#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>
#include <optional>
#include <vector>

/*
    Stepped-sine frequency response + THD measurement (e.g. of a reamp box in
    the Line Out 8 -> box -> IN 2 loopback).

    Stimulus:  [silence][log chirp marker][silence][sine f1][sine f2]...
      - The chirp is cross-correlated with the recording to find the loop's
        latency (integer + fractional samples) and polarity.
      - Each sine segment: 5 ms raised-cosine ramp, settling time (>= latency
        margin + a few cycles), then an analysis window holding an exact
        integer number of cycles, then a ramp out. Frequencies are snapped so
        the window holds whole cycles, which makes the single-bin DFTs of the
        fundamental and its harmonics leakage-free (rectangular window).

    Per point: gain = |Y1| / A, phase = arg(Y1) relative to the generator
    (latency removed), THD = sqrt(sum |Yk|^2, k = 2..10, k*f < 0.45 fs) / |Y1|.
*/
namespace fr
{
    constexpr int kMaxHarmonic = 10;

    struct Settings
    {
        double startHz = 20.0, endHz = 20000.0;
        int pointsPerOctave = 12;
        float levelDbfs = -12.0f;
        double sampleRate = 48000.0;
        int latencyMarginSamples = 2048;   // settling headroom for the round-trip latency

        bool sameGridAs (const Settings& o) const noexcept
        {
            return std::abs (startHz - o.startHz) < 1e-6 && std::abs (endHz - o.endHz) < 1e-6
                && pointsPerOctave == o.pointsPerOctave && std::abs (sampleRate - o.sampleRate) < 0.5;
        }
    };

    struct Segment
    {
        double frequency = 0;          // exact: cycles * fs / windowLength
        juce::int64 start = 0;         // phase reference (generator phase 0)
        juce::int64 windowStart = 0;
        int windowLength = 0;
        int cycles = 0;
        juce::int64 end = 0;
    };

    struct Plan
    {
        Settings settings;
        float amplitude = 0;
        juce::int64 markerStart = 0;
        int markerLength = 0;
        int maxLag = 0;
        std::vector<Segment> segments;
        juce::int64 totalSamples = 0;

        double durationSeconds() const noexcept { return settings.sampleRate > 0 ? (double) totalSamples / settings.sampleRate : 0.0; }
    };

    /** Hann-windowed log chirp (100 Hz - 12 kHz) used as a latency / polarity marker. */
    std::vector<float> makeChirpMarker (int length, double sampleRate, float amplitude);

    struct DelayEstimate
    {
        bool valid = false;
        double samples = 0;            // integer + parabolic fraction
        int polarity = 1;
    };

    /** Cross-correlates the marker with recording[markerStart + lag], lag in [0, maxLag]. */
    DelayEstimate estimateDelay (const float* recording, juce::int64 markerStart, const std::vector<float>& marker, int maxLag);

    Plan makePlan (const Settings&);
    juce::AudioBuffer<float> renderStimulus (const Plan&);
    std::vector<float> renderMarker (const Plan&);

    struct Point
    {
        double frequency = 0;
        double levelDbfs = -200;       // fundamental peak level at the input
        double gainDb = -200;          // input fundamental / stimulus amplitude
        double rawPhaseDeg = 0;        // vs the generator, latency included
        double phaseDeg = 0;           // latency removed, wrapped to (-180, 180]
        double thdPercent = -1;        // -1: no harmonic within the band
        int numHarmonics = 0;
        std::array<double, kMaxHarmonic + 1> harmonicDbc {};   // index k = harmonic k, relative to the fundamental
        bool clipped = false;
    };

    struct Result
    {
        Settings settings;
        std::vector<Point> points;
        bool delayValid = false;
        double delaySamples = 0;
        int polarity = 1;              // -1 = inverted (from the chirp correlation)
        int clippedSamples = 0;
        float peakDbfs = -200;
        juce::Time measuredAt;

        bool isEmpty() const noexcept { return points.empty(); }
        juce::var toVar() const;
        static Result fromVar (const juce::var&);
    };

    /** Analyses a recording incrementally (samples below 'available' must be final). */
    class Analyzer
    {
    public:
        explicit Analyzer (Plan);

        void process (const float* recording, juce::int64 available);
        bool isComplete() const noexcept    { return (size_t) nextSegment >= plan.segments.size(); }
        int numAnalysed() const noexcept    { return nextSegment; }
        const Plan& getPlan() const noexcept { return plan; }

        /** Current result. With finalRefine, a residual pure delay fitted to the phase
            slope over the upper band (~5-16 kHz) is removed as well. Without a reference,
            phase is therefore shown relative to that pure delay. */
        Result result (bool finalRefine) const;

    private:
        void estimateDelay (const float* recording);
        Point analyseSegment (const Segment&, const float* recording) const;

        Plan plan;
        std::vector<float> marker;
        std::vector<Point> points;
        int nextSegment = 0;
        bool delayDone = false, delayValid = false;
        double delay = 0;
        int polarity = 1;
        int clipped = 0;
        float peak = 0;
        juce::int64 scanned = 0;
    };

    //==============================================================================
    struct DisplayPoint
    {
        double frequency = 0, magnitudeDb = 0, phaseDeg = 0, thdPercent = -1, levelDbfs = -200;
    };

    double wrapDegrees (double deg) noexcept;
    std::vector<double> unwrapDegrees (const std::vector<double>&);

    /** Magnitude relative to the point nearest 1 kHz, phase unwrapped. */
    std::vector<DisplayPoint> relativeTo1kHz (const Result&);

    /** measurement / reference (removes the interface's own response). nullopt if the grids differ. */
    std::optional<std::vector<DisplayPoint>> relativeToReference (const Result& measurement, const Result& reference,
                                                                  juce::String* note = nullptr);

    /** Frequency where the magnitude first drops 'dropDb' below the 1 kHz value, searching outward. */
    std::optional<double> cornerFrequency (const std::vector<DisplayPoint>&, bool below1k, double dropDb = 3.0);

    juce::String toCsv (const std::vector<DisplayPoint>& display, const Result& measurement);
}
