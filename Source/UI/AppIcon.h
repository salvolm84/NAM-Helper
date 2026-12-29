#pragma once

#include <juce_graphics/juce_graphics.h>

#include <cmath>

/*
    NAM Helper app icon: dark graphite tile with a faint oscilloscope grid and a
    glowing teal-to-blue sine burst (a captured / calibrated signal).

    drawTile()  - the tile itself, at any size (also used for the in-app logo)
    render()    - full macOS icon canvas (1024 template: 824 px tile + soft shadow)
*/
namespace appicon
{
    inline const juce::Colour kTeal { 0xFF2FD3B8 };
    inline const juce::Colour kBlue { 0xFF6E9BFF };

    inline juce::Path wavePath (juce::Rectangle<float> tile)
    {
        juce::Path p;
        const float x0 = tile.getX() + tile.getWidth() * 0.13f;
        const float x1 = tile.getRight() - tile.getWidth() * 0.13f;
        const float cy = tile.getCentreY();
        const float amp = tile.getHeight() * 0.27f;
        const int steps = 240;

        for (int i = 0; i <= steps; ++i)
        {
            const float t = (float) i / steps;
            const float env = std::sin (t * juce::MathConstants<float>::pi);
            const float y = cy - amp * env * std::sin (t * juce::MathConstants<float>::twoPi * 2.5f);
            const float x = x0 + t * (x1 - x0);
            if (i == 0) p.startNewSubPath (x, y);
            else        p.lineTo (x, y);
        }
        return p;
    }

    inline void drawTile (juce::Graphics& g, juce::Rectangle<float> tile, bool withGrid = true)
    {
        using namespace juce;

        const float radius = tile.getWidth() * 0.2257f;   // macOS squircle-ish corner
        Path shape;
        shape.addRoundedRectangle (tile, radius);

        g.setGradientFill (ColourGradient (Colour (0xFF242C3D), tile.getX(), tile.getY(),
                                           Colour (0xFF0B0E14), tile.getX(), tile.getBottom(), false));
        g.fillPath (shape);

        if (withGrid)
        {
            g.saveState();
            g.reduceClipRegion (shape);
            const int divisions = 8;
            for (int i = 1; i < divisions; ++i)
            {
                const float fx = tile.getX() + tile.getWidth() * (float) i / divisions;
                const float fy = tile.getY() + tile.getHeight() * (float) i / divisions;
                const float w = jmax (1.0f, tile.getWidth() / 512.0f);
                g.setColour (Colours::white.withAlpha (i == divisions / 2 ? 0.10f : 0.045f));
                g.fillRect (fx - w * 0.5f, tile.getY(), w, tile.getHeight());
                g.fillRect (tile.getX(), fy - w * 0.5f, tile.getWidth(), w);
            }
            g.restoreState();
        }

        // Subtle top highlight and rim
        g.setColour (Colours::white.withAlpha (0.10f));
        g.strokePath (shape, PathStrokeType (jmax (1.0f, tile.getWidth() / 400.0f)));

        const auto wave = wavePath (tile);
        const float stroke = tile.getWidth() * 0.055f;
        g.setGradientFill (ColourGradient (kTeal, tile.getX() + tile.getWidth() * 0.15f, tile.getCentreY(),
                                           kBlue, tile.getRight() - tile.getWidth() * 0.15f, tile.getCentreY(), false));
        g.strokePath (wave, PathStrokeType (stroke, PathStrokeType::curved, PathStrokeType::rounded));
    }

    /** Full icon at 'size' px (designed for 1024) with drop shadow and glow. */
    inline juce::Image render (int size)
    {
        using namespace juce;

        const float s = (float) size / 1024.0f;
        Image image (Image::ARGB, size, size, true);
        const Rectangle<float> tile (100.0f * s, 100.0f * s, 824.0f * s, 824.0f * s);

        // Shadow
        {
            Image shadow (Image::ARGB, size, size, true);
            {
                Graphics sg (shadow);
                sg.setColour (Colours::black.withAlpha (0.55f));
                sg.fillRoundedRectangle (tile.translated (0, 14.0f * s), tile.getWidth() * 0.2257f);
            }
            ImageConvolutionKernel blur (jmax (3, (int) (41 * s) | 1));
            blur.createGaussianBlur (18.0f * s);
            blur.applyToImage (shadow, shadow, shadow.getBounds());
            Graphics g (image);
            g.drawImageAt (shadow, 0, 0);
        }

        {
            Graphics g (image);
            drawTile (g, tile, true);
        }

        // Glow under the wave
        {
            Image glow (Image::ARGB, size, size, true);
            {
                Graphics gg (glow);
                gg.setGradientFill (ColourGradient (kTeal, tile.getX(), tile.getCentreY(), kBlue, tile.getRight(), tile.getCentreY(), false));
                gg.strokePath (wavePath (tile), PathStrokeType (tile.getWidth() * 0.11f, PathStrokeType::curved, PathStrokeType::rounded));
            }
            ImageConvolutionKernel blur (jmax (3, (int) (61 * s) | 1));
            blur.createGaussianBlur (26.0f * s);
            blur.applyToImage (glow, glow, glow.getBounds());

            Graphics g (image);
            Path shape;
            shape.addRoundedRectangle (tile, tile.getWidth() * 0.2257f);
            g.reduceClipRegion (shape);
            g.setOpacity (0.55f);
            g.drawImageAt (glow, 0, 0);
            g.setOpacity (1.0f);

            // crisp wave on top of the glow
            const auto wave = wavePath (tile);
            g.setGradientFill (ColourGradient (kTeal, tile.getX() + tile.getWidth() * 0.15f, tile.getCentreY(),
                                               kBlue, tile.getRight() - tile.getWidth() * 0.15f, tile.getCentreY(), false));
            g.strokePath (wave, PathStrokeType (tile.getWidth() * 0.055f, PathStrokeType::curved, PathStrokeType::rounded));
        }

        return image;
    }
}
