#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <cmath>

#include "Core/ChainFidelity.h"
#include "Theme.h"

/** File-playback fidelity: magnitude and distortion+noise vs frequency, residual vs time. */
class FidelityPlot : public juce::Component
{
public:
    void setResult (const fid::Result* r)   { result = r; repaint(); }
    void setEmptyText (const juce::String& s) { emptyText = s; repaint(); }

    void mouseMove (const juce::MouseEvent& e) override { hover = e.position; repaint(); }
    void mouseExit (const juce::MouseEvent&) override   { hover = { -1, -1 }; repaint(); }

    void paint (juce::Graphics& g) override
    {
        using namespace juce;

        auto r = getLocalBounds().toFloat();
        const float left = 58.0f, right = 12.0f, gap = 30.0f;
        r.removeFromTop (4.0f);
        const float h = r.getHeight() - 2 * gap - 18.0f;

        magArea  = Rectangle<float> (r.getX() + left, r.getY(), r.getWidth() - left - right, h * 0.30f);
        dnArea   = magArea.withY (magArea.getBottom() + 18.0f).withHeight (h * 0.30f - 10.0f);
        timeArea = dnArea.withY (dnArea.getBottom() + gap + 10.0f).withHeight (h * 0.40f - 8.0f);

        for (auto a : { magArea, dnArea, timeArea })
        {
            g.setColour (theme::well);
            g.fillRoundedRectangle (a.expanded (2.0f), 4.0f);
        }

        const bool has = result != nullptr && result->ok && ! result->bands.empty();
        fLo = has ? result->bands.front().frequency : 20.0;
        fHi = has ? result->bands.back().frequency : 20000.0;
        tEnd = has ? juce::jmax (1.0, result->sourceSeconds) : 180.0;

        drawFreqGrid (g, dnArea.getBottom() + 3.0f);
        drawTimeGrid (g);

        if (! has)
        {
            g.setColour (theme::textFaint);
            g.setFont (theme::ui (13.0f));
            g.drawFittedText (emptyText, magArea.getUnion (dnArea).reduced (20.0f).toNearestInt(), Justification::centred, 4, 1.0f);
            caption (g, magArea, "Magnitude re. 1 kHz (dB)");
            caption (g, dnArea, "Distortion + noise re. signal (dB)");
            caption (g, timeArea, "Over time: residual (amber) vs source level (blue)");
            return;
        }

        // ---- magnitude
        {
            double lo = 1e9, hi = -1e9;
            for (auto& b : result->bands) if (b.valid) { lo = jmin (lo, b.magnitudeDb); hi = jmax (hi, b.magnitudeDb); }
            lo = jmin (lo, -3.5); hi = jmax (hi, 0.5);
            const auto rg = nice (lo, hi, 2.0);
            yAxis (g, magArea, rg, [] (double v) { return (v > 0 ? "+" : "") + (std::abs (v - std::round (v)) > 1e-6 ? String (v, 1) : String (roundToInt (v))); });
            dashed (g, magArea, rg, -3.0, theme::warn.withAlpha (0.5f));
            seriesF (g, magArea, rg, theme::accent2, [] (const fid::BandPoint& b) { return b.magnitudeDb; });
            caption (g, magArea, "Magnitude re. 1 kHz (dB)");
        }

        // ---- distortion + noise
        {
            double lo = 1e9, hi = -1e9;
            for (auto& b : result->bands) if (b.valid) { lo = jmin (lo, b.dnRatioDb); hi = jmax (hi, b.dnRatioDb); }
            lo = jmax (-120.0, std::floor (lo / 10.0) * 10.0);
            hi = jmin (0.0, std::ceil (hi / 10.0) * 10.0);
            if (hi - lo < 30.0) lo = hi - 30.0;
            const Range rg { lo, hi, (hi - lo) > 60 ? 20.0 : 10.0 };
            yAxis (g, dnArea, rg, [] (double v) { return String ((int) v); });
            seriesF (g, dnArea, rg, theme::warn, [] (const fid::BandPoint& b) { return b.dnRatioDb; });
            caption (g, dnArea, "Distortion + noise re. signal (dB)   from coherence");
        }

        // ---- over time
        {
            const Range rg { -80.0, 0.0, 20.0 };
            yAxis (g, timeArea, rg, [] (double v) { return String ((int) v); });

            Path level, residual;
            bool startedL = false, startedR = false;
            for (auto& t : result->frames)
            {
                const float x = tx (t.timeSeconds);
                const float yl = jlimit (timeArea.getY(), timeArea.getBottom(), yv (timeArea, rg, t.sourceDbfs));
                if (! startedL) { level.startNewSubPath (x, timeArea.getBottom()); startedL = true; }
                level.lineTo (x, yl);

                if (t.valid)
                {
                    const float yr = jlimit (timeArea.getY(), timeArea.getBottom(), yv (timeArea, rg, t.residualDb));
                    if (! startedR) { residual.startNewSubPath (x, yr); startedR = true; }
                    else            residual.lineTo (x, yr);
                }
                else startedR = false;
            }
            if (startedL)
            {
                level.lineTo (tx (result->frames.back().timeSeconds), timeArea.getBottom());
                level.closeSubPath();
                g.setColour (theme::accent2.withAlpha (0.18f));
                g.fillPath (level);
            }
            g.setColour (theme::warn);
            g.strokePath (residual, PathStrokeType (1.6f, PathStrokeType::curved, PathStrokeType::rounded));
            caption (g, timeArea, "Over time: residual / distortion + noise (amber, dB re. signal)  vs  source RMS level (blue, dBFS)");
        }

        drawHover (g);
    }

private:
    struct Range { double lo, hi, step; };

    static Range nice (double lo, double hi, double minSpan)
    {
        if (hi - lo < minSpan) { const double m = 0.5 * (lo + hi); lo = m - minSpan / 2; hi = m + minSpan / 2; }
        const double c[] = { 0.25, 0.5, 1, 2, 3, 5, 10, 20 };
        double step = 1;
        for (auto s : c) { step = s; if ((hi - lo) / s <= 6.0) break; }
        return { std::floor (lo / step) * step, std::ceil (hi / step) * step, step };
    }

    float fx (double f) const { return magArea.getX() + (float) (std::log (f / fLo) / std::log (fHi / fLo)) * magArea.getWidth(); }
    float tx (double t) const { return timeArea.getX() + (float) (t / tEnd) * timeArea.getWidth(); }
    static float yv (const juce::Rectangle<float>& a, const Range& r, double v) { return a.getBottom() - (float) ((v - r.lo) / (r.hi - r.lo)) * a.getHeight(); }

    void drawFreqGrid (juce::Graphics& g, float labelY) const
    {
        using namespace juce;
        g.setFont (theme::mono (10.0f));
        for (double d = 1; d <= 100000; d *= 10)
            for (int m = 1; m <= 9; ++m)
            {
                const double f = d * m;
                if (f < fLo * 0.999 || f > fHi * 1.001) continue;
                const float x = fx (f);
                g.setColour (m == 1 ? theme::borderHi : theme::border.withAlpha (0.6f));
                for (auto a : { magArea, dnArea }) g.fillRect (x, a.getY(), 1.0f, a.getHeight());
                if (m == 1 || m == 2 || m == 5)
                {
                    g.setColour (theme::textFaint);
                    g.drawText (f >= 1000 ? String (roundToInt (f / 1000.0)) + "k" : String ((int) f), Rectangle<float> (x - 20, labelY, 40, 14), Justification::centred, false);
                }
            }
    }

    void drawTimeGrid (juce::Graphics& g) const
    {
        using namespace juce;
        const double steps[] = { 1, 2, 5, 10, 15, 30, 60, 120 };
        double step = 10;
        for (auto s : steps) { step = s; if (tEnd / s <= 10) break; }
        g.setFont (theme::mono (10.0f));
        for (double t = 0; t <= tEnd + 1e-6; t += step)
        {
            const float x = tx (t);
            g.setColour (theme::border.withAlpha (0.7f));
            g.fillRect (x, timeArea.getY(), 1.0f, timeArea.getHeight());
            g.setColour (theme::textFaint);
            const int m = (int) (t / 60), s = (int) t - m * 60;
            g.drawText (String (m) + ":" + String (s).paddedLeft ('0', 2), Rectangle<float> (x - 20, timeArea.getBottom() + 3, 40, 14), Justification::centred, false);
        }
    }

    template <typename Fmt>
    static void yAxis (juce::Graphics& g, const juce::Rectangle<float>& a, const Range& r, Fmt fmt)
    {
        using namespace juce;
        g.setFont (theme::mono (10.0f));
        const int n = (int) std::round ((r.hi - r.lo) / r.step);
        for (int i = 0; i <= n; ++i)
        {
            const double v = r.lo + i * r.step;
            const float y = yv (a, r, v);
            g.setColour (std::abs (v) < 1e-9 ? theme::borderHi : theme::border.withAlpha (0.7f));
            g.fillRect (a.getX(), y, a.getWidth(), 1.0f);
            g.setColour (theme::textFaint);
            g.drawText (fmt (v), Rectangle<float> (a.getX() - 58, y - 7, 52, 14), Justification::centredRight, false);
        }
    }

    static void dashed (juce::Graphics& g, const juce::Rectangle<float>& a, const Range& r, double v, juce::Colour c)
    {
        if (v < r.lo || v > r.hi) return;
        g.setColour (c);
        for (float x = a.getX(); x < a.getRight(); x += 7.0f) g.fillRect (x, yv (a, r, v), 4.0f, 1.0f);
    }

    template <typename Get>
    void seriesF (juce::Graphics& g, const juce::Rectangle<float>& a, const Range& r, juce::Colour c, Get get) const
    {
        using namespace juce;
        Path p;
        bool started = false;
        for (auto& b : result->bands)
        {
            if (! b.valid) { started = false; continue; }
            const float x = fx (b.frequency), y = jlimit (a.getY(), a.getBottom(), yv (a, r, get (b)));
            if (! started) { p.startNewSubPath (x, y); started = true; } else p.lineTo (x, y);
        }
        g.saveState();
        g.reduceClipRegion (a.expanded (2.0f).toNearestInt());
        g.setColour (c);
        g.strokePath (p, PathStrokeType (1.8f, PathStrokeType::curved, PathStrokeType::rounded));
        g.restoreState();
    }

    static void caption (juce::Graphics& g, const juce::Rectangle<float>& a, const juce::String& t)
    {
        theme::drawCaption (g, t, a.reduced (8.0f, 4.0f).withHeight (14.0f), theme::textDim);
    }

    void drawHover (juce::Graphics& g) const
    {
        using namespace juce;
        if (result == nullptr || hover.x < 0) return;

        String text;
        float x = 0;
        Rectangle<float> pane;

        if ((magArea.contains (hover) || dnArea.contains (hover)) && ! result->bands.empty())
        {
            const double f = fLo * std::pow (fHi / fLo, (hover.x - magArea.getX()) / magArea.getWidth());
            const fid::BandPoint* best = nullptr;
            for (auto& b : result->bands)
                if (best == nullptr || std::abs (std::log (b.frequency / f)) < std::abs (std::log (best->frequency / f))) best = &b;
            x = fx (best->frequency);
            pane = magArea.getUnion (dnArea);
            text = (best->frequency >= 1000 ? String (best->frequency / 1000.0, 2) + " kHz" : String (best->frequency, 1) + " Hz")
                   + "   " + theme::signedDb (best->magnitudeDb, 2) + " dB   D+N " + String (best->dnRatioDb, 1) + " dB";
        }
        else if (timeArea.contains (hover) && ! result->frames.empty())
        {
            const double t = (hover.x - timeArea.getX()) / timeArea.getWidth() * tEnd;
            const fid::TimePoint* best = nullptr;
            for (auto& p : result->frames)
                if (best == nullptr || std::abs (p.timeSeconds - t) < std::abs (best->timeSeconds - t)) best = &p;
            x = tx (best->timeSeconds);
            pane = timeArea;
            const int m = (int) (best->timeSeconds / 60);
            text = String (m) + ":" + String (best->timeSeconds - m * 60, 1).paddedLeft ('0', 4) + "   src " + String (best->sourceDbfs, 1)
                   + " dBFS   ~" + String (roundToInt (best->dominantHz)) + " Hz   residual " + String (best->residualDb, 1)
                   + " dB   gain " + theme::signedDb (best->compressionDb, 2) + " dB";
        }
        else return;

        g.setColour (theme::text.withAlpha (0.35f));
        g.fillRect (x, pane.getY(), 1.0f, pane.getHeight());

        const auto font = theme::mono (11.5f, true);
        const float w = GlyphArrangement::getStringWidth (font, text) + 20.0f;
        auto box = Rectangle<float> (w, 24.0f).withPosition (jlimit (pane.getX(), pane.getRight() - w, x + 10.0f), pane.getY() + 20.0f);
        g.setColour (theme::panelRaised.withAlpha (0.95f));
        g.fillRoundedRectangle (box, 5.0f);
        g.setColour (theme::borderHi);
        g.drawRoundedRectangle (box, 5.0f, 1.0f);
        g.setColour (theme::text);
        g.setFont (font);
        g.drawText (text, box, Justification::centred, false);
    }

    const fid::Result* result = nullptr;
    juce::String emptyText;
    double fLo = 20, fHi = 20000, tEnd = 180;
    juce::Point<float> hover { -1, -1 };
    mutable juce::Rectangle<float> magArea, dnArea, timeArea;
};
