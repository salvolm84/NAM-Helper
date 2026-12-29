#pragma once

#include <juce_core/juce_core.h>

#include <atomic>

#include "MotuProtocol.h"

/*
    Background, read-only reader of the UltraLite mk5 hardware input gains
    published by CueMix 5 on ws://127.0.0.1:1281/<serial>.

    - Never sends application-level messages (only the WebSocket handshake,
      pong replies and a close frame, which are protocol-level).
    - Gains are "unknown" (-1) until received and are invalidated on disconnect.
    - Reconnects with bounded exponential backoff.
    - The UI polls getSnapshot(); everything is lock-free except the status text.
*/
class MotuGainReader : private juce::Thread
{
public:
    enum class Status
    {
        Stopped,
        Connecting,
        Connected,      // socket upgraded; gains may still be unknown
        Retrying        // last attempt failed, waiting to retry
    };

    struct Snapshot
    {
        Status status = Status::Stopped;
        int gainDb[2] { -1, -1 };          // [0] = IN1, [1] = IN2, -1 = unknown
        juce::uint32 revision = 0;         // increments on every gain change / invalidation
        juce::String message;              // human-readable state / last error

        int gainFor (int physicalInput) const noexcept
        {
            return (physicalInput == 1 || physicalInput == 2) ? gainDb[physicalInput - 1] : -1;
        }
    };

    MotuGainReader (juce::String host = motu::kServiceHost,
                    int port = motu::kServicePort,
                    juce::String deviceSerial = motu::kDeviceSerial);
    ~MotuGainReader() override;

    void start();
    void stop();

    Snapshot getSnapshot() const;

    juce::String getEndpointDescription() const;

    // Diagnostics / tests
    juce::int64 getNumBinaryMessages() const noexcept   { return numBinaryMessages.load(); }
    juce::int64 getNumGainMessages() const noexcept     { return numGainMessages.load(); }
    juce::int64 getNumDataFramesSent() const noexcept   { return numDataFramesSent.load(); }

private:
    void run() override;
    bool runSession();   // returns true if the upgrade succeeded (resets backoff)
    bool sendFrame (juce::StreamingSocket&, int opcode, const std::vector<std::uint8_t>& payload);
    void setStatus (Status, const juce::String& message);
    void setGain (int physicalInput, int gainDb);
    void invalidateGains();

    const juce::String host, serial;
    const int port;

    std::atomic<int> status { (int) Status::Stopped };
    std::atomic<int> gains[2] { { -1 }, { -1 } };
    std::atomic<juce::uint32> revision { 0 };

    std::atomic<juce::int64> numBinaryMessages { 0 }, numGainMessages { 0 }, numDataFramesSent { 0 };

    mutable juce::CriticalSection messageLock;
    juce::String statusMessage { "Not started" };

    juce::Random random;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MotuGainReader)
};
