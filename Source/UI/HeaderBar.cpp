#include "HeaderBar.h"

#include "NamLookAndFeel.h"
#include "Theme.h"

HeaderBar::HeaderBar (AppContext& c) : ctx (c)
{
    for (auto* tab : { &calibrateTab, &captureTab })
    {
        NamLookAndFeel::setVariant (*tab, "tab");
        tab->setClickingTogglesState (true);
        tab->setRadioGroupId (1001);
        addAndMakeVisible (*tab);
    }

    calibrateTab.setToggleState (true, juce::dontSendNotification);
    calibrateTab.onClick = [this] { if (calibrateTab.getToggleState() && onTabChanged) onTabChanged (0); };
    captureTab.onClick   = [this] { if (captureTab.getToggleState() && onTabChanged) onTabChanged (1); };

    settingsButton.setTooltip ("Audio device & channel routing");
    settingsButton.onClick = [this] { if (onSettings) onSettings(); };
    addAndMakeVisible (settingsButton);
}

void HeaderBar::setTab (int index)
{
    (index == 0 ? calibrateTab : captureTab).setToggleState (true, juce::sendNotification);
}

void HeaderBar::refresh()
{
    const auto& m = ctx.motu;

    switch (m.status)
    {
        case MotuGainReader::Status::Connected:
            if (m.gainDb[0] >= 0 && m.gainDb[1] >= 0)
            {
                motuColour = theme::ok;
                motuText = "CueMix LIVE";
                motuDetail = "IN1 " + juce::String (m.gainDb[0]) + " dB  |  IN2 " + juce::String (m.gainDb[1]) + " dB";
            }
            else
            {
                motuColour = theme::warn;
                motuText = "CueMix";
                motuDetail = "waiting for gain state";
            }
            break;
        case MotuGainReader::Status::Connecting:
        case MotuGainReader::Status::Retrying:
            motuColour = theme::warn;
            motuText = "CueMix OFFLINE";
            motuDetail = "gains unknown";
            break;
        case MotuGainReader::Status::Stopped:
            motuColour = theme::textFaint;
            motuText = "CueMix";
            motuDetail = "stopped";
            break;
    }

    if (ctx.engine.isDeviceOpen())
    {
        const double sr = ctx.engine.getSampleRate();
        audioColour = std::abs (sr - AudioEngine::kSampleRate) < 0.5 ? theme::ok : theme::danger;
        audioText = ctx.engine.getDeviceName() + "  |  " + juce::String (sr / 1000.0, 1) + " kHz  |  "
                    + juce::String (ctx.engine.getBufferSize()) + " smp";
    }
    else
    {
        audioColour = theme::danger;
        audioText = "No audio device";
    }

    settingsButton.setTooltip ("Audio device & routing\nCueMix: " + m.message);
    repaint();
}

void HeaderBar::paint (juce::Graphics& g)
{
    using namespace juce;

    g.fillAll (theme::bgHeader);
    g.setColour (theme::border);
    g.fillRect (getLocalBounds().removeFromBottom (1));

    // Brand mark: rounded tile with a waveform
    auto mark = Rectangle<float> (20.0f, (float) getHeight() * 0.5f - 15.0f, 30.0f, 30.0f);
    g.setGradientFill (ColourGradient (theme::accent, mark.getX(), mark.getY(),
                                       theme::accent2, mark.getRight(), mark.getBottom(), false));
    g.fillRoundedRectangle (mark, 8.0f);

    Path wave;
    const float x0 = mark.getX() + 6.0f, w = mark.getWidth() - 12.0f, cy = mark.getCentreY();
    wave.startNewSubPath (x0, cy);
    for (int i = 1; i <= 24; ++i)
    {
        const float t = (float) i / 24.0f;
        const float env = std::sin (t * MathConstants<float>::pi);
        wave.lineTo (x0 + t * w, cy - std::sin (t * MathConstants<float>::twoPi * 2.0f) * 8.0f * env);
    }
    g.setColour (theme::bg);
    g.strokePath (wave, PathStrokeType (2.0f, PathStrokeType::curved, PathStrokeType::rounded));

    g.setColour (theme::text);
    g.setFont (theme::ui (16.0f, true).withExtraKerningFactor (0.06f));
    g.drawText ("NAM HELPER", Rectangle<float> (60.0f, (float) getHeight() * 0.5f - 17.0f, 200.0f, 20.0f),
                Justification::centredLeft, false);
    g.setColour (theme::textFaint);
    g.setFont (theme::ui (11.5f));
    g.drawText ("Calibrated capture for Neural Amp Modeler",
                Rectangle<float> (60.0f, (float) getHeight() * 0.5f + 2.0f, 260.0f, 16.0f), Justification::centredLeft, false);

    // Status pills
    auto drawPill = [&g] (Rectangle<int> r, Colour c, const String& title, const String& detail)
    {
        auto rf = r.toFloat();
        g.setColour (theme::panel);
        g.fillRoundedRectangle (rf, rf.getHeight() * 0.5f);
        g.setColour (theme::border);
        g.drawRoundedRectangle (rf.reduced (0.5f), rf.getHeight() * 0.5f, 1.0f);
        theme::drawStatusDot (g, { rf.getX() + 16.0f, rf.getCentreY() }, c, 3.5f);

        auto text = rf.withTrimmedLeft (28.0f).withTrimmedRight (12.0f);
        g.setFont (theme::caption (10.5f));
        g.setColour (theme::text);
        const float tw = GlyphArrangement::getStringWidth (theme::caption (10.5f), title);
        g.drawText (title, text, Justification::centredLeft, false);
        g.setFont (theme::mono (11.0f));
        g.setColour (theme::textDim);
        g.drawText (detail, text.withTrimmedLeft (tw + 10.0f), Justification::centredLeft, true);
    };

    if (! motuPill.isEmpty())  drawPill (motuPill, motuColour, motuText, motuDetail);
    if (! audioPill.isEmpty()) drawPill (audioPill, audioColour, "AUDIO", audioText);
}

void HeaderBar::resized()
{
    auto r = getLocalBounds();
    const int cy = r.getCentreY();

    const int tabW = 132, tabH = 34;
    const int tabsX = 340;
    calibrateTab.setBounds (tabsX, cy - tabH / 2, tabW, tabH);
    captureTab.setBounds (tabsX + tabW + 6, cy - tabH / 2, tabW, tabH);

    settingsButton.setBounds (r.getRight() - 54, cy - 17, 34, 34);

    const int pillH = 30;
    const int audioW = 330, motuW = 245;
    audioPill = { settingsButton.getX() - 10 - audioW, cy - pillH / 2, audioW, pillH };
    motuPill = { audioPill.getX() - 8 - motuW, cy - pillH / 2, motuW, pillH };

    if (motuPill.getX() < captureTab.getRight() + 16)
        motuPill = {};
}

void HeaderBar::SettingsButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    using namespace juce;
    auto r = getLocalBounds().toFloat().reduced (0.5f);

    g.setColour (down ? theme::panelRaised.darker (0.2f) : highlighted ? theme::panelRaised : theme::panel);
    g.fillRoundedRectangle (r, 8.0f);
    g.setColour (highlighted ? theme::borderHi : theme::border);
    g.drawRoundedRectangle (r, 8.0f, 1.0f);

    // Gear: toothed ring
    const auto c = r.getCentre();
    Path gear;
    const int teeth = 8;
    for (int i = 0; i < teeth * 2; ++i)
    {
        const float a0 = (float) i / (teeth * 2) * MathConstants<float>::twoPi;
        const float a1 = (float) (i + 1) / (teeth * 2) * MathConstants<float>::twoPi;
        const float rad = (i % 2 == 0) ? 9.0f : 7.0f;
        if (i == 0) gear.startNewSubPath (c.x + rad * std::cos (a0), c.y + rad * std::sin (a0));
        else        gear.lineTo (c.x + rad * std::cos (a0), c.y + rad * std::sin (a0));
        gear.lineTo (c.x + rad * std::cos (a1), c.y + rad * std::sin (a1));
    }
    gear.closeSubPath();
    gear.addEllipse (c.x - 3.0f, c.y - 3.0f, 6.0f, 6.0f);
    gear.setUsingNonZeroWinding (false);

    g.setColour (highlighted ? theme::text : theme::textDim);
    g.fillPath (gear);
}
