#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "AppContext.h"
#include "LevelMeter.h"
#include "ReampAnalysisView.h"

/** Live view of one input: meter, hardware gain from CueMix, absolute calibration. */
class ChannelCard : public juce::Component
{
public:
    ChannelCard (AppContext&, AudioEngine::Input, juce::String title, juce::String role, juce::Colour accent);

    void refresh (float dt);
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    AppContext& ctx;
    const AudioEngine::Input which;
    const juce::String title, role;
    const juce::Colour accent;
    LevelMeter meter;
    juce::Rectangle<int> infoArea;
};

/** Step-by-step loopback measurement of the NAM Send Level. */
class SendCard : public juce::Component
{
public:
    explicit SendCard (AppContext&);

    std::function<void()> onOpenAnalysis;

    void refresh();
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Status { juce::String text; juce::Colour colour; bool canLock; };
    Status evaluate() const;
    void toggleTone();
    void lockValue();

    AppContext& ctx;
    juce::ComboBox toneLevel;
    juce::TextButton toneButton { "PLAY TONE" }, lockButton { "USE THIS VALUE" }, analysisButton { "REAMP BOX ANALYSIS" };
    juce::Rectangle<int> step1, step2, step3, readout;
    double lockedFlashUntil = 0;
};

/** The two numbers to type into TONE3000. */
class ResultCard : public juce::Component
{
public:
    explicit ResultCard (AppContext&);

    void refresh();
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void copyValue (std::optional<double>, juce::TextButton&);

    AppContext& ctx;
    juce::TextButton copySend { "COPY" }, copyReturn { "COPY" };
    juce::Rectangle<int> sendTile, returnTile;
};

//==============================================================================
class CalibrationPage : public juce::Component
{
public:
    explicit CalibrationPage (AppContext&);

    void refresh (float dt);
    void resized() override;

    void showAnalysis (bool);
    void showAnalysisDemo (bool fileMode);   // developer aid for UI snapshots

private:
    ChannelCard in1Card, in2Card;
    SendCard sendCard;
    ResultCard resultCard;
    ReampAnalysisView analysis;
    bool showingAnalysis = false;
};
