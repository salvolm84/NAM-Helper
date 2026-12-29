#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "AppContext.h"
#include "BodePlot.h"
#include "Core/ChainFidelity.h"
#include "Core/FrequencyResponse.h"
#include "Core/SweepFile.h"
#include "FidelityPlot.h"
#include "LevelMeter.h"

/*
    Reamp box / chain analysis (Calibrate page, loopback: send output -> box -> calibration input).

    Stepped sine:  Bode plot (magnitude, phase) and THD versus frequency. An optional
                   direct-loopback reference removes the interface's own response.
    WAV file:      plays any 48 kHz file (e.g. the NAM sweep) through the chain and compares
                   the recording with the source: linear response, distortion + noise per
                   frequency, residual over time (saturation / compression) and ESR.
*/
class ReampAnalysisView : public juce::Component
{
public:
    explicit ReampAnalysisView (AppContext&);
    ~ReampAnalysisView() override;

    std::function<void()> onBack;

    void refresh (float dt);
    bool isMeasuring() const;

    void paint (juce::Graphics&) override;
    void resized() override;

    /** Developer aid for UI snapshots: fills in simulated measurements. */
    void loadDemoContent (bool fileMode);

private:
    enum class Mode { sine, file };
    enum class Run { none, measurement, reference, file };

    void setMode (Mode);
    fr::Settings currentSettings() const;
    float currentTrimGain() const;
    void start (Run);
    void finish();
    void fidelityDone (fid::Result);
    void loadSource (const juce::File&);
    void chooseSource();
    void updatePlot();
    void exportCsv();
    void saveImage();
    void saveSettings();
    std::vector<fr::DisplayPoint> currentDisplay (juce::String* mode, bool* relative) const;
    void paintSineSummary (juce::Graphics&, juce::Rectangle<float>);
    void paintFileSummary (juce::Graphics&, juce::Rectangle<float>);

    AppContext& ctx;
    Mode mode = Mode::sine;

    juce::TextButton sineTab { "STEPPED SINE" }, fileTab { "WAV FILE" };

    // Stepped sine
    juce::ComboBox startBox, endBox, resolutionBox, levelBox;
    juce::TextButton measureButton { "MEASURE REAMP BOX" }, referenceButton { "MEASURE REFERENCE" },
                     clearReferenceButton { "CLEAR" };
    juce::ToggleButton normaliseToggle { "Normalise to the reference" };

    // WAV file
    juce::TextButton loadFileButton { "LOAD WAV..." }, useSweepButton { "USE CAPTURE SWEEP" };
    juce::ComboBox trimBox;
    SweepData source;
    juce::String sourceError;

    // Shared
    juce::TextButton abortButton { "ABORT" }, exportButton { "EXPORT CSV" }, imageButton { "SAVE IMAGE" }, backButton { "LEVELS" };
    LevelMeter meter { LevelMeter::Orientation::horizontal };
    BodePlot plot;
    FidelityPlot fidelityPlot;

    Run running = Run::none;
    std::unique_ptr<fr::Analyzer> analyzer;
    fr::Result measurement, reference, live;
    fid::Plan filePlan;
    float fileTrim = 1.0f;
    fid::Result fidelity;
    bool analysingFile = false;

    std::optional<int> gainAtStart;
    bool gainChanged = false;
    juce::String status;
    juce::Colour statusColour;

    juce::ThreadPool pool { 1 };
    std::shared_ptr<std::atomic<bool>> cancelFlag = std::make_shared<std::atomic<bool>> (false);
    std::unique_ptr<juce::FileChooser> chooser;

    juce::Rectangle<int> controlCard, plotCard, tabsArea, patchArea, settingsArea, durationArea, progressArea,
                         referenceArea, meterCaption, summaryArea;
};
