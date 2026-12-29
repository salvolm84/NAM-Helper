#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>

#include <complex>
#include <thread>

#include "Core/AudioEngine.h"
#include "Core/Calibration.h"
#include "Core/ChainFidelity.h"
#include "Core/FrequencyResponse.h"
#include "Core/GearProfile.h"
#include "Core/MotuGainReader.h"
#include "Core/MotuProtocol.h"
#include "Core/SweepFile.h"

using Bytes = std::vector<std::uint8_t>;

static Bytes serverFrame (int opcode, const Bytes& payload, bool fin = true)
{
    Bytes out;
    out.push_back ((std::uint8_t) ((fin ? 0x80 : 0x00) | opcode));

    if (payload.size() < 126)
    {
        out.push_back ((std::uint8_t) payload.size());
    }
    else
    {
        out.push_back (126);
        out.push_back ((std::uint8_t) (payload.size() >> 8));
        out.push_back ((std::uint8_t) (payload.size() & 0xFF));
    }

    out.insert (out.end(), payload.begin(), payload.end());
    return out;
}

static void append (Bytes& a, const Bytes& b) { a.insert (a.end(), b.begin(), b.end()); }

//==============================================================================
class DecoderTest : public juce::UnitTest
{
public:
    DecoderTest() : juce::UnitTest ("MOTU gain decoder", "NAM") {}

    void runTest() override
    {
        beginTest ("Captured examples from the handoff");
        struct Vec { Bytes msg; int ch, gain; };
        const Vec ok[] = {
            { { 0x13, 0x89, 0x00, 0x00, 0x0C }, 1, 12 }, { { 0x13, 0x89, 0x00, 0x00, 0x0D }, 1, 13 },
            { { 0x13, 0x89, 0x00, 0x00, 0x0E }, 1, 14 }, { { 0x13, 0x89, 0x00, 0x00, 0x0F }, 1, 15 },
            { { 0x13, 0x89, 0x00, 0x01, 0x00 }, 2, 0 },  { { 0x13, 0x89, 0x00, 0x01, 0x01 }, 2, 1 },
            { { 0x13, 0x89, 0x00, 0x01, 0x0C }, 2, 12 }, { { 0x13, 0x89, 0x00, 0x01, 0x1E }, 2, 30 },
            { { 0x13, 0x89, 0x00, 0x01, 0x26 }, 2, 38 } };

        for (auto& v : ok)
        {
            auto d = motu::decodeGain (v.msg.data(), v.msg.size());
            expect (d.has_value());
            if (d) { expectEquals (d->channel, v.ch); expectEquals (d->gainDb, v.gain); }
        }

        beginTest ("Negative cases");
        const Bytes bad[] = { { 0x13, 0x88, 0x00, 0x01, 0x0C }, { 0x13, 0x89, 0x00, 0x02, 0x0C },
                              { 0x13, 0x89, 0x00, 0x01, 0x4B }, { 0x13, 0x89, 0x00, 0x01, 0x0C, 0x00 },
                              { 0x17, 0x70, 0x00, 0x00 }, {} };
        for (auto& b : bad)
            expect (! motu::decodeGain (b.data(), b.size()).has_value());

        expect (! motu::decodeGain (nullptr, 5).has_value());
    }
};

//==============================================================================
class FrameParserTest : public juce::UnitTest
{
public:
    FrameParserTest() : juce::UnitTest ("WebSocket frame parser", "NAM") {}

    void runTest() override
    {
        using Event = motu::WsFrameParser::Event;
        Bytes payload;

        beginTest ("Single binary frame delivered byte by byte");
        {
            motu::WsFrameParser p;
            auto f = serverFrame (2, { 0x13, 0x89, 0x00, 0x00, 0x0C });
            for (size_t i = 0; i < f.size(); ++i)
            {
                p.append (&f[i], 1);
                auto ev = p.next (payload);
                expect (i + 1 < f.size() ? ev == Event::None : ev == Event::Binary);
            }
            expectEquals ((int) payload.size(), 5);
        }

        beginTest ("Extended 16-bit length, multiple frames in one chunk");
        {
            motu::WsFrameParser p;
            Bytes big (300, 0xAB);
            Bytes chunk = serverFrame (2, big);
            append (chunk, serverFrame (1, { 'h', 'i' }));
            p.append (chunk.data(), chunk.size());
            expect (p.next (payload) == Event::Binary);
            expectEquals ((int) payload.size(), 300);
            expect (p.next (payload) == Event::Text);
            expect (p.next (payload) == Event::None);
        }

        beginTest ("Fragmented binary message with interleaved ping");
        {
            motu::WsFrameParser p;
            Bytes chunk = serverFrame (2, { 0x13, 0x89, 0x00 }, false);
            append (chunk, serverFrame (9, { 'p' }));
            append (chunk, serverFrame (0, { 0x01, 0x26 }, true));
            p.append (chunk.data(), chunk.size());
            expect (p.next (payload) == Event::Ping);
            expect (p.next (payload) == Event::Binary);
            auto d = motu::decodeGain (payload.data(), payload.size());
            expect (d.has_value() && d->channel == 2 && d->gainDb == 38);
        }

        beginTest ("Masked frame round-trip (client frame builder)");
        {
            motu::WsFrameParser p;
            const Bytes data { 1, 2, 3, 4, 5, 6, 7 };
            auto f = motu::WsFrameParser::makeClientFrame (0xA, data.data(), data.size(), 0xDEADBEEF);
            expect ((f[1] & 0x80) != 0);
            p.append (f.data(), f.size());
            expect (p.next (payload) == Event::Pong);
            expect (payload == data);
        }

        beginTest ("Protocol errors");
        {
            motu::WsFrameParser p;
            Bytes f { 0xC2, 0x00 };   // RSV1 set
            p.append (f.data(), f.size());
            expect (p.next (payload) == Event::ProtocolError);

            motu::WsFrameParser q;
            auto c = serverFrame (0, { 1 });   // continuation without start
            q.append (c.data(), c.size());
            expect (q.next (payload) == Event::ProtocolError);

            motu::WsFrameParser r (16);
            auto big = serverFrame (2, Bytes (20, 0));
            r.append (big.data(), big.size());
            expect (r.next (payload) == Event::ProtocolError);
        }
    }
};

//==============================================================================
/** Minimal fake CueMix 5 WebSocket service. */
class MockCueMix
{
public:
    explicit MockCueMix (bool reply404) : notFound (reply404)
    {
        for (int attempt = 0; attempt < 20 && port == 0; ++attempt)
        {
            const int candidate = 47000 + juce::Random::getSystemRandom().nextInt (2000);
            if (listener.createListener (candidate, "127.0.0.1"))
                port = candidate;
        }

        thread = std::thread ([this] { serve(); });
    }

    ~MockCueMix()
    {
        quit = true;
        sendUpdate.signal();
        closeNow.signal();
        listener.close();
        if (thread.joinable())
            thread.join();
    }

    int port = 0;
    juce::WaitableEvent sendUpdate, closeNow;
    std::atomic<bool> gotPong { false }, quit { false };
    std::atomic<int> clientDataFrames { 0 };
    juce::String requestText;

private:
    void writeAll (juce::StreamingSocket& s, const Bytes& b) { s.write (b.data(), (int) b.size()); }

    void serve()
    {
        std::unique_ptr<juce::StreamingSocket> client (listener.waitForNextConnection());
        listener.close();

        if (client == nullptr || quit)
            return;

        Bytes req;
        std::uint8_t buf[4096];
        while (req.size() < 4 || ! juce::String::fromUTF8 ((const char*) req.data(), (int) req.size()).contains ("\r\n\r\n"))
        {
            if (client->waitUntilReady (true, 2000) <= 0) return;
            const int n = client->read (buf, sizeof (buf), false);
            if (n <= 0) return;
            req.insert (req.end(), buf, buf + n);
        }
        requestText = juce::String::fromUTF8 ((const char*) req.data(), (int) req.size());

        if (notFound)
        {
            const juce::String r = "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\n\r\n";
            client->write (r.toRawUTF8(), (int) r.getNumBytesAsUTF8());
            juce::Thread::sleep (100);
            return;
        }

        const juce::String hs = "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\n"
                                "Connection: Upgrade\r\nSec-WebSocket-Accept: test\r\n\r\n";
        Bytes out (hs.toRawUTF8(), hs.toRawUTF8() + hs.getNumBytesAsUTF8());
        append (out, serverFrame (2, { 0x13, 0x89, 0x00, 0x00, 0x0C }));   // IN1 = 12, same TCP write as handshake

        Bytes telemetry (104, 0x00);
        telemetry[0] = 0x17; telemetry[1] = 0x70;
        append (out, serverFrame (2, telemetry));
        append (out, serverFrame (1, { 'x' }));
        append (out, serverFrame (2, { 0x13, 0x89, 0x00, 0x02, 0x0C }));   // out of scope channel
        append (out, serverFrame (2, { 0x13, 0x89, 0x00 }, false));        // IN2 = 0, fragmented
        append (out, serverFrame (0, { 0x01, 0x00 }, true));
        append (out, serverFrame (9, { 'h', 'i' }));                       // ping
        writeAll (*client, out);

        // Collect the client's frames (expect exactly one pong, no data frames).
        motu::WsFrameParser parser;
        Bytes payload;
        const auto until = juce::Time::getMillisecondCounter() + 2000;
        while (! gotPong && juce::Time::getMillisecondCounter() < until)
        {
            if (client->waitUntilReady (true, 100) <= 0) continue;
            const int n = client->read (buf, sizeof (buf), false);
            if (n <= 0) break;
            parser.append (buf, (size_t) n);
            for (auto ev = parser.next (payload); ev != motu::WsFrameParser::Event::None; ev = parser.next (payload))
            {
                if (ev == motu::WsFrameParser::Event::Pong && payload == Bytes { 'h', 'i' }) gotPong = true;
                if (ev == motu::WsFrameParser::Event::Binary || ev == motu::WsFrameParser::Event::Text) ++clientDataFrames;
            }
        }

        sendUpdate.wait (5000);
        if (quit) return;
        writeAll (*client, serverFrame (2, { 0x13, 0x89, 0x00, 0x00, 0x0F }));   // IN1 = 15

        closeNow.wait (5000);
        client->close();   // abrupt disconnect
    }

    bool notFound;
    juce::StreamingSocket listener;
    std::thread thread;
};

class ReaderTest : public juce::UnitTest
{
public:
    ReaderTest() : juce::UnitTest ("MOTU gain reader (mock CueMix)", "NAM") {}

    template <typename Pred>
    bool waitFor (Pred pred, int ms = 3000)
    {
        const auto until = juce::Time::getMillisecondCounter() + (juce::uint32) ms;
        while (juce::Time::getMillisecondCounter() < until)
        {
            if (pred()) return true;
            juce::Thread::sleep (10);
        }
        return pred();
    }

    void runTest() override
    {
        beginTest ("Handshake, initial state, update, pong, disconnect");
        {
            MockCueMix server (false);
            expect (server.port != 0);

            MotuGainReader reader ("127.0.0.1", server.port, "UL5LFEECF0");
            reader.start();

            expect (waitFor ([&] { auto s = reader.getSnapshot(); return s.gainDb[0] == 12 && s.gainDb[1] == 0; }),
                    "initial gains not received");
            expect (waitFor ([&] { return server.gotPong.load(); }), "no pong for ping");
            expect (server.requestText.startsWith ("GET /UL5LFEECF0 HTTP/1.1\r\n"));
            expect (server.requestText.contains ("Sec-WebSocket-Version: 13"));

            auto snap = reader.getSnapshot();
            expect (snap.status == MotuGainReader::Status::Connected);
            expectEquals (snap.message, juce::String ("Live"));

            server.sendUpdate.signal();
            expect (waitFor ([&] { return reader.getSnapshot().gainDb[0] == 15; }), "update not received");

            server.closeNow.signal();
            expect (waitFor ([&] { auto s = reader.getSnapshot(); return s.gainDb[0] == -1 && s.gainDb[1] == -1; }),
                    "gains not invalidated on disconnect");
            expect (reader.getSnapshot().status != MotuGainReader::Status::Connected);

            reader.stop();
            expectEquals ((int) reader.getNumDataFramesSent(), 0);
            expectEquals (server.clientDataFrames.load(), 0);
            expectEquals ((int) reader.getNumGainMessages(), 3);
        }

        beginTest ("HTTP 404 (wrong serial) is reported");
        {
            MockCueMix server (true);
            MotuGainReader reader ("127.0.0.1", server.port, "WRONG");
            reader.start();
            expect (waitFor ([&] { return reader.getSnapshot().message.contains ("404"); }));
            expectEquals (reader.getSnapshot().gainDb[0], -1);
            reader.stop();
        }

        beginTest ("Nothing listening -> retrying, no crash, clean stop");
        {
            MotuGainReader reader ("127.0.0.1", 1, "UL5LFEECF0");
            reader.start();
            expect (waitFor ([&] { return reader.getSnapshot().message.contains ("not reachable"); }));
            reader.stop();
            expect (reader.getSnapshot().status == MotuGainReader::Status::Stopped);
        }
    }
};

//==============================================================================
class CalibrationTest : public juce::UnitTest
{
public:
    CalibrationTest() : juce::UnitTest ("Calibration maths", "NAM") {}

    void runTest() override
    {
        beginTest ("Reference level");
        expectWithinAbsoluteError (cal::referenceLevelDbu(), -7.7815, 0.001);

        beginTest ("Full scale / return level from table");
        expectWithinAbsoluteError (*cal::fullScaleDbu (1, 0), -7.7815 + 27.0, 0.001);
        expectWithinAbsoluteError (*cal::returnLevelDbu (1, 14), -7.7815 + 13.8, 0.001);
        expectWithinAbsoluteError (*cal::returnLevelDbu (1, 15), -7.7815 + 12.3, 0.001);
        expectWithinAbsoluteError (*cal::fullScaleDbu (2, 26), -7.7815 + 1.0, 0.001);

        beginTest ("Send level from loopback");
        // IN2 at 12 dB: full scale = -7.7815 + 15.7 = 7.9185 dBu. Tone -12 dBFS read as -15.0 dBFS.
        expectWithinAbsoluteError (*cal::sendLevelDbu (2, 12, -15.0, -12.0), 7.9185 - 3.0, 0.001);

        beginTest ("Out of calibrated range");
        expect (! cal::fullScaleDbu (1, 27).has_value());
        expect (! cal::fullScaleDbu (1, -1).has_value());
        expect (! cal::fullScaleDbu (3, 10).has_value());
        expect (! cal::sendLevelDbu (2, 40, -10, -12).has_value());

        beginTest ("File name helper");
        expectEquals (audiofiles::makeWavFileName ("  Mesa Lead ch3  "), juce::String ("Mesa Lead ch3.wav"));
        expectEquals (audiofiles::makeWavFileName ("amp.WAV"), juce::String ("amp.wav"));
        expectEquals (audiofiles::makeWavFileName ("a/b:c"), juce::String ("abc.wav"));
        expectEquals (audiofiles::makeWavFileName ("   "), juce::String());
    }
};

//==============================================================================
class AudioEngineTest : public juce::UnitTest
{
public:
    AudioEngineTest() : juce::UnitTest ("Audio engine (simulated device)", "NAM") {}

    void process (AudioEngine& e, juce::AudioBuffer<float>& in, juce::AudioBuffer<float>& out, int n)
    {
        juce::AudioIODeviceCallbackContext ctx {};
        e.audioDeviceIOCallbackWithContext (in.getArrayOfReadPointers(), in.getNumChannels(),
                                            out.getArrayOfWritePointers(), out.getNumChannels(), n, ctx);
    }

    void runTest() override
    {
        AudioEngine engine;
        engine.inputPos[0].store (0);
        engine.inputPos[1].store (1);
        engine.outputPos.store (1);

        beginTest ("Loopback tone measured at -12 dBFS / 1 kHz");
        {
            juce::AudioBuffer<float> in (2, 256), out (2, 256);
            in.clear();
            engine.startTone (-12.0f);

            for (int block = 0; block < 400; ++block)   // ~2.1 s
            {
                process (engine, in, out, 256);
                in.copyFrom (1, 0, out, 1, 0, 256);      // LINE OUT -> IN2 loopback
                expectEquals (out.getMagnitude (0, 0, 256), 0.0f);   // nothing on other outputs
            }

            auto w = engine.getWindowStats (AudioEngine::calibrationInput);
            expect (w.counter > 10);
            expectWithinAbsoluteError (w.peakDbfs, -12.0f, 0.05f);
            expectWithinAbsoluteError (w.rmsDbfs, -12.0f - 3.0103f, 0.05f);
            expectWithinAbsoluteError (w.freqHz, 1000.0f, 11.0f);
            expect (engine.getWindowStats (AudioEngine::captureInput).peakDbfs <= AudioEngine::kSilenceDb);

            engine.stopTone();
            for (int block = 0; block < 10; ++block)
                process (engine, in, out, 256);
            expectEquals (out.getMagnitude (1, 0, 256), 0.0f);
        }

        beginTest ("Capture: exact length, sample-synchronous, clip counting");
        {
            const int sweepLen = 10007;
            juce::AudioBuffer<float> sweep (1, sweepLen);
            for (int i = 0; i < sweepLen; ++i)
                sweep.setSample (0, i, 0.5f * std::sin (0.01f * (float) i));

            engine.armCapture (sweep);
            expect (engine.getCaptureState() == AudioEngine::CaptureState::running);

            const int sizes[] = { 512, 333, 1024, 64, 777 };
            juce::AudioBuffer<float> in (2, 1024), out (2, 1024);
            int fed = 0, playedOk = 0, idx = 0;
            std::vector<float> expectedRec;

            while (engine.getCaptureState() == AudioEngine::CaptureState::running && idx < 1000)
            {
                const int n = sizes[idx++ % 5];
                for (int i = 0; i < n; ++i)
                    in.setSample (0, i, (fed + i) == 5000 ? 1.0f : 0.25f * (float) ((fed + i) % 7) / 7.0f);

                process (engine, in, out, n);

                for (int i = 0; i < n && fed + i < sweepLen; ++i)
                {
                    expectedRec.push_back (in.getSample (0, i));
                    if (out.getSample (1, i) == sweep.getSample (0, fed + i)) ++playedOk;
                }
                fed += n;
            }

            expect (engine.getCaptureState() == AudioEngine::CaptureState::completed);
            expectEquals ((int) engine.getCapturePosition(), sweepLen);
            expectEquals (engine.getRecording().getNumSamples(), sweepLen);
            expectEquals (playedOk, sweepLen);
            expectEquals (engine.getCaptureClipCount(), 1);

            int recOk = 0;
            for (int i = 0; i < sweepLen; ++i)
                if (engine.getRecording().getSample (0, i) == expectedRec[(size_t) i]) ++recOk;
            expectEquals (recOk, sweepLen);

            process (engine, in, out, 256);
            expectEquals (out.getMagnitude (1, 0, 256), 0.0f);   // silent afterwards
            engine.acknowledgeCapture();
            expect (engine.getCaptureState() == AudioEngine::CaptureState::idle);
        }

        beginTest ("Capture abort");
        {
            juce::AudioBuffer<float> sweep (1, 48000), in (2, 256), out (2, 256);
            sweep.clear();
            in.clear();
            engine.armCapture (sweep);
            process (engine, in, out, 256);
            engine.abortRequested.store (true);
            process (engine, in, out, 256);
            expect (engine.getCaptureState() == AudioEngine::CaptureState::aborted);
            engine.acknowledgeCapture();
        }

        beginTest ("WAV writer: 48 kHz / 24-bit / mono, exact length");
        {
            auto dir = juce::File::createTempFile ("namhelper");
            dir.createDirectory();
            auto f = dir.getChildFile ("test capture.wav");

            juce::AudioBuffer<float> buf (1, 12345);
            for (int i = 0; i < buf.getNumSamples(); ++i)
                buf.setSample (0, i, 0.5f * std::sin ((float) i * 0.05f));

            expect (audiofiles::writeMonoWav (f, buf, buf.getNumSamples(), 48000.0).wasOk());

            SweepData back;
            expect (audiofiles::loadSweep (f, back).wasOk());
            expectEquals (back.samples.getNumSamples(), 12345);
            expectEquals (back.sourceChannels, 1);
            expectEquals (back.sourceBitDepth, 24);
            expectWithinAbsoluteError (back.samples.getSample (0, 100), buf.getSample (0, 100), 1.0e-5f);
            expect (! dir.getChildFile ("test capture.partial.wav").exists());

            juce::WavAudioFormat wav;
            auto f44 = dir.getChildFile ("44k.wav");
            expect (audiofiles::writeMonoWav (f44, buf, 100, 44100.0).wasOk());
            SweepData bad;
            expect (audiofiles::loadSweep (f44, bad).failed());

            dir.deleteRecursively();
        }
    }
};


//==============================================================================
class GearProfileTest : public juce::UnitTest
{
public:
    GearProfileTest() : juce::UnitTest ("Gear profiles & file names", "NAM") {}

    void runTest() override
    {
        beginTest ("Example from the spec: Boss BD2 V5 T4 G3");
        {
            GearProfile p;
            p.brand = "Boss";
            p.model = "BD2";
            p.controls.push_back (GearControl::makeKnob ("Volume", "V", 0, 10, 0.5, 5));
            p.controls.push_back (GearControl::makeKnob ("Tone", "T", 0, 10, 0.5, 4));
            p.controls.push_back (GearControl::makeKnob ("Gain", "G", 0, 10, 0.5, 3));
            expectEquals (p.fileNameStem(), juce::String ("Boss BD2 V5 T4 G3"));
            expectEquals (p.fileNameStem ("  take2 "), juce::String ("Boss BD2 V5 T4 G3 take2"));
        }

        beginTest ("Value formatting, switches, exclusion, sanitising");
        {
            auto k = GearControl::makeKnob ("Gain", "G", 0, 10, 0.5, 3.26);
            expectEquals (k.valueText(), juce::String ("3.5"));          // snapped to step
            k.value = k.snap (7.0);
            expectEquals (k.fileToken(), juce::String ("G7"));
            auto fine = GearControl::makeKnob ("Bass", "B", -5, 5, 0.1, 0.30000000004);
            expectEquals (fine.valueText(), juce::String ("0.3"));
            auto neg = GearControl::makeKnob ("Bass", "B", -5, 5, 1, -2);
            expectEquals (neg.fileToken(), juce::String ("B-2"));
            auto cont = GearControl::makeKnob ("Level", "L", 0, 10, 0, 6.666);
            expectEquals (cont.valueText(), juce::String ("6.67"));

            auto sw = GearControl::makeToggle ("Boost", "B", "Off", "On");
            sw.selected = 1;
            expectEquals (sw.fileToken(), juce::String ("BOn"));
            auto sel = GearControl::makeSelector ("Mode", "", { "Lo", "Mid", "Hi" });
            sel.selected = 2;
            expectEquals (sel.fileToken(), juce::String ("Hi"));         // empty tag -> value only

            GearProfile p;
            p.brand = "Klon";
            p.model = "";
            p.controls = { sw, sel, k };
            p.controls[2].inFileName = false;
            expectEquals (p.fileNameStem(), juce::String ("Klon BOn Hi"));

            GearControl bad = GearControl::makeKnob ("X", "X", 10, 2, -1, 99);
            expect (bad.maxValue > bad.minValue);
            expect (bad.value <= bad.maxValue);
            auto t = GearControl::makeToggle ("S", "S", "", "");
            expectEquals (t.options.size(), 2);
            auto m = GearControl::makeSelector ("M", "M", { "only" });
            expect (m.options.size() >= 2);

            expectEquals (GearControl::defaultTag ("Low Cut"), juce::String ("LC"));

            GearProfile unnamed;
            expect (unnamed.fileNameStem().isEmpty());
            GearProfile illegal;
            illegal.brand = "A/B: Box?";
            expectEquals (illegal.fileNameStem(), juce::String ("AB Box"));
        }

        beginTest ("Calibration tokens appended to the file name");
        {
            expectEquals (calibrationFileTokens (8.8, 7.8185), juce::String ("IN+8.80 OUT+7.82"));
            expectEquals (calibrationFileTokens (-3.104, std::nullopt), juce::String ("IN-3.10"));
            expectEquals (calibrationFileTokens (std::nullopt, -0.001), juce::String ("OUT+0.00"));
            expect (calibrationFileTokens (std::nullopt, std::nullopt).isEmpty());

            GearProfile p;
            p.brand = "Boss";
            p.model = "BD2";
            p.controls.push_back (GearControl::makeKnob ("Gain", "G", 0, 10, 0.5, 3));
            expectEquals (p.fileNameStem (calibrationFileTokens (8.8, 7.82) + " take2"),
                          juce::String ("Boss BD2 G3 IN+8.80 OUT+7.82 take2"));
        }

        beginTest ("JSON round trip and definition comparison");
        {
            auto p = GearProfile::makeDefault();
            p.brand = "Boss";
            p.model = "BD2";
            p.controls.push_back (GearControl::makeSelector ("Mode", "M", { "A", "B", "C" }));
            p.controls.back().selected = 1;

            auto q = GearProfile::fromJson (p.toJson());
            expectEquals (q.fileNameStem(), p.fileNameStem());
            expect (q.sameDefinitionAs (p));

            q.controls[0].value = 9.0;               // value change only
            expect (q.sameDefinitionAs (p));
            q.controls[0].label = "Level";           // definition change
            expect (! q.sameDefinitionAs (p));
        }

        beginTest ("Library save / list / load / remove");
        {
            auto dir = juce::File::createTempFile ("gearlib");
            GearLibrary lib (dir);
            auto p = GearProfile::makeDefault();
            p.brand = "Boss";
            p.model = "BD2";
            juce::File saved;
            expect (lib.save (p, saved).wasOk());
            expectEquals (saved.getFileName(), juce::String ("Boss BD2.namgear"));
            expectEquals (lib.list().size(), 1);

            GearProfile loaded;
            expect (lib.load (saved, loaded).wasOk());
            expect (loaded.sameDefinitionAs (p));

            GearProfile nameless;
            expect (lib.save (nameless, saved).failed());

            expect (lib.remove (lib.list()[0]));
            expectEquals (lib.list().size(), 0);
            dir.deleteRecursively();
        }
    }
};


//==============================================================================
class FrequencyResponseTest : public juce::UnitTest
{
public:
    FrequencyResponseTest() : juce::UnitTest ("Reamp box frequency response / THD", "NAM") {}

    // Simulated loop: integer delay, optional polarity flip, 1st-order high-pass, y + c*y^2 distortion.
    struct Model
    {
        int delay = 237;
        int polarity = 1;
        double hpHz = 0;          // 0 = no filter
        double distortion = 0;
        double fs = 48000;

        double b0 = 1, a1 = 0;

        void prepare()
        {
            if (hpHz > 0)
            {
                const double K = std::tan (juce::MathConstants<double>::pi * hpHz / fs);
                b0 = 1.0 / (1.0 + K);
                a1 = (K - 1.0) / (K + 1.0);
            }
        }

        std::complex<double> response (double f) const
        {
            if (hpHz <= 0) return 1.0;
            const auto z1 = std::exp (std::complex<double> (0, -juce::MathConstants<double>::twoPi * f / fs));
            return b0 * (1.0 - z1) / (1.0 + a1 * z1);
        }

        std::vector<float> run (const juce::AudioBuffer<float>& x)
        {
            prepare();
            const int n = x.getNumSamples();
            std::vector<float> y ((size_t) n, 0.0f);
            double xPrev = 0, yPrev = 0;
            for (int i = 0; i < n; ++i)
            {
                const double in = i >= delay ? (double) x.getSample (0, i - delay) * polarity : 0.0;
                double out = in;
                if (hpHz > 0)
                {
                    out = b0 * (in - xPrev) - a1 * yPrev;
                    xPrev = in;
                    yPrev = out;
                }
                out += distortion * out * out;
                y[(size_t) i] = (float) out;
            }
            return y;
        }
    };

    void runTest() override
    {
        fr::Settings settings;
        settings.startHz = 20;
        settings.endHz = 20000;
        settings.pointsPerOctave = 6;
        settings.levelDbfs = -12;
        settings.latencyMarginSamples = 512;
        const auto plan = fr::makePlan (settings);
        const auto stimulus = fr::renderStimulus (plan);

        beginTest ("Plan: log grid on 1 kHz, integer cycles, sensible duration");
        {
            expect (plan.segments.size() >= 55 && plan.segments.size() <= 62);
            bool has1k = false;
            for (auto& s : plan.segments)
            {
                expectWithinAbsoluteError (s.cycles * settings.sampleRate / s.windowLength, s.frequency, 1e-9);
                has1k = has1k || std::abs (s.frequency - 1000.0) < 1e-9;
            }
            expect (has1k);
            expect (plan.durationSeconds() < 30.0);
            expectEquals (stimulus.getNumSamples(), (int) plan.totalSamples);
        }

        beginTest ("High-pass box: magnitude, phase, delay, -3 dB point, THD");
        {
            Model box;
            box.hpHz = 30;
            box.distortion = 0.02;
            const auto rec = box.run (stimulus);

            fr::Analyzer an (plan);
            an.process (rec.data(), (juce::int64) rec.size());
            expect (an.isComplete());
            const auto r = an.result (true);
            expect (r.delayValid);
            expectEquals (r.polarity, 1);
            expectWithinAbsoluteError (r.delaySamples, 237.0, 0.01);

            const auto d = fr::relativeTo1kHz (r);
            const double ref1k = 20.0 * std::log10 (std::abs (box.response (1000.0)));
            const double refPh1k = juce::radiansToDegrees (std::arg (box.response (1000.0)));
            double worstMag = 0, worstPh = 0;
            for (auto& p : d)
            {
                const auto h = box.response (p.frequency);
                worstMag = juce::jmax (worstMag, std::abs (p.magnitudeDb - (20.0 * std::log10 (std::abs (h)) - ref1k)));
                worstPh = juce::jmax (worstPh, std::abs (fr::wrapDegrees (p.phaseDeg - juce::radiansToDegrees (std::arg (h)))));
            }
            expectLessThan (worstMag, 0.02);
            expectLessThan (worstPh, 1.0);
            juce::ignoreUnused (refPh1k);

            const auto corner = fr::cornerFrequency (d, true);
            expect (corner.has_value());
            if (corner) expectWithinAbsoluteError (*corner, 30.0, 1.0);
            expect (! fr::cornerFrequency (d, false).has_value());

            // THD of y + c*y^2 for a sine of amplitude B is 100 * c * B / 2 %
            for (auto& p : r.points)
                if (std::abs (p.frequency - 1000.0) < 1e-6)
                {
                    const double B = juce::Decibels::decibelsToGain (p.levelDbfs);
                    expectWithinAbsoluteError (p.thdPercent, 100.0 * 0.02 * B / 2.0, 0.002);
                    expectWithinAbsoluteError (p.harmonicDbc[2], 20.0 * std::log10 (0.02 * B / 2.0), 0.1);
                    expectLessThan (p.harmonicDbc[3], -100.0);
                }

            // Highest points have no harmonic below 0.45 fs
            expectEquals (r.points.back().thdPercent, -1.0);
        }

        beginTest ("Incremental processing gives the same result as one pass");
        {
            Model box;
            box.hpHz = 30;
            const auto rec = box.run (stimulus);

            fr::Analyzer once (plan), chunks (plan);
            once.process (rec.data(), (juce::int64) rec.size());
            for (juce::int64 pos = 0; pos < (juce::int64) rec.size(); pos += 1777)
                chunks.process (rec.data(), juce::jmin ((juce::int64) rec.size(), pos + 1777));

            const auto a = once.result (true), b = chunks.result (true);
            expectEquals ((int) a.points.size(), (int) b.points.size());
            bool same = a.points.size() == b.points.size();
            for (size_t i = 0; same && i < a.points.size(); ++i)
                same = std::abs (a.points[i].gainDb - b.points[i].gainDb) < 1e-9;
            expect (same);
        }

        beginTest ("Polarity inversion is detected");
        {
            Model box;
            box.polarity = -1;
            const auto rec = box.run (stimulus);
            fr::Analyzer an (plan);
            an.process (rec.data(), (juce::int64) rec.size());
            const auto r = an.result (true);
            expectEquals (r.polarity, -1);
            for (auto& p : fr::relativeTo1kHz (r))
                if (std::abs (p.frequency - 1000.0) < 1e-6)
                    expectWithinAbsoluteError (std::abs (p.phaseDeg), 180.0, 0.5);
        }

        beginTest ("Normalising to a direct-loopback reference recovers the box");
        {
            Model direct;                 // interface only: delay
            Model box;                    // interface + box
            box.hpHz = 30;

            fr::Analyzer refAn (plan), boxAn (plan);
            const auto refRec = direct.run (stimulus);
            const auto boxRec = box.run (stimulus);
            refAn.process (refRec.data(), (juce::int64) refRec.size());
            boxAn.process (boxRec.data(), (juce::int64) boxRec.size());

            juce::String note;
            const auto norm = fr::relativeToReference (boxAn.result (true), refAn.result (true), &note);
            expect (norm.has_value());
            expect (note.isEmpty());

            double worstMag = 0, worstPh = 0;
            if (norm)
                for (auto& p : *norm)
                {
                    const auto h = box.response (p.frequency);
                    worstMag = juce::jmax (worstMag, std::abs (p.magnitudeDb - 20.0 * std::log10 (std::abs (h))));
                    worstPh = juce::jmax (worstPh, std::abs (fr::wrapDegrees (p.phaseDeg - juce::radiansToDegrees (std::arg (h)))));
                }
            expectLessThan (worstMag, 0.01);
            expectLessThan (worstPh, 0.1);

            // Different grid -> not comparable
            auto other = settings;
            other.pointsPerOctave = 3;
            fr::Result r2;
            r2.settings = other;
            expect (! fr::relativeToReference (boxAn.result (true), r2).has_value());

            // Persistence round trip
            const auto restored = fr::Result::fromVar (refAn.result (true).toVar());
            expectEquals ((int) restored.points.size(), (int) refAn.result (true).points.size());
            expectWithinAbsoluteError (restored.delaySamples, refAn.result (true).delaySamples, 1e-9);
        }

        beginTest ("No signal: delay is reported invalid");
        {
            std::vector<float> silence ((size_t) plan.totalSamples, 0.0f);
            fr::Analyzer an (plan);
            an.process (silence.data(), plan.totalSamples);
            expect (! an.result (true).delayValid);
        }
    }
};


//==============================================================================
class ChainFidelityTest : public juce::UnitTest
{
public:
    ChainFidelityTest() : juce::UnitTest ("Reamp chain fidelity (file playback)", "NAM") {}

    static juce::AudioBuffer<float> makeSweep (double seconds, float amp)
    {
        const double fs = 48000;
        const int n = (int) (seconds * fs);
        juce::AudioBuffer<float> b (1, n);
        const double f0 = 20, f1 = 20000, k = std::log (f1 / f0);
        for (int i = 0; i < n; ++i)
        {
            const double t = i / fs;
            b.setSample (0, i, (float) (amp * std::sin (juce::MathConstants<double>::twoPi * f0 * seconds / k * (std::exp (t / seconds * k) - 1.0))));
        }
        return b;
    }

    // delay, gain, polarity, 1st-order HP, and cubic saturation applied to the low band only (or broadband)
    static std::vector<float> chain (const juce::AudioBuffer<float>& x, int delay, double gain, double hpHz, double cubic, bool lowOnly)
    {
        const double fs = 48000;
        const double K = std::tan (juce::MathConstants<double>::pi * hpHz / fs), b0 = 1.0 / (1.0 + K), a1 = (K - 1.0) / (K + 1.0);
        const double KL = std::tan (juce::MathConstants<double>::pi * 150.0 / fs), c0 = KL / (1.0 + KL), c1 = (KL - 1.0) / (KL + 1.0);
        std::vector<float> y ((size_t) x.getNumSamples(), 0.0f);
        double xp = 0, yp = 0, lp = 0, lin = 0;
        for (int i = delay; i < x.getNumSamples(); ++i)
        {
            double v = x.getSample (0, i - delay) * gain;
            if (hpHz > 0) { const double h = b0 * (v - xp) - a1 * yp; xp = v; yp = h; v = h; }
            const double l = c0 * (v + lin) - c1 * lp; lin = v; lp = l;
            const double drive = lowOnly ? l : v;
            v += cubic * drive * drive * drive;
            y[(size_t) i] = (float) v;
        }
        return y;
    }

    void runTest() override
    {
        const auto source = makeSweep (12.0, 0.5f);
        const auto plan = fid::makePlan (source.getNumSamples(), 48000.0, 1024, 0.25f);
        const auto stim = fid::renderStimulus (plan, source, 1.0f);

        auto worstFrame = [] (const fid::Result& r)
        {
            const fid::TimePoint* w = nullptr;
            for (auto& t : r.frames) if (t.valid && (w == nullptr || t.residualDb > w->residualDb)) w = &t;
            return w;
        };

        beginTest ("Linear chain: low residual, correct gain, -3 dB corner, delay");
        double linearEsrDb = 0;
        {
            const auto rec = chain (stim, 300, 0.9, 30.0, 0.0, false);
            const auto r = fid::analyse (plan, rec.data(), source.getReadPointer (0), 1.0f);
            expect (r.ok, r.error);
            expectWithinAbsoluteError (r.delaySamples, 300.0, 0.15);
            expectEquals (r.polarity, 1);
            expectWithinAbsoluteError (r.gainAt1kDb, 20.0 * std::log10 (0.9), 0.02);

            linearEsrDb = 10.0 * std::log10 (r.esrLinear);
            expectLessThan (linearEsrDb, -50.0);
            expectGreaterThan (10.0 * std::log10 (r.esrGainOnly), linearEsrDb + 20.0);   // the HP shows up without the linear model
            expectLessThan (worstFrame (r)->residualDb, -40.0);

            double worstDn = -200;
            for (auto& b : r.bands) if (b.valid) worstDn = juce::jmax (worstDn, b.dnRatioDb);
            expectLessThan (worstDn, -33.0);

            for (auto& b : r.bands)
                if (std::abs (b.frequency - 30.0) < 0.8)
                {
                    expectWithinAbsoluteError (b.magnitudeDb, -3.0, 0.3);
                    expectWithinAbsoluteError (b.phaseDeg, 45.0, 3.0);
                }
        }

        beginTest ("Inverted polarity is detected and removed from the phase");
        {
            const auto rec = chain (stim, 300, -0.9, 30.0, 0.0, false);
            const auto r = fid::analyse (plan, rec.data(), source.getReadPointer (0), 1.0f);
            expect (r.ok, r.error);
            expectEquals (r.polarity, -1);
            expectLessThan (10.0 * std::log10 (r.esrLinear), -50.0);
            for (auto& b : r.bands)
                if (std::abs (b.frequency - 1000.0) < 30.0)
                    expectWithinAbsoluteError (b.phaseDeg, 0.0, 3.0);
        }

        beginTest ("Low-frequency saturation is detected and located");
        {
            const auto rec = chain (stim, 300, 0.9, 5.0, 4.0, true);
            const auto r = fid::analyse (plan, rec.data(), source.getReadPointer (0), 1.0f);
            expect (r.ok, r.error);
            const double esrDb = 10.0 * std::log10 (r.esrLinear);
            expectGreaterThan (esrDb, linearEsrDb + 20.0);
            const auto* w = worstFrame (r);
            expect (w != nullptr && w->residualDb > -25.0);
            expect (w != nullptr && w->dominantHz < 100.0);
        }

        beginTest ("Silence and short files are reported");
        {
            std::vector<float> silence ((size_t) plan.totalSamples, 0.0f);
            const auto r = fid::analyse (plan, silence.data(), source.getReadPointer (0), 1.0f);
            expect (! r.ok);
            expect (r.error.contains ("No signal"));

            const auto shortSrc = makeSweep (1.0, 0.5f);
            const auto shortPlan = fid::makePlan (shortSrc.getNumSamples(), 48000.0, 1024, 0.25f);
            std::vector<float> dummy ((size_t) shortPlan.totalSamples, 0.0f);
            expect (! fid::analyse (shortPlan, dummy.data(), shortSrc.getReadPointer (0), 1.0f).ok);
        }
    }
};

//==============================================================================
static ChainFidelityTest chainFidelityTest;
static FrequencyResponseTest frequencyResponseTest;
static GearProfileTest gearProfileTest;
static DecoderTest decoderTest;
static FrameParserTest frameParserTest;
static ReaderTest readerTest;
static CalibrationTest calibrationTest;
static AudioEngineTest audioEngineTest;

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    juce::UnitTestRunner runner;
    runner.setAssertOnFailure (false);
    runner.runTestsInCategory ("NAM");

    int failures = 0;
    for (int i = 0; i < runner.getNumResults(); ++i)
        failures += runner.getResult (i)->failures;

    std::cout << (failures == 0 ? "ALL TESTS PASSED" : "TESTS FAILED: " + std::to_string (failures)) << std::endl;
    return failures == 0 ? 0 : 1;
}
