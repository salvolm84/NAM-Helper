#include "ChainFidelity.h"

#include <juce_dsp/juce_dsp.h>

#include <cmath>
#include <complex>

#include "FrequencyResponse.h"

namespace fid
{
    namespace
    {
        constexpr int kFftOrder = 16;                  // 65536 points: 0.73 Hz bins at 48 kHz
        constexpr int kFftSize = 1 << kFftOrder;
        constexpr int kHop = kFftSize / 2;
        constexpr int kBins = kFftSize / 2 + 1;
        constexpr double kBandLowHz = 20.0, kBandHighHz = 20000.0;
        constexpr double kSilenceDbfs = -60.0;

        using cd = std::complex<double>;
    }

    Plan makePlan (juce::int64 sourceLength, double fs, int latencyMarginSamples, float markerAmplitude)
    {
        Plan p;
        p.sampleRate = fs;
        p.markerAmplitude = markerAmplitude;
        p.markerStart = (juce::int64) std::lround (0.05 * fs);
        p.markerLength = (int) std::lround (0.1 * fs);
        p.maxLag = juce::jmax ((int) std::lround (0.1 * fs), 2 * juce::jmax (256, latencyMarginSamples));
        p.sourceStart = p.markerStart + p.markerLength + p.maxLag + (juce::int64) std::lround (0.1 * fs);
        p.sourceLength = sourceLength;
        p.totalSamples = p.sourceStart + sourceLength + p.maxLag + (juce::int64) std::lround (0.05 * fs);
        return p;
    }

    juce::AudioBuffer<float> renderStimulus (const Plan& p, const juce::AudioBuffer<float>& source, float trimGain)
    {
        juce::AudioBuffer<float> out (1, (int) p.totalSamples);
        out.clear();

        const auto marker = fr::makeChirpMarker (p.markerLength, p.sampleRate, p.markerAmplitude);
        for (int i = 0; i < p.markerLength; ++i)
            out.setSample (0, (int) p.markerStart + i, marker[(size_t) i]);

        out.copyFrom (0, (int) p.sourceStart, source, 0, 0, (int) p.sourceLength);
        out.applyGain (0, (int) p.sourceStart, (int) p.sourceLength, trimGain);
        return out;
    }

    Result analyse (const Plan& p, const float* rec, const float* src, float trimGain, const std::atomic<bool>* cancel)
    {
        Result r;
        r.sampleRate = p.sampleRate;
        r.sourceSeconds = (double) p.sourceLength / p.sampleRate;

        auto cancelled = [cancel] { return cancel != nullptr && cancel->load(); };

        if (p.sourceLength < kFftSize * 2)
        {
            r.error = "The file is too short (needs at least " + juce::String (2.0 * kFftSize / p.sampleRate, 1) + " s).";
            return r;
        }

        // --- Alignment ----------------------------------------------------------
        const auto marker = fr::makeChirpMarker (p.markerLength, p.sampleRate, p.markerAmplitude);
        const auto est = fr::estimateDelay (rec, p.markerStart, marker, p.maxLag);
        r.delayValid = est.valid;
        r.delaySamples = est.samples;
        r.polarity = est.polarity;

        if (! est.valid)
        {
            r.error = "No signal detected on the input (check the patch and the input gain).";
            return r;
        }

        const int D = (int) std::lround (est.samples);
        const double frac = est.samples - D;
        const float* y = rec + p.sourceStart + D;
        const juce::int64 n = p.sourceLength;

        float peak = 0;
        for (juce::int64 i = 0; i < n; ++i)
        {
            const float a = std::abs (y[i]);
            peak = juce::jmax (peak, a);
            if (a >= 0.999f) ++r.clippedSamples;
        }
        r.outputPeakDbfs = juce::Decibels::gainToDecibels (peak, -200.0f);

        // --- Pass 1: Welch spectra -------------------------------------------------
        juce::dsp::FFT fft (kFftOrder);
        std::vector<float> window ((size_t) kFftSize);
        for (int i = 0; i < kFftSize; ++i)
            window[(size_t) i] = (float) (0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * i / kFftSize));

        std::vector<float> bx ((size_t) kFftSize * 2), by ((size_t) kFftSize * 2);
        std::vector<double> sxx ((size_t) kBins, 0.0), syy ((size_t) kBins, 0.0);
        std::vector<cd> sxy ((size_t) kBins, cd());

        const int numFrames = (int) ((n - kFftSize) / kHop) + 1;

        auto transform = [&] (juce::int64 start)
        {
            for (int i = 0; i < kFftSize; ++i)
            {
                bx[(size_t) i] = src[start + i] * trimGain * window[(size_t) i];
                by[(size_t) i] = y[start + i] * window[(size_t) i];
            }
            std::fill (bx.begin() + kFftSize, bx.end(), 0.0f);
            std::fill (by.begin() + kFftSize, by.end(), 0.0f);
            fft.performRealOnlyForwardTransform (bx.data(), true);
            fft.performRealOnlyForwardTransform (by.data(), true);
        };

        auto binX = [&] (int k) { return cd (bx[(size_t) (2 * k)], bx[(size_t) (2 * k + 1)]); };
        auto binY = [&] (int k) { return cd (by[(size_t) (2 * k)], by[(size_t) (2 * k + 1)]); };

        for (int f = 0; f < numFrames; ++f)
        {
            if (cancelled()) { r.error = "Cancelled"; return r; }
            transform ((juce::int64) f * kHop);
            for (int k = 0; k < kBins; ++k)
            {
                const auto X = binX (k), Y = binY (k);
                sxx[(size_t) k] += std::norm (X);
                syy[(size_t) k] += std::norm (Y);
                sxy[(size_t) k] += std::conj (X) * Y;
            }
        }

        const double binHz = p.sampleRate / kFftSize;
        const int kLo = juce::jmax (1, (int) std::ceil (kBandLowHz / binHz));
        const int kHi = juce::jmin (kBins - 1, (int) std::floor (juce::jmin (kBandHighHz, 0.45 * p.sampleRate) / binHz));

        // --- Smoothed linear model per bin (1/24 octave, prefix sums) --------------
        std::vector<double> cumXX ((size_t) kBins + 1, 0.0), cumYY ((size_t) kBins + 1, 0.0);
        std::vector<cd> cumXY ((size_t) kBins + 1, cd());
        for (int k = 0; k < kBins; ++k)
        {
            cumXX[(size_t) k + 1] = cumXX[(size_t) k] + sxx[(size_t) k];
            cumYY[(size_t) k + 1] = cumYY[(size_t) k] + syy[(size_t) k];
            cumXY[(size_t) k + 1] = cumXY[(size_t) k] + sxy[(size_t) k];
        }

        auto bandSums = [&] (int a, int b, double& xx, double& yy, cd& xy)   // inclusive bins
        {
            a = juce::jlimit (0, kBins - 1, a);
            b = juce::jlimit (a, kBins - 1, b);
            xx = cumXX[(size_t) b + 1] - cumXX[(size_t) a];
            yy = cumYY[(size_t) b + 1] - cumYY[(size_t) a];
            xy = cumXY[(size_t) b + 1] - cumXY[(size_t) a];
        };

        double maxSxx = 0;
        for (int k = kLo; k <= kHi; ++k) maxSxx = juce::jmax (maxSxx, sxx[(size_t) k]);

        std::vector<cd> H ((size_t) kBins, cd());
        for (int k = 0; k < kBins; ++k)
        {
            const int w = (int) std::floor (k * 0.0145);   // 1/24 octave; per-bin at low frequencies
            double xx, yy; cd xy;
            bandSums (k - w, k + w, xx, yy, xy);
            H[(size_t) k] = xx > maxSxx * 1e-12 ? xy / xx : cd();
        }

        // Broadband gain + fractional delay model
        cd gNum; double gDen = 0;
        for (int k = kLo; k <= kHi; ++k)
        {
            const double w = juce::MathConstants<double>::twoPi * k / kFftSize;
            gNum += sxy[(size_t) k] * std::polar (1.0, w * frac);
            gDen += sxx[(size_t) k];
        }
        const double g = gDen > 0 ? gNum.real() / gDen : 0.0;

        // --- Pass 2: per-frame residual -----------------------------------------
        double sumE = 0, sumEg = 0, sumY = 0;
        for (int f = 0; f < numFrames; ++f)
        {
            if (cancelled()) { r.error = "Cancelled"; return r; }
            const auto start = (juce::int64) f * kHop;
            transform (start);

            double e = 0, eg = 0, yp = 0, pp = 0, cross = 0, xmax = 0;
            int dominant = kLo;

            for (int k = kLo; k <= kHi; ++k)
            {
                const auto X = binX (k), Y = binY (k);
                const auto P = H[(size_t) k] * X;
                const double w = juce::MathConstants<double>::twoPi * k / kFftSize;
                const auto Pg = g * X * std::polar (1.0, -w * frac);

                e += std::norm (Y - P);
                eg += std::norm (Y - Pg);
                yp += std::norm (Y);
                pp += std::norm (P);
                cross += (Y * std::conj (P)).real();

                if (std::norm (X) > xmax) { xmax = std::norm (X); dominant = k; }
            }

            sumE += e;
            sumEg += eg;
            sumY += yp;

            double srcSq = 0, outSq = 0;
            for (int i = 0; i < kFftSize; ++i)
            {
                const double xs = src[start + i] * trimGain, ys = y[start + i];
                srcSq += xs * xs;
                outSq += ys * ys;
            }

            TimePoint t;
            t.timeSeconds = (double) (start + kFftSize / 2) / p.sampleRate;
            t.sourceDbfs = 10.0 * std::log10 (juce::jmax (1e-20, srcSq / kFftSize));
            t.outputDbfs = 10.0 * std::log10 (juce::jmax (1e-20, outSq / kFftSize));
            t.valid = t.sourceDbfs > kSilenceDbfs && pp > 0;
            t.residualDb = pp > 0 ? 10.0 * std::log10 (juce::jmax (1e-20, e / pp)) : 0.0;
            t.compressionDb = pp > 0 && cross > 0 ? 20.0 * std::log10 (cross / pp) : 0.0;
            t.dominantHz = dominant * binHz;
            r.frames.push_back (t);
        }

        r.esrLinear = sumY > 0 ? sumE / sumY : 0.0;
        r.esrGainOnly = sumY > 0 ? sumEg / sumY : 0.0;

        // --- Bands (1/12 octave, anchored on 1 kHz) ----------------------------------
        const int ppo = 12;
        const int iLo = (int) std::ceil (std::log2 (kBandLowHz / 1000.0) * ppo - 1e-9);
        const int iHi = (int) std::floor (std::log2 (kHi * binHz / 1000.0) * ppo + 1e-9);
        int lastA = -1, lastB = -1;

        for (int i = iLo; i <= iHi; ++i)
        {
            const double fc = 1000.0 * std::pow (2.0, (double) i / ppo);
            int a = (int) std::ceil (fc * std::pow (2.0, -0.5 / ppo) / binHz);
            int b = (int) std::floor (fc * std::pow (2.0, 0.5 / ppo) / binHz);
            if (b < a) { a = b = (int) std::lround (fc / binHz); }
            a = juce::jmax (a, kLo);
            b = juce::jmin (b, kHi);
            if (b < a || (a == lastA && b == lastB)) continue;
            lastA = a; lastB = b;

            double xx, yy; cd xy;
            bandSums (a, b, xx, yy, xy);

            // Per-bin coherent / non-coherent output power, summed over the band (summing
            // cross-spectra first would turn phase rotation across the band into fake incoherence).
            double coherentPower = 0, noncoherentPower = 0;
            cd hSum;
            double hWeight = 0;
            for (int k = a; k <= b; ++k)
            {
                const double sx = sxx[(size_t) k], sy = syy[(size_t) k];
                if (sx <= 0) continue;
                const double c = std::norm (sxy[(size_t) k]) / sx;
                coherentPower += c;
                noncoherentPower += juce::jmax (0.0, sy - c);
                const double w = juce::MathConstants<double>::twoPi * k / kFftSize;
                hSum += sxy[(size_t) k] * std::polar (1.0, w * frac);   // fractional delay removed before averaging
                hWeight += sx;
            }

            BandPoint bp;
            bp.frequency = 0.5 * (a + b) * binHz;
            bp.valid = xx > maxSxx * (b - a + 1) * 1e-8 && yy > 0 && coherentPower > 0;

            if (hWeight > 0 && coherentPower > 0)
            {
                const auto h = hSum / hWeight * (double) est.polarity;
                bp.absoluteGainDb = 20.0 * std::log10 (juce::jmax (1e-12, std::abs (h)));
                bp.phaseDeg = juce::radiansToDegrees (std::arg (h));
                bp.coherence = coherentPower / (coherentPower + noncoherentPower);
                bp.dnRatioDb = 10.0 * std::log10 (juce::jmax (1e-12, noncoherentPower) / coherentPower);
            }

            r.bands.push_back (bp);
        }

        // Relative magnitude and unwrapped phase
        if (! r.bands.empty())
        {
            size_t ref = 0;
            for (size_t i = 1; i < r.bands.size(); ++i)
                if (std::abs (std::log (r.bands[i].frequency / 1000.0)) < std::abs (std::log (r.bands[ref].frequency / 1000.0)))
                    ref = i;

            r.gainAt1kDb = r.bands[ref].absoluteGainDb;
            std::vector<double> ph;
            for (auto& b : r.bands)
            {
                b.magnitudeDb = b.absoluteGainDb - r.gainAt1kDb;
                ph.push_back (b.phaseDeg);
            }
            ph = fr::unwrapDegrees (ph);
            const double shift = fr::wrapDegrees (ph[ref]) - ph[ref];
            for (size_t i = 0; i < r.bands.size(); ++i)
                r.bands[i].phaseDeg = ph[i] + shift;
        }

        r.ok = true;
        return r;
    }

    juce::String toCsv (const Result& r)
    {
        juce::String csv;
        csv << "# bands\nfrequency_hz,magnitude_db,loop_gain_db,phase_deg,coherence,distortion_noise_db,valid\n";
        for (auto& b : r.bands)
            csv << juce::String (b.frequency, 2) << "," << juce::String (b.magnitudeDb, 4) << "," << juce::String (b.absoluteGainDb, 4) << ","
                << juce::String (b.phaseDeg, 3) << "," << juce::String (b.coherence, 8) << "," << juce::String (b.dnRatioDb, 2) << ","
                << (b.valid ? 1 : 0) << "\n";

        csv << "\n# frames\ntime_s,source_dbfs,output_dbfs,residual_db,compression_db,dominant_hz,valid\n";
        for (auto& t : r.frames)
            csv << juce::String (t.timeSeconds, 3) << "," << juce::String (t.sourceDbfs, 2) << "," << juce::String (t.outputDbfs, 2) << ","
                << juce::String (t.residualDb, 2) << "," << juce::String (t.compressionDb, 3) << "," << juce::String (t.dominantHz, 1) << ","
                << (t.valid ? 1 : 0) << "\n";
        return csv;
    }
}
