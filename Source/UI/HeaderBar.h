#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "AppContext.h"

class HeaderBar : public juce::Component
{
public:
    explicit HeaderBar (AppContext&);

    std::function<void (int)> onTabChanged;
    std::function<void()> onSettings;

    void setTab (int index);
    void refresh();

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct SettingsButton : public juce::Button
    {
        SettingsButton() : juce::Button ("Settings") {}
        void paintButton (juce::Graphics&, bool highlighted, bool down) override;
    };

    AppContext& ctx;
    juce::TextButton calibrateTab { "1  CALIBRATE" }, captureTab { "2  CAPTURE" };
    SettingsButton settingsButton;

    juce::Rectangle<int> motuPill, audioPill;
    juce::String motuText, motuDetail, audioText;
    juce::Colour motuColour, audioColour;
};
