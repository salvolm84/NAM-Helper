#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>

/** The TONE3000 / NAM training sweep, loaded into memory as mono float. */
struct SweepData
{
    juce::File file;
    juce::AudioBuffer<float> samples;   // 1 channel
    double sampleRate = 0.0;
    int sourceChannels = 0;
    int sourceBitDepth = 0;
    float peakDbfs = -100.0f;
    juce::String note;                  // non-fatal remarks (e.g. "stereo file: using left channel")

    bool isLoaded() const noexcept { return samples.getNumSamples() > 0; }
    double getLengthSeconds() const noexcept { return sampleRate > 0 ? samples.getNumSamples() / sampleRate : 0.0; }
};

namespace audiofiles
{
    constexpr double kRequiredSampleRate = 48000.0;
    constexpr int    kCaptureBitDepth    = 24;

    /** Loads and validates a sweep file (must be 48 kHz; first channel is used). */
    juce::Result loadSweep (const juce::File& file, SweepData& out);

    /** Writes a mono 48 kHz / 24-bit PCM WAV. Overwrites an existing file. */
    juce::Result writeMonoWav (const juce::File& file, const juce::AudioBuffer<float>& buffer,
                               int numSamples, double sampleRate);

    /** "Mesa Lead Ch3" -> "Mesa Lead Ch3.wav", legal characters only. */
    juce::String makeWavFileName (const juce::String& userText);
}
