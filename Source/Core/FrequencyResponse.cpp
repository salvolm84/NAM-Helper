#include "FrequencyResponse.h"

#include <cmath>

namespace fr
{
    namespace
    {
        constexpr double kTwoPi = juce::MathConstants<double>::twoPi;
        constexpr double kRampSeconds = 0.005;
        constexpr double kMinWindowSeconds = 0.1;
        constexpr int kMinCycles = 10;
        constexpr double kMarkerSeconds = 0.1;
        constexpr double kMarkerLowHz = 100.0, kMarkerHighHz = 12000.0;

        double rampGain (juce::int64 i, juce::int64 length, int ramp)
        {
            if (i < ramp)          return 0.5 - 0.5 * std::cos (juce::MathConstants<double>::pi * (double) i / ramp);
            if (i >= length - ramp) return 0.5 - 0.5 * std::cos (juce::MathConstants<double>::pi * (double) (length - 1 - i) / ramp);
            return 1.0;
        }

        /** Amplitude and phase (vs sin(theta * m)) of y over the window, m = n - start. */
        void correlate (const float* y, const Segment& s, double theta, double& amp, double& phaseRad)
        {
            double a = 0, b = 0;
            const juce::int64 m0 = s.windowStart - s.start;

            for (int i = 0; i < s.windowLength; ++i)
            {
                const double ph = theta * (double) (m0 + i);
                const double v = y[s.windowStart + i];
                a += v * std::sin (ph);
                b += v * std::cos (ph);
            }

            a *= 2.0 / s.windowLength;
            b *= 2.0 / s.windowLength;
            amp = std::hypot (a, b);
            phaseRad = std::atan2 (b, a);
        }

        double nearest1kIndex (const std::vector<DisplayPoint>& d)
        {
            size_t best = 0;
            for (size_t i = 1; i < d.size(); ++i)
                if (std::abs (std::log (d[i].frequency / 1000.0)) < std::abs (std::log (d[best].frequency / 1000.0)))
                    best = i;
            return (double) best;
        }

        void unwrapDisplay (std::vector<DisplayPoint>& d)
        {
            if (d.empty()) return;

            std::vector<double> ph;
            for (auto& p : d) ph.push_back (p.phaseDeg);
            ph = unwrapDegrees (ph);

            // Shift by whole turns so the 1 kHz phase sits in (-180, 180].
            const auto ref = (size_t) nearest1kIndex (d);
            const double shift = wrapDegrees (ph[ref]) - ph[ref];
            for (size_t i = 0; i < d.size(); ++i)
                d[i].phaseDeg = ph[i] + shift;
        }
    }

    double wrapDegrees (double deg) noexcept
    {
        deg = std::fmod (deg, 360.0);
        if (deg <= -180.0) deg += 360.0;
        if (deg > 180.0)   deg -= 360.0;
        return deg;
    }

    std::vector<double> unwrapDegrees (const std::vector<double>& in)
    {
        std::vector<double> out (in);
        for (size_t i = 1; i < out.size(); ++i)
        {
            double d = out[i] - out[i - 1];
            while (d > 180.0)   { out[i] -= 360.0; d -= 360.0; }
            while (d <= -180.0) { out[i] += 360.0; d += 360.0; }
        }
        return out;
    }

    //==============================================================================
    Plan makePlan (const Settings& s)
    {
        Plan plan;
        plan.settings = s;
        plan.amplitude = juce::Decibels::decibelsToGain (juce::jlimit (-60.0f, -1.0f, s.levelDbfs));

        const double fs = s.sampleRate;
        const int ramp = (int) std::lround (kRampSeconds * fs);
        const int margin = juce::jmax (256, s.latencyMarginSamples);

        plan.markerStart = (juce::int64) std::lround (0.05 * fs);
        plan.markerLength = (int) std::lround (kMarkerSeconds * fs);
        plan.maxLag = juce::jmax ((int) std::lround (0.1 * fs), 2 * margin);

        juce::int64 pos = plan.markerStart + plan.markerLength + plan.maxLag + (juce::int64) std::lround (0.05 * fs);

        // Log grid anchored on 1 kHz.
        const int ppo = juce::jmax (1, s.pointsPerOctave);
        const int kLow = (int) std::ceil (std::log2 (s.startHz / 1000.0) * ppo - 1e-9);
        const int kHigh = (int) std::floor (std::log2 (juce::jmin (s.endHz, 0.45 * fs) / 1000.0) * ppo + 1e-9);

        double lastF = 0;

        for (int k = kLow; k <= kHigh; ++k)
        {
            const double target = 1000.0 * std::pow (2.0, (double) k / ppo);
            const int cycles = juce::jmax (kMinCycles, (int) std::ceil (target * kMinWindowSeconds));
            const int window = (int) std::lround (cycles * fs / target);
            const double f = cycles * fs / window;

            if (f <= lastF * 1.0001)
                continue;

            Segment seg;
            seg.frequency = f;
            seg.cycles = cycles;
            seg.windowLength = window;
            seg.start = pos;

            const int settle = juce::jmax ((int) std::lround (0.05 * fs), (int) std::lround (3.0 * fs / f)) + margin;
            seg.windowStart = pos + ramp + settle;
            seg.end = seg.windowStart + window + ramp;

            plan.segments.push_back (seg);
            pos = seg.end;
            lastF = f;
        }

        plan.totalSamples = pos + (juce::int64) std::lround (0.05 * fs);
        return plan;
    }

    std::vector<float> makeChirpMarker (int length, double fs, float amplitude)
    {
        std::vector<float> m ((size_t) juce::jmax (2, length));
        const double T = (double) m.size() / fs;
        const double k = std::log (kMarkerHighHz / kMarkerLowHz);

        for (size_t i = 0; i < m.size(); ++i)
        {
            const double t = (double) i / fs;
            const double phase = kTwoPi * kMarkerLowHz * T / k * (std::exp (t / T * k) - 1.0);
            const double win = 0.5 - 0.5 * std::cos (kTwoPi * (double) i / (double) (m.size() - 1));
            m[i] = (float) (amplitude * win * std::sin (phase));
        }
        return m;
    }

    std::vector<float> renderMarker (const Plan& plan)
    {
        return makeChirpMarker (plan.markerLength, plan.settings.sampleRate, plan.amplitude);
    }

    DelayEstimate estimateDelay (const float* y, juce::int64 markerStart, const std::vector<float>& marker, int maxLag)
    {
        DelayEstimate est;
        const int L = (int) marker.size();
        std::vector<double> corr ((size_t) maxLag + 1);
        double energy = 0;
        for (auto v : marker) energy += (double) v * v;

        size_t best = 0;
        for (int lag = 0; lag <= maxLag; ++lag)
        {
            double cc = 0;
            const float* r = y + markerStart + lag;
            for (int i = 0; i < L; ++i)
                cc += (double) marker[(size_t) i] * r[i];
            corr[(size_t) lag] = cc;
            if (std::abs (cc) > std::abs (corr[best]))
                best = (size_t) lag;
        }

        // Normalised peak: ~1 for an un-attenuated copy. Reject if there is essentially no signal.
        const double norm = energy > 0 ? std::abs (corr[best]) / energy : 0.0;
        est.valid = norm > 1.0e-3;
        est.polarity = corr[best] < 0 ? -1 : 1;

        double frac = 0;
        if (best > 0 && best < (size_t) maxLag)
        {
            const double a = std::abs (corr[best - 1]), b = std::abs (corr[best]), cc = std::abs (corr[best + 1]);
            const double den = a - 2.0 * b + cc;
            if (std::abs (den) > 1e-30)
                frac = juce::jlimit (-0.5, 0.5, 0.5 * (a - cc) / den);
        }

        est.samples = (double) best + frac;
        return est;
    }

    juce::AudioBuffer<float> renderStimulus (const Plan& plan)
    {
        juce::AudioBuffer<float> out (1, (int) plan.totalSamples);
        out.clear();
        float* d = out.getWritePointer (0);

        const auto marker = renderMarker (plan);
        for (int i = 0; i < plan.markerLength; ++i)
            d[plan.markerStart + i] = marker[(size_t) i];

        const int ramp = (int) std::lround (kRampSeconds * plan.settings.sampleRate);

        for (auto& s : plan.segments)
        {
            const double theta = kTwoPi * s.frequency / plan.settings.sampleRate;
            const auto length = s.end - s.start;

            for (juce::int64 m = 0; m < length; ++m)
                d[s.start + m] = (float) (plan.amplitude * rampGain (m, length, ramp) * std::sin (theta * (double) m));
        }

        return out;
    }

    //==============================================================================
    Analyzer::Analyzer (Plan p) : plan (std::move (p)), marker (renderMarker (plan)) {}

    void Analyzer::estimateDelay (const float* y)
    {
        const auto est = fr::estimateDelay (y, plan.markerStart, marker, plan.maxLag);
        delayValid = est.valid;
        delay = est.samples;
        polarity = est.polarity;
        delayDone = true;
    }

    Point Analyzer::analyseSegment (const Segment& s, const float* y) const
    {
        Point p;
        p.frequency = s.frequency;

        const double fs = plan.settings.sampleRate;
        const double theta = kTwoPi * s.frequency / fs;
        double amp = 0, ph = 0;
        correlate (y, s, theta, amp, ph);

        p.levelDbfs = juce::Decibels::gainToDecibels ((float) amp, -200.0f);
        p.gainDb = 20.0 * std::log10 (juce::jmax (1.0e-12, amp / plan.amplitude));
        p.rawPhaseDeg = juce::radiansToDegrees (ph);

        double harmonicPower = 0;
        for (int k = 2; k <= kMaxHarmonic && k * s.frequency < 0.45 * fs; ++k)
        {
            double hAmp = 0, hPh = 0;
            correlate (y, s, theta * k, hAmp, hPh);
            harmonicPower += hAmp * hAmp;
            p.harmonicDbc[(size_t) k] = 20.0 * std::log10 (juce::jmax (1.0e-12, hAmp / juce::jmax (1.0e-12, amp)));
            p.numHarmonics = k - 1;
        }

        if (p.numHarmonics > 0 && amp > 0)
            p.thdPercent = 100.0 * std::sqrt (harmonicPower) / amp;

        for (int i = 0; i < s.windowLength; ++i)
            if (std::abs (y[s.windowStart + i]) >= 0.999f)
            {
                p.clipped = true;
                break;
            }

        return p;
    }

    void Analyzer::process (const float* y, juce::int64 available)
    {
        if (y == nullptr)
            return;

        available = juce::jmin (available, plan.totalSamples);

        for (; scanned < available; ++scanned)
        {
            const float a = std::abs (y[scanned]);
            peak = juce::jmax (peak, a);
            if (a >= 0.999f) ++clipped;
        }

        if (! delayDone && available >= plan.markerStart + plan.markerLength + plan.maxLag)
            estimateDelay (y);

        while ((size_t) nextSegment < plan.segments.size())
        {
            const auto& s = plan.segments[(size_t) nextSegment];
            if (s.windowStart + s.windowLength > available)
                break;

            points.push_back (analyseSegment (s, y));
            ++nextSegment;
        }
    }

    Result Analyzer::result (bool finalRefine) const
    {
        Result r;
        r.settings = plan.settings;
        r.points = points;
        r.delayValid = delayValid;
        r.delaySamples = delay;
        r.polarity = polarity;
        r.clippedSamples = clipped;
        r.peakDbfs = juce::Decibels::gainToDecibels (peak, -200.0f);
        r.measuredAt = juce::Time::getCurrentTime();

        const double fs = plan.settings.sampleRate;
        auto compensate = [&r, fs]
        {
            for (auto& p : r.points)
                p.phaseDeg = wrapDegrees (p.rawPhaseDeg + 360.0 * p.frequency * (r.delayValid ? r.delaySamples : 0.0) / fs);
        };
        compensate();

        if (finalRefine && r.delayValid && ! r.points.empty())
        {
            // Residual pure delay from the phase slope over the upper band. A pure delay is
            // linear in f, while low-frequency roll-off phase decays as 1/f and is negligible
            // up here, so this does not eat the box's LF phase.
            double fMax = 0;
            for (auto& p : r.points) fMax = juce::jmax (fMax, p.frequency);
            const double bandLo = juce::jmax (2000.0, 0.25 * fMax), bandHi = juce::jmin (16000.0, fMax);

            std::vector<double> f, ph;
            for (auto& p : r.points)
                if (p.frequency >= bandLo && p.frequency <= bandHi)
                {
                    f.push_back (p.frequency);
                    ph.push_back (p.phaseDeg);
                }

            if (f.size() >= 3)
            {
                ph = unwrapDegrees (ph);
                double fm = 0, pm = 0;
                for (size_t i = 0; i < f.size(); ++i) { fm += f[i]; pm += ph[i]; }
                fm /= (double) f.size();
                pm /= (double) f.size();

                double num = 0, den = 0;
                for (size_t i = 0; i < f.size(); ++i)
                {
                    num += (f[i] - fm) * (ph[i] - pm);
                    den += (f[i] - fm) * (f[i] - fm);
                }

                if (den > 0)
                {
                    const double slopeDegPerHz = num / den;
                    const double residual = -slopeDegPerHz * fs / 360.0;
                    if (std::abs (residual) < 4.0)
                    {
                        r.delaySamples += residual;
                        compensate();
                    }
                }
            }
        }

        return r;
    }

    //==============================================================================
    juce::var Result::toVar() const
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("start_hz", settings.startHz);
        o->setProperty ("end_hz", settings.endHz);
        o->setProperty ("points_per_octave", settings.pointsPerOctave);
        o->setProperty ("level_dbfs", settings.levelDbfs);
        o->setProperty ("sample_rate", settings.sampleRate);
        o->setProperty ("delay_valid", delayValid);
        o->setProperty ("delay_samples", delaySamples);
        o->setProperty ("polarity", polarity);
        o->setProperty ("clipped_samples", clippedSamples);
        o->setProperty ("peak_dbfs", peakDbfs);
        o->setProperty ("measured_at", measuredAt.toISO8601 (true));

        juce::Array<juce::var> arr;
        for (auto& p : points)
        {
            auto* q = new juce::DynamicObject();
            q->setProperty ("f", p.frequency);
            q->setProperty ("level", p.levelDbfs);
            q->setProperty ("gain", p.gainDb);
            q->setProperty ("raw_phase", p.rawPhaseDeg);
            q->setProperty ("thd", p.thdPercent);
            q->setProperty ("nh", p.numHarmonics);
            q->setProperty ("clip", p.clipped);
            juce::Array<juce::var> h;
            for (int k = 2; k <= kMaxHarmonic; ++k) h.add (p.harmonicDbc[(size_t) k]);
            q->setProperty ("h", h);
            arr.add (juce::var (q));
        }
        o->setProperty ("points", arr);
        return juce::var (o);
    }

    Result Result::fromVar (const juce::var& v)
    {
        Result r;
        auto* o = v.getDynamicObject();
        if (o == nullptr)
            return r;

        r.settings.startHz = o->getProperty ("start_hz");
        r.settings.endHz = o->getProperty ("end_hz");
        r.settings.pointsPerOctave = o->getProperty ("points_per_octave");
        r.settings.levelDbfs = (float) (double) o->getProperty ("level_dbfs");
        r.settings.sampleRate = o->getProperty ("sample_rate");
        r.delayValid = o->getProperty ("delay_valid");
        r.delaySamples = o->getProperty ("delay_samples");
        r.polarity = o->getProperty ("polarity");
        r.clippedSamples = o->getProperty ("clipped_samples");
        r.peakDbfs = (float) (double) o->getProperty ("peak_dbfs");
        r.measuredAt = juce::Time::fromISO8601 (o->getProperty ("measured_at").toString());

        if (auto* arr = o->getProperty ("points").getArray())
            for (auto& item : *arr)
                if (auto* q = item.getDynamicObject())
                {
                    Point p;
                    p.frequency = q->getProperty ("f");
                    p.levelDbfs = q->getProperty ("level");
                    p.gainDb = q->getProperty ("gain");
                    p.rawPhaseDeg = q->getProperty ("raw_phase");
                    p.thdPercent = q->getProperty ("thd");
                    p.numHarmonics = q->getProperty ("nh");
                    p.clipped = q->getProperty ("clip");
                    if (auto* h = q->getProperty ("h").getArray())
                        for (int k = 2; k <= kMaxHarmonic && k - 2 < h->size(); ++k)
                            p.harmonicDbc[(size_t) k] = (*h)[k - 2];
                    p.phaseDeg = wrapDegrees (p.rawPhaseDeg + 360.0 * p.frequency * (r.delayValid ? r.delaySamples : 0.0) / r.settings.sampleRate);
                    r.points.push_back (p);
                }

        return r;
    }

    //==============================================================================
    std::vector<DisplayPoint> relativeTo1kHz (const Result& r)
    {
        std::vector<DisplayPoint> d;
        for (auto& p : r.points)
            d.push_back ({ p.frequency, p.gainDb, p.phaseDeg, p.thdPercent, p.levelDbfs });

        if (d.empty())
            return d;

        const double ref = d[(size_t) nearest1kIndex (d)].magnitudeDb;
        for (auto& p : d)
            p.magnitudeDb -= ref;

        unwrapDisplay (d);
        return d;
    }

    std::optional<std::vector<DisplayPoint>> relativeToReference (const Result& m, const Result& ref, juce::String* note)
    {
        if (m.points.size() != ref.points.size() || m.points.empty() || ! m.settings.sameGridAs (ref.settings))
            return std::nullopt;

        for (size_t i = 0; i < m.points.size(); ++i)
            if (std::abs (m.points[i].frequency - ref.points[i].frequency) > 1e-6 * m.points[i].frequency)
                return std::nullopt;

        // Raw phases cancel the interface latency exactly if it did not change between runs.
        const bool sameLatency = m.delayValid && ref.delayValid && std::abs (m.delaySamples - ref.delaySamples) < 1.5;
        if (note != nullptr)
            *note = sameLatency ? juce::String() : juce::String ("Latency differs from the reference run: phase uses delay-compensated values.");

        std::vector<DisplayPoint> d;
        for (size_t i = 0; i < m.points.size(); ++i)
        {
            const auto& a = m.points[i];
            const auto& b = ref.points[i];
            const double ph = sameLatency ? wrapDegrees (a.rawPhaseDeg - b.rawPhaseDeg) : wrapDegrees (a.phaseDeg - b.phaseDeg);
            // Gains are already normalised to each run's stimulus amplitude.
            d.push_back ({ a.frequency, a.gainDb - b.gainDb, ph, a.thdPercent, a.levelDbfs });
        }

        unwrapDisplay (d);
        return d;
    }

    std::optional<double> cornerFrequency (const std::vector<DisplayPoint>& d, bool below1k, double dropDb)
    {
        if (d.size() < 2)
            return std::nullopt;

        const auto refIdx = (int) nearest1kIndex (d);
        const double refMag = d[(size_t) refIdx].magnitudeDb;
        const int step = below1k ? -1 : 1;

        for (int i = refIdx; i + step >= 0 && i + step < (int) d.size(); i += step)
        {
            const auto& a = d[(size_t) i];
            const auto& b = d[(size_t) (i + step)];
            const double ta = a.magnitudeDb - refMag + dropDb;
            const double tb = b.magnitudeDb - refMag + dropDb;

            if (ta >= 0 && tb < 0)
            {
                const double t = ta / (ta - tb);
                return std::exp (std::log (a.frequency) + t * (std::log (b.frequency) - std::log (a.frequency)));
            }
        }

        return std::nullopt;
    }

    juce::String toCsv (const std::vector<DisplayPoint>& d, const Result& m)
    {
        juce::String csv;
        csv << "frequency_hz,magnitude_db,phase_deg,thd_percent,level_dbfs";
        for (int k = 2; k <= kMaxHarmonic; ++k) csv << ",h" << k << "_dbc";
        csv << "\n";

        for (size_t i = 0; i < d.size(); ++i)
        {
            const auto& p = d[i];
            csv << juce::String (p.frequency, 3) << "," << juce::String (p.magnitudeDb, 4) << "," << juce::String (p.phaseDeg, 3) << ","
                << (p.thdPercent >= 0 ? juce::String (p.thdPercent, 6) : juce::String()) << "," << juce::String (p.levelDbfs, 3);

            const Point* src = i < m.points.size() ? &m.points[i] : nullptr;
            for (int k = 2; k <= kMaxHarmonic; ++k)
            {
                csv << ",";
                if (src != nullptr && k - 1 <= src->numHarmonics)
                    csv << juce::String (src->harmonicDbc[(size_t) k], 2);
            }
            csv << "\n";
        }
        return csv;
    }
}
