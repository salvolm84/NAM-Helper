#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "Theme.h"

/** Segmented peak meter with hold, clip LED, dB scale and an optional target marker. */
class LevelMeter : public juce::Component
{
public:
    enum class Orientation { vertical, horizontal };

    explicit LevelMeter (Orientation o = Orientation::vertical) : orientation (o) {}

    void setRange (float minimumDb, float maximumDb)   { minDb = minimumDb; maxDb = maximumDb; repaint(); }
    void setTargetDb (std::optional<float> t)           { target = t; repaint(); }
    void setShowScale (bool s)                          { showScale = s; repaint(); }
    void setAccent (juce::Colour c)                     { accent = c; repaint(); }

    /** Feed the linear peak measured since the last frame; dtSeconds = frame interval. */
    void update (float linearPeak, float dtSeconds)
    {
        const float db = juce::Decibels::gainToDecibels (linearPeak, -120.0f);
        const auto now = juce::Time::getMillisecondCounterHiRes() * 0.001;

        level = juce::jmax (db, level - 26.0f * dtSeconds);   // ~26 dB/s release

        if (db >= hold) { hold = db; holdTime = now; }
        else if (now - holdTime > 1.5) hold = juce::jmax (db, hold - 40.0f * dtSeconds);

        if (linearPeak >= 0.9993f)
            clipUntil = now + 2.5;

        clipping = now < clipUntil;
        repaint();
    }

    void reset() { level = hold = -120.0f; clipUntil = 0; clipping = false; repaint(); }

    void paint (juce::Graphics& g) override
    {
        using namespace juce;
        auto bounds = getLocalBounds().toFloat();
        const bool vertical = orientation == Orientation::vertical;

        // Layout: [scale][bar] (vertical) or bar over scale (horizontal); clip LED at the hot end.
        Rectangle<float> scaleArea, led;

        if (vertical)
        {
            led = bounds.removeFromTop (8.0f);
            bounds.removeFromTop (4.0f);
            if (showScale) scaleArea = bounds.removeFromLeft (24.0f);
        }
        else
        {
            led = bounds.removeFromRight (8.0f);
            bounds.removeFromRight (4.0f);
            if (showScale) scaleArea = bounds.removeFromBottom (14.0f);
        }

        auto bar = bounds;

        // clip LED
        g.setColour (clipping ? theme::danger : theme::well);
        g.fillRoundedRectangle (vertical ? led.withSizeKeepingCentre (bar.getWidth(), 6.0f).withX (bar.getX())
                                         : led.withSizeKeepingCentre (6.0f, bar.getHeight()).withY (bar.getY()), 2.0f);

        // track
        g.setColour (theme::well);
        g.fillRoundedRectangle (bar, 3.0f);

        auto proportion = [this] (float db) { return jlimit (0.0f, 1.0f, (db - minDb) / (maxDb - minDb)); };

        // gradient fill
        ColourGradient grad = vertical
            ? ColourGradient (accent, bar.getX(), bar.getBottom(), theme::danger, bar.getX(), bar.getY(), false)
            : ColourGradient (accent, bar.getX(), bar.getY(), theme::danger, bar.getRight(), bar.getY(), false);
        grad.addColour (proportion (-18.0f), accent);
        grad.addColour (proportion (-9.0f), theme::warn);
        grad.addColour (proportion (-3.0f), theme::danger.interpolatedWith (theme::warn, 0.3f));

        const float p = proportion (level);
        auto filled = vertical ? bar.withTop (bar.getBottom() - bar.getHeight() * p)
                               : bar.withWidth (bar.getWidth() * p);

        if (p > 0.0f)
        {
            g.setGradientFill (grad);
            g.fillRoundedRectangle (filled, 3.0f);
        }

        // LED segmentation
        g.setColour (theme::panel.withAlpha (0.55f));
        if (vertical)
            for (float y = bar.getBottom() - 3.0f; y > bar.getY(); y -= 3.0f)
                g.fillRect (bar.getX(), y, bar.getWidth(), 1.0f);
        else
            for (float x = bar.getX() + 3.0f; x < bar.getRight(); x += 3.0f)
                g.fillRect (x, bar.getY(), 1.0f, bar.getHeight());

        // peak hold
        if (hold > minDb)
        {
            const float hp = proportion (hold);
            g.setColour (hold > -3.0f ? theme::danger : theme::text);
            if (vertical) g.fillRect (bar.getX(), bar.getBottom() - bar.getHeight() * hp - 1.0f, bar.getWidth(), 2.0f);
            else          g.fillRect (bar.getX() + bar.getWidth() * hp - 1.0f, bar.getY(), 2.0f, bar.getHeight());
        }

        // target marker
        if (target.has_value())
        {
            const float tp = proportion (*target);
            g.setColour (theme::text.withAlpha (0.85f));
            if (vertical)
            {
                const float y = bar.getBottom() - bar.getHeight() * tp;
                g.drawLine (bar.getX() - 3.0f, y, bar.getRight() + 3.0f, y, 1.2f);
            }
            else
            {
                const float x = bar.getX() + bar.getWidth() * tp;
                for (float y = bar.getY() - 3.0f; y < bar.getBottom() + 3.0f; y += 4.0f)
                    g.drawLine (x, y, x, jmin (y + 2.0f, bar.getBottom() + 3.0f), 1.4f);
            }
        }

        // scale
        if (showScale)
        {
            g.setFont (theme::mono (9.0f));
            const float marks[] = { 0, -6, -12, -18, -24, -36, -48, -60 };

            for (auto m : marks)
            {
                if (m < minDb || m > maxDb) continue;
                const float mp = proportion (m);
                g.setColour (theme::textFaint);

                if (vertical)
                {
                    const float y = bar.getBottom() - bar.getHeight() * mp;
                    g.drawText (String ((int) m), scaleArea.withY (y - 6.0f).withHeight (12.0f).constrainedWithin (scaleArea)
                                    .withTrimmedRight (4.0f), Justification::centredRight, false);
                }
                else
                {
                    const float x = bar.getX() + bar.getWidth() * mp;
                    g.drawText (String ((int) m), Rectangle<float> (x - 14.0f, scaleArea.getY() + 2.0f, 28.0f, 12.0f)
                                                      .constrainedWithin (scaleArea.expanded (2.0f, 0)),
                                Justification::centred, false);
                }
            }
        }
    }

private:
    Orientation orientation;
    float minDb = -60.0f, maxDb = 0.0f;
    float level = -120.0f, hold = -120.0f;
    double holdTime = 0.0, clipUntil = 0.0;
    bool clipping = false, showScale = true;
    std::optional<float> target;
    juce::Colour accent = theme::accent;
};
