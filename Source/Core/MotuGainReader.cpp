#include "MotuGainReader.h"

namespace
{
    constexpr int kConnectTimeoutMs     = 2000;
    constexpr int kHandshakeTimeoutMs   = 5000;
    constexpr int kPollIntervalMs       = 250;
    constexpr int kMaxHandshakeBytes    = 16384;
    constexpr int kInitialBackoffMs     = 500;
    constexpr int kMaxBackoffMs         = 5000;

    int findHeaderEnd (const std::vector<std::uint8_t>& data)
    {
        for (size_t i = 3; i < data.size(); ++i)
            if (data[i - 3] == '\r' && data[i - 2] == '\n' && data[i - 1] == '\r' && data[i] == '\n')
                return (int) (i + 1);

        return -1;
    }
}

MotuGainReader::MotuGainReader (juce::String h, int p, juce::String s)
    : juce::Thread ("MOTU gain reader"), host (std::move (h)), serial (std::move (s)), port (p)
{
}

MotuGainReader::~MotuGainReader()
{
    stop();
}

void MotuGainReader::start()
{
    if (! isThreadRunning())
        startThread (juce::Thread::Priority::low);
}

void MotuGainReader::stop()
{
    signalThreadShouldExit();
    notify();
    stopThread (4000);
    invalidateGains();
    setStatus (Status::Stopped, "Stopped");
}

juce::String MotuGainReader::getEndpointDescription() const
{
    return "ws://" + host + ":" + juce::String (port) + "/" + serial;
}

MotuGainReader::Snapshot MotuGainReader::getSnapshot() const
{
    Snapshot snap;
    snap.status    = (Status) status.load();
    snap.gainDb[0] = gains[0].load();
    snap.gainDb[1] = gains[1].load();
    snap.revision  = revision.load();

    const juce::ScopedLock sl (messageLock);
    snap.message = statusMessage;
    return snap;
}

void MotuGainReader::setStatus (Status s, const juce::String& message)
{
    {
        const juce::ScopedLock sl (messageLock);
        statusMessage = message;
    }
    status.store ((int) s);
}

void MotuGainReader::setGain (int physicalInput, int gainDb)
{
    if (gains[physicalInput - 1].exchange (gainDb) != gainDb)
        ++revision;
}

void MotuGainReader::invalidateGains()
{
    bool changed = false;
    for (auto& g : gains)
        changed |= (g.exchange (-1) != -1);

    if (changed)
        ++revision;
}

bool MotuGainReader::sendFrame (juce::StreamingSocket& socket, int opcode, const std::vector<std::uint8_t>& payload)
{
    const auto frame = motu::WsFrameParser::makeClientFrame (opcode, payload.data(), payload.size(),
                                                             (std::uint32_t) random.nextInt());
    if (opcode < 0x8)
        ++numDataFramesSent;   // must stay zero: we never send application data

    return socket.write (frame.data(), (int) frame.size()) == (int) frame.size();
}

//==============================================================================
void MotuGainReader::run()
{
    int backoffMs = kInitialBackoffMs;

    while (! threadShouldExit())
    {
        const bool upgraded = runSession();
        invalidateGains();

        if (threadShouldExit())
            break;

        if (upgraded)
            backoffMs = kInitialBackoffMs;

        const auto reason = getSnapshot().message;
        setStatus (Status::Retrying, reason);

        wait (backoffMs);
        backoffMs = juce::jmin (backoffMs * 2, kMaxBackoffMs);
    }
}

bool MotuGainReader::runSession()
{
    setStatus (Status::Connecting, "Connecting to CueMix 5...");

    juce::StreamingSocket socket;

    if (! socket.connect (host, port, kConnectTimeoutMs))
    {
        setStatus (Status::Connecting, "CueMix 5 not reachable on " + host + ":" + juce::String (port)
                                         + " - is CueMix 5 open?");
        return false;
    }

    // --- HTTP upgrade -------------------------------------------------------
    std::uint8_t keyBytes[16];
    for (auto& b : keyBytes)
        b = (std::uint8_t) random.nextInt (256);

    const auto key = juce::Base64::toBase64 (keyBytes, sizeof (keyBytes));
    const auto path = "/" + juce::URL::addEscapeChars (serial, false);

    const juce::String request = "GET " + path + " HTTP/1.1\r\n"
                                 "Host: " + host + ":" + juce::String (port) + "\r\n"
                                 "Upgrade: websocket\r\n"
                                 "Connection: Upgrade\r\n"
                                 "Sec-WebSocket-Key: " + key + "\r\n"
                                 "Sec-WebSocket-Version: 13\r\n"
                                 "\r\n";

    const int requestBytes = (int) request.getNumBytesAsUTF8();

    if (socket.write (request.toRawUTF8(), requestBytes) != requestBytes)
    {
        setStatus (Status::Connecting, "Failed to send WebSocket handshake");
        return false;
    }

    std::vector<std::uint8_t> response;
    std::uint8_t chunk[4096];
    const auto deadline = juce::Time::getMillisecondCounter() + (juce::uint32) kHandshakeTimeoutMs;
    int headerEnd = -1;

    while (headerEnd < 0)
    {
        if (threadShouldExit())
            return false;

        const int ready = socket.waitUntilReady (true, kPollIntervalMs);

        if (ready < 0)
        {
            setStatus (Status::Connecting, "Socket error during handshake");
            return false;
        }

        if (ready == 0)
        {
            if (juce::Time::getMillisecondCounter() > deadline)
            {
                setStatus (Status::Connecting, "CueMix 5 handshake timed out");
                return false;
            }
            continue;
        }

        const int n = socket.read (chunk, (int) sizeof (chunk), false);

        if (n <= 0)
        {
            setStatus (Status::Connecting, "CueMix 5 closed the connection during handshake");
            return false;
        }

        response.insert (response.end(), chunk, chunk + n);
        headerEnd = findHeaderEnd (response);

        if (headerEnd < 0 && (int) response.size() > kMaxHandshakeBytes)
        {
            setStatus (Status::Connecting, "Invalid handshake response");
            return false;
        }
    }

    const auto headerText = juce::String::fromUTF8 ((const char*) response.data(), headerEnd);
    const auto statusLine = headerText.upToFirstOccurrenceOf ("\r\n", false, false);
    const int httpCode = statusLine.fromFirstOccurrenceOf (" ", false, false).getIntValue();

    if (httpCode != 101 || ! headerText.containsIgnoreCase ("websocket"))
    {
        if (httpCode == 404)
            setStatus (Status::Connecting, "CueMix 5 answered 404: device " + serial
                                             + " not found. Is the UltraLite connected and online in CueMix 5?");
        else
            setStatus (Status::Connecting, "Unexpected handshake reply: " + statusLine);

        return false;
    }

    motu::WsFrameParser parser;

    if ((int) response.size() > headerEnd)
        parser.append (response.data() + headerEnd, response.size() - (size_t) headerEnd);

    setStatus (Status::Connected, "Connected - waiting for gain state...");

    // --- Receive loop -------------------------------------------------------
    std::vector<std::uint8_t> payload;
    std::vector<std::uint8_t> readBuffer (65536);
    bool announcedLive = false;

    for (;;)
    {
        for (auto ev = parser.next (payload); ev != motu::WsFrameParser::Event::None; ev = parser.next (payload))
        {
            using Event = motu::WsFrameParser::Event;

            switch (ev)
            {
                case Event::Binary:
                {
                    ++numBinaryMessages;

                    if (auto g = motu::decodeGain (payload.data(), payload.size()))
                    {
                        ++numGainMessages;
                        setGain (g->channel, g->gainDb);

                        if (! announcedLive && gains[0].load() >= 0 && gains[1].load() >= 0)
                        {
                            announcedLive = true;
                            setStatus (Status::Connected, "Live");
                        }
                    }
                    break;
                }

                case Event::Ping:
                    sendFrame (socket, 0xA, payload);
                    break;

                case Event::Close:
                {
                    std::vector<std::uint8_t> code (payload.begin(), payload.begin() + (std::ptrdiff_t) juce::jmin ((size_t) 2, payload.size()));
                    sendFrame (socket, 0x8, code);
                    setStatus (Status::Connecting, "CueMix 5 closed the connection");
                    return true;
                }

                case Event::ProtocolError:
                    setStatus (Status::Connecting, "WebSocket protocol error");
                    return true;

                case Event::Text:
                case Event::Pong:
                case Event::None:
                    break;
            }
        }

        if (threadShouldExit())
        {
            sendFrame (socket, 0x8, { 0x03, 0xE8 });   // 1000 normal closure
            return true;
        }

        const int ready = socket.waitUntilReady (true, kPollIntervalMs);

        if (ready < 0)
        {
            setStatus (Status::Connecting, "Connection to CueMix 5 lost");
            return true;
        }

        if (ready == 0)
            continue;

        const int n = socket.read (readBuffer.data(), (int) readBuffer.size(), false);

        if (n <= 0)
        {
            setStatus (Status::Connecting, "CueMix 5 connection closed");
            return true;
        }

        parser.append (readBuffer.data(), (size_t) n);
    }
}
