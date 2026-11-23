#pragma once
/**
 * @file block.hpp
 * @brief Bloco de amostras trocado entre o core1 (aquisicao) e o core0
 *        (tela, SD, USB). Os bytes de amostra sao copiados SEM conversao do
 *        quadro do ADS131M04: 4 canais x int24 big-endian (two's complement),
 *        exatamente o payload do pacote DATA.
 */
#include <cstddef>
#include <cstdint>

#include "config.hpp"

namespace pearl
{

struct Block
{
    uint32_t first_index; ///< indice da 1a conversao (conta desde o START, inclui perdas)
    uint16_t n;           ///< amostras validas no bloco
    uint8_t flags;        ///< proto::FLAG_*
    uint8_t reserved;
    uint32_t t_first_us;  ///< instante (timer de 1 us) do DRDY da 1a amostra
    uint8_t data[cfg::BLOCK_SAMPLES * cfg::SAMPLE_BYTES];
};

/// Converte int24 big-endian (3 bytes) em int32 com sinal.
inline int32_t int24_be(const uint8_t* p)
{
    int32_t v = (static_cast<int32_t>(p[0]) << 16) | (static_cast<int32_t>(p[1]) << 8) | static_cast<int32_t>(p[2]);
    return (v ^ 0x800000) - 0x800000;
}

inline int32_t sample_at(const Block& b, std::size_t i, std::size_t ch)
{
    return int24_be(b.data + i * cfg::SAMPLE_BYTES + ch * 3);
}

inline void put_int24_be(uint8_t* p, int32_t v)
{
    if (v > 8388607) v = 8388607;
    if (v < -8388608) v = -8388608;
    uint32_t u = static_cast<uint32_t>(v) & 0xFFFFFFu;
    p[0] = static_cast<uint8_t>(u >> 16);
    p[1] = static_cast<uint8_t>(u >> 8);
    p[2] = static_cast<uint8_t>(u);
}

constexpr int32_t FULL_SCALE_COUNTS = 8388608; ///< 2^23
/// |x| >= este valor conta como saturacao (99,99 % FS).
constexpr int32_t CLIP_COUNTS = 8387770;

} // namespace pearl
