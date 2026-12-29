#include "AudioEngine.h"

#include <cmath>

namespace
{
    constexpr float kZeroCrossHysteresis = 0.001f;   // -60 dBFS
    constexpr double kWindowSeconds = 0.1;
    constexpr double kToneRampSeconds = 0.02;

    void storeMax (std::atomic<float>& target, float value) noexcept
    {
        auto current = target.load (std::memory_order_relaxed);
        while (value > current && ! target.compare_exchange_weak (current, value, std::memory_order_relaxed))
        {}
    }

    int positionInMask (const juce::BigInteger& mask, int index) noexcept
    {
        if (index < 0 || ! mask[index])
            return -1;

        int pos = 0;
        for (int i = 0; i < index; ++i)
            if (mask[i])
                ++pos;

        return pos;
    }
}

AudioEngine::AudioEngine()
{
    deviceManager.initialise (0, 0, nullptr, false);
    deviceManager.setCurrentAudioDeviceType ("CoreAudio", true);
    deviceManager.addAudioCallback (this);
}

AudioEngine::~AudioEngine()
{
    deviceManager.removeAudioCallback (this);
    deviceManager.closeAudioDevice();
}

//==============================================================================
juce::StringArray AudioEngine::getAvailableDeviceNames()
{
    juce::StringArray result;

    if (auto* type = deviceManager.getCurrentDeviceTypeObject())
    {
        type->scanForDevices();
        const auto inputs = type->getDeviceNames (true);

        for (auto& name : type->getDeviceNames (false))
            if (inputs.contains (name))
                result.add (name);
    }

    return result;
}

juce::String AudioEngine::openDevice (const juce::String& deviceName, int bufferSize)
{
    if (getCaptureState() == CaptureState::running)
        return "Cannot change the audio device while a capture is running.";

    stopTone();

    auto setup = deviceManager.getAudioDeviceSetup();
    setup.inputDeviceName = deviceName;
    setup.outputDeviceName = deviceName;
    setup.sampleRate = kSampleRate;
    setup.bufferSize = bufferSize;
    setup.useDefaultInputChannels = false;
    setup.useDefaultOutputChannels = false;
    setup.inputChannels.clear();
    setup.outputChannels.clear();
    setup.inputChannels.setRange (0, 2, true);
    setup.outputChannels.setRange (0, 2, true);

    auto error = deviceManager.setAudioDeviceSetup (setup, true);

    if (error.isNotEmpty())
        return error;

    auto* device = deviceManager.getCurrentAudioDevice();

    if (device == nullptr)
        return "Could not open " + deviceName;

    // Re-open with every channel active so indices map 1:1 to device channels.
    setup = deviceManager.getAudioDeviceSetup();
    setup.inputChannels.clear();
    setup.outputChannels.clear();
    setup.inputChannels.setRange (0, device->getInputChannelNames().size(), true);
    setup.outputChannels.setRange (0, device->getOutputChannelNames().size(), true);

    error = deviceManager.setAudioDeviceSetup (setup, true);

    if (error.isNotEmpty())
        return error;

    device = deviceManager.getCurrentAudioDevice();

    if (device == nullptr)
        return "Could not open " + deviceName;

    if (std::abs (device->getCurrentSampleRate() - kSampleRate) > 0.5)
        return deviceName + " is running at " + juce::String (device->getCurrentSampleRate() / 1000.0, 1)
               + " kHz and could not be switched to 48 kHz. Set 48 kHz in CueMix 5 / Audio MIDI Setup.";

    updateChannelPositions (device);
    return {};
}

void AudioEngine::closeDevice()
{
    deviceManager.closeAudioDevice();
}

bool AudioEngine::isDeviceOpen() const
{
    auto* d = deviceManager.getCurrentAudioDevice();
    return d != nullptr && d->isOpen() && d->isPlaying();
}

juce::String AudioEngine::getDeviceName() const
{
    auto* d = deviceManager.getCurrentAudioDevice();
    return d != nullptr ? d->getName() : juce::String();
}

double AudioEngine::getSampleRate() const
{
    auto* d = deviceManager.getCurrentAudioDevice();
    return d != nullptr ? d->getCurrentSampleRate() : 0.0;
}

int AudioEngine::getBufferSize() const
{
    auto* d = deviceManager.getCurrentAudioDevice();
    return d != nullptr ? d->getCurrentBufferSizeSamples() : 0;
}

juce::Array<int> AudioEngine::getAvailableBufferSizes() const
{
    auto* d = deviceManager.getCurrentAudioDevice();
    return d != nullptr ? d->getAvailableBufferSizes() : juce::Array<int>();
}

juce::StringArray AudioEngine::getInputChannelNames() const
{
    auto* d = deviceManager.getCurrentAudioDevice();
    return d != nullptr ? d->getInputChannelNames() : juce::StringArray();
}

juce::StringArray AudioEngine::getOutputChannelNames() const
{
    auto* d = deviceManager.getCurrentAudioDevice();
    return d != nullptr ? d->getOutputChannelNames() : juce::StringArray();
}

int AudioEngine::getXRunCount() const
{
    auto* d = deviceManager.getCurrentAudioDevice();
    return d != nullptr ? d->getXRunCount() : -1;
}

int AudioEngine::getRoundTripLatencySamples() const
{
    auto* d = deviceManager.getCurrentAudioDevice();
    return d != nullptr ? d->getInputLatencyInSamples() + d->getOutputLatencyInSamples() : 0;
}

void AudioEngine::setChannels (int captureIdx, int calibrationIdx, int sendIdx)
{
    channelIndex[0].store (captureIdx);
    channelIndex[1].store (calibrationIdx);
    channelIndex[2].store (sendIdx);
    updateChannelPositions (deviceManager.getCurrentAudioDevice());
}

bool AudioEngine::areChannelsValid() const noexcept
{
    return inputPos[0].load() >= 0 && inputPos[1].load() >= 0 && outputPos.load() >= 0;
}

void AudioEngine::updateChannelPositions (juce::AudioIODevice* device)
{
    if (device == nullptr)
    {
        inputPos[0].store (-1);
        inputPos[1].store (-1);
        outputPos.store (-1);
        return;
    }

    const auto ins = device->getActiveInputChannels();
    const auto outs = device->getActiveOutputChannels();

    inputPos[0].store (positionInMask (ins, channelIndex[0].load()));
    inputPos[1].store (positionInMask (ins, channelIndex[1].load()));
    outputPos.store (positionInMask (outs, channelIndex[2].load()));
}

//==============================================================================
float AudioEngine::popPeak (Input which) noexcept
{
    return fastPeak[which].exchange (0.0f);
}

AudioEngine::WindowStats AudioEngine::getWindowStats (Input which) const noexcept
{
    const auto& pw = published[which];

    for (int attempt = 0; attempt < 16; ++attempt)
    {
        const auto s1 = pw.sequence.load (std::memory_order_acquire);

        if (s1 & 1u)
            continue;

        WindowStats stats;
        stats.peakDbfs = pw.peakDb.load (std::memory_order_relaxed);
        stats.rmsDbfs  = pw.rmsDb.load (std::memory_order_relaxed);
        stats.freqHz   = pw.freqHz.load (std::memory_order_relaxed);
        std::atomic_thread_fence (std::memory_order_acquire);

        if (pw.sequence.load (std::memory_order_relaxed) == s1)
        {
            stats.counter = s1 / 2;
            return stats;
        }
    }

    return {};
}

//==============================================================================
bool AudioEngine::startTone (float peakDbfs, float frequencyHz)
{
    if (getCaptureState() == CaptureState::running)
        return false;

    toneLevelDb.store (juce::jlimit (-60.0f, 0.0f, peakDbfs));
    toneFrequency.store (frequencyHz);
    toneOn.store (true);
    return true;
}

void AudioEngine::setToneLevel (float peakDbfs) noexcept
{
    toneLevelDb.store (juce::jlimit (-60.0f, 0.0f, peakDbfs));
}

void AudioEngine::stopTone() noexcept
{
    toneOn.store (false);
}

//==============================================================================
juce::Result AudioEngine::startCapture (const juce::AudioBuffer<float>& sweep, Input recordFrom, Purpose purpose)
{
    if (getCaptureState() == CaptureState::running)
        return juce::Result::fail ("A capture is already running.");

    if (! isDeviceOpen())
        return juce::Result::fail ("The audio device is not running.");

    if (std::abs (getSampleRate() - kSampleRate) > 0.5)
        return juce::Result::fail ("The audio device must run at 48 kHz.");

    if (outputPos.load() < 0)
        return juce::Result::fail ("The send output channel is not available on this device.");

    if (inputPos[recordFrom].load() < 0)
        return juce::Result::fail (recordFrom == captureInput ? "The capture input channel is not available on this device."
                                                              : "The calibration input channel is not available on this device.");

    if (toneOn.load())
        return juce::Result::fail ("Stop the calibration tone before capturing.");

    if (sweep.getNumSamples() <= 0 || sweep.getNumChannels() < 1)
        return juce::Result::fail ("No sweep loaded.");

    armCapture (sweep, recordFrom, purpose);
    return juce::Result::ok();
}

void AudioEngine::armCapture (const juce::AudioBuffer<float>& sweep, Input recordFrom, Purpose purpose)
{
    captureInputSel.store ((int) recordFrom);
    capturePurpose.store ((int) purpose);

    const int n = sweep.getNumSamples();

    // Safe: the audio thread does not touch these buffers unless state == running.
    sweepBuffer.setSize (1, n, false, false, false);
    sweepBuffer.copyFrom (0, 0, sweep, 0, 0, n);
    recording.setSize (1, n, false, false, false);
    recording.clear();

    capturePos.store (0);
    captureLength.store (n);
    captureClips.store (0);
    capturePeak.store (0.0f);
    abortRequested.store (false);

    captureState.store ((int) CaptureState::running, std::memory_order_release);
}

void AudioEngine::abortCapture()
{
    abortRequested.store (true);

    if (! isDeviceOpen())
    {
        int expected = (int) CaptureState::running;
        captureState.compare_exchange_strong (expected, (int) CaptureState::aborted);
    }
}

void AudioEngine::acknowledgeCapture()
{
    if (getCaptureState() != CaptureState::running)
        captureState.store ((int) CaptureState::idle);
}

//==============================================================================
void AudioEngine::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    const double sr = device->getCurrentSampleRate();
    currentSampleRate.store (sr > 0 ? sr : kSampleRate);
    windowLength = juce::jmax (1, (int) std::lround (currentSampleRate.load() * kWindowSeconds));

    for (auto& a : accumulators)
        a = WindowAccumulator{};

    toneCurrentAmp = 0.0f;
    tonePhase = 0.0;

    updateChannelPositions (device);
}

void AudioEngine::audioDeviceStopped()
{
    int expected = (int) CaptureState::running;
    captureState.compare_exchange_strong (expected, (int) CaptureState::deviceLost);
    toneCurrentAmp = 0.0f;
}

void AudioEngine::meterInput (int which, const float* data, int numSamples) noexcept
{
    auto& acc = accumulators[which];
    float blockPeak = 0.0f;
    const double sr = currentSampleRate.load (std::memory_order_relaxed);

    for (int i = 0; i < numSamples; ++i)
    {
        const float x = data != nullptr ? data[i] : 0.0f;
        const float a = std::abs (x);

        blockPeak = juce::jmax (blockPeak, a);
        acc.peak = juce::jmax (acc.peak, a);
        acc.sumSquares += (double) x * (double) x;

        if (x > kZeroCrossHysteresis)
        {
            if (! acc.positive)
            {
                acc.positive = true;
                ++acc.crossings;
            }
        }
        else if (x < -kZeroCrossHysteresis)
        {
            acc.positive = false;
        }

        if (++acc.count >= windowLength)
        {
            auto& pw = published[which];
            const auto s = pw.sequence.load (std::memory_order_relaxed);
            pw.sequence.store (s + 1, std::memory_order_relaxed);
            std::atomic_thread_fence (std::memory_order_release);

            const double rms = std::sqrt (acc.sumSquares / acc.count);
            pw.peakDb.store (juce::Decibels::gainToDecibels (acc.peak, kSilenceDb), std::memory_order_relaxed);
            pw.rmsDb.store (juce::Decibels::gainToDecibels ((float) rms, kSilenceDb), std::memory_order_relaxed);
            pw.freqHz.store ((float) (acc.crossings * sr / acc.count), std::memory_order_relaxed);

            pw.sequence.store (s + 2, std::memory_order_release);
            acc = WindowAccumulator { 0.0f, 0.0, 0, 0, acc.positive };
        }
    }

    storeMax (fastPeak[which], blockPeak);
}

void AudioEngine::audioDeviceIOCallbackWithContext (const float* const* inputChannelData, int numInputChannels,
                                                    float* const* outputChannelData, int numOutputChannels,
                                                    int numSamples, const juce::AudioIODeviceCallbackContext&)
{
    for (int ch = 0; ch < numOutputChannels; ++ch)
        if (outputChannelData[ch] != nullptr)
            juce::FloatVectorOperations::clear (outputChannelData[ch], numSamples);

    auto inputFor = [&] (int which) -> const float*
    {
        const int pos = inputPos[which].load (std::memory_order_relaxed);
        return (pos >= 0 && pos < numInputChannels) ? inputChannelData[pos] : nullptr;
    };

    const float* captureIn = inputFor (captureInput);
    const float* calibrationIn = inputFor (calibrationInput);

    const int outIndex = outputPos.load (std::memory_order_relaxed);
    float* sendOut = (outIndex >= 0 && outIndex < numOutputChannels) ? outputChannelData[outIndex] : nullptr;

    meterInput (captureInput, captureIn, numSamples);
    meterInput (calibrationInput, calibrationIn, numSamples);

    if (captureState.load (std::memory_order_acquire) == (int) CaptureState::running)
    {
        toneCurrentAmp = 0.0f;

        if (abortRequested.load (std::memory_order_relaxed))
        {
            int expected = (int) CaptureState::running;
            captureState.compare_exchange_strong (expected, (int) CaptureState::aborted, std::memory_order_release);
            return;
        }

        const float* recordIn = captureInputSel.load (std::memory_order_relaxed) == (int) calibrationInput ? calibrationIn : captureIn;
        const auto pos = capturePos.load (std::memory_order_relaxed);
        const auto total = captureLength.load (std::memory_order_relaxed);
        const int n = (int) juce::jmin ((juce::int64) numSamples, total - pos);

        if (n > 0)
        {
            const float* sweep = sweepBuffer.getReadPointer (0, (int) pos);
            float* rec = recording.getWritePointer (0, (int) pos);

            if (sendOut != nullptr)
                juce::FloatVectorOperations::copy (sendOut, sweep, n);

            int clips = 0;
            float peak = 0.0f;

            if (recordIn != nullptr)
            {
                for (int i = 0; i < n; ++i)
                {
                    const float x = recordIn[i];
                    rec[i] = x;
                    const float a = std::abs (x);
                    peak = juce::jmax (peak, a);
                    if (a >= kClipThreshold)
                        ++clips;
                }
            }

            if (clips > 0)
                captureClips.fetch_add (clips, std::memory_order_relaxed);

            storeMax (capturePeak, peak);
            capturePos.store (pos + n, std::memory_order_release);   // publishes rec[0, pos+n) to the UI
        }

        if (pos + n >= total)
        {
            int expected = (int) CaptureState::running;
            captureState.compare_exchange_strong (expected, (int) CaptureState::completed, std::memory_order_release);
        }

        return;
    }

    // Calibration tone (with click-free ramp)
    const float target = toneOn.load (std::memory_order_relaxed)
                             ? juce::Decibels::decibelsToGain (toneLevelDb.load (std::memory_order_relaxed))
                             : 0.0f;

    if (toneCurrentAmp <= 0.0f && target <= 0.0f)
        return;

    const double sr = currentSampleRate.load (std::memory_order_relaxed);
    const double increment = juce::MathConstants<double>::twoPi * toneFrequency.load (std::memory_order_relaxed) / sr;
    const float step = (float) (1.0 / (kToneRampSeconds * sr));

    for (int i = 0; i < numSamples; ++i)
    {
        if (toneCurrentAmp < target)       toneCurrentAmp = juce::jmin (target, toneCurrentAmp + step);
        else if (toneCurrentAmp > target)  toneCurrentAmp = juce::jmax (target, toneCurrentAmp - step);

        if (sendOut != nullptr)
            sendOut[i] = (float) std::sin (tonePhase) * toneCurrentAmp;

        tonePhase += increment;
        if (tonePhase >= juce::MathConstants<double>::twoPi)
            tonePhase -= juce::MathConstants<double>::twoPi;
    }
}
