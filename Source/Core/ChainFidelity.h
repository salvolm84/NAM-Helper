#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <atomic>
#include <vector>

/*
    Reamp-chain fidelity from arbitrary program material (e.g. the NAM / TONE3000 sweep):

        stimulus = [silence][chirp marker][gap][source file][tail]

    The recording is aligned to the source with the marker (integer delay; the
    fractional remainder is carried in the linear model), then analysed with
    Welch spectra (16384-point Hann frames, 50 % overlap):

      - Linear transfer H(f) = Sxy / Sxx, band-smoothed (1/24 octave).
      - Coherence g2(f) = |Sxy|^2 / (Sxx Syy). Distortion + noise per frequency:
            D+N(f) = 10 log10 ((1 - g2) / g2)   [dB re. the coherent output]
      - Per frame: residual E = Y - H X, ratio |E|^2 / |H X|^2 (distortion + noise
        over time) and gain |Y.(HX)*| / |HX|^2 (compression).
      - ESR (NAM style, sum |error|^2 / sum |y|^2), with the linear response removed
        and with only a broadband gain (and the fractional delay) removed.
*/
namespace fid
{
    struct Plan
    {
        double sampleRate = 48000.0;
        float markerAmplitude = 0.25f;
        juce::int64 markerStart = 0;
        int markerLength = 0;
        int maxLag = 0;
        juce::int64 sourceStart = 0;
        juce::int64 sourceLength = 0;
        juce::int64 totalSamples = 0;

        double durationSeconds() const noexcept { return (double) totalSamples / sampleRate; }
    };

    Plan makePlan (juce::int64 sourceLength, double sampleRate, int latencyMarginSamples, float markerAmplitude);
    juce::AudioBuffer<float> renderStimulus (const Plan&, const juce::AudioBuffer<float>& source, float trimGain);

    struct BandPoint
    {
        double frequency = 0;
        double magnitudeDb = 0;        // re. the band nearest 1 kHz
        double absoluteGainDb = 0;     // loop gain (output / source)
        double phaseDeg = 0;           // fractional delay and polarity removed
        double coherence = 0;
        double dnRatioDb = 0;          // distortion + noise re. the coherent output
        bool valid = false;            // false: too little source energy in this band
    };

    struct TimePoint
    {
        double timeSeconds = 0;        // frame centre, in source time
        double sourceDbfs = -200;      // RMS level of the source frame
        double outputDbfs = -200;      // RMS level of the recorded frame
        double residualDb = 0;         // |E|^2 / |HX|^2
        double compressionDb = 0;      // gain deviation vs the linear model
        double dominantHz = 0;         // strongest source frequency in the frame
        bool valid = false;            // false: source (nearly) silent
    };

    struct Result
    {
        bool ok = false;
        juce::String error;

        bool delayValid = false;
        double delaySamples = 0;
        int polarity = 1;

        std::vector<BandPoint> bands;
        std::vector<TimePoint> frames;

        double esrLinear = 0;          // error after removing H
        double esrGainOnly = 0;        // error after removing a broadband gain + fractional delay
        double gainAt1kDb = 0;
        int clippedSamples = 0;
        float outputPeakDbfs = -200;
        double sourceSeconds = 0;
        double sampleRate = 48000.0;
    };

    /** Analyses the recording (stimulus-aligned, at least plan.totalSamples long) against the source. */
    Result analyse (const Plan&, const float* recording, const float* source, float trimGain,
                    const std::atomic<bool>* cancel = nullptr);

    juce::String toCsv (const Result&);
}
