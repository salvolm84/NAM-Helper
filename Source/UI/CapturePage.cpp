#include "CapturePage.h"

#include "NamLookAndFeel.h"
#include "Theme.h"

using namespace juce;

namespace
{
    const String kArrow = String (CharPointer_UTF8 ("\xe2\x86\x92"));
    const String kDot   = String (CharPointer_UTF8 (" \xc2\xb7 "));
    const String kTick  = String (CharPointer_UTF8 ("\xe2\x9c\x93"));
    const String kDash  = String (CharPointer_UTF8 ("\xe2\x80\x94"));
    constexpr const char* kTone3000CaptureUrl = "https://www.tone3000.com/capture";
    constexpr const char* kCaptureExtraKey = "captureExtra";
    constexpr const char* kAppendCalibrationKey = "appendCalibrationToName";

    String formatTime (double seconds)
    {
        seconds = jmax (0.0, seconds);
        const int m = (int) (seconds / 60.0);
        const double s = seconds - m * 60.0;
        return String (m) + ":" + String (s, 1).paddedLeft ('0', 4);
    }

    void drawCardHeader (Graphics& g, Rectangle<float> r, const String& title, const String& subtitle, Colour accent)
    {
        g.setColour (accent);
        g.fillRoundedRectangle (r.getX(), r.getY() + 3.0f, 3.0f, 14.0f, 1.5f);
        g.setColour (theme::text);
        g.setFont (theme::ui (14.0f, true).withExtraKerningFactor (0.05f));
        g.drawText (title, r.withTrimmedLeft (12.0f).withHeight (20.0f), Justification::centredLeft, false);
        if (subtitle.isNotEmpty())
            theme::drawCaption (g, subtitle, r.withTrimmedLeft (12.0f).withTrimmedTop (20.0f).withHeight (16.0f), theme::textFaint);
    }

    File defaultOutputFolder()
    {
        return File::getSpecialLocation (File::userMusicDirectory).getChildFile ("NAM Captures");
    }
}

CapturePage::CapturePage (AppContext& c) : ctx (c), gearCard (c, gear, library)
{
    // Gear -----------------------------------------------------------------------
    gearCard.onProfileChanged = [this] { repaint(); };
    gearCard.onEditControls = [this] { openGearEditor(); };
    addAndMakeVisible (gearCard);
    gearCard.restoreSession();

    // Sweep ----------------------------------------------------------------------
    NamLookAndFeel::setVariant (loadSweepButton, "primary");
    loadSweepButton.onClick = [this] { chooseSweep(); };
    addAndMakeVisible (loadSweepButton);

    NamLookAndFeel::setVariant (getSweepButton, "ghost");
    getSweepButton.setTooltip (String ("Opens TONE3000 in your browser: Create Tone ") + kArrow + " Capture "
                               + kArrow + " download the sweep signal, then load it here.");
    getSweepButton.onClick = [] { URL (kTone3000CaptureUrl).launchInDefaultBrowser(); };
    addAndMakeVisible (getSweepButton);

    // Output -----------------------------------------------------------------------
    extraEditor.setFont (theme::ui (14.0f));
    extraEditor.setIndents (10, 0);
    extraEditor.setJustification (Justification::centredLeft);
    extraEditor.setTextToShowWhenEmpty ("Optional suffix, e.g. take2", theme::textFaint);
    extraEditor.setText (ctx.settings.getValue (kCaptureExtraKey), dontSendNotification);
    extraEditor.onTextChange = [this]
    {
        ctx.settings.setValue (kCaptureExtraKey, extraEditor.getText());
        repaint();
    };
    addAndMakeVisible (extraEditor);

    NamLookAndFeel::setVariant (folderButton, "ghost");
    folderButton.onClick = [this] { chooseFolder(); };
    addAndMakeVisible (folderButton);

    NamLookAndFeel::setVariant (revealButton, "ghost");
    revealButton.onClick = [this]
    {
        if (lastSaved.existsAsFile()) lastSaved.revealToUser();
        else if (outputFolder.isDirectory()) outputFolder.revealToUser();
    };
    addAndMakeVisible (revealButton);


    appendCalToggle.setToggleState (ctx.settings.getBoolValue (kAppendCalibrationKey, false), dontSendNotification);
    appendCalToggle.setTooltip ("Adds e.g. \"IN+8.80 OUT+7.82\" after the control values: IN = Send Level (input_level_dbu), "
                                "OUT = Return Level (output_level_dbu). Values that are not available are left out.");
    appendCalToggle.onClick = [this]
    {
        ctx.settings.setValue (kAppendCalibrationKey, appendCalToggle.getToggleState());
        repaint();
    };
    addAndMakeVisible (appendCalToggle);

    const auto savedFolder = ctx.settings.getValue (settingsKeys::outputFolder);
    outputFolder = savedFolder.isNotEmpty() ? File (savedFolder) : defaultOutputFolder();

    // Capture ----------------------------------------------------------------------
    meter.setRange (-48.0f, 0.0f);
    meter.setTargetDb (-8.0f);
    addAndMakeVisible (meter);
    addAndMakeVisible (waveform);

    NamLookAndFeel::setVariant (recordButton, "danger");
    recordButton.onClick = [this] { requestStart(); };
    addAndMakeVisible (recordButton);

    NamLookAndFeel::setVariant (abortButton, "ghost");
    abortButton.onClick = [this] { ctx.engine.abortCapture(); };
    addChildComponent (abortButton);

    const auto savedSweep = ctx.settings.getValue (settingsKeys::sweepPath);
    if (savedSweep.isNotEmpty())
        loadSweep (File (savedSweep));
}

CapturePage::~CapturePage()
{
    if (isCapturing())
        ctx.engine.abortCapture();
}

bool CapturePage::isCapturing() const
{
    return ctx.engine.isRunning (AudioEngine::Purpose::capture);
}

void CapturePage::loadDemoContent()
{
    gear = GearProfile();
    gear.brand = "Boss";
    gear.model = "BD2";
    gear.controls.push_back (GearControl::makeKnob ("Volume", "V", 0, 10, 0.5, 5));
    gear.controls.push_back (GearControl::makeKnob ("Tone", "T", 0, 10, 0.5, 4));
    gear.controls.push_back (GearControl::makeKnob ("Gain", "G", 0, 10, 0.5, 3));
    gear.controls.push_back (GearControl::makeToggle ("Boost", "B", "Off", "On"));
    gear.controls.push_back (GearControl::makeSelector ("Clip", "C", { "Si", "Ge", "LED" }));
    gear.controls.back().selected = 1;
    gearCard.restoreSessionFrom (gear);

    const int n = 48000 * 20;
    AudioBuffer<float> demo (1, n);
    for (int i = 0; i < n; ++i)
    {
        const double t = i / 48000.0;
        demo.setSample (0, i, (float) (0.7 * std::sin (2.0 * MathConstants<double>::pi * (20.0 * t + 400.0 * t * t))
                                       * (0.6 + 0.4 * std::sin (t * 0.9))));
    }
    waveform.setSweep (demo, 48000.0);
    waveform.beginRecording (n);
    demo.applyGain (0.55f);
    waveform.update (demo.getReadPointer (0), n * 62 / 100);
    repaint();
}

//==============================================================================
void CapturePage::openGearEditor()
{
    if (isCapturing())
        return;

    gearEditor = std::make_unique<GearEditor> (gear);
    gearEditor->onChanged = [this] { repaint(); };
    gearEditor->onClose = [this]
    {
        MessageManager::callAsync ([safe = Component::SafePointer<CapturePage> (this)]
        {
            if (safe != nullptr) safe->closeGearEditor();
        });
    };
    addAndMakeVisible (*gearEditor);
    gearEditor->setBounds (getLocalBounds());
    gearEditor->grabKeyboardFocus();
}

void CapturePage::closeGearEditor()
{
    if (gearEditor == nullptr)
        return;

    // Commit an edit that is still focused (min/max fields apply on focus loss).
    if (auto* focused = Component::getCurrentlyFocusedComponent())
        if (gearEditor->isParentOf (focused))
            focused->giveAwayKeyboardFocus();

    gearEditor = nullptr;
    gearCard.rebuildCells();
    repaint();
}

//==============================================================================
void CapturePage::chooseSweep()
{
    auto start = sweep.file.existsAsFile() ? sweep.file.getParentDirectory()
                                           : File::getSpecialLocation (File::userHomeDirectory).getChildFile ("Downloads");
    chooser = std::make_unique<FileChooser> ("Choose the TONE3000 sweep signal (48 kHz WAV)", start, "*.wav;*.WAV");
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                          [this] (const FileChooser& fc)
                          {
                              const auto f = fc.getResult();
                              if (f.existsAsFile())
                                  loadSweep (f);
                          });
}

void CapturePage::loadSweep (const File& f)
{
    if (isCapturing())
        return;

    SweepData loaded;
    const auto result = audiofiles::loadSweep (f, loaded);

    if (result.failed())
    {
        sweepError = result.getErrorMessage();
        sweep = SweepData{};
        waveform.clearSweep();
    }
    else
    {
        sweepError.clear();
        sweep = std::move (loaded);
        waveform.setSweep (sweep.samples, sweep.sampleRate);
        ctx.settings.setValue (settingsKeys::sweepPath, f.getFullPathName());
    }
    repaint();
}

void CapturePage::chooseFolder()
{
    chooser = std::make_unique<FileChooser> ("Choose the folder for captures", outputFolder.exists() ? outputFolder : defaultOutputFolder());
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectDirectories
                              | FileBrowserComponent::canSelectFiles,
                          [this] (const FileChooser& fc)
                          {
                              auto f = fc.getResult();
                              if (f == File()) return;
                              if (! f.isDirectory()) f = f.getParentDirectory();
                              outputFolder = f;
                              ctx.settings.setValue (settingsKeys::outputFolder, f.getFullPathName());
                              repaint();
                          });
}

std::optional<double> CapturePage::fileNameSendDbu() const
{
    return ctx.sendCal.valid ? std::optional<double> (ctx.sendCal.sendDbu) : std::nullopt;
}

File CapturePage::targetFile() const
{
    String extra = extraEditor.getText().trim();

    if (appendCalToggle.getToggleState())
        extra = (calibrationFileTokens (fileNameSendDbu(), ctx.returnLevelDbu()) + " " + extra).trim();

    const auto stem = gear.fileNameStem (extra);
    return stem.isEmpty() ? File() : outputFolder.getChildFile (stem + ".wav");
}

//==============================================================================
std::vector<CapturePage::CheckItem> CapturePage::buildChecklist() const
{
    std::vector<CheckItem> items;
    const bool deviceOk = ctx.engine.isDeviceOpen() && std::abs (ctx.engine.getSampleRate() - AudioEngine::kSampleRate) < 0.5;
    const bool routingOk = ctx.engine.getCaptureInputIndex() >= 0 && ctx.engine.getSendOutputIndex() >= 0;

    items.push_back ({ deviceOk, true, deviceOk ? "Audio device at 48 kHz" : "Audio device not at 48 kHz" });
    items.push_back ({ routingOk, true, ctx.sendOutputName() + "  " + kArrow + "  gear  " + kArrow + "  " + ctx.inputName (AudioEngine::captureInput) });
    items.push_back ({ sweep.isLoaded(), true, sweep.isLoaded() ? "Sweep loaded (" + formatTime (sweep.getLengthSeconds()) + ")" : "Load the TONE3000 sweep" });
    items.push_back ({ gear.hasName(), true, gear.hasName() ? "Gear: " + gear.displayName() : "Enter the gear brand / model" });

    const auto gain = ctx.gainFor (AudioEngine::captureInput);
    if (! gain.has_value())
        items.push_back ({ false, false, "IN 1 gain unknown (CueMix offline)" });
    else if (! cal::isCalibratedGain (*gain))
        items.push_back ({ false, false, "IN 1 gain " + String (*gain) + " dB outside 0-26 dB" });
    else
        items.push_back ({ true, false, "Return " + theme::signedDb (*ctx.returnLevelDbu()) + " dBu (IN 1 " + String (*gain) + " dB)" });

    items.push_back ({ ctx.sendCal.valid, false, ctx.sendCal.valid ? "Send " + theme::signedDb (ctx.sendCal.sendDbu) + " dBu"
                                                                   : (appendCalToggle.getToggleState() ? "Send not measured: no IN in name"
                                                                                                       : "Send Level not measured") });
    return items;
}

bool CapturePage::canStart() const
{
    if (ctx.engine.getCaptureState() != AudioEngine::CaptureState::idle || gearEditor != nullptr)
        return false;

    for (auto& item : buildChecklist())
        if (item.blocking && ! item.ok)
            return false;

    return true;
}

void CapturePage::requestStart()
{
    if (! canStart())
        return;

    const auto file = targetFile();

    if (file.exists())
    {
        auto options = MessageBoxOptions::makeOptionsOkCancel (MessageBoxIconType::QuestionIcon,
                                                               "Replace existing capture?",
                                                               file.getFileName() + " already exists in " + outputFolder.getFullPathName()
                                                                   + ".\nIt (and its .json) will be replaced when the new capture completes.",
                                                               "Replace", "Cancel", this);
        messageBox = NativeMessageBox::showScopedAsync (options, [this, file] (int result)
        {
            if (result == 1)
                beginCapture (file);
        });
        return;
    }

    beginCapture (file);
}

void CapturePage::beginCapture (const File& file)
{
    if (ctx.engine.isToneOn())
    {
        // Let the tone ramp out before the sweep starts.
        ctx.engine.stopTone();
        Timer::callAfterDelay (120, [safe = Component::SafePointer<CapturePage> (this), file]
        {
            if (safe != nullptr) safe->beginCapture (file);
        });
        return;
    }

    pendingFile = file;
    gearAtStart = gear;
    sendAtStart = ctx.sendCal;
    xrunsAtStart = ctx.engine.getXRunCount();
    gainAtStart = ctx.gainFor (AudioEngine::captureInput);
    returnAtStart = ctx.returnLevelDbu();
    gainChangedDuringCapture = false;
    startedAt = Time::getCurrentTime();
    resultLines.clear();
    resultColours.clear();
    meter.reset();

    const auto result = ctx.engine.startCapture (sweep.samples);

    if (result.failed())
        setResult (result.getErrorMessage(), theme::danger);
    else
        waveform.beginRecording (sweep.samples.getNumSamples());

    repaint();
}

void CapturePage::setResult (const String& text, Colour colour)
{
    resultLines.add (text);
    resultColours.add (colour);
}

Result CapturePage::writeSidecar (const File& wav) const
{
    auto opt = [] (std::optional<double> v) { return v.has_value() ? var (std::round (*v * 100.0) / 100.0) : var(); };

    auto* calib = new DynamicObject();
    calib->setProperty ("input_level_dbu", sendAtStart.valid ? var (std::round (sendAtStart.sendDbu * 100.0) / 100.0) : var());
    calib->setProperty ("output_level_dbu", opt (returnAtStart));

    auto* t3k = new DynamicObject();
    t3k->setProperty ("send_level_dbu", calib->getProperty ("input_level_dbu"));
    t3k->setProperty ("return_level_dbu", calib->getProperty ("output_level_dbu"));

    auto* hw = new DynamicObject();
    hw->setProperty ("interface", ctx.engine.getDeviceName());
    hw->setProperty ("capture_input", ctx.inputName (AudioEngine::captureInput));
    hw->setProperty ("send_output", ctx.sendOutputName());
    hw->setProperty ("capture_input_gain_db", gainAtStart.has_value() ? var (*gainAtStart) : var());
    hw->setProperty ("gain_changed_during_capture", gainChangedDuringCapture);

    auto* send = new DynamicObject();
    if (sendAtStart.valid)
    {
        send->setProperty ("measured_at", sendAtStart.measuredAt.toISO8601 (true));
        send->setProperty ("tone_dbfs", sendAtStart.toneDbfs);
        send->setProperty ("measured_peak_dbfs", std::round (sendAtStart.measuredDbfs * 100.0) / 100.0);
        send->setProperty ("calibration_input_gain_db", sendAtStart.in2GainDb);
    }

    const int dropouts = (xrunsAtStart >= 0 && ctx.engine.getXRunCount() >= 0) ? ctx.engine.getXRunCount() - xrunsAtStart : -1;

    auto* capture = new DynamicObject();
    capture->setProperty ("peak_dbfs", std::round (Decibels::gainToDecibels (ctx.engine.getCapturePeak(), -120.0f) * 100.0f) / 100.0f);
    capture->setProperty ("clipped_samples", ctx.engine.getCaptureClipCount());
    capture->setProperty ("dropouts", dropouts >= 0 ? var (dropouts) : var());

    auto* root = new DynamicObject();
    root->setProperty ("file", wav.getFileName());
    root->setProperty ("recorded_at", startedAt.toISO8601 (true));
    root->setProperty ("sample_rate", 48000);
    root->setProperty ("bit_depth", 24);
    root->setProperty ("channels", 1);
    root->setProperty ("length_samples", ctx.engine.getRecording().getNumSamples());
    root->setProperty ("sweep_file", sweep.file.getFileName());
    root->setProperty ("gear", gearAtStart.toVar (true));
    root->setProperty ("calibration", var (calib));
    root->setProperty ("tone3000", var (t3k));
    root->setProperty ("hardware", var (hw));
    root->setProperty ("send_measurement", var (send));
    root->setProperty ("capture", var (capture));
    root->setProperty ("generator", String ("NAM Helper ") + JUCE_APPLICATION_VERSION_STRING);

    const auto json = wav.withFileExtension ("json");
    if (! json.replaceWithText (JSON::toString (var (root), false)))
        return Result::fail ("Could not write " + json.getFileName());

    return Result::ok();
}

void CapturePage::finishCapture()
{
    const auto state = ctx.engine.getCaptureState();
    resultLines.clear();
    resultColours.clear();

    if (state == AudioEngine::CaptureState::aborted)
    {
        setResult ("Capture aborted: nothing was saved.", theme::warn);
    }
    else if (state == AudioEngine::CaptureState::deviceLost)
    {
        setResult ("The audio device stopped during the capture: nothing was saved.", theme::danger);
    }
    else if (state == AudioEngine::CaptureState::completed)
    {
        const auto& rec = ctx.engine.getRecording();
        waveform.update (rec.getReadPointer (0), rec.getNumSamples());

        const auto result = audiofiles::writeMonoWav (pendingFile, rec, rec.getNumSamples(), AudioEngine::kSampleRate);

        if (result.failed())
        {
            setResult ("Save failed: " + result.getErrorMessage(), theme::danger);
        }
        else
        {
            lastSaved = pendingFile;
            const float peakDb = Decibels::gainToDecibels (ctx.engine.getCapturePeak(), -120.0f);
            setResult (kTick + "  Saved " + pendingFile.getFileName() + "  (+ .json)" + kDot + formatTime (rec.getNumSamples() / AudioEngine::kSampleRate) + kDot + "peak " + String (peakDb, 1) + " dBFS",
                       theme::ok);

            if (auto r = writeSidecar (pendingFile); r.failed())
                setResult (r.getErrorMessage(), theme::warn);

            const int clips = ctx.engine.getCaptureClipCount();
            const int xruns = (xrunsAtStart >= 0 && ctx.engine.getXRunCount() >= 0) ? ctx.engine.getXRunCount() - xrunsAtStart : 0;

            if (clips > 0)
                setResult (String (clips) + " clipped samples: lower the IN 1 gain and capture again.", theme::danger);
            if (xruns > 0)
                setResult (String (xruns) + " audio dropout(s): raise the buffer size (Settings) and capture again.", theme::danger);
            if (gainChangedDuringCapture)
                setResult ("The IN 1 gain changed during the capture: the Return Level is ambiguous.", theme::warn);
            if (peakDb < -30.0f)
                setResult ("Very low level: consider raising the IN 1 gain (TONE3000 suggests peaks around -8 dBFS).", theme::warn);

            if (clips == 0 && xruns == 0 && ! gainChangedDuringCapture)
                setResult ("TONE3000: Send " + (sendAtStart.valid ? theme::signedDb (sendAtStart.sendDbu) : String ("?"))
                               + " dBu" + kDot + "Return " + theme::dbOrDash (returnAtStart) + " dBu", theme::text);
        }
    }

    waveform.endRecording();
    ctx.engine.acknowledgeCapture();
}

//==============================================================================
void CapturePage::refresh (float dt)
{
    meter.update (ctx.framePeak[AudioEngine::captureInput], dt);

    const auto state = ctx.engine.getCaptureState();
    const bool ours = ctx.engine.getCapturePurpose() == AudioEngine::Purpose::capture;

    if (! ours)
    {
        // A reamp-box analysis owns the engine: nothing to track here.
    }
    else if (state == AudioEngine::CaptureState::running)
    {
        if (ctx.gainFor (AudioEngine::captureInput) != gainAtStart)
            gainChangedDuringCapture = true;

        waveform.update (ctx.engine.getRecording().getReadPointer (0), ctx.engine.getCapturePosition());
    }
    else if (state != AudioEngine::CaptureState::idle)
    {
        finishCapture();
    }

    const bool running = isCapturing();
    recordButton.setVisible (! running);
    recordButton.setEnabled (canStart());
    abortButton.setVisible (running);
    gearCard.setLocked (running);
    loadSweepButton.setEnabled (! running);
    folderButton.setEnabled (! running);
    extraEditor.setEnabled (! running);
    appendCalToggle.setEnabled (! running);
    revealButton.setEnabled (lastSaved.existsAsFile() || outputFolder.isDirectory());

    repaint (captureCard);
}

void CapturePage::resized()
{
    auto r = getLocalBounds().reduced (20);
    const int gap = 16;

    auto left = r.removeFromLeft (jmax (470, r.getWidth() * 46 / 100));
    r.removeFromLeft (gap);
    captureCard = r;

    outputCard = left.removeFromBottom (216);
    left.removeFromBottom (gap);
    sweepCard = left.removeFromBottom (100);
    left.removeFromBottom (gap);
    gearCard.setBounds (left);

    // Sweep card: title row with buttons, info below
    {
        auto c = sweepCard.reduced (20);
        auto top = c.removeFromTop (34);
        getSweepButton.setBounds (top.removeFromRight (176));
        top.removeFromRight (8);
        loadSweepButton.setBounds (top.removeFromRight (140));
        c.removeFromTop (8);
        sweepInfo = c;
    }

    // Output card
    {
        auto c = outputCard.reduced (20);
        c.removeFromTop (40);
        fileNameArea = c.removeFromTop (40);
        c.removeFromTop (10 + 18);
        auto row = c.removeFromTop (32);
        const int extraW = jmin (210, row.getWidth() / 3);
        extraEditor.setBounds (row.removeFromLeft (extraW));
        row.removeFromLeft (14);
        revealButton.setBounds (row.removeFromRight (128));
        row.removeFromRight (6);
        folderButton.setBounds (row.removeFromRight (92));
        c.removeFromTop (12);
        appendCalToggle.setBounds (c.removeFromTop (24));
    }

    // Capture card
    {
        auto c = captureCard.reduced (22);
        c.removeFromTop (52);
        readoutArea = c.removeFromTop (78);
        c.removeFromTop (16);
        meterArea = c.removeFromTop (20);
        meter.setBounds (c.removeFromTop (40));
        c.removeFromTop (14);

        resultArea = c.removeFromBottom (70);
        c.removeFromBottom (8);
        progressArea = c.removeFromBottom (22);
        c.removeFromBottom (10);
        auto buttons = c.removeFromBottom (50);
        recordButton.setBounds (buttons.removeFromLeft (240));
        abortButton.setBounds (recordButton.getBounds());
        c.removeFromBottom (14);
        checklistArea = c.removeFromBottom (22 + 3 * 24);
        c.removeFromBottom (14);

        waveformCaption = c.removeFromTop (20);
        waveform.setBounds (c);
    }

    if (gearEditor != nullptr)
        gearEditor->setBounds (getLocalBounds());
}

void CapturePage::paint (Graphics& g)
{
    // --- Sweep card -------------------------------------------------------------
    theme::fillPanel (g, sweepCard.toFloat());
    drawCardHeader (g, sweepCard.toFloat().reduced (20.0f), "SWEEP SIGNAL", "TONE3000 / NAM training input", theme::accent2);
    {
        auto info = sweepInfo.toFloat();

        if (sweep.isLoaded())
        {
            g.setColour (theme::text);
            g.setFont (theme::ui (13.5f, true));
            g.drawText (sweep.file.getFileName(), info.removeFromTop (20.0f), Justification::centredLeft, true);

            g.setFont (theme::mono (11.5f));
            g.setColour (theme::textDim);
            String details = formatTime (sweep.getLengthSeconds()) + kDot + "48 kHz" + kDot + String (sweep.sourceBitDepth) + "-bit" + kDot
                             + (sweep.sourceChannels == 1 ? "mono" : String (sweep.sourceChannels) + " ch") + kDot + "peak "
                             + String (sweep.peakDbfs, 1) + " dBFS";
            if (sweep.note.isNotEmpty())
                details << kDot << sweep.note;
            g.drawText (details, info.removeFromTop (18.0f), Justification::centredLeft, true);
        }
        else
        {
            g.setColour (sweepError.isNotEmpty() ? theme::danger : theme::textDim);
            g.setFont (theme::ui (12.0f));
            g.drawFittedText (sweepError.isNotEmpty() ? sweepError
                                                      : String ("Download it from TONE3000 (Create Tone ") + kArrow + " Capture) and load the WAV. "
                                                            "It is played unmodified on " + ctx.sendOutputName() + ".",
                              info.toNearestInt(), Justification::topLeft, 2, 1.0f);
        }
    }

    // --- Output card ------------------------------------------------------------
    theme::fillPanel (g, outputCard.toFloat());
    drawCardHeader (g, outputCard.toFloat().reduced (20.0f), "OUTPUT FILE", "48 kHz" + kDot + "24-bit" + kDot + "mono WAV  +  .json with calibration & control values", theme::accent);
    {
        const auto f = targetFile();
        auto fn = fileNameArea.toFloat();
        theme::fillPanel (g, fn, 7.0f, theme::well, theme::border);
        g.setFont (theme::mono (14.0f, true));
        g.setColour (f != File() ? theme::text : theme::textFaint);
        g.drawText (f != File() ? f.getFileName() : String ("Enter the gear brand / model above"), fn.reduced (12.0f, 0), Justification::centredLeft, true);

        if (f.exists() && ! isCapturing())
            theme::drawTag (g, "Exists", { fn.getRight() - 74.0f, fn.getCentreY() - 8.5f }, theme::warn);
        else if (appendCalToggle.getToggleState() && (! fileNameSendDbu().has_value() || ! ctx.returnLevelDbu().has_value()))
            theme::drawTag (g, fileNameSendDbu().has_value() ? "No OUT" : (ctx.returnLevelDbu().has_value() ? "No IN" : "No IN / OUT"),
                            { fn.getRight() - 108.0f, fn.getCentreY() - 8.5f }, theme::warn);

        theme::drawCaption (g, "Suffix", extraEditor.getBounds().toFloat().translated (0, -18.0f).withHeight (16.0f));
        auto folderText = Rectangle<int> (extraEditor.getRight() + 14, extraEditor.getY(), folderButton.getX() - extraEditor.getRight() - 20, extraEditor.getHeight()).toFloat();
        theme::drawCaption (g, "Folder", folderText.translated (0, -18.0f).withHeight (16.0f));
        g.setColour (theme::textDim);
        g.setFont (theme::ui (12.0f));
        g.drawText (outputFolder.getFullPathName(), folderText, Justification::centredLeft, true);
    }

    // --- Capture card -----------------------------------------------------------
    theme::fillPanel (g, captureCard.toFloat());
    drawCardHeader (g, captureCard.toFloat().reduced (22.0f), "CAPTURE",
                    "Sweep on " + ctx.sendOutputName() + "  " + kArrow + "  gear  " + kArrow + "  " + ctx.inputName (AudioEngine::captureInput),
                    theme::record);

    // Readouts
    {
        auto ro = readoutArea;
        const int gap = 12;
        const int w = (ro.getWidth() - 2 * gap) / 3;

        auto tile = [&g] (Rectangle<int> a, const String& caption, const String& value, const String& unit, Colour c, const String& sub)
        {
            auto t = a.toFloat();
            theme::fillPanel (g, t, 8.0f, theme::well, theme::border);
            auto in = t.reduced (14.0f, 10.0f);
            theme::drawCaption (g, caption, in.removeFromTop (14.0f), theme::textDim);
            auto row = in.removeFromTop (32.0f);
            const auto f = theme::mono (26.0f, true);
            g.setFont (f);
            g.setColour (c);
            g.drawText (value, row, Justification::centredLeft, false);
            g.setFont (theme::ui (12.0f));
            g.setColour (theme::textDim);
            g.drawText (unit, row.withTrimmedLeft (GlyphArrangement::getStringWidth (f, value) + 5.0f).withTrimmedTop (8.0f),
                        Justification::centredLeft, false);
            g.setFont (theme::ui (10.5f));
            g.setColour (theme::textFaint);
            g.drawText (sub, in, Justification::centredLeft, true);
        };

        const auto gain = ctx.gainFor (AudioEngine::captureInput);
        tile (ro.removeFromLeft (w), "IN 1 gain", gain.has_value() ? String (*gain) : kDash, "dB",
              gain.has_value() ? theme::text : theme::textFaint, gain.has_value() ? "live from CueMix" : "CueMix offline");
        ro.removeFromLeft (gap);
        const auto ret = ctx.returnLevelDbu();
        tile (ro.removeFromLeft (w), "Return level", theme::dbOrDash (ret), "dBu", ret.has_value() ? theme::accent : theme::textFaint, "output_level_dbu");
        ro.removeFromLeft (gap);
        tile (ro, "Send level", ctx.sendCal.valid ? theme::signedDb (ctx.sendCal.sendDbu) : kDash, "dBu",
              ctx.sendCal.valid ? theme::accent2 : theme::textFaint, "input_level_dbu");
    }

    // Meter + waveform captions
    {
        auto m = meterArea.toFloat();
        theme::drawCaption (g, ctx.inputName (AudioEngine::captureInput) + "  input", m, theme::textDim);
        g.setFont (theme::ui (11.0f));
        g.setColour (theme::textFaint);
        g.drawText ("dashed line: -8 dBFS (TONE3000 guideline)", m, Justification::centredRight, true);

        auto w = waveformCaption.toFloat();
        theme::drawCaption (g, isCapturing() ? "Recording" : "Recording waveform", w, theme::textDim);
        g.setFont (theme::ui (11.0f));
        g.setColour (theme::textFaint);
        g.drawText ("sweep shown in blue, recording on top", w, Justification::centredRight, true);
    }

    // Checklist (two columns)
    {
        auto cl = checklistArea.toFloat();
        theme::drawCaption (g, "Pre-flight", cl.removeFromTop (18.0f), theme::textDim);
        cl.removeFromTop (4.0f);

        const auto items = buildChecklist();
        const float colW = cl.getWidth() * 0.5f;

        for (size_t i = 0; i < items.size(); ++i)
        {
            const auto& item = items[i];
            auto row = Rectangle<float> (cl.getX() + (float) (i / 3) * colW, cl.getY() + (float) (i % 3) * 24.0f, colW - 10.0f, 24.0f);
            const auto c = item.ok ? theme::ok : (item.blocking ? theme::danger : theme::warn);
            auto icon = Rectangle<float> (16.0f, 16.0f).withPosition (row.getX(), row.getCentreY() - 8.0f);
            g.setColour (c.withAlpha (0.16f));
            g.fillEllipse (icon);
            g.setColour (c);
            g.setFont (theme::ui (11.0f, true));
            g.drawText (item.ok ? kTick : String ("!"), icon, Justification::centred, false);
            g.setColour (item.ok ? theme::text : c.interpolatedWith (theme::text, 0.35f));
            g.setFont (theme::ui (12.5f));
            g.drawText (item.text, row.withTrimmedLeft (24.0f), Justification::centredLeft, true);
        }
    }

    // Progress
    {
        auto p = progressArea.toFloat();
        const auto len = ctx.engine.getCaptureLength();
        const bool running = isCapturing();
        const double total = running && len > 0 ? (double) len / AudioEngine::kSampleRate : sweep.getLengthSeconds();
        const double done = running ? (double) ctx.engine.getCapturePosition() / AudioEngine::kSampleRate : 0.0;
        const float frac = total > 0 ? (float) jlimit (0.0, 1.0, done / total) : 0.0f;

        auto timeArea = p.removeFromRight (150.0f);
        auto bar = p.withSizeKeepingCentre (p.getWidth() - 10.0f, 8.0f);
        g.setColour (theme::well);
        g.fillRoundedRectangle (bar, 4.0f);
        if (frac > 0.0f)
        {
            g.setColour (theme::record);
            g.fillRoundedRectangle (bar.withWidth (jmax (8.0f, bar.getWidth() * frac)), 4.0f);
        }

        g.setFont (theme::mono (13.0f, true));
        g.setColour (running ? theme::text : theme::textFaint);
        g.drawText (formatTime (done) + " / " + formatTime (total), timeArea, Justification::centredRight, false);

        auto status = recordButton.getBounds().toFloat().withX ((float) recordButton.getRight() + 18.0f)
                          .withRight ((float) captureCard.getRight() - 22.0f);

        if (running)
        {
            const bool blink = (Time::getMillisecondCounter() / 500) % 2 == 0;
            theme::drawStatusDot (g, { status.getX() + 6.0f, status.getCentreY() - 8.0f }, blink ? theme::record : theme::record.withAlpha (0.35f), 5.0f);
            g.setColour (theme::text);
            g.setFont (theme::ui (13.0f, true));
            g.drawText ("RECORDING", status.withTrimmedLeft (20.0f).withHeight (status.getHeight() * 0.5f), Justification::centredLeft, true);
            g.setFont (theme::mono (11.5f));
            g.setColour (theme::textDim);
            g.drawText (pendingFile.getFileName(), status.withTrimmedLeft (20.0f).withTrimmedTop (status.getHeight() * 0.5f), Justification::centredLeft, true);

            const int clips = ctx.engine.getCaptureClipCount();
            if (clips > 0)
            {
                g.setColour (theme::danger);
                g.setFont (theme::ui (12.0f, true));
                g.drawText (String (clips) + " clipped", status, Justification::centredRight, true);
            }
        }
        else if (const auto f = targetFile(); f != File())
        {
            g.setFont (theme::ui (11.0f));
            g.setColour (theme::textFaint);
            g.drawText ("Next file", status.withHeight (status.getHeight() * 0.5f), Justification::bottomLeft, true);
            g.setFont (theme::mono (12.0f, true));
            g.setColour (theme::textDim);
            g.drawText (f.getFileName(), status.withTrimmedTop (status.getHeight() * 0.5f), Justification::centredLeft, true);
        }
    }

    // Result
    {
        auto rr = resultArea.toFloat();
        for (int i = 0; i < resultLines.size(); ++i)
        {
            if (rr.getHeight() < 16.0f) break;
            g.setColour (resultColours[i]);
            g.setFont (theme::ui (12.5f, i == 0));
            g.drawText (resultLines[i], rr.removeFromTop (22.0f), Justification::centredLeft, true);
        }
    }
}
