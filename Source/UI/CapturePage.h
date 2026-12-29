#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "AppContext.h"
#include "Core/GearProfile.h"
#include "Core/SweepFile.h"
#include "GearPanel.h"
#include "LevelMeter.h"
#include "WaveformView.h"

class CapturePage : public juce::Component
{
public:
    explicit CapturePage (AppContext&);
    ~CapturePage() override;

    void refresh (float dt);
    void paint (juce::Graphics&) override;
    void resized() override;

    bool isCapturing() const;
    void openGearEditor();

    /** Developer aid for UI snapshots: sample gear and a partly drawn waveform. */
    void loadDemoContent();

private:
    struct CheckItem { bool ok; bool blocking; juce::String text; };
    std::vector<CheckItem> buildChecklist() const;
    bool canStart() const;

    void chooseSweep();
    void loadSweep (const juce::File&);
    void chooseFolder();
    juce::File targetFile() const;
    std::optional<double> fileNameSendDbu() const;

    void closeGearEditor();

    void requestStart();
    void beginCapture (const juce::File&);
    void finishCapture();
    juce::Result writeSidecar (const juce::File& wav) const;

    void setResult (const juce::String& text, juce::Colour colour);

    AppContext& ctx;

    // Gear
    GearProfile gear;
    GearLibrary library;
    GearCard gearCard;
    std::unique_ptr<GearEditor> gearEditor;

    // Sweep
    juce::TextButton loadSweepButton { "LOAD SWEEP..." }, getSweepButton { "GET FROM TONE3000" };
    SweepData sweep;
    juce::String sweepError;

    // Output
    juce::TextEditor extraEditor;
    juce::TextButton folderButton { "CHOOSE..." }, revealButton { "SHOW IN FINDER" };
    juce::ToggleButton appendCalToggle { "Append calibration to the file name  (IN = send, OUT = return, dBu)" };
    juce::File outputFolder, lastSaved;

    // Capture
    LevelMeter meter { LevelMeter::Orientation::horizontal };
    WaveformView waveform;
    juce::TextButton recordButton { "START CAPTURE" }, abortButton { "ABORT" };

    std::unique_ptr<juce::FileChooser> chooser;
    juce::ScopedMessageBox messageBox;

    // Capture bookkeeping (snapshot taken when the capture starts)
    juce::File pendingFile;
    GearProfile gearAtStart;
    int xrunsAtStart = -1;
    std::optional<int> gainAtStart;
    std::optional<double> returnAtStart;
    SendCalibration sendAtStart;
    bool gainChangedDuringCapture = false;
    juce::Time startedAt;

    juce::StringArray resultLines;
    juce::Array<juce::Colour> resultColours;

    juce::Rectangle<int> sweepCard, outputCard, captureCard, sweepInfo, fileNameArea, readoutArea,
                         meterArea, waveformCaption, checklistArea, progressArea, resultArea;
};
