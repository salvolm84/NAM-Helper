#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "Core/AudioEngine.h"
#include "Core/MotuGainReader.h"
#include "UI/AppContext.h"
#include "UI/CalibrationPage.h"
#include "UI/CapturePage.h"
#include "UI/HeaderBar.h"
#include "UI/NamLookAndFeel.h"
#include "UI/SettingsPanel.h"

class MainComponent : public juce::Component,
                      private juce::Timer,
                      private juce::ChangeListener
{
public:
    MainComponent();
    ~MainComponent() override;

    bool isCapturing() const;
    void showTabForSnapshot (int tab, bool settings, bool editor, bool demo, int analysisDemo = -1)
    {
        header.setTab (tab);
        if (analysisDemo >= 0) calibrationPage.showAnalysisDemo (analysisDemo == 1);
        if (demo) capturePage.loadDemoContent();
        if (editor) capturePage.openGearEditor();
        if (settings) showSettings (true);
    }
    void abortCapture();

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

    /** Keeps the window on screen and within limits after a scale change. */
    void fitWindowToScreen();

private:
    void timerCallback() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;

    void openAudio (const juce::String& preferredDevice, int bufferSize);
    void resolveChannels();
    void applyChannels (int captureIn, int calibrationIn, int sendOut);
    void showSettings (bool shouldShow);
    void showTab (int index);
    void applyUiScale (float scale);
    void stepUiScale (int direction);

    static std::unique_ptr<juce::PropertiesFile> createSettingsFile();

    NamLookAndFeel lookAndFeel;
    std::unique_ptr<juce::PropertiesFile> settingsFile;
    AudioEngine engine;
    MotuGainReader reader;
    AppContext ctx;

    HeaderBar header;
    CalibrationPage calibrationPage;
    CapturePage capturePage;
    SettingsPanel settingsPanel;
    juce::TooltipWindow tooltips { this, 600 };

    juce::String deviceError;
    int lastGain[2] { -2, -2 };
    double lastTick = 0;
    bool permissionDenied = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};
