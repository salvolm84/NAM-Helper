#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <optional>

namespace theme
{
    // Surfaces
    inline const juce::Colour bg          { 0xFF0A0C10 };
    inline const juce::Colour bgHeader    { 0xFF0E1116 };
    inline const juce::Colour panel       { 0xFF13161D };
    inline const juce::Colour panelRaised { 0xFF1A1E27 };
    inline const juce::Colour well        { 0xFF080A0D };
    inline const juce::Colour border      { 0xFF232833 };
    inline const juce::Colour borderHi    { 0xFF323947 };

    // Text
    inline const juce::Colour text        { 0xFFE7EAF0 };
    inline const juce::Colour textDim     { 0xFF9099AA };
    inline const juce::Colour textFaint   { 0xFF5B6475 };

    // Accents
    inline const juce::Colour accent      { 0xFF2FD3B8 };   // teal  - IN1 / primary
    inline const juce::Colour accent2     { 0xFF6E9BFF };   // blue  - IN2 / calibration
    inline const juce::Colour ok          { 0xFF3DDC84 };
    inline const juce::Colour warn        { 0xFFFFB547 };
    inline const juce::Colour danger      { 0xFFFF4D5E };
    inline const juce::Colour record      { 0xFFFF3B4E };

    inline juce::Font ui (float height, bool bold = false)
    {
        return juce::Font (juce::FontOptions (height, bold ? juce::Font::bold : juce::Font::plain));
    }

    inline juce::Font mono (float height, bool bold = false)
    {
        return juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), height,
                                              bold ? juce::Font::bold : juce::Font::plain));
    }

    /** Small, spaced, uppercase caption text. */
    inline juce::Font caption (float height = 10.5f)
    {
        return ui (height, true).withExtraKerningFactor (0.09f);
    }

    inline juce::String signedDb (double v, int decimals = 2)
    {
        return (v >= 0.0 ? "+" : "") + juce::String (v, decimals);
    }

    inline juce::String dbOrDash (std::optional<double> v, int decimals = 2, bool withSign = true)
    {
        if (! v.has_value())
            return juce::String (juce::CharPointer_UTF8 ("\xe2\x80\x94"));   // em dash

        return withSign ? signedDb (*v, decimals) : juce::String (*v, decimals);
    }

    inline void fillPanel (juce::Graphics& g, juce::Rectangle<float> r, float radius = 10.0f,
                           juce::Colour fill = panel, juce::Colour outline = border)
    {
        g.setColour (fill);
        g.fillRoundedRectangle (r, radius);
        g.setColour (outline);
        g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.0f);
    }

    inline void drawCaption (juce::Graphics& g, const juce::String& s, juce::Rectangle<float> r,
                             juce::Colour c = textDim, juce::Justification j = juce::Justification::centredLeft)
    {
        g.setColour (c);
        g.setFont (caption());
        g.drawText (s.toUpperCase(), r, j, false);
    }

    /** Small rounded tag such as "LIVE" or "LOCKED". Returns its width. */
    inline float drawTag (juce::Graphics& g, const juce::String& s, juce::Point<float> topLeft,
                          juce::Colour c, bool filled = false)
    {
        const auto f = caption (9.5f);
        const float w = juce::GlyphArrangement::getStringWidth (f, s.toUpperCase()) + 14.0f;
        juce::Rectangle<float> r (topLeft.x, topLeft.y, w, 17.0f);

        g.setColour (filled ? c : c.withAlpha (0.14f));
        g.fillRoundedRectangle (r, 8.5f);
        g.setColour (filled ? bg : c);
        g.setFont (f);
        g.drawText (s.toUpperCase(), r, juce::Justification::centred, false);
        return w;
    }

    inline void drawStatusDot (juce::Graphics& g, juce::Point<float> centre, juce::Colour c, float radius = 4.0f)
    {
        g.setColour (c.withAlpha (0.25f));
        g.fillEllipse (juce::Rectangle<float> (radius * 4, radius * 4).withCentre (centre));
        g.setColour (c);
        g.fillEllipse (juce::Rectangle<float> (radius * 2, radius * 2).withCentre (centre));
    }
}
