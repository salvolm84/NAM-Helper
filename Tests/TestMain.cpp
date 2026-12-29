#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>

#include <thread>

#include "Core/AudioEngine.h"
#include "Core/Calibration.h"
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
