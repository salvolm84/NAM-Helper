#include "ReampAnalysisView.h"

#include "NamLookAndFeel.h"
#include "Theme.h"

using namespace juce;

namespace
{
    const String kArrow = String (CharPointer_UTF8 ("\xe2\x86\x92"));
    const String kDot   = String (CharPointer_UTF8 (" \xc2\xb7 "));
    const String kDeg   = String (CharPointer_UTF8 ("\xc2\xb0"));
    const String kDash  = String (CharPointer_UTF8 ("\xe2\x80\x94"));
    const String kTick  = String (CharPointer_UTF8 ("\xe2\x9c\x93  "));

    namespace keys
    {
        constexpr const char* start      = "fr.startHz";
        constexpr const char* end        = "fr.endHz";
        constexpr const char* ppo        = "fr.pointsPerOctave";
        constexpr const char* level      = "fr.levelDbfs";
        constexpr const char* normalise  = "fr.normalise";
        constexpr const char* reference  = "fr.reference";
        constexpr const char* mode       = "fr.mode";
        constexpr const char* filePath   = "fid.sourcePath";
        constexpr const char* trim       = "fid.trimDb";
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

    String formatHz (double f)
    {
        if (f >= 1000.0) return String (f / 1000.0, f >= 10000.0 ? 1 : 2) + " kHz";
        return (f < 100.0 ? String (f, 1) : String (roundToInt (f))) + " Hz";
    }

    String formatThd (double pct)
    {
        if (pct < 0) return kDash;
        const double db = 20.0 * std::log10 (jmax (1e-9, pct / 100.0));
        return String (pct, pct < 0.01 ? 4 : (pct < 1 ? 3 : 2)) + " %  (" + String (db, 1) + " dB)";
    }

    String formatTime (double s)
    {
        const int m = (int) (s / 60.0);
        return String (m) + ":" + String (s - m * 60, 1).paddedLeft ('0', 4);
    }

    String formatEsr (double esr)
    {
        const double db = 10.0 * std::log10 (jmax (1e-15, esr));
        return String (esr, esr < 0.001 ? 6 : 4) + "  (" + String (db, 1) + " dB)";
    }

    Colour esrColour (double esr)
    {
        const double db = 10.0 * std::log10 (jmax (1e-15, esr));
        return db <= -40.0 ? theme::ok : db <= -25.0 ? theme::warn : theme::danger;
    }

    const fr::Point* pointNear (const fr::Result& r, double f)
    {
        const fr::Point* best = nullptr;
        for (auto& p : r.points)
            if (best == nullptr || std::abs (std::log (p.frequency / f)) < std::abs (std::log (best->frequency / f)))
                best = &p;
        return best;
    }
}

ReampAnalysisView::ReampAnalysisView (AppContext& c) : ctx (c)
{
    // Mode tabs ---------------------------------------------------------------------
    for (auto* t : { &sineTab, &fileTab })
    {
        NamLookAndFeel::setVariant (*t, "tab");
        t->setClickingTogglesState (true);
        t->setRadioGroupId (7101);
        addAndMakeVisible (*t);
    }
    sineTab.onClick = [this] { if (sineTab.getToggleState()) setMode (Mode::sine); };
    fileTab.onClick = [this] { if (fileTab.getToggleState()) setMode (Mode::file); };

    // Stepped sine ---------------------------------------------------------------------
    auto addBox = [this] (ComboBox& box, std::initializer_list<std::pair<const char*, int>> items, int selected)
    {
        for (auto& [text, id] : items)
            box.addItem (text, id);
        box.setSelectedId (selected, dontSendNotification);
        if (box.getSelectedId() == 0)
            box.setSelectedItemIndex (0, dontSendNotification);
        box.onChange = [this] { saveSettings(); repaint(); };
        addAndMakeVisible (box);
    };

    addBox (startBox, { { "10 Hz", 10 }, { "20 Hz", 20 }, { "50 Hz", 50 } }, (int) ctx.settings.getDoubleValue (keys::start, 20));
    addBox (endBox, { { "10 kHz", 10000 }, { "20 kHz", 20000 }, { "21 kHz", 21000 } }, (int) ctx.settings.getDoubleValue (keys::end, 20000));
    addBox (resolutionBox, { { "1/3 octave", 3 }, { "1/6 octave", 6 }, { "1/12 octave", 12 }, { "1/24 octave", 24 } },
            ctx.settings.getIntValue (keys::ppo, 12));
    addBox (levelBox, { { "-30 dBFS", 30 }, { "-24 dBFS", 24 }, { "-18 dBFS", 18 }, { "-12 dBFS", 12 }, { "-6 dBFS", 6 }, { "-3 dBFS", 3 } },
            (int) -ctx.settings.getDoubleValue (keys::level, -12));
    addBox (trimBox, { { "As recorded (0 dB)", 1 }, { "-3 dB", 4 }, { "-6 dB", 7 }, { "-12 dB", 13 }, { "+3 dB", 100 } },
            ctx.settings.getIntValue (keys::trim, 1));

    startBox.setTooltip ("Lowest frequency of the stepped sine");
    endBox.setTooltip ("Highest frequency (limited to 0.45 x sample rate)");
    resolutionBox.setTooltip ("Frequency points per octave. Finer = longer measurement.");
    levelBox.setTooltip ("Peak level of each sine on the send output. Transformer THD rises with level at low frequencies.");
    trimBox.setTooltip ("Level change applied to the file before playback. Use 0 dB to test at the real capture level.");

    NamLookAndFeel::setVariant (measureButton, "primary");
    measureButton.onClick = [this] { start (mode == Mode::file ? Run::file : Run::measurement); };
    addAndMakeVisible (measureButton);

    NamLookAndFeel::setVariant (referenceButton, "ghost");
    referenceButton.setTooltip ("Patch Line Out 8 directly into IN 2 (no reamp box) and run this once: "
                                "the interface's own response is then divided out of the box measurement.");
    referenceButton.onClick = [this] { start (Run::reference); };
    addAndMakeVisible (referenceButton);

    NamLookAndFeel::setVariant (clearReferenceButton, "ghost");
    clearReferenceButton.onClick = [this]
    {
        reference = fr::Result();
        ctx.settings.removeValue (keys::reference);
        updatePlot();
    };
    addAndMakeVisible (clearReferenceButton);

    normaliseToggle.setToggleState (ctx.settings.getBoolValue (keys::normalise, true), dontSendNotification);
    normaliseToggle.onClick = [this] { saveSettings(); updatePlot(); };
    addAndMakeVisible (normaliseToggle);

    // WAV file ------------------------------------------------------------------------
    NamLookAndFeel::setVariant (loadFileButton, "ghost");
    loadFileButton.onClick = [this] { chooseSource(); };
    addAndMakeVisible (loadFileButton);

    NamLookAndFeel::setVariant (useSweepButton, "ghost");
    useSweepButton.setTooltip ("Use the sweep loaded on the Capture tab");
    useSweepButton.onClick = [this]
    {
        const File f (ctx.settings.getValue (settingsKeys::sweepPath));
        if (f.existsAsFile()) loadSource (f);
    };
    addAndMakeVisible (useSweepButton);

    // Shared ---------------------------------------------------------------------------
    NamLookAndFeel::setVariant (abortButton, "danger");
    abortButton.onClick = [this] { ctx.engine.abortCapture(); };
    addChildComponent (abortButton);

    for (auto* b : { &exportButton, &imageButton })
    {
        NamLookAndFeel::setVariant (*b, "ghost");
        addAndMakeVisible (*b);
    }
    exportButton.onClick = [this] { exportCsv(); };
    imageButton.onClick = [this] { saveImage(); };

    NamLookAndFeel::setVariant (backButton, "ghost");
    backButton.setButtonText (String (CharPointer_UTF8 ("\xe2\x80\xb9  ")) + "LEVELS");
    backButton.onClick = [this] { if (onBack) onBack(); };
    addAndMakeVisible (backButton);

    meter.setRange (-60.0f, 0.0f);
    meter.setAccent (theme::accent2);
    addAndMakeVisible (meter);

    plot.setEmptyText ("Patch " + ctx.sendOutputName() + "  " + kArrow + "  reamp box  " + kArrow + "  IN 2 and press Measure reamp box.\n"
                       "For exact phase and magnitude, also measure a direct reference (no box) once.");
    addAndMakeVisible (plot);

    fidelityPlot.setEmptyText ("Load a 48 kHz WAV (e.g. the NAM / TONE3000 sweep), patch " + ctx.sendOutputName() + "  " + kArrow
                               + "  reamp box  " + kArrow + "  IN 2 and press Measure chain.\n"
                               "The recording is compared with the file: linear response, distortion + noise per frequency, "
                               "and the residual over time (saturation in the low end shows up where the file gets loud and low).");
    fidelityPlot.setResult (&fidelity);
    addChildComponent (fidelityPlot);

    const auto savedRef = ctx.settings.getValue (keys::reference);
    if (savedRef.isNotEmpty())
        reference = fr::Result::fromVar (JSON::parse (savedRef));

    const File savedSource (ctx.settings.getValue (keys::filePath));
    if (savedSource.existsAsFile())
        loadSource (savedSource);

    setMode (ctx.settings.getIntValue (keys::mode, 0) == 1 ? Mode::file : Mode::sine);
}

ReampAnalysisView::~ReampAnalysisView()
{
    cancelFlag->store (true);
    pool.removeAllJobs (true, 10000);

    if (isMeasuring())
        ctx.engine.abortCapture();
}

bool ReampAnalysisView::isMeasuring() const
{
    return ctx.engine.isRunning (AudioEngine::Purpose::analysis);
}

void ReampAnalysisView::setMode (Mode m)
{
    mode = m;
    (m == Mode::sine ? sineTab : fileTab).setToggleState (true, dontSendNotification);
    ctx.settings.setValue (keys::mode, m == Mode::file ? 1 : 0);

    const bool sine = m == Mode::sine;
    for (Component* comp : std::initializer_list<Component*> { &startBox, &endBox, &resolutionBox, &levelBox, &referenceButton,
                                                              &clearReferenceButton, &normaliseToggle, &plot })
        comp->setVisible (sine);
    for (Component* comp : std::initializer_list<Component*> { &loadFileButton, &useSweepButton, &trimBox, &fidelityPlot })
        comp->setVisible (! sine);

    measureButton.setButtonText (sine ? "MEASURE REAMP BOX" : "MEASURE CHAIN");
    resized();
    updatePlot();
}

fr::Settings ReampAnalysisView::currentSettings() const
{
    fr::Settings s;
    s.startHz = startBox.getSelectedId();
    s.endHz = endBox.getSelectedId();
    s.pointsPerOctave = resolutionBox.getSelectedId();
    s.levelDbfs = (float) -levelBox.getSelectedId();
    s.sampleRate = AudioEngine::kSampleRate;
    s.latencyMarginSamples = jlimit (1024, 16384, ctx.engine.getRoundTripLatencySamples() + 1024);
    return s;
}

float ReampAnalysisView::currentTrimGain() const
{
    const int id = trimBox.getSelectedId();
    const float db = id == 100 ? 3.0f : -(float) (id - 1);
    return Decibels::decibelsToGain (db);
}

void ReampAnalysisView::saveSettings()
{
    ctx.settings.setValue (keys::start, startBox.getSelectedId());
    ctx.settings.setValue (keys::end, endBox.getSelectedId());
    ctx.settings.setValue (keys::ppo, resolutionBox.getSelectedId());
    ctx.settings.setValue (keys::level, -levelBox.getSelectedId());
    ctx.settings.setValue (keys::normalise, normaliseToggle.getToggleState());
    ctx.settings.setValue (keys::trim, trimBox.getSelectedId());
}

//==============================================================================
void ReampAnalysisView::chooseSource()
{
    auto startDir = source.file.existsAsFile() ? source.file.getParentDirectory()
                                               : File::getSpecialLocation (File::userHomeDirectory).getChildFile ("Downloads");
    chooser = std::make_unique<FileChooser> ("Choose a 48 kHz WAV to play through the reamp chain", startDir, "*.wav;*.WAV");
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                          [this] (const FileChooser& fc)
                          {
                              if (fc.getResult().existsAsFile())
                                  loadSource (fc.getResult());
                          });
}

void ReampAnalysisView::loadSource (const File& f)
{
    if (running != Run::none || analysingFile)
        return;

    SweepData loaded;
    const auto r = audiofiles::loadSweep (f, loaded);
    if (r.failed())
    {
        sourceError = r.getErrorMessage();
        source = SweepData{};
    }
    else
    {
        sourceError.clear();
        source = std::move (loaded);
        ctx.settings.setValue (keys::filePath, f.getFullPathName());
    }
    repaint();
}

//==============================================================================
void ReampAnalysisView::start (Run kind)
{
    if (ctx.engine.getCaptureState() != AudioEngine::CaptureState::idle || analysingFile)
        return;

    if (kind == Run::file && ! source.isLoaded())
    {
        status = "Load a WAV file first.";
        statusColour = theme::warn;
        repaint();
        return;
    }

    if (ctx.engine.isToneOn())
    {
        ctx.engine.stopTone();
        Timer::callAfterDelay (120, [safe = Component::SafePointer<ReampAnalysisView> (this), kind]
        {
            if (safe != nullptr) safe->start (kind);
        });
        return;
    }

    juce::AudioBuffer<float> stimulus;

    if (kind == Run::file)
    {
        fileTrim = currentTrimGain();
        filePlan = fid::makePlan (source.samples.getNumSamples(), AudioEngine::kSampleRate,
                                  jlimit (1024, 16384, ctx.engine.getRoundTripLatencySamples() + 1024),
                                  Decibels::decibelsToGain (-12.0f));
        stimulus = fid::renderStimulus (filePlan, source.samples, fileTrim);
    }
    else
    {
        const auto plan = fr::makePlan (currentSettings());
        stimulus = fr::renderStimulus (plan);
        analyzer = std::make_unique<fr::Analyzer> (plan);
    }

    const auto result = ctx.engine.startCapture (stimulus, AudioEngine::calibrationInput, AudioEngine::Purpose::analysis);

    if (result.failed())
    {
        analyzer.reset();
        status = result.getErrorMessage();
        statusColour = theme::danger;
        repaint();
        return;
    }

    running = kind;
    live = fr::Result();
    gainAtStart = ctx.gainFor (AudioEngine::calibrationInput);
    gainChanged = false;
    status = kind == Run::reference ? "Measuring the direct reference..."
           : kind == Run::file      ? "Playing " + source.file.getFileName() + "..."
                                    : "Measuring the reamp box...";
    statusColour = theme::textDim;
    updatePlot();
}

void ReampAnalysisView::finish()
{
    const auto state = ctx.engine.getCaptureState();

    if (state == AudioEngine::CaptureState::completed && running == Run::file)
    {
        // Copy what the background job needs: the engine buffer is reused by the next run.
        const auto& rec = ctx.engine.getRecording();
        auto recCopy = std::make_shared<std::vector<float>> (rec.getReadPointer (0), rec.getReadPointer (0) + rec.getNumSamples());
        auto srcCopy = std::make_shared<std::vector<float>> (source.samples.getReadPointer (0),
                                                             source.samples.getReadPointer (0) + source.samples.getNumSamples());
        const auto plan = filePlan;
        const float trim = fileTrim;
        auto cancel = cancelFlag;
        analysingFile = true;
        status = "Analysing the recording...";
        statusColour = theme::textDim;

        pool.addJob ([recCopy, srcCopy, plan, trim, cancel, safe = Component::SafePointer<ReampAnalysisView> (this)]
        {
            auto analysed = fid::analyse (plan, recCopy->data(), srcCopy->data(), trim, cancel.get());
            if (cancel->load()) return;
            MessageManager::callAsync ([safe, res = std::move (analysed)]() mutable
            {
                if (safe != nullptr) safe->fidelityDone (std::move (res));
            });
        });
    }
    else if (state == AudioEngine::CaptureState::completed && analyzer != nullptr)
    {
        const auto& rec = ctx.engine.getRecording();
        analyzer->process (rec.getReadPointer (0), rec.getNumSamples());
        auto r = analyzer->result (true);

        if (running == Run::reference)
        {
            reference = r;
            ctx.settings.setValue (keys::reference, JSON::toString (reference.toVar(), true));
            ctx.settings.saveIfNeeded();
        }
        else
        {
            measurement = r;
        }

        StringArray issues;
        if (! r.delayValid)          issues.add ("no signal detected on IN 2 (check the patch)");
        if (r.clippedSamples > 0)    issues.add ("IN 2 clipped: lower the IN 2 gain or the level");
        else if (r.peakDbfs < -45.0) issues.add ("very low level on IN 2: raise the IN 2 gain");
        if (gainChanged)             issues.add ("the IN 2 gain changed during the run");

        if (issues.isEmpty())
        {
            status = kTick + (running == Run::reference ? "Reference stored" : "Measurement complete") + kDot + String ((int) r.points.size()) + " points";
            statusColour = theme::ok;
        }
        else
        {
            status = "Done, but " + issues.joinIntoString ("; ") + ".";
            statusColour = theme::warn;
        }
    }
    else if (state == AudioEngine::CaptureState::aborted)
    {
        status = "Measurement aborted.";
        statusColour = theme::warn;
    }
    else if (state == AudioEngine::CaptureState::deviceLost)
    {
        status = "The audio device stopped during the measurement.";
        statusColour = theme::danger;
    }

    ctx.engine.acknowledgeCapture();
    analyzer.reset();
    running = Run::none;
    live = fr::Result();
    updatePlot();
}

void ReampAnalysisView::fidelityDone (fid::Result r)
{
    analysingFile = false;
    fidelity = std::move (r);

    if (! fidelity.ok)
    {
        status = fidelity.error;
        statusColour = theme::danger;
    }
    else
    {
        StringArray issues;
        if (fidelity.clippedSamples > 0)       issues.add (String (fidelity.clippedSamples) + " clipped samples on IN 2 (lower the IN 2 gain)");
        else if (fidelity.outputPeakDbfs < -40) issues.add ("very low level on IN 2");
        if (gainChanged)                        issues.add ("the IN 2 gain changed during the run");

        status = issues.isEmpty() ? kTick + "Chain analysed" + kDot + formatTime (fidelity.sourceSeconds)
                                  : "Done, but " + issues.joinIntoString ("; ") + ".";
        statusColour = issues.isEmpty() ? theme::ok : theme::warn;
    }

    fidelityPlot.setResult (&fidelity);
    updatePlot();
}

void ReampAnalysisView::refresh (float dt)
{
    meter.update (ctx.framePeak[AudioEngine::calibrationInput], dt);

    if (ctx.engine.getCapturePurpose() == AudioEngine::Purpose::analysis && running != Run::none)
    {
        const auto state = ctx.engine.getCaptureState();

        if (state == AudioEngine::CaptureState::running)
        {
            if (ctx.gainFor (AudioEngine::calibrationInput) != gainAtStart)
                gainChanged = true;

            if (analyzer != nullptr)
            {
                const int before = analyzer->numAnalysed();
                analyzer->process (ctx.engine.getRecording().getReadPointer (0), ctx.engine.getCapturePosition());
                if (analyzer->numAnalysed() != before)
                {
                    live = analyzer->result (false);
                    updatePlot();
                }
            }
        }
        else if (state != AudioEngine::CaptureState::idle)
        {
            finish();
        }
    }

    const bool busy = ctx.engine.getCaptureState() != AudioEngine::CaptureState::idle || analysingFile;
    const bool ready = ctx.engine.isDeviceOpen() && ctx.engine.getCalibrationInputIndex() >= 0 && ctx.engine.getSendOutputIndex() >= 0;
    const bool measuring = isMeasuring();

    measureButton.setVisible (! measuring);
    referenceButton.setVisible (! measuring && mode == Mode::sine);
    abortButton.setVisible (measuring);
    measureButton.setEnabled (ready && ! busy && (mode == Mode::sine || source.isLoaded()));
    referenceButton.setEnabled (ready && ! busy);
    sineTab.setEnabled (! busy);
    fileTab.setEnabled (! busy);
    for (auto* b : { &startBox, &endBox, &resolutionBox, &levelBox, &trimBox })
        b->setEnabled (! busy);
    loadFileButton.setEnabled (! busy);
    useSweepButton.setEnabled (! busy && File (ctx.settings.getValue (settingsKeys::sweepPath)).existsAsFile());
    clearReferenceButton.setEnabled (! reference.isEmpty() && ! busy);
    normaliseToggle.setEnabled (! reference.isEmpty());

    const bool hasData = mode == Mode::sine ? (! measurement.isEmpty() || ! reference.isEmpty()) : fidelity.ok;
    exportButton.setEnabled (hasData && ! busy);
    imageButton.setEnabled (hasData || ! live.isEmpty());

    repaint (controlCard);
}

//==============================================================================
std::vector<fr::DisplayPoint> ReampAnalysisView::currentDisplay (String* modeText, bool* relative) const
{
    *relative = true;

    if (running == Run::measurement || running == Run::reference)
    {
        *modeText = running == Run::reference ? "Reference (live)  -  magnitude re. 1 kHz" : "Reamp box (live)  -  magnitude re. 1 kHz";
        return fr::relativeTo1kHz (live);
    }

    if (! measurement.isEmpty())
    {
        if (normaliseToggle.getToggleState() && ! reference.isEmpty())
            if (auto norm = fr::relativeToReference (measurement, reference))
            {
                *modeText = "Reamp box  -  gain re. direct reference (dB)";
                *relative = false;
                return *norm;
            }

        *modeText = "Reamp box  -  magnitude re. 1 kHz (dB)";
        return fr::relativeTo1kHz (measurement);
    }

    if (! reference.isEmpty())
    {
        *modeText = "Reference (interface only)  -  magnitude re. 1 kHz (dB)";
        return fr::relativeTo1kHz (reference);
    }

    *modeText = "Magnitude (dB)";
    return {};
}

void ReampAnalysisView::updatePlot()
{
    String modeText;
    bool relative = true;
    auto display = currentDisplay (&modeText, &relative);

    std::vector<fr::DisplayPoint> floor;
    if (! reference.isEmpty() && (! measurement.isEmpty() || running == Run::measurement))
        floor = fr::relativeTo1kHz (reference);

    const auto s = analyzer != nullptr ? analyzer->getPlan().settings
                 : ! measurement.isEmpty() ? measurement.settings
                 : ! reference.isEmpty() ? reference.settings : currentSettings();

    plot.setData (std::move (display), std::move (floor), s.startHz, jmin (s.endHz, 0.45 * s.sampleRate), modeText, relative);
    fidelityPlot.repaint();
    repaint();
}

//==============================================================================
void ReampAnalysisView::exportCsv()
{
    const bool fileMode = mode == Mode::file;
    String text;

    if (fileMode)
    {
        if (! fidelity.ok) return;
        text << "# NAM Helper reamp chain fidelity: " << source.file.getFileName() << "\n"
             << "# ESR (linear removed) " << String (fidelity.esrLinear, 8) << ", ESR (gain only) " << String (fidelity.esrGainOnly, 8)
             << ", loop gain @1k " << String (fidelity.gainAt1kDb, 3) << " dB, latency " << String (fidelity.delaySamples, 2)
             << " samples, polarity " << (fidelity.polarity < 0 ? "inverted" : "normal") << "\n"
             << fid::toCsv (fidelity);
    }
    else
    {
        String modeText;
        bool relative = true;
        const auto display = currentDisplay (&modeText, &relative);
        const auto& src = ! measurement.isEmpty() ? measurement : reference;
        if (display.empty()) return;

        text << "# NAM Helper reamp box measurement, " << src.measuredAt.formatted ("%Y-%m-%d %H:%M") << "\n"
             << "# " << modeText << "\n"
             << "# level " << String (roundToInt (src.settings.levelDbfs)) << " dBFS, " << src.settings.pointsPerOctave
             << " points/octave, loop latency " << String (src.delaySamples, 2) << " samples, polarity "
             << (src.polarity < 0 ? "inverted" : "normal") << "\n"
             << fr::toCsv (display, src);
    }

    const auto name = String (fileMode ? "Reamp chain " : "Reamp box ") + Time::getCurrentTime().formatted ("%Y-%m-%d %H%M") + ".csv";
    chooser = std::make_unique<FileChooser> ("Export measurement", File::getSpecialLocation (File::userDocumentsDirectory).getChildFile (name), "*.csv");
    chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::warnAboutOverwriting,
                          [this, text] (const FileChooser& fc)
                          {
                              auto f = fc.getResult();
                              if (f == File()) return;
                              if (! f.hasFileExtension ("csv")) f = f.withFileExtension ("csv");
                              const bool ok = f.replaceWithText (text);
                              status = ok ? "Exported " + f.getFileName() : "Could not write " + f.getFileName();
                              statusColour = ok ? theme::ok : theme::danger;
                              repaint();
                          });
}

void ReampAnalysisView::saveImage()
{
    const auto name = String (mode == Mode::file ? "Reamp chain " : "Reamp box ") + Time::getCurrentTime().formatted ("%Y-%m-%d %H%M") + ".png";
    chooser = std::make_unique<FileChooser> ("Save plot image", File::getSpecialLocation (File::userDocumentsDirectory).getChildFile (name), "*.png");
    chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::warnAboutOverwriting,
                          [this] (const FileChooser& fc)
                          {
                              auto f = fc.getResult();
                              if (f == File()) return;
                              if (! f.hasFileExtension ("png")) f = f.withFileExtension ("png");

                              const auto image = createComponentSnapshot (plotCard, true, 2.0f);
                              f.deleteFile();
                              FileOutputStream out (f);
                              const bool ok = out.openedOk() && PNGImageFormat().writeImageToStream (image, out);
                              status = ok ? "Saved " + f.getFileName() : "Could not write " + f.getFileName();
                              statusColour = ok ? theme::ok : theme::danger;
                              repaint();
                          });
}

//==============================================================================
void ReampAnalysisView::resized()
{
    auto r = getLocalBounds().reduced (20);
    controlCard = r.removeFromLeft (jmax (400, r.getWidth() * 30 / 100));
    r.removeFromLeft (16);
    plotCard = r;

    auto c = controlCard.reduced (20);
    auto header = c.removeFromTop (40);
    backButton.setBounds (header.removeFromRight (100).withSizeKeepingCentre (100, 30));
    c.removeFromTop (6);

    tabsArea = c.removeFromTop (32);
    {
        auto t = tabsArea;
        const int w = (t.getWidth() - 6) / 2;
        sineTab.setBounds (t.removeFromLeft (w));
        t.removeFromLeft (6);
        fileTab.setBounds (t);
    }
    c.removeFromTop (10);

    patchArea = c.removeFromTop (54);
    c.removeFromTop (8);

    settingsArea = c.removeFromTop (2 * (18 + 32) + 10);
    {
        auto s = settingsArea;
        const int w = (s.getWidth() - 10) / 2;
        auto row1 = s.removeFromTop (50).withTrimmedTop (18);
        auto row1b = row1;
        startBox.setBounds (row1.removeFromLeft (w));
        row1.removeFromLeft (10);
        endBox.setBounds (row1);
        loadFileButton.setBounds (row1b.removeFromLeft (w));
        row1b.removeFromLeft (10);
        useSweepButton.setBounds (row1b);

        s.removeFromTop (10);
        auto row2 = s.removeFromTop (50).withTrimmedTop (18);
        auto row2b = row2;
        resolutionBox.setBounds (row2.removeFromLeft (w));
        row2.removeFromLeft (10);
        levelBox.setBounds (row2);
        trimBox.setBounds (row2b.removeFromLeft (w));
    }

    durationArea = c.removeFromTop (22);
    c.removeFromTop (4);
    auto buttons = c.removeFromTop (38);
    if (mode == Mode::sine)
    {
        auto b = buttons;
        measureButton.setBounds (b.removeFromLeft ((b.getWidth() - 10) * 55 / 100));
        b.removeFromLeft (10);
        referenceButton.setBounds (b);
    }
    else
    {
        measureButton.setBounds (buttons);
    }
    abortButton.setBounds (buttons);
    c.removeFromTop (8);
    progressArea = c.removeFromTop (34);
    c.removeFromTop (6);

    if (mode == Mode::sine)
    {
        referenceArea = c.removeFromTop (22);
        clearReferenceButton.setBounds (referenceArea.removeFromRight (64).withSizeKeepingCentre (64, 22));
        c.removeFromTop (4);
        normaliseToggle.setBounds (c.removeFromTop (24));
        c.removeFromTop (10);
    }
    else
    {
        referenceArea = {};
    }

    meterCaption = c.removeFromTop (16);
    meter.setBounds (c.removeFromTop (30));
    c.removeFromTop (10);

    auto bottom = c.removeFromBottom (32);
    exportButton.setBounds (bottom.removeFromLeft ((bottom.getWidth() - 10) / 2));
    bottom.removeFromLeft (10);
    imageButton.setBounds (bottom);
    c.removeFromBottom (10);
    summaryArea = c;

    auto p = plotCard.reduced (20);
    p.removeFromTop (44);
    plot.setBounds (p);
    fidelityPlot.setBounds (p);
}

void ReampAnalysisView::paint (Graphics& g)
{
    const bool sine = mode == Mode::sine;

    // ---- control card
    theme::fillPanel (g, controlCard.toFloat());
    drawCardHeader (g, controlCard.toFloat().reduced (20.0f), "REAMP CHAIN ANALYSIS",
                    sine ? "Stepped sine" + kDot + "Bode plot" + kDot + "THD" : "File playback" + kDot + "distortion" + kDot + "ESR",
                    theme::accent2);

    {
        auto a = patchArea.toFloat();
        g.setFont (theme::ui (12.5f));
        g.setColour (theme::text);
        g.drawText ("Measure:  " + ctx.sendOutputName() + "  " + kArrow + "  reamp box  " + kArrow + "  " + ctx.inputName (AudioEngine::calibrationInput),
                    a.removeFromTop (18.0f), Justification::centredLeft, true);
        g.setColour (theme::textDim);
        if (sine)
            g.drawText ("Reference (optional):  " + ctx.sendOutputName() + "  " + kArrow + "  " + ctx.inputName (AudioEngine::calibrationInput) + " direct",
                        a.removeFromTop (18.0f), Justification::centredLeft, true);
        else
            g.drawText ("Plays the file as is (with the trim below), like a real capture.", a.removeFromTop (18.0f), Justification::centredLeft, true);
        g.setColour (theme::textFaint);
        g.setFont (theme::ui (11.5f));
        g.drawText ("Load the box's output as your gear would (same cable / input impedance).", a, Justification::centredLeft, true);
    }

    auto caption = [&g] (Component& c, const String& t)
    {
        theme::drawCaption (g, t, c.getBounds().toFloat().translated (0, -18.0f).withHeight (16.0f));
    };

    if (sine)
    {
        caption (startBox, "From");
        caption (endBox, "To");
        caption (resolutionBox, "Resolution");
        caption (levelBox, "Level");

        const auto plan = fr::makePlan (currentSettings());
        g.setFont (theme::ui (11.5f));
        g.setColour (theme::textFaint);
        g.drawText (String ((int) plan.segments.size()) + " frequencies" + kDot + "about " + String (roundToInt (plan.durationSeconds())) + " s"
                        + kDot + "THD up to the 10th harmonic",
                    durationArea.toFloat(), Justification::centredLeft, true);
    }
    else
    {
        caption (loadFileButton, "Source file");
        caption (trimBox, "Trim");

        auto info = Rectangle<float> ((float) trimBox.getRight() + 10.0f, (float) trimBox.getY() - 18.0f,
                                      (float) (settingsArea.getRight() - trimBox.getRight() - 10), 50.0f);
        if (source.isLoaded())
        {
            g.setColour (theme::text);
            g.setFont (theme::ui (12.0f, true));
            g.drawText (source.file.getFileName(), info.removeFromTop (20.0f), Justification::centredLeft, true);
            g.setFont (theme::mono (11.0f));
            g.setColour (theme::textDim);
            g.drawText (formatTime (source.getLengthSeconds()) + kDot + "peak " + String (source.peakDbfs, 1) + " dBFS",
                        info.removeFromTop (18.0f), Justification::centredLeft, true);
        }
        else
        {
            g.setColour (sourceError.isNotEmpty() ? theme::danger : theme::textFaint);
            g.setFont (theme::ui (11.5f));
            g.drawFittedText (sourceError.isNotEmpty() ? sourceError : String ("No file loaded (48 kHz WAV)"), info.toNearestInt(),
                              Justification::centredLeft, 2, 1.0f);
        }

        g.setFont (theme::ui (11.5f));
        g.setColour (theme::textFaint);
        const String peakNote = source.isLoaded()
            ? "Peak on the send output: " + String (source.peakDbfs + Decibels::gainToDecibels (currentTrimGain()), 1) + " dBFS" + kDot + "about "
                  + String (roundToInt (source.getLengthSeconds() + 1.0)) + " s"
            : String ("Tip: the NAM / TONE3000 sweep stresses the low end hardest.");
        g.drawText (peakNote, durationArea.toFloat(), Justification::centredLeft, true);
    }

    // progress / status
    {
        auto a = progressArea.toFloat();
        if (isMeasuring())
        {
            const auto total = ctx.engine.getCaptureLength();
            const double frac = total > 0 ? (double) ctx.engine.getCapturePosition() / (double) total : 0.0;
            auto bar = a.removeFromTop (8.0f);
            g.setColour (theme::well);
            g.fillRoundedRectangle (bar, 4.0f);
            g.setColour (theme::accent2);
            g.fillRoundedRectangle (bar.withWidth (jmax (8.0f, bar.getWidth() * (float) jlimit (0.0, 1.0, frac))), 4.0f);
            a.removeFromTop (6.0f);

            String text;
            const double remaining = (1.0 - frac) * (double) total / AudioEngine::kSampleRate;

            if (running == Run::file)
                text = "Playing  " + formatTime (frac * (double) total / AudioEngine::kSampleRate) + " / " + formatTime ((double) total / AudioEngine::kSampleRate);
            else if (analyzer != nullptr)
            {
                const auto& plan = analyzer->getPlan();
                const int done = analyzer->numAnalysed();
                text = (running == Run::reference ? "Reference  " : "Reamp box  ") + String (done) + " / " + String ((int) plan.segments.size());
                if (done < (int) plan.segments.size())
                    text << kDot << formatHz (plan.segments[(size_t) done].frequency);
            }
            text << kDot << String (roundToInt (remaining)) << " s left";

            g.setColour (theme::text);
            g.setFont (theme::ui (12.0f, true));
            g.drawText (text, a, Justification::centredLeft, true);
        }
        else if (status.isNotEmpty())
        {
            g.setColour (statusColour);
            g.setFont (theme::ui (12.0f, true));
            g.drawFittedText (status, a.toNearestInt(), Justification::centredLeft, 2, 1.0f);
        }
    }

    // reference line (sine mode)
    if (sine)
    {
        auto a = referenceArea.toFloat();
        if (reference.isEmpty())
            theme::drawTag (g, "No reference", { a.getX(), a.getCentreY() - 8.5f }, theme::textFaint);
        else
        {
            const float w = theme::drawTag (g, "Reference", { a.getX(), a.getCentreY() - 8.5f }, theme::accent2);
            g.setFont (theme::ui (11.5f));
            g.setColour (theme::textDim);
            g.drawText (reference.measuredAt.formatted ("%d %b %H:%M") + kDot + String ((int) reference.points.size()) + " pts" + kDot
                            + String (roundToInt (reference.settings.levelDbfs)) + " dBFS",
                        a.withTrimmedLeft (w + 8.0f), Justification::centredLeft, true);
        }
    }

    {
        const auto gain = ctx.gainFor (AudioEngine::calibrationInput);
        theme::drawCaption (g, ctx.inputName (AudioEngine::calibrationInput) + (gain ? "  " + String (*gain) + " dB" : String ("  gain unknown")),
                            meterCaption.toFloat(), theme::textDim);
    }

    if (sine) paintSineSummary (g, summaryArea.toFloat());
    else      paintFileSummary (g, summaryArea.toFloat());

    // ---- plot card
    theme::fillPanel (g, plotCard.toFloat());
    if (sine)
    {
        String modeText;
        bool relative = true;
        juce::ignoreUnused (currentDisplay (&modeText, &relative));
        drawCardHeader (g, plotCard.toFloat().reduced (20.0f), "BODE PLOT",
                        relative ? String ("Magnitude re. 1 kHz") + kDot + "phase re. fitted loop delay" + kDot + "measure a reference for exact values"
                                 : String ("Box re. direct reference: interface response and latency removed"),
                        theme::accent);
    }
    else
    {
        drawCardHeader (g, plotCard.toFloat().reduced (20.0f), "CHAIN FIDELITY",
                        fidelity.ok ? source.file.getFileName() + kDot + "recording vs source, linear response removed"
                                    : String ("Recording vs source file"),
                        theme::accent);
    }
}

void ReampAnalysisView::paintSineSummary (Graphics& g, Rectangle<float> a)
{
    const auto& src = ! measurement.isEmpty() ? measurement : reference;
    String modeText;
    bool relative = true;
    const auto display = running == Run::none ? currentDisplay (&modeText, &relative) : std::vector<fr::DisplayPoint>();

    theme::drawCaption (g, measurement.isEmpty() && ! reference.isEmpty() ? String ("Results (reference)") : String ("Results"),
                        a.removeFromTop (18.0f), theme::textDim);
    a.removeFromTop (2.0f);

    auto row = [&g, &a] (const String& key, const String& value, Colour c = theme::text)
    {
        if (a.getHeight() < 20.0f) return;
        auto rr = a.removeFromTop (21.0f);
        g.setFont (theme::ui (12.0f));
        g.setColour (theme::textDim);
        g.drawText (key, rr, Justification::centredLeft, true);
        g.setFont (theme::mono (12.0f, true));
        g.setColour (c);
        g.drawText (value, rr, Justification::centredRight, true);
    };

    if (src.isEmpty() || display.empty())
    {
        g.setColour (theme::textFaint);
        g.setFont (theme::ui (12.0f));
        g.drawFittedText (running != Run::none ? String ("Measuring...") : String ("Run a measurement to see the results."),
                          a.toNearestInt(), Justification::topLeft, 2, 1.0f);
        return;
    }

    const fr::Point* p1k = pointNear (src, 1000.0);
    const auto fs = ctx.fullScaleDbu (AudioEngine::calibrationInput);

    if (p1k != nullptr)
        row ("Level @ 1 kHz", String (p1k->levelDbfs, 2) + " dBFS" + (fs ? "  " + theme::signedDb (*fs + p1k->levelDbfs) + " dBu" : String()));

    if (! relative)
        for (auto& d : display)
            if (std::abs (std::log (d.frequency / 1000.0)) < 0.03)
                row ("Box gain @ 1 kHz", theme::signedDb (d.magnitudeDb, 2) + " dB", theme::accent2);

    const auto lo = fr::cornerFrequency (display, true);
    const auto hi = fr::cornerFrequency (display, false);
    row ("-3 dB low", lo ? formatHz (*lo) : "< " + formatHz (display.front().frequency));
    row ("-3 dB high", hi ? formatHz (*hi) : "> " + formatHz (display.back().frequency));

    double mn = 1e9, mx = -1e9;
    for (auto& d : display) { mn = jmin (mn, d.magnitudeDb); mx = jmax (mx, d.magnitudeDb); }
    row ("Flatness " + formatHz (display.front().frequency) + " - " + formatHz (display.back().frequency),
         String (CharPointer_UTF8 ("\xc2\xb1")) + String ((mx - mn) * 0.5, 2) + " dB");

    row ("Phase @ " + formatHz (display.front().frequency) + " / " + formatHz (display.back().frequency),
         theme::signedDb (display.front().phaseDeg, 1) + kDeg + " / " + theme::signedDb (display.back().phaseDeg, 1) + kDeg);

    if (p1k != nullptr)
    {
        row ("THD @ 1 kHz", formatThd (p1k->thdPercent), theme::warn);
        if (p1k->numHarmonics >= 2)
            row ("H2 / H3 @ 1 kHz", String (p1k->harmonicDbc[2], 1) + " / " + String (p1k->harmonicDbc[3], 1) + " dBc");
    }

    if (auto* p100 = pointNear (src, 100.0); p100 != nullptr && p100->frequency < 200.0)
        row ("THD @ " + formatHz (p100->frequency), formatThd (p100->thdPercent));

    const fr::Point* worst = nullptr;
    for (auto& p : src.points)
        if (p.thdPercent >= 0 && (worst == nullptr || p.thdPercent > worst->thdPercent))
            worst = &p;
    if (worst != nullptr)
        row ("THD max (" + formatHz (worst->frequency) + ")", formatThd (worst->thdPercent));

    row ("Loop latency", src.delayValid ? String (src.delaySamples / src.settings.sampleRate * 1000.0, 2) + " ms" + kDot
                                              + (src.polarity < 0 ? "polarity inverted" : "polarity normal")
                                        : String ("not detected"),
         src.polarity < 0 ? theme::warn : theme::text);
}

void ReampAnalysisView::paintFileSummary (Graphics& g, Rectangle<float> a)
{
    theme::drawCaption (g, "Results", a.removeFromTop (18.0f), theme::textDim);
    a.removeFromTop (2.0f);

    auto row = [&g, &a] (const String& key, const String& value, Colour c = theme::text)
    {
        if (a.getHeight() < 20.0f) return;
        auto rr = a.removeFromTop (21.0f);
        g.setFont (theme::ui (12.0f));
        g.setColour (theme::textDim);
        g.drawText (key, rr, Justification::centredLeft, true);
        g.setFont (theme::mono (12.0f, true));
        g.setColour (c);
        g.drawText (value, rr, Justification::centredRight, true);
    };

    if (! fidelity.ok)
    {
        g.setColour (theme::textFaint);
        g.setFont (theme::ui (12.0f));
        g.drawFittedText (analysingFile ? String ("Analysing...") : running == Run::file ? String ("Playing...")
                                                                                         : String ("Run a measurement to see the results."),
                          a.toNearestInt(), Justification::topLeft, 2, 1.0f);
        return;
    }

    row ("ESR, linear removed", formatEsr (fidelity.esrLinear), esrColour (fidelity.esrLinear));
    row ("ESR, gain only", formatEsr (fidelity.esrGainOnly), theme::textDim);
    row ("Loop gain @ 1 kHz", theme::signedDb (fidelity.gainAt1kDb, 2) + " dB");

    std::vector<fr::DisplayPoint> asDisplay;
    for (auto& b : fidelity.bands)
        if (b.valid) asDisplay.push_back ({ b.frequency, b.magnitudeDb, b.phaseDeg, -1, 0 });
    if (! asDisplay.empty())
    {
        const auto lo = fr::cornerFrequency (asDisplay, true);
        const auto hi = fr::cornerFrequency (asDisplay, false);
        row ("-3 dB low / high", (lo ? formatHz (*lo) : "< " + formatHz (asDisplay.front().frequency)) + " / "
                                     + (hi ? formatHz (*hi) : "> " + formatHz (asDisplay.back().frequency)));
    }

    const fid::BandPoint* worstBand = nullptr;
    for (auto& b : fidelity.bands)
        if (b.valid && (worstBand == nullptr || b.dnRatioDb > worstBand->dnRatioDb))
            worstBand = &b;
    if (worstBand != nullptr)
        row ("Worst D+N band", String (worstBand->dnRatioDb, 1) + " dB @ " + formatHz (worstBand->frequency),
             worstBand->dnRatioDb > -30 ? theme::warn : theme::text);

    const fid::TimePoint* worstFrame = nullptr;
    const fid::TimePoint* mostCompressed = nullptr;
    for (auto& t : fidelity.frames)
    {
        if (! t.valid) continue;
        if (worstFrame == nullptr || t.residualDb > worstFrame->residualDb) worstFrame = &t;
        if (mostCompressed == nullptr || t.compressionDb < mostCompressed->compressionDb) mostCompressed = &t;
    }
    if (worstFrame != nullptr)
    {
        row ("Worst moment", String (worstFrame->residualDb, 1) + " dB @ " + formatTime (worstFrame->timeSeconds),
             worstFrame->residualDb > -30 ? theme::warn : theme::text);
        row ("  content there", "~" + formatHz (worstFrame->dominantHz) + kDot + String (worstFrame->sourceDbfs, 1) + " dBFS");
    }
    if (mostCompressed != nullptr)
        row ("Max gain drop", theme::signedDb (mostCompressed->compressionDb, 2) + " dB @ " + formatTime (mostCompressed->timeSeconds),
             mostCompressed->compressionDb < -0.5 ? theme::warn : theme::text);

    row ("IN 2 peak / clipped", String (fidelity.outputPeakDbfs, 1) + " dBFS" + kDot + String (fidelity.clippedSamples),
         fidelity.clippedSamples > 0 ? theme::danger : theme::text);
    row ("Loop latency", String (fidelity.delaySamples / fidelity.sampleRate * 1000.0, 2) + " ms" + kDot
                             + (fidelity.polarity < 0 ? "polarity inverted" : "polarity normal"),
         fidelity.polarity < 0 ? theme::warn : theme::text);
}

//==============================================================================
void ReampAnalysisView::loadDemoContent (bool fileMode)
{
    const double fs = AudioEngine::kSampleRate;

    // Simulated passive box: 12 Hz transformer high-pass, 23 kHz low-pass, -1.2 dB loss, LF saturation.
    auto boxModel = [fs] (const float* x, int n, bool box, double satAmount)
    {
        std::vector<float> y ((size_t) n, 0.0f);
        const int delay = 311;
        const double K = std::tan (MathConstants<double>::pi * 12.0 / fs), b0 = 1.0 / (1.0 + K), a1 = (K - 1.0) / (K + 1.0);
        const double KL = std::tan (MathConstants<double>::pi * 23000.0 / fs), c0 = KL / (1.0 + KL), c1 = (KL - 1.0) / (KL + 1.0);
        const double KB = std::tan (MathConstants<double>::pi * 120.0 / fs), d0 = KB / (1.0 + KB), d1 = (KB - 1.0) / (KB + 1.0);
        double xp = 0, yp = 0, lp = 0, lin = 0, bp = 0, bin = 0;
        for (int i = delay; i < n; ++i)
        {
            double v = x[i - delay];
            if (box)
            {
                const double hp = b0 * (v - xp) - a1 * yp; xp = v; yp = hp;
                const double l = c0 * (hp + lin) - c1 * lp; lin = hp; lp = l;
                const double low = d0 * (l + bin) - d1 * bp; bin = l; bp = low;
                v = 0.87 * l + satAmount * low * low * low;
            }
            y[(size_t) i] = (float) v;
        }
        return y;
    };

    if (fileMode)
    {
        // A 30 s stand-in for a capture sweep: log sweep with loud low end, then noise bursts.
        const int n = (int) (30.0 * fs);
        AudioBuffer<float> src (1, n);
        Random rnd (42);
        for (int i = 0; i < n; ++i)
        {
            const double t = i / fs;
            double v;
            if (t < 20.0)
            {
                const double k = std::log (1000.0);
                v = 0.6 * std::sin (MathConstants<double>::twoPi * 20.0 * 20.0 / k * (std::exp (t / 20.0 * k) - 1.0));
            }
            else
                v = 0.3 * (rnd.nextFloat() * 2.0f - 1.0f);
            src.setSample (0, i, (float) v);
        }

        source = SweepData{};
        source.samples = src;
        source.sampleRate = fs;
        source.file = File ("/demo/input.wav");
        source.peakDbfs = Decibels::gainToDecibels (src.getMagnitude (0, 0, n));

        const auto plan = fid::makePlan (n, fs, 1024, Decibels::decibelsToGain (-12.0f));
        const auto stim = fid::renderStimulus (plan, src, 1.0f);
        const auto rec = boxModel (stim.getReadPointer (0), stim.getNumSamples(), true, 3.0);
        fidelity = fid::analyse (plan, rec.data(), src.getReadPointer (0), 1.0f);
        fidelityPlot.setResult (&fidelity);
        status = kTick + "Demo (simulated box with low-end saturation)";
        statusColour = theme::ok;
        setMode (Mode::file);
        return;
    }

    fr::Settings s = currentSettings();
    s.latencyMarginSamples = 1024;
    const auto plan = fr::makePlan (s);
    const auto x = fr::renderStimulus (plan);

    auto run = [&] (bool box)
    {
        const auto y = boxModel (x.getReadPointer (0), x.getNumSamples(), box, 0.8);
        fr::Analyzer an (plan);
        an.process (y.data(), (juce::int64) y.size());
        return an.result (true);
    };

    reference = run (false);
    measurement = run (true);
    status = kTick + "Demo measurement (simulated box)";
    statusColour = theme::ok;
    setMode (Mode::sine);
}
