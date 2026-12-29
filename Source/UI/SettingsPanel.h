#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "AppContext.h"

/** Modal overlay: audio device, buffer size and channel routing. */
class SettingsPanel : public juce::Component
{
public:
    explicit SettingsPanel (AppContext&);

    std::function<void()> onClose;
    std::function<void (const juce::String& deviceName, int bufferSize)> onDeviceChange;
    std::function<void (int captureIn, int calibrationIn, int sendOut)> onChannelsChange;
    std::function<void (float scale)> onScaleChange;

    static const juce::Array<float>& scaleSteps();

    void populate (const juce::String& deviceError);

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    void channelsChanged();

    AppContext& ctx;
    juce::ComboBox scaleBox, deviceBox, bufferBox, captureInBox, calibrationInBox, sendOutBox;
    juce::TextButton doneButton { "DONE" };
    juce::Rectangle<int> card;
    juce::String error;
    bool populating = false;
};
