#include "SettingsPanel.h"

#include "NamLookAndFeel.h"
#include "Theme.h"

using namespace juce;

const Array<float>& SettingsPanel::scaleSteps()
{
    static const Array<float> steps { 1.0f, 1.1f, 1.25f, 1.4f, 1.5f, 1.75f, 2.0f };
    return steps;
}

SettingsPanel::SettingsPanel (AppContext& c) : ctx (c)
{
    setWantsKeyboardFocus (true);

    for (int i = 0; i < scaleSteps().size(); ++i)
        scaleBox.addItem (String (roundToInt (scaleSteps()[i] * 100.0f)) + " %", i + 1);
    scaleBox.onChange = [this]
    {
        const int idx = scaleBox.getSelectedId() - 1;
        if (! populating && onScaleChange && isPositiveAndBelow (idx, scaleSteps().size()))
            onScaleChange (scaleSteps()[idx]);
    };
    scaleBox.setTooltip (String ("Shortcuts: ") + String (CharPointer_UTF8 ("â")) + "+ / "
                         + String (CharPointer_UTF8 ("â")) + "- / " + String (CharPointer_UTF8 ("â")) + "0");

    for (auto* box : { &scaleBox, &deviceBox, &bufferBox, &captureInBox, &calibrationInBox, &sendOutBox })
        addAndMakeVisible (*box);

    deviceBox.onChange = [this]
    {
        if (! populating && onDeviceChange)
            onDeviceChange (deviceBox.getText(), bufferBox.getSelectedId());
    };

    bufferBox.onChange = [this]
    {
        if (! populating && onDeviceChange)
            onDeviceChange (deviceBox.getText(), bufferBox.getSelectedId());
    };

    for (auto* box : { &captureInBox, &calibrationInBox, &sendOutBox })
        box->onChange = [this] { channelsChanged(); };

    NamLookAndFeel::setVariant (doneButton, "primary");
    doneButton.onClick = [this] { if (onClose) onClose(); };
    addAndMakeVisible (doneButton);
}

void SettingsPanel::channelsChanged()
{
    if (! populating && onChannelsChange)
        onChannelsChange (captureInBox.getSelectedId() - 1, calibrationInBox.getSelectedId() - 1, sendOutBox.getSelectedId() - 1);
    repaint();
}

void SettingsPanel::populate (const String& deviceError)
{
    const ScopedValueSetter<bool> svs (populating, true);
    error = deviceError;

    const float scale = Desktop::getInstance().getGlobalScaleFactor();
    int best = 0;
    for (int i = 0; i < scaleSteps().size(); ++i)
        if (std::abs (scaleSteps()[i] - scale) < std::abs (scaleSteps()[best] - scale))
            best = i;
    scaleBox.setSelectedId (best + 1, dontSendNotification);

    deviceBox.clear (dontSendNotification);
    const auto devices = ctx.engine.getAvailableDeviceNames();
    for (int i = 0; i < devices.size(); ++i)
        deviceBox.addItem (devices[i], i + 1);
    deviceBox.setSelectedId (devices.indexOf (ctx.engine.getDeviceName()) + 1, dontSendNotification);

    bufferBox.clear (dontSendNotification);
    for (auto size : ctx.engine.getAvailableBufferSizes())
        if (size >= 32 && size <= 4096)
            bufferBox.addItem (String (size) + " samples  (" + String (size * 1000.0 / AudioEngine::kSampleRate, 1) + " ms)", size);
    bufferBox.setSelectedId (ctx.engine.getBufferSize(), dontSendNotification);

    auto fill = [] (ComboBox& box, const StringArray& names, int selected)
    {
        box.clear (dontSendNotification);
        for (int i = 0; i < names.size(); ++i)
            box.addItem (String (i + 1) + "  " + names[i], i + 1);
        box.setSelectedId (selected + 1, dontSendNotification);
    };

    fill (captureInBox, ctx.engine.getInputChannelNames(), ctx.engine.getCaptureInputIndex());
    fill (calibrationInBox, ctx.engine.getInputChannelNames(), ctx.engine.getCalibrationInputIndex());
    fill (sendOutBox, ctx.engine.getOutputChannelNames(), ctx.engine.getSendOutputIndex());

    repaint();
}

void SettingsPanel::resized()
{
    card = getLocalBounds().withSizeKeepingCentre (560, jmin (getHeight() - 20, 640));
    auto r = card.reduced (28);
    r.removeFromTop (60);

    auto row = [&r] (ComboBox& box)
    {
        r.removeFromTop (20);
        box.setBounds (r.removeFromTop (34));
        r.removeFromTop (12);
    };

    row (scaleBox);
    r.removeFromTop (14);
    row (deviceBox);
    row (bufferBox);
    r.removeFromTop (14);
    row (captureInBox);
    row (calibrationInBox);
    row (sendOutBox);

    doneButton.setBounds (card.getRight() - 28 - 110, card.getBottom() - 28 - 36, 110, 36);
}

void SettingsPanel::paint (Graphics& g)
{
    g.fillAll (Colours::black.withAlpha (0.62f));
    theme::fillPanel (g, card.toFloat(), 14.0f, theme::panel, theme::borderHi);

    auto r = card.toFloat().reduced (28.0f);
    g.setColour (theme::text);
    g.setFont (theme::ui (18.0f, true));
    g.drawText ("Settings", r.removeFromTop (26.0f), Justification::centredLeft, false);
    g.setColour (theme::textFaint);
    g.setFont (theme::ui (12.0f));
    g.drawText ("Core Audio" + String (CharPointer_UTF8 (" \xc2\xb7 ")) + "fixed at 48 kHz" + String (CharPointer_UTF8 (" \xc2\xb7 "))
                    + "CueMix " + ctx.reader.getEndpointDescription(),
                r.removeFromTop (18.0f), Justification::centredLeft, true);

    auto label = [&g] (Component& c, const String& text)
    {
        theme::drawCaption (g, text, c.getBounds().toFloat().translated (0, -19.0f).withHeight (16.0f));
    };

    label (scaleBox, "Interface scale");
    label (deviceBox, "Audio interface");
    label (bufferBox, "Buffer size");
    label (captureInBox, "Capture input (gear output " + String (CharPointer_UTF8 ("\xe2\x86\x92")) + " IN 1)");
    label (calibrationInBox, "Calibration input (loopback, IN 2)");
    label (sendOutBox, "Send output (sweep & tone, LINE OUT 8)");

    // CueMix gain mapping hint
    auto hint = Rectangle<float> ((float) card.getX() + 28.0f, (float) doneButton.getY(), (float) doneButton.getX() - card.getX() - 40.0f, 36.0f);
    g.setFont (theme::ui (11.5f));

    if (error.isNotEmpty())
    {
        g.setColour (theme::danger);
        g.drawFittedText (error, hint.toNearestInt(), Justification::centredLeft, 3, 1.0f);
    }
    else
    {
        g.setColour (theme::textFaint);
        g.drawFittedText ("Hardware gain (and the calibration tables) follow the physical input: device channel 1 = IN 1, channel 2 = IN 2.",
                          hint.toNearestInt(), Justification::centredLeft, 3, 1.0f);
    }
}

void SettingsPanel::mouseDown (const MouseEvent& e)
{
    if (! card.contains (e.getPosition()) && onClose)
        onClose();
}

bool SettingsPanel::keyPressed (const KeyPress& key)
{
    if (key == KeyPress::escapeKey && onClose)
    {
        onClose();
        return true;
    }
    return false;
}
