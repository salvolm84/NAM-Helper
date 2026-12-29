#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <vector>

#include "Theme.h"

/*
    Overview waveform of the capture: the sweep is drawn as a faint ghost over the
    full length; the recording fills in live (min/max per bin), with clipped regions
    in red and a playhead. Bins are cached, so nothing reads the audio buffer once
    the capture has finished.
*/
class WaveformView : public juce::Component
{
public:
    static constexpr int kBins = 2400;

    void setSweep (const juce::AudioBuffer<float>& sweep, double sampleRate)
    {
        total = sweep.getNumSamples();
        rate = sampleRate;
        computeBins (sweep.getNumChannels() > 0 ? sweep.getReadPointer (0) : nullptr, total, sweepMin, sweepMax, nullptr);
        resetRecording();
    }

    void clearSweep()
    {
        total = 0;
        sweepMin.clear();
        sweepMax.clear();
        resetRecording();
    }

    void resetRecording()
    {
        recMin.assign (kBins, 0.0f);
        recMax.assign (kBins, 0.0f);
        recClip.assign (kBins, false);
        processed = 0;
        recording = false;
        hasRecording = false;
        repaint();
    }

    void beginRecording (juce::int64 totalSamples)
    {
        total = totalSamples;
        resetRecording();
        recording = true;
        hasRecording = true;
    }

    /** Folds in samples [processed, available) of the live recording. */
    void update (const float* data, juce::int64 available)
    {
        if (data == nullptr || total <= 0)
            return;

        available = juce::jmin (available, total);

        for (auto i = processed; i < available; ++i)
        {
            const int bin = (int) (i * kBins / total);
            const float x = data[i];
            recMin[(size_t) bin] = juce::jmin (recMin[(size_t) bin], x);
            recMax[(size_t) bin] = juce::jmax (recMax[(size_t) bin], x);
            if (std::abs (x) >= 0.9993f)
                recClip[(size_t) bin] = true;
        }

        if (available != processed)
        {
            processed = available;
            repaint();
        }
    }

    void endRecording() { recording = false; repaint(); }

    void paint (juce::Graphics& g) override
    {
        using namespace juce;

        auto bounds = getLocalBounds().toFloat();
        theme::fillPanel (g, bounds, 8.0f, theme::well, theme::border);

        auto labels = bounds.removeFromBottom (16.0f).reduced (10.0f, 0);
        auto area = bounds.reduced (10.0f, 8.0f);
        const float mid = area.getCentreY();
        const float halfH = area.getHeight() * 0.5f;

        // Guides: centre line and the -8 dBFS target
        g.setColour (theme::border);
        g.fillRect (area.getX(), mid, area.getWidth(), 1.0f);

        const float target = Decibels::decibelsToGain (-8.0f) * halfH;
        g.setColour (theme::textFaint.withAlpha (0.45f));
        for (float x = area.getX(); x < area.getRight(); x += 6.0f)
        {
            g.fillRect (x, mid - target, 3.0f, 1.0f);
            g.fillRect (x, mid + target, 3.0f, 1.0f);
        }

        if (total <= 0 || sweepMin.empty())
        {
            g.setColour (theme::textFaint);
            g.setFont (theme::ui (12.5f));
            g.drawText ("Load a sweep: the recording's waveform is drawn here live during the capture.",
                        area, Justification::centred, true);
            return;
        }

        const int columns = jmax (1, (int) area.getWidth());
        const float progress = (float) processed / (float) total;

        auto binRange = [columns] (int col, int& b0, int& b1)
        {
            b0 = col * kBins / columns;
            b1 = jmax (b0 + 1, (col + 1) * kBins / columns);
        };

        // Sweep ghost
        g.setColour (theme::accent2.withAlpha (0.16f));
        for (int col = 0; col < columns; ++col)
        {
            int b0, b1;
            binRange (col, b0, b1);
            float lo = 0, hi = 0;
            for (int b = b0; b < b1 && b < kBins; ++b) { lo = jmin (lo, sweepMin[(size_t) b]); hi = jmax (hi, sweepMax[(size_t) b]); }
            g.fillRect (area.getX() + (float) col, mid - hi * halfH, 1.0f, jmax (1.0f, (hi - lo) * halfH));
        }

        // Recording
        if (hasRecording)
        {
            const int lastBin = (int) ((processed * kBins) / jmax<juce::int64> (1, total));

            for (int col = 0; col < columns; ++col)
            {
                int b0, b1;
                binRange (col, b0, b1);
                if (b0 >= lastBin) break;

                float lo = 0, hi = 0;
                bool clip = false;
                for (int b = b0; b < b1 && b < lastBin; ++b)
                {
                    lo = jmin (lo, recMin[(size_t) b]);
                    hi = jmax (hi, recMax[(size_t) b]);
                    clip = clip || recClip[(size_t) b];
                }

                g.setColour (clip ? theme::danger : (jmax (hi, -lo) > 0.7f ? theme::warn : theme::accent));
                g.fillRect (area.getX() + (float) col, mid - hi * halfH, 1.0f, jmax (1.0f, (hi - lo) * halfH));
            }

            if (recording)
            {
                const float x = area.getX() + area.getWidth() * progress;
                g.setColour (theme::text);
                g.fillRect (x, area.getY() - 4.0f, 1.5f, area.getHeight() + 8.0f);
            }
        }

        // Time labels
        g.setFont (theme::mono (10.0f));
        g.setColour (theme::textFaint);
        const double seconds = (double) total / rate;
        for (int i = 0; i <= 4; ++i)
        {
            const double t = seconds * i / 4.0;
            const int m = (int) (t / 60.0);
            const auto text = String (m) + ":" + String ((int) t - m * 60).paddedLeft ('0', 2);
            const float x = labels.getX() + labels.getWidth() * (float) i / 4.0f;
            const auto box = i == 0 ? Rectangle<float> (x, labels.getY(), 40.0f, labels.getHeight())
                           : i == 4 ? Rectangle<float> (x - 40.0f, labels.getY(), 40.0f, labels.getHeight())
                                    : Rectangle<float> (x - 20.0f, labels.getY(), 40.0f, labels.getHeight());
            g.drawText (text, box, i == 0 ? Justification::centredLeft : i == 4 ? Justification::centredRight : Justification::centred, false);
        }

        g.drawText ("-8 dBFS", Rectangle<float> (area.getRight() - 60.0f, mid - target - 13.0f, 58.0f, 12.0f),
                    Justification::centredRight, false);
    }

private:
    static void computeBins (const float* data, juce::int64 n, std::vector<float>& mins, std::vector<float>& maxs,
                             std::vector<bool>* clips)
    {
        mins.assign (kBins, 0.0f);
        maxs.assign (kBins, 0.0f);
        if (clips) clips->assign (kBins, false);
        if (data == nullptr || n <= 0) return;

        for (juce::int64 i = 0; i < n; ++i)
        {
            const int bin = (int) (i * kBins / n);
            mins[(size_t) bin] = juce::jmin (mins[(size_t) bin], data[i]);
            maxs[(size_t) bin] = juce::jmax (maxs[(size_t) bin], data[i]);
        }
    }

    juce::int64 total = 0, processed = 0;
    double rate = 48000.0;
    std::vector<float> sweepMin, sweepMax, recMin, recMax;
    std::vector<bool> recClip;
    bool recording = false, hasRecording = false;
};
