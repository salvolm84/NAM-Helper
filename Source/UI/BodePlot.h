#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <cmath>
#include <vector>

#include "Core/FrequencyResponse.h"
#include "Theme.h"

/** Magnitude / phase / THD versus log frequency, with a hover read-out. */
class BodePlot : public juce::Component
{
public:
    void setData (std::vector<fr::DisplayPoint> points, std::vector<fr::DisplayPoint> thdFloor,
                  double fLo, double fHi, juce::String magnitudeCaption, bool relative)
    {
        data = std::move (points);
        floor = std::move (thdFloor);
        freqLo = fLo;
        freqHi = fHi;
        magCaption = std::move (magnitudeCaption);
        showMinus3 = relative;
        repaint();
    }

    void setEmptyText (const juce::String& s) { emptyText = s; repaint(); }

    void mouseMove (const juce::MouseEvent& e) override  { hoverX = (float) e.x; repaint(); }
    void mouseExit (const juce::MouseEvent&) override    { hoverX = -1; repaint(); }

    void paint (juce::Graphics& g) override
    {
        using namespace juce;

        auto r = getLocalBounds().toFloat();
        auto xLabels = r.removeFromBottom (20.0f);
        r.removeFromTop (4.0f);
        const float left = 58.0f, right = 12.0f;
        const float gap = 14.0f;
        const float h = r.getHeight() - 2 * gap;

        magArea   = Rectangle<float> (r.getX() + left, r.getY(), r.getWidth() - left - right, h * 0.46f);
        phaseArea = magArea.withY (magArea.getBottom() + gap).withHeight (h * 0.29f);
        thdArea   = phaseArea.withY (phaseArea.getBottom() + gap).withHeight (h * 0.25f);

        for (auto a : { magArea, phaseArea, thdArea })
        {
            g.setColour (theme::well);
            g.fillRoundedRectangle (a.expanded (2.0f), 4.0f);
        }

        drawFrequencyGrid (g, xLabels);

        if (data.empty())
        {
            g.setColour (theme::textFaint);
            g.setFont (theme::ui (13.0f));
            g.drawFittedText (emptyText, magArea.reduced (20.0f).toNearestInt(), Justification::centred, 3, 1.0f);
        }

        // ---- magnitude
        {
            double lo = 1e9, hi = -1e9;
            for (auto& p : data) { lo = jmin (lo, p.magnitudeDb); hi = jmax (hi, p.magnitudeDb); }
            if (data.empty()) { lo = -3; hi = 1; }
            if (showMinus3) { lo = jmin (lo, -3.5); hi = jmax (hi, 0.5); }
            auto [y0, y1, step] = niceRange (lo, hi, 2.0);
            drawYAxis (g, magArea, y0, y1, step, [] (double v) { return (v > 0 ? "+" : "") + (std::abs (v - std::round (v)) > 1e-6 ? String (v, 1) : String (roundToInt (v))); }, false);

            if (showMinus3)
                drawDashedLevel (g, magArea, y0, y1, -3.0, theme::warn.withAlpha (0.5f));

            drawSeries (g, magArea, y0, y1, theme::accent2, [] (const fr::DisplayPoint& p) { return p.magnitudeDb; }, data, false);
            drawPaneCaption (g, magArea, magCaption);
        }

        // ---- phase
        {
            double lo = 1e9, hi = -1e9;
            for (auto& p : data) { lo = jmin (lo, p.phaseDeg); hi = jmax (hi, p.phaseDeg); }
            if (data.empty()) { lo = -45; hi = 45; }
            auto [y0, y1, step] = niceRange (lo, hi, 20.0, true);
            drawYAxis (g, phaseArea, y0, y1, step, [] (double v) { return (v > 0 ? "+" : "") + String ((int) std::lround (v)) + String (CharPointer_UTF8 ("\xc2\xb0")); }, false);
            drawSeries (g, phaseArea, y0, y1, theme::accent, [] (const fr::DisplayPoint& p) { return p.phaseDeg; }, data, false);
            drawPaneCaption (g, phaseArea, "Phase (deg)");
        }

        // ---- THD (log %)
        {
            double lo = 1e9, hi = -1e9;
            auto consider = [&] (const std::vector<fr::DisplayPoint>& v)
            {
                for (auto& p : v)
                    if (p.thdPercent > 0) { lo = jmin (lo, p.thdPercent); hi = jmax (hi, p.thdPercent); }
            };
            consider (data);
            consider (floor);
            if (hi <= 0 || lo > hi) { lo = 0.001; hi = 1.0; }

            double d0 = std::floor (std::log10 (jmax (1e-4, lo)));   // floor: 0.0001 % (-120 dB)
            double d1 = std::ceil (std::log10 (hi));
            if (d1 - d0 < 2) d0 = d1 - 2;
            thdLo = d0; thdHi = d1;

            drawYAxis (g, thdArea, d0, d1, 1.0, [] (double v)
            {
                const double pct = std::pow (10.0, v);
                return (pct >= 1 ? String (roundToInt (pct)) : String (pct, jlimit (0, 6, (int) -std::floor (v + 1e-9)))) + "%";
            }, true);

            drawSeries (g, thdArea, d0, d1, theme::textFaint, [] (const fr::DisplayPoint& p) { return std::log10 (p.thdPercent); }, floor, true, true);
            drawSeries (g, thdArea, d0, d1, theme::warn, [] (const fr::DisplayPoint& p) { return std::log10 (p.thdPercent); }, data, true);
            drawPaneCaption (g, thdArea, floor.empty() ? String ("THD") : String ("THD   (dashed: reference / interface)"));
        }

        drawHover (g);
    }

private:
    struct Range { double lo, hi, step; };

    static Range niceRange (double lo, double hi, double minSpan, bool degrees = false)
    {
        if (hi - lo < minSpan)
        {
            const double mid = 0.5 * (lo + hi);
            lo = mid - minSpan * 0.5;
            hi = mid + minSpan * 0.5;
        }

        const double span = hi - lo;
        const double candidates[] = { 0.1, 0.2, 0.25, 0.5, 1, 2, 2.5, 5, 10, 15, 20, 30, 45, 60, 90, 180 };
        double step = candidates[0];
        for (auto c : candidates)
        {
            if (degrees && c < 1) continue;
            step = c;
            if (span / c <= 6.0) break;
        }

        lo = std::floor (lo / step) * step;
        hi = std::ceil (hi / step) * step;
        if (hi - lo < step) hi = lo + step;
        return { lo, hi, step };
    }

    float xFor (double f) const
    {
        const double t = std::log (f / freqLo) / std::log (freqHi / freqLo);
        return magArea.getX() + (float) t * magArea.getWidth();
    }

    static float yFor (const juce::Rectangle<float>& a, double v, double lo, double hi)
    {
        return a.getBottom() - (float) ((v - lo) / (hi - lo)) * a.getHeight();
    }

    void drawFrequencyGrid (juce::Graphics& g, juce::Rectangle<float> labelRow) const
    {
        using namespace juce;
        g.setFont (theme::mono (10.0f));

        for (double decade = 1.0; decade <= 100000.0; decade *= 10.0)
            for (int m = 1; m <= 9; ++m)
            {
                const double f = decade * m;
                if (f < freqLo * 0.999 || f > freqHi * 1.001) continue;
                const float x = xFor (f);
                g.setColour (m == 1 ? theme::borderHi : theme::border.withAlpha (0.6f));
                for (auto a : { magArea, phaseArea, thdArea })
                    g.fillRect (x, a.getY(), 1.0f, a.getHeight());

                if (m == 1 || m == 2 || m == 5)
                {
                    const String text = f >= 1000 ? String (roundToInt (f / 1000.0)) + "k" : String ((int) f);
                    g.setColour (theme::textFaint);
                    g.drawText (text, Rectangle<float> (x - 20.0f, labelRow.getY() + 2.0f, 40.0f, 14.0f), Justification::centred, false);
                }
            }
    }

    template <typename Fmt>
    static void drawYAxis (juce::Graphics& g, const juce::Rectangle<float>& a, double lo, double hi, double step, Fmt fmt, bool)
    {
        using namespace juce;
        g.setFont (theme::mono (10.0f));
        const int n = (int) std::round ((hi - lo) / step);
        for (int i = 0; i <= n; ++i)
        {
            const double v = lo + i * step;
            const float y = yFor (a, v, lo, hi);
            g.setColour (std::abs (v) < 1e-9 ? theme::borderHi : theme::border.withAlpha (0.7f));
            g.fillRect (a.getX(), y, a.getWidth(), 1.0f);
            g.setColour (theme::textFaint);
            g.drawText (fmt (v), Rectangle<float> (a.getX() - 58.0f, y - 7.0f, 52.0f, 14.0f), Justification::centredRight, false);
        }
    }

    static void drawDashedLevel (juce::Graphics& g, const juce::Rectangle<float>& a, double lo, double hi, double v, juce::Colour c)
    {
        if (v < lo || v > hi) return;
        const float y = yFor (a, v, lo, hi);
        g.setColour (c);
        for (float x = a.getX(); x < a.getRight(); x += 7.0f)
            g.fillRect (x, y, 4.0f, 1.0f);
    }

    template <typename Get>
    void drawSeries (juce::Graphics& g, const juce::Rectangle<float>& a, double lo, double hi, juce::Colour c, Get get,
                     const std::vector<fr::DisplayPoint>& pts, bool thd, bool dashed = false) const
    {
        using namespace juce;
        Path path;
        bool started = false;
        std::vector<Point<float>> dots;

        for (auto& p : pts)
        {
            if (thd && p.thdPercent <= 0) { started = false; continue; }
            const float x = xFor (p.frequency);
            const float y = jlimit (a.getY(), a.getBottom(), yFor (a, get (p), lo, hi));
            if (! started) { path.startNewSubPath (x, y); started = true; }
            else           path.lineTo (x, y);
            dots.push_back ({ x, y });
        }

        g.saveState();
        g.reduceClipRegion (a.expanded (2.0f).toNearestInt());
        g.setColour (c);

        if (dashed)
        {
            const float dashes[] = { 4.0f, 4.0f };
            Path dashedPath;
            PathStrokeType (1.2f).createDashedStroke (dashedPath, path, dashes, 2);
            g.fillPath (dashedPath);
        }
        else
        {
            g.strokePath (path, PathStrokeType (1.8f, PathStrokeType::curved, PathStrokeType::rounded));
            if (dots.size() <= 70)
                for (auto& d : dots)
                    g.fillEllipse (d.x - 2.2f, d.y - 2.2f, 4.4f, 4.4f);
        }
        g.restoreState();
    }

    static void drawPaneCaption (juce::Graphics& g, const juce::Rectangle<float>& a, const juce::String& text)
    {
        theme::drawCaption (g, text, a.reduced (8.0f, 4.0f).withHeight (14.0f), theme::textDim);
    }

    void drawHover (juce::Graphics& g) const
    {
        using namespace juce;
        if (hoverX < magArea.getX() || hoverX > magArea.getRight() || data.empty())
            return;

        // nearest point (log distance)
        const double f = freqLo * std::pow (freqHi / freqLo, (hoverX - magArea.getX()) / magArea.getWidth());
        size_t best = 0;
        for (size_t i = 1; i < data.size(); ++i)
            if (std::abs (std::log (data[i].frequency / f)) < std::abs (std::log (data[best].frequency / f)))
                best = i;

        const auto& p = data[best];
        const float x = xFor (p.frequency);
        g.setColour (theme::text.withAlpha (0.35f));
        for (auto a : { magArea, phaseArea, thdArea })
            g.fillRect (x, a.getY(), 1.0f, a.getHeight());

        const String fText = p.frequency >= 1000 ? String (p.frequency / 1000.0, 3) + " kHz" : String (p.frequency, 1) + " Hz";
        String text = fText + "   " + theme::signedDb (p.magnitudeDb, 2) + " dB   " + theme::signedDb (p.phaseDeg, 1)
                      + String (CharPointer_UTF8 ("\xc2\xb0"));
        if (p.thdPercent > 0)
            text << "   THD " << String (p.thdPercent, p.thdPercent < 0.01 ? 4 : 3) << " %";

        const auto font = theme::mono (11.5f, true);
        const float w = GlyphArrangement::getStringWidth (font, text) + 20.0f;
        auto box = Rectangle<float> (w, 24.0f).withPosition (jlimit (magArea.getX(), magArea.getRight() - w, x + 10.0f), magArea.getY() + 22.0f);
        g.setColour (theme::panelRaised.withAlpha (0.95f));
        g.fillRoundedRectangle (box, 5.0f);
        g.setColour (theme::borderHi);
        g.drawRoundedRectangle (box, 5.0f, 1.0f);
        g.setColour (theme::text);
        g.setFont (font);
        g.drawText (text, box, Justification::centred, false);
    }

    std::vector<fr::DisplayPoint> data, floor;
    double freqLo = 20, freqHi = 20000;
    double thdLo = -3, thdHi = 0;
    juce::String magCaption { "Magnitude (dB)" }, emptyText { "No measurement yet." };
    bool showMinus3 = true;
    float hoverX = -1;
    mutable juce::Rectangle<float> magArea, phaseArea, thdArea;
};
