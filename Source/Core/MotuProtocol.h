#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

/*
    Read-only CueMix 5 protocol pieces for the MOTU UltraLite mk5.
    See MOTU_UltraLite_Mk5_Gain_Protocol_Handoff.md for provenance.

    Gain message (one complete binary WebSocket message, exactly 5 bytes):
        [0..1] uint16 BE  command  = 0x1389
        [2..3] uint16 BE  channel  = 0 (IN1) | 1 (IN2)
        [4]    uint8      gain dB  (0..74)
*/
namespace motu
{
    constexpr const char* kDeviceSerial   = "UL5LFEECF0";   // owner's UltraLite mk5
    constexpr const char* kServiceHost    = "127.0.0.1";    // loopback only
    constexpr int         kServicePort    = 1281;
    constexpr std::uint16_t kGainCommand  = 0x1389;
    constexpr int         kMaxGainDb      = 74;

    struct GainUpdate
    {
        int channel;   // 1 or 2 (user-facing)
        int gainDb;
    };

    inline std::optional<GainUpdate> decodeGain (const std::uint8_t* data, std::size_t length) noexcept
    {
        if (data == nullptr || length != 5)
            return std::nullopt;

        const auto command = (std::uint16_t) ((data[0] << 8) | data[1]);
        const auto index   = (std::uint16_t) ((data[2] << 8) | data[3]);
        const int gain     = (int) data[4];

        if (command != kGainCommand || index > 1 || gain > kMaxGainDb)
            return std::nullopt;

        return GainUpdate { (int) index + 1, gain };
    }

    //==============================================================================
    /** Minimal RFC 6455 frame parser for the client side (server frames are unmasked,
        but masked frames are tolerated). Handles fragmentation and control frames. */
    class WsFrameParser
    {
    public:
        enum class Event { None, Binary, Text, Ping, Pong, Close, ProtocolError };

        explicit WsFrameParser (std::size_t maxMessageBytes = 2 * 1024 * 1024)
            : maxMessage (maxMessageBytes) {}

        void append (const std::uint8_t* data, std::size_t length)
        {
            compact();
            buffer.insert (buffer.end(), data, data + length);
        }

        /** Returns the next complete event; payload receives the message data. */
        Event next (std::vector<std::uint8_t>& payload)
        {
            for (;;)
            {
                const std::size_t avail = buffer.size() - readPos;

                if (avail < 2)
                    return Event::None;

                const std::uint8_t* p = buffer.data() + readPos;
                const bool fin    = (p[0] & 0x80) != 0;
                const int  rsv    = (p[0] & 0x70);
                const int  opcode = (p[0] & 0x0F);
                const bool masked = (p[1] & 0x80) != 0;
                std::uint64_t len = (std::uint64_t) (p[1] & 0x7F);
                std::size_t header = 2;

                if (rsv != 0)
                    return Event::ProtocolError;   // no extensions negotiated

                if (len == 126)
                {
                    if (avail < 4) return Event::None;
                    len = ((std::uint64_t) p[2] << 8) | p[3];
                    header = 4;
                }
                else if (len == 127)
                {
                    if (avail < 10) return Event::None;
                    len = 0;
                    for (int i = 0; i < 8; ++i)
                        len = (len << 8) | p[2 + i];
                    header = 10;
                }

                if (len > maxMessage)
                    return Event::ProtocolError;

                std::uint8_t mask[4] = {};

                if (masked)
                {
                    if (avail < header + 4) return Event::None;
                    for (int i = 0; i < 4; ++i)
                        mask[i] = p[header + (std::size_t) i];
                    header += 4;
                }

                if (avail < header + (std::size_t) len)
                    return Event::None;

                std::vector<std::uint8_t> data (p + header, p + header + (std::size_t) len);

                if (masked)
                    for (std::size_t i = 0; i < data.size(); ++i)
                        data[i] ^= mask[i & 3];

                readPos += header + (std::size_t) len;

                if (opcode >= 0x8)   // control frames
                {
                    if (! fin || len > 125)
                        return Event::ProtocolError;

                    payload = std::move (data);

                    switch (opcode)
                    {
                        case 0x8: return Event::Close;
                        case 0x9: return Event::Ping;
                        case 0xA: return Event::Pong;
                        default:  return Event::ProtocolError;
                    }
                }

                if (opcode == 0x0)   // continuation
                {
                    if (fragmentOpcode < 0)
                        return Event::ProtocolError;

                    if (fragment.size() + data.size() > maxMessage)
                        return Event::ProtocolError;

                    fragment.insert (fragment.end(), data.begin(), data.end());

                    if (! fin)
                        continue;

                    payload = std::move (fragment);
                    fragment.clear();
                    const int op = fragmentOpcode;
                    fragmentOpcode = -1;
                    return op == 0x2 ? Event::Binary : Event::Text;
                }

                if (opcode == 0x1 || opcode == 0x2)
                {
                    if (fragmentOpcode >= 0)
                        return Event::ProtocolError;

                    if (fin)
                    {
                        payload = std::move (data);
                        return opcode == 0x2 ? Event::Binary : Event::Text;
                    }

                    fragmentOpcode = opcode;
                    fragment = std::move (data);
                    continue;
                }

                return Event::ProtocolError;
            }
        }

        /** Builds a masked client frame (RFC 6455 requires client frames to be masked). */
        static std::vector<std::uint8_t> makeClientFrame (int opcode, const std::uint8_t* data,
                                                          std::size_t length, std::uint32_t maskKey)
        {
            std::vector<std::uint8_t> out;
            out.push_back ((std::uint8_t) (0x80 | (opcode & 0x0F)));

            if (length < 126)
            {
                out.push_back ((std::uint8_t) (0x80 | length));
            }
            else if (length <= 0xFFFF)
            {
                out.push_back (0x80 | 126);
                out.push_back ((std::uint8_t) (length >> 8));
                out.push_back ((std::uint8_t) (length & 0xFF));
            }
            else
            {
                out.push_back (0x80 | 127);
                for (int i = 7; i >= 0; --i)
                    out.push_back ((std::uint8_t) (((std::uint64_t) length >> (8 * i)) & 0xFF));
            }

            const std::uint8_t mask[4] = { (std::uint8_t) (maskKey >> 24), (std::uint8_t) (maskKey >> 16),
                                           (std::uint8_t) (maskKey >> 8),  (std::uint8_t) maskKey };
            out.insert (out.end(), mask, mask + 4);

            for (std::size_t i = 0; i < length; ++i)
                out.push_back ((std::uint8_t) (data[i] ^ mask[i & 3]));

            return out;
        }

    private:
        void compact()
        {
            if (readPos > 0 && (readPos == buffer.size() || readPos > 65536))
            {
                buffer.erase (buffer.begin(), buffer.begin() + (std::ptrdiff_t) readPos);
                readPos = 0;
            }
        }

        std::vector<std::uint8_t> buffer, fragment;
        std::size_t readPos = 0;
        int fragmentOpcode = -1;
        std::size_t maxMessage;
    };
}
