#pragma once

#include <juce_data_structures/juce_data_structures.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <optional>

#include "Core/AudioEngine.h"
#include "Core/Calibration.h"
#include "Core/MotuGainReader.h"

/** Averages the engine's 100 ms measurement windows over the last second (message thread). */
class MeasurementTracker
{
public:
    static constexpr int kWindows = 10;

    void push (const AudioEngine::WindowStats& w)
    {
        if (w.counter == lastCounter)
            return;

        lastCounter = w.counter;
        peaks[(size_t) (writeIndex++ % kWindows)] = w.peakDbfs;
        count = juce::jmin (count + 1, kWindows);
        lastRms = w.rmsDbfs;
        lastFreq = w.freqHz;
    }

    void reset() { count = 0; writeIndex = 0; }

    bool hasData() const noexcept { return count > 0; }
    int numWindows() const noexcept { return count; }

    double meanPeakDbfs() const noexcept
    {
        if (count == 0) return AudioEngine::kSilenceDb;
        double sum = 0;
        for (int i = 0; i < count; ++i) sum += peaks[(size_t) i];
        return sum / count;
    }

    double spreadDb() const noexcept
    {
        if (count == 0) return 0;
        float lo = peaks[0], hi = peaks[0];
        for (int i = 1; i < count; ++i) { lo = juce::jmin (lo, peaks[(size_t) i]); hi = juce::jmax (hi, peaks[(size_t) i]); }
        return hi - lo;
    }

    bool isStable() const noexcept     { return count == kWindows && spreadDb() < 0.1; }
    bool hasSignal() const noexcept    { return count > 0 && meanPeakDbfs() > -70.0; }
    float rmsDbfs() const noexcept     { return lastRms; }
    float frequencyHz() const noexcept { return lastFreq; }

private:
    std::array<float, kWindows> peaks {};
    int count = 0, writeIndex = 0;
    juce::uint32 lastCounter = 0xffffffff;
    float lastRms = AudioEngine::kSilenceDb, lastFreq = 0;
};

//==============================================================================
/** The locked Send Level measurement (persisted). */
struct SendCalibration
{
    bool valid = false;
    double sendDbu = 0;
    int in2GainDb = -1;
    double toneDbfs = -12;
    double measuredDbfs = 0;
    juce::Time measuredAt;
    juce::String outputChannel;

    juce::String toJson() const
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("valid", valid);
        o->setProperty ("send_dbu", sendDbu);
        o->setProperty ("in2_gain_db", in2GainDb);
        o->setProperty ("tone_dbfs", toneDbfs);
        o->setProperty ("measured_dbfs", measuredDbfs);
        o->setProperty ("measured_at", measuredAt.toISO8601 (true));
        o->setProperty ("output_channel", outputChannel);
        return juce::JSON::toString (juce::var (o), true);
    }

    static SendCalibration fromJson (const juce::String& s)
    {
        SendCalibration c;
        auto v = juce::JSON::parse (s);
        if (auto* o = v.getDynamicObject())
        {
            c.valid = (bool) o->getProperty ("valid");
            c.sendDbu = (double) o->getProperty ("send_dbu");
            c.in2GainDb = (int) o->getProperty ("in2_gain_db");
            c.toneDbfs = (double) o->getProperty ("tone_dbfs");
            c.measuredDbfs = (double) o->getProperty ("measured_dbfs");
            c.measuredAt = juce::Time::fromISO8601 (o->getProperty ("measured_at").toString());
            c.outputChannel = o->getProperty ("output_channel").toString();
        }
        return c;
    }
};

//==============================================================================
namespace settingsKeys
{
    inline constexpr const char* deviceName         = "deviceName";
    inline constexpr const char* bufferSize         = "bufferSize";
    inline constexpr const char* captureInputName   = "captureInputName";
    inline constexpr const char* calibrationInName  = "calibrationInputName";
    inline constexpr const char* sendOutputName     = "sendOutputName";
    inline constexpr const char* toneLevelDb        = "toneLevelDb";
    inline constexpr const char* sweepPath          = "sweepPath";
    inline constexpr const char* outputFolder       = "outputFolder";
    inline constexpr const char* captureName        = "captureName";
    inline constexpr const char* sendCalibration    = "sendCalibration";
}

/** Shared state handed to every page. Message thread only. */
struct AppContext
{
    AppContext (AudioEngine& e, MotuGainReader& r, juce::PropertiesFile& s) : engine (e), reader (r), settings (s) {}

    AudioEngine& engine;
    MotuGainReader& reader;
    juce::PropertiesFile& settings;

    MotuGainReader::Snapshot motu;
    MeasurementTracker trackers[2];
    float framePeak[2] { 0.0f, 0.0f };   // linear peak since the previous UI frame
    SendCalibration sendCal;

    std::function<void()> openSettings;

    int physicalInput (AudioEngine::Input which) const noexcept
    {
        return AudioEngine::physicalInputFor (which == AudioEngine::captureInput ? engine.getCaptureInputIndex()
                                                                                 : engine.getCalibrationInputIndex());
    }

    /** Live hardware gain of the physical input behind this channel (nullopt if unknown). */
    std::optional<int> gainFor (AudioEngine::Input which) const noexcept
    {
        const int g = motu.gainFor (physicalInput (which));
        return g >= 0 ? std::optional<int> (g) : std::nullopt;
    }

    std::optional<double> fullScaleDbu (AudioEngine::Input which) const noexcept
    {
        if (auto g = gainFor (which))
            return cal::fullScaleDbu (physicalInput (which), *g);
        return std::nullopt;
    }

    std::optional<double> returnLevelDbu() const noexcept   { return fullScaleDbu (AudioEngine::captureInput); }

    /** Live Send Level from the running loopback tone (nullopt if not measurable). */
    std::optional<double> liveSendLevelDbu() const noexcept
    {
        const auto& t = trackers[AudioEngine::calibrationInput];

        if (! engine.isToneOn() || t.numWindows() < 5 || ! t.hasSignal() || t.meanPeakDbfs() > -0.5)
            return std::nullopt;

        if (auto g = gainFor (AudioEngine::calibrationInput))
            return cal::sendLevelDbu (physicalInput (AudioEngine::calibrationInput), *g,
                                      t.meanPeakDbfs(), engine.getToneLevelDbfs());
        return std::nullopt;
    }

    juce::String inputName (AudioEngine::Input which) const
    {
        const int idx = which == AudioEngine::captureInput ? engine.getCaptureInputIndex() : engine.getCalibrationInputIndex();
        const auto names = engine.getInputChannelNames();
        return juce::isPositiveAndBelow (idx, names.size()) ? names[idx] : juce::String ("(none)");
    }

    juce::String sendOutputName() const
    {
        const int idx = engine.getSendOutputIndex();
        const auto names = engine.getOutputChannelNames();
        return juce::isPositiveAndBelow (idx, names.size()) ? names[idx] : juce::String ("(none)");
    }

    void saveSendCalibration()
    {
        settings.setValue (settingsKeys::sendCalibration, sendCal.toJson());
        settings.saveIfNeeded();
    }
};
