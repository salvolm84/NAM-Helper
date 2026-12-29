#include "MainComponent.h"

#include "UI/Theme.h"

using namespace juce;

namespace
{
    constexpr const char* kDefaultCaptureInput     = "Mic/Line/Inst In 1";
    constexpr const char* kDefaultCalibrationInput = "Mic/Line/Inst In 2";
    constexpr const char* kDefaultSendOutput       = "Line Out 8";
    constexpr int kDefaultBufferSize = 256;
    constexpr int kHeaderHeight = 68;
    constexpr int kDefaultWidth = 1400, kDefaultHeight = 920;
    constexpr int kMinWidth = 1180, kMinHeight = 780;
    constexpr const char* kUiScaleKey = "uiScale";

    int findChannel (const StringArray& names, const String& saved, const String& preferred, int fallback)
    {
        if (saved.isNotEmpty() && names.contains (saved)) return names.indexOf (saved);
        if (names.contains (preferred)) return names.indexOf (preferred);
        return isPositiveAndBelow (fallback, names.size()) ? fallback : -1;
    }
}

std::unique_ptr<PropertiesFile> MainComponent::createSettingsFile()
{
    PropertiesFile::Options options;
    // Snapshot runs (developer aid) must not touch the user's real settings.
    const bool snapshot = JUCEApplicationBase::getCommandLineParameters().contains ("--snapshot=");
    options.applicationName = snapshot ? "NAM Helper Snapshot" : "NAM Helper";
    options.filenameSuffix = ".settings";
    options.folderName = "NAM Helper";
    options.osxLibrarySubFolder = "Application Support";
    options.storageFormat = PropertiesFile::storeAsXML;
    return std::make_unique<PropertiesFile> (options);
}

MainComponent::MainComponent()
    : settingsFile (createSettingsFile()),
      ctx (engine, reader, *settingsFile),
      header (ctx),
      calibrationPage (ctx),
      capturePage (ctx),
      settingsPanel (ctx)
{
    LookAndFeel::setDefaultLookAndFeel (&lookAndFeel);
    setLookAndFeel (&lookAndFeel);

    ctx.sendCal = SendCalibration::fromJson (settingsFile->getValue (settingsKeys::sendCalibration));
    ctx.openSettings = [this] { showSettings (true); };

    addAndMakeVisible (header);
    addAndMakeVisible (calibrationPage);
    addChildComponent (capturePage);
    addChildComponent (settingsPanel);

    header.onTabChanged = [this] (int i) { showTab (i); };
    header.onSettings = [this] { showSettings (true); };

    settingsPanel.onClose = [this] { showSettings (false); };
    settingsPanel.onDeviceChange = [this] (const String& name, int buffer)
    {
        openAudio (name, buffer);
        settingsPanel.populate (deviceError);
    };
    settingsPanel.onChannelsChange = [this] (int a, int b, int c) { applyChannels (a, b, c); };
    settingsPanel.onScaleChange = [this] (float s) { applyUiScale (s); };

    // Interface scale: saved value, or 125 % on screens large enough for it.
    float scale = (float) settingsFile->getDoubleValue (kUiScaleKey, 0.0);
    if (scale <= 0.0f)
    {
        const auto area = Desktop::getInstance().getDisplays().getPrimaryDisplay()->userBounds.getSmallestIntegerContainer();
        scale = (area.getWidth() >= kDefaultWidth * 1.25f && area.getHeight() >= kDefaultHeight * 1.25f) ? 1.25f : 1.0f;
    }
    Desktop::getInstance().setGlobalScaleFactor (jlimit (1.0f, 2.0f, scale));
    setWantsKeyboardFocus (true);

    engine.getDeviceManager().addChangeListener (this);
    reader.start();

    setSize (kDefaultWidth, kDefaultHeight);

    // Ask for input access first (macOS privacy), then open the interface.
    RuntimePermissions::request (RuntimePermissions::recordAudio,
                                 [safe = Component::SafePointer<MainComponent> (this)] (bool granted)
                                 {
                                     if (safe == nullptr) return;
                                     safe->permissionDenied = ! granted;
                                     safe->openAudio (safe->settingsFile->getValue (settingsKeys::deviceName),
                                                      safe->settingsFile->getIntValue (settingsKeys::bufferSize, kDefaultBufferSize));
                                 });

    lastTick = Time::getMillisecondCounterHiRes();
    startTimerHz (30);
}

MainComponent::~MainComponent()
{
    stopTimer();
    engine.stopTone();
    if (isCapturing())
        engine.abortCapture();

    engine.getDeviceManager().removeChangeListener (this);
    reader.stop();
    settingsFile->saveIfNeeded();

    setLookAndFeel (nullptr);
    LookAndFeel::setDefaultLookAndFeel (nullptr);
}

bool MainComponent::isCapturing() const   { return engine.getCaptureState() == AudioEngine::CaptureState::running; }
void MainComponent::abortCapture()        { engine.abortCapture(); }

//==============================================================================
void MainComponent::openAudio (const String& preferredDevice, int bufferSize)
{
    const auto devices = engine.getAvailableDeviceNames();
    String name;

    if (preferredDevice.isNotEmpty() && devices.contains (preferredDevice))
        name = preferredDevice;
    else
        for (auto& d : devices)
            if (d.containsIgnoreCase ("UltraLite")) { name = d; break; }

    if (name.isEmpty())
    {
        deviceError = devices.isEmpty() ? "No Core Audio device with inputs and outputs found."
                                        : "MOTU UltraLite not found: choose an interface in Settings.";
        if (devices.isEmpty())
            return;
        name = devices[0];
    }

    const auto error = engine.openDevice (name, bufferSize > 0 ? bufferSize : kDefaultBufferSize);

    if (error.isNotEmpty())
        deviceError = error;
    else if (! name.containsIgnoreCase ("UltraLite"))
        deviceError = "Using " + name + ": hardware gain and calibration tables are only valid for the MOTU UltraLite mk5.";
    else
        deviceError.clear();

    if (permissionDenied)
        deviceError = "Microphone access is denied, so inputs are silent. Allow NAM Helper in System Settings > Privacy & Security > Microphone.";

    settingsFile->setValue (settingsKeys::deviceName, engine.getDeviceName());
    settingsFile->setValue (settingsKeys::bufferSize, engine.getBufferSize());
    resolveChannels();
    resized();
}

void MainComponent::resolveChannels()
{
    const auto ins = engine.getInputChannelNames();
    const auto outs = engine.getOutputChannelNames();

    engine.setChannels (findChannel (ins, settingsFile->getValue (settingsKeys::captureInputName), kDefaultCaptureInput, 0),
                        findChannel (ins, settingsFile->getValue (settingsKeys::calibrationInName), kDefaultCalibrationInput, 1),
                        findChannel (outs, settingsFile->getValue (settingsKeys::sendOutputName), kDefaultSendOutput, 7));

    for (auto& t : ctx.trackers)
        t.reset();
}

void MainComponent::applyChannels (int captureIn, int calibrationIn, int sendOut)
{
    if (isCapturing())
        return;

    engine.stopTone();
    engine.setChannels (captureIn, calibrationIn, sendOut);

    const auto ins = engine.getInputChannelNames();
    const auto outs = engine.getOutputChannelNames();
    settingsFile->setValue (settingsKeys::captureInputName, ins[captureIn]);
    settingsFile->setValue (settingsKeys::calibrationInName, ins[calibrationIn]);
    settingsFile->setValue (settingsKeys::sendOutputName, outs[sendOut]);
    settingsFile->saveIfNeeded();

    for (auto& t : ctx.trackers)
        t.reset();
}

void MainComponent::changeListenerCallback (ChangeBroadcaster*)
{
    // Device list / state changed (e.g. interface unplugged or replugged).
    if (! engine.isDeviceOpen() && deviceError.isEmpty())
        deviceError = "The audio device stopped. Reconnect the interface or choose one in Settings.";
    else if (engine.isDeviceOpen() && deviceError.startsWith ("The audio device stopped"))
        deviceError.clear();

    resolveChannels();
    resized();
}

void MainComponent::showSettings (bool shouldShow)
{
    if (shouldShow)
    {
        settingsPanel.populate (deviceError);
        settingsPanel.setVisible (true);
        settingsPanel.toFront (true);
        settingsPanel.grabKeyboardFocus();
    }
    else
    {
        settingsPanel.setVisible (false);
        settingsFile->saveIfNeeded();
    }
}

void MainComponent::applyUiScale (float scale)
{
    scale = jlimit (1.0f, 2.0f, scale);
    Desktop::getInstance().setGlobalScaleFactor (scale);
    settingsFile->setValue (kUiScaleKey, scale);
    settingsFile->saveIfNeeded();
    fitWindowToScreen();

    if (settingsPanel.isVisible())
        settingsPanel.populate (deviceError);
}

void MainComponent::stepUiScale (int direction)
{
    const auto& steps = SettingsPanel::scaleSteps();
    const float current = Desktop::getInstance().getGlobalScaleFactor();
    int idx = 0;
    for (int i = 0; i < steps.size(); ++i)
        if (std::abs (steps[i] - current) < std::abs (steps[idx] - current))
            idx = i;

    if (direction == 0)
        applyUiScale (1.0f);
    else
        applyUiScale (steps[jlimit (0, steps.size() - 1, idx + direction)]);
}

void MainComponent::fitWindowToScreen()
{
    auto* window = findParentComponentOfClass<DocumentWindow>();
    if (window == nullptr)
        return;

    const auto* display = Desktop::getInstance().getDisplays().getDisplayForRect (window->getScreenBounds());
    if (display == nullptr)
        return;

    const auto area = display->userBounds.getSmallestIntegerContainer();
    window->setResizeLimits (jmin (kMinWidth, area.getWidth()), jmin (kMinHeight, area.getHeight() - 30), 5000, 4000);

    auto bounds = window->getBounds();
    if (bounds.getWidth() > area.getWidth() || bounds.getHeight() > area.getHeight())
        bounds = bounds.withSize (jmin (bounds.getWidth(), area.getWidth()), jmin (bounds.getHeight(), area.getHeight()));
    window->setBounds (bounds.constrainedWithin (area));
}

bool MainComponent::keyPressed (const KeyPress& key)
{
    if (! key.getModifiers().isCommandDown())
        return false;

    const auto ch = key.getTextCharacter();
    const int code = key.getKeyCode();

    if (ch == '=' || ch == '+' || code == '=' || code == '+') { stepUiScale (+1); return true; }
    if (ch == '-' || code == '-')                              { stepUiScale (-1); return true; }
    if (ch == '0' || code == '0')                              { stepUiScale (0);  return true; }
    return false;
}

void MainComponent::showTab (int index)
{
    calibrationPage.setVisible (index == 0);
    capturePage.setVisible (index == 1);
}

//==============================================================================
void MainComponent::timerCallback()
{
    const double now = Time::getMillisecondCounterHiRes();
    const float dt = (float) jlimit (0.001, 0.2, (now - lastTick) * 0.001);
    lastTick = now;

    ctx.motu = reader.getSnapshot();

    for (int i = 0; i < 2; ++i)
    {
        const auto which = (AudioEngine::Input) i;
        ctx.framePeak[i] = engine.popPeak (which);

        // A gain change invalidates the running average.
        const int g = ctx.motu.gainFor (ctx.physicalInput (which));
        if (g != lastGain[i])
        {
            lastGain[i] = g;
            ctx.trackers[i].reset();
        }

        ctx.trackers[i].push (engine.getWindowStats (which));
    }

    header.refresh();
    calibrationPage.refresh (dt);
    capturePage.refresh (dt);

    if (deviceError.isNotEmpty())
        repaint (0, kHeaderHeight, getWidth(), 30);
}

void MainComponent::paint (Graphics& g)
{
    g.fillAll (theme::bg);

    if (deviceError.isNotEmpty())
    {
        auto banner = Rectangle<int> (0, kHeaderHeight, getWidth(), 30).toFloat();
        g.setColour (theme::danger.withAlpha (0.12f));
        g.fillRect (banner);
        g.setColour (theme::danger.withAlpha (0.4f));
        g.fillRect (banner.removeFromBottom (1.0f));
        theme::drawStatusDot (g, { 26.0f, banner.getCentreY() }, theme::danger, 3.0f);
        g.setColour (theme::text);
        g.setFont (theme::ui (12.5f));
        g.drawText (deviceError, banner.withTrimmedLeft (40.0f).withTrimmedRight (20.0f), Justification::centredLeft, true);
    }
}

void MainComponent::resized()
{
    auto r = getLocalBounds();
    header.setBounds (r.removeFromTop (kHeaderHeight));

    if (deviceError.isNotEmpty())
        r.removeFromTop (30);

    calibrationPage.setBounds (r);
    capturePage.setBounds (r);
    settingsPanel.setBounds (getLocalBounds());
}
