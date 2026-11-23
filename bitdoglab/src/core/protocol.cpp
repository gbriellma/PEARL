#include "protocol.hpp"

#include <cstring>

namespace pearl::proto
{

namespace
{
struct CrcTable
{
    uint16_t t[256];
    CrcTable()
    {
        for (unsigned i = 0; i < 256; ++i) {
            uint16_t c = static_cast<uint16_t>(i << 8);
            for (int b = 0; b < 8; ++b)
                c = (c & 0x8000) ? static_cast<uint16_t>((c << 1) ^ 0x1021) : static_cast<uint16_t>(c << 1);
            t[i] = c;
        }
    }
};
const CrcTable& table()
{
    static const CrcTable tbl;
    return tbl;
}

inline void put16(uint8_t* p, uint16_t v)
{
    p[0] = static_cast<uint8_t>(v);
    p[1] = static_cast<uint8_t>(v >> 8);
}
inline void put32(uint8_t* p, uint32_t v)
{
    p[0] = static_cast<uint8_t>(v);
    p[1] = static_cast<uint8_t>(v >> 8);
    p[2] = static_cast<uint8_t>(v >> 16);
    p[3] = static_cast<uint8_t>(v >> 24);
}

std::size_t finish(uint8_t* pkt, uint8_t type, uint16_t payload_len)
{
    pkt[0] = SYNC0;
    pkt[1] = SYNC1;
    pkt[2] = type;
    pkt[3] = 0;
    put16(pkt + 4, payload_len);
    uint16_t crc = crc16_ccitt(pkt + 2, 4 + static_cast<std::size_t>(payload_len));
    put16(pkt + HDR_LEN + payload_len, crc);
    return HDR_LEN + payload_len + CRC_LEN;
}
} // namespace

uint16_t crc16_ccitt(const uint8_t* data, std::size_t n, uint16_t crc)
{
    const uint16_t* t = table().t;
    while (n--) crc = static_cast<uint16_t>((crc << 8) ^ t[static_cast<uint8_t>((crc >> 8) ^ *data++)]);
    return crc;
}

std::size_t build_data(uint8_t* out, uint32_t first_index, uint16_t n, uint8_t flags, const uint8_t* samples)
{
    uint8_t* p = out + HDR_LEN;
    put32(p, first_index);
    put16(p + 4, n);
    p[6] = flags;
    p[7] = 0;
    std::memcpy(p + DATA_HDR_LEN, samples, static_cast<std::size_t>(n) * SAMPLE_BYTES);
    return finish(out, TYPE_DATA, static_cast<uint16_t>(DATA_HDR_LEN + n * SAMPLE_BYTES));
}

std::size_t build_text(uint8_t* out, const char* text)
{
    std::size_t n = std::strlen(text);
    if (n > TEXT_MAX) n = TEXT_MAX;
    std::memcpy(out + HDR_LEN, text, n);
    return finish(out, TYPE_TEXT, static_cast<uint16_t>(n));
}

std::size_t build_config(uint8_t* out, const ConfigInfo& c)
{
    uint8_t* p = out + HDR_LEN;
    put32(p, c.clkin_hz);
    put16(p + 4, c.osr);
    p[6] = c.gain[0];
    p[7] = c.gain[1];
    p[8] = c.gain[2];
    p[9] = c.gain[3];
    p[10] = c.mux;
    p[11] = c.dcblock;
    p[12] = c.pwr;
    p[13] = 0;
    put16(p + 14, c.block_samples);
    return finish(out, TYPE_CONFIG, static_cast<uint16_t>(CONFIG_LEN));
}

} // namespace pearl::proto
