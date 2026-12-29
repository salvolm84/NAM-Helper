#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_devices/juce_audio_devices.h>

#include <atomic>

/*
    Real-time audio engine.

    - Meters two inputs (capture input = IN1, calibration input = IN2): fast peaks for
      meter ballistics plus 100 ms measurement windows (peak, RMS, frequency).
    - Plays a calibration sine on the send output (LINE OUT 8).
    - Captures: plays the sweep on the send output and records the capture input
      sample-synchronously, producing exactly as many samples as the sweep.

    The audio thread never allocates or locks. Buffers are handed over through an
    atomic state machine: the message thread only touches them while no capture runs.
*/
class AudioEngine : private juce::AudioIODeviceCallback
{
public:
    enum Input { captureInput = 0, calibrationInput = 1 };

    enum class CaptureState { idle, running, completed, aborted, deviceLost };

    /** Who started the play/record run, so each page only handles its own. */
    enum class Purpose { capture, analysis };

    struct WindowStats
    {
        juce::uint32 counter = 0;   // increments every window (100 ms)
        float peakDbfs = -120.0f;
        float rmsDbfs  = -120.0f;
        float freqHz   = 0.0f;
    };

    static constexpr double kSampleRate = 48000.0;
    static constexpr float  kClipThreshold = 0.9993f;   // ~ -0.006 dBFS
    static constexpr float  kSilenceDb = -120.0f;

    AudioEngine();
    ~AudioEngine() override;

    juce::AudioDeviceManager& getDeviceManager() noexcept { return deviceManager; }

    //==============================================================================
    // Device
    juce::StringArray getAvailableDeviceNames();
    juce::String openDevice (const juce::String& deviceName, int bufferSize);
    void closeDevice();

    bool isDeviceOpen() const;
    juce::String getDeviceName() const;
    double getSampleRate() const;
    int getBufferSize() const;
    juce::Array<int> getAvailableBufferSizes() const;
    juce::StringArray getInputChannelNames() const;
    juce::StringArray getOutputChannelNames() const;
    int getXRunCount() const;
    int getRoundTripLatencySamples() const;

    /** Channel indices on the current device (0-based, -1 = none). */
    void setChannels (int captureInputIndex, int calibrationInputIndex, int sendOutputIndex);
    int getCaptureInputIndex() const noexcept       { return channelIndex[0].load(); }
    int getCalibrationInputIndex() const noexcept   { return channelIndex[1].load(); }
    int getSendOutputIndex() const noexcept         { return channelIndex[2].load(); }

    /** Device channel 0 -> MOTU IN1, 1 -> IN2, anything else -> 0 (no hardware gain known). */
    static int physicalInputFor (int channelIndex) noexcept
    {
        return channelIndex == 0 ? 1 : channelIndex == 1 ? 2 : 0;
    }

    bool areChannelsValid() const noexcept;

    //==============================================================================
    // Meters
    float popPeak (Input) noexcept;                 // linear peak since last call
    WindowStats getWindowStats (Input) const noexcept;

    //==============================================================================
    // Calibration tone
    bool startTone (float peakDbfs, float frequencyHz = 1000.0f);
    void setToneLevel (float peakDbfs) noexcept;
    void stopTone() noexcept;
    bool isToneOn() const noexcept                  { return toneOn.load(); }
    float getToneLevelDbfs() const noexcept         { return toneLevelDb.load(); }

    //==============================================================================
    // Capture
    /** Plays 'stimulus' on the send output and records 'recordFrom' sample-synchronously,
        producing exactly stimulus-length samples. */
    juce::Result startCapture (const juce::AudioBuffer<float>& stimulus,
                               Input recordFrom = captureInput,
                               Purpose purpose = Purpose::capture);
    void abortCapture();
    void acknowledgeCapture();                      // completed/aborted -> idle

    CaptureState getCaptureState() const noexcept   { return (CaptureState) captureState.load (std::memory_order_acquire); }
    Purpose getCapturePurpose() const noexcept      { return (Purpose) capturePurpose.load(); }
    bool isRunning (Purpose p) const noexcept       { return getCaptureState() == CaptureState::running && getCapturePurpose() == p; }
    /** Samples recorded so far. Recording samples below this position are final and may be
        read from the message thread while the capture runs (acquire/release on the position). */
    juce::int64 getCapturePosition() const noexcept { return capturePos.load (std::memory_order_acquire); }
    juce::int64 getCaptureLength() const noexcept   { return captureLength.load(); }
    int getCaptureClipCount() const noexcept        { return captureClips.load(); }
    float getCapturePeak() const noexcept           { return capturePeak.load(); }

    /** Valid only when the capture state is 'completed'. Exactly sweep-length samples. */
    const juce::AudioBuffer<float>& getRecording() const noexcept { return recording; }

private:
    friend class AudioEngineTest;

    void armCapture (const juce::AudioBuffer<float>& stimulus, Input recordFrom = captureInput,
                     Purpose purpose = Purpose::capture);
    void audioDeviceIOCallbackWithContext (const float* const* inputChannelData, int numInputChannels,
                                           float* const* outputChannelData, int numOutputChannels,
                                           int numSamples, const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceStopped() override;

    void updateChannelPositions (juce::AudioIODevice*);
    void meterInput (int which, const float* data, int numSamples) noexcept;

    juce::AudioDeviceManager deviceManager;

    // Channel selection (device indices) and their positions in the compacted
    // callback arrays (JUCE only passes active channels).
    std::atomic<int> channelIndex[3] { { 0 }, { 1 }, { 7 } };
    std::atomic<int> inputPos[2] { { -1 }, { -1 } };
    std::atomic<int> outputPos { -1 };
    std::atomic<double> currentSampleRate { kSampleRate };

    // Meters --------------------------------------------------------------------
    struct WindowAccumulator
    {
        float peak = 0.0f;
        double sumSquares = 0.0;
        int count = 0;
        int crossings = 0;
        bool positive = false;
    };

    struct PublishedWindow
    {
        std::atomic<juce::uint32> sequence { 0 };
        std::atomic<float> peakDb { kSilenceDb }, rmsDb { kSilenceDb }, freqHz { 0.0f };
    };

    WindowAccumulator accumulators[2];
    PublishedWindow published[2];
    std::atomic<float> fastPeak[2] { { 0.0f }, { 0.0f } };
    int windowLength = 4800;

    // Tone ------------------------------------------------------------------------
    std::atomic<bool> toneOn { false };
    std::atomic<float> toneLevelDb { -12.0f };
    std::atomic<float> toneFrequency { 1000.0f };
    double tonePhase = 0.0;
    float toneCurrentAmp = 0.0f;

    // Capture ---------------------------------------------------------------------
    juce::AudioBuffer<float> sweepBuffer, recording;
    std::atomic<int> captureState { (int) CaptureState::idle };
    std::atomic<int> captureInputSel { (int) captureInput };
    std::atomic<int> capturePurpose { (int) Purpose::capture };
    std::atomic<bool> abortRequested { false };
    std::atomic<juce::int64> capturePos { 0 }, captureLength { 0 };
    std::atomic<int> captureClips { 0 };
    std::atomic<float> capturePeak { 0.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AudioEngine)
};
