#pragma once
/**
 * @file protocol.hpp
 * @brief Formato de pacote binario - IDENTICO ao do firmware do XIAO, para que
 *        tools/capture.py, live_plot.py e analyze.py funcionem sem mudanca.
 *        O MESMO formato e usado nos arquivos .bin do cartao SD.
 *
 *   [0]    0xA5
 *   [1]    0x5A
 *   [2]    tipo        (1 = DATA, 2 = TEXT, 3 = CONFIG)
 *   [3]    reservado (0)
 *   [4..5] tamanho do payload (u16 LE)
 *   [6..]  payload
 *   [..]   CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF) dos bytes [2 .. fim do payload], u16 LE
 *
 * DATA   : u32 indice da 1a amostra | u16 n | u8 flags | u8 0 | n x (4 canais x int24 big-endian)
 *          flags: bit0 = erro de CRC do ADC em alguma amostra do bloco
 *                 bit1 = dados SIMULADOS (gerador interno, nao e sinal fisico)
 *                 bit2 = o bloco comeca depois de uma perda (indice saltou)
 *          O indice conta conversoes desde o inicio; salto de indice = amostras perdidas.
 * TEXT   : ASCII (respostas, estatisticas, metadados "META ..." e "END ..." nos arquivos)
 * CONFIG : u32 CLKIN Hz | u16 OSR | u8 ganho[4] | u8 mux | u8 dcblock | u8 pwr | u8 0 | u16 amostras/bloco
 *          fs = CLKIN / (2 * OSR); LSB(V) = 1,2 / (ganho * 2^23)
 */
#include <cstddef>
#include <cstdint>

namespace pearl::proto
{

constexpr uint8_t SYNC0 = 0xA5;
constexpr uint8_t SYNC1 = 0x5A;
constexpr uint8_t TYPE_DATA = 1;
constexpr uint8_t TYPE_TEXT = 2;
constexpr uint8_t TYPE_CONFIG = 3;

constexpr uint8_t FLAG_ADC_CRC = 0x01;
constexpr uint8_t FLAG_SIMULATED = 0x02;
constexpr uint8_t FLAG_GAP = 0x04;

constexpr std::size_t HDR_LEN = 6;
constexpr std::size_t CRC_LEN = 2;
constexpr std::size_t DATA_HDR_LEN = 8;
constexpr std::size_t SAMPLE_BYTES = 12;
constexpr std::size_t CONFIG_LEN = 16;
constexpr std::size_t TEXT_MAX = 240;
/// Os parsers Python descartam pacotes com payload > 4096 (falso sincronismo).
constexpr std::size_t MAX_PAYLOAD = 4096;

constexpr std::size_t data_packet_size(std::size_t n) { return HDR_LEN + DATA_HDR_LEN + n * SAMPLE_BYTES + CRC_LEN; }
constexpr std::size_t text_packet_max() { return HDR_LEN + TEXT_MAX + CRC_LEN; }
constexpr std::size_t config_packet_size() { return HDR_LEN + CONFIG_LEN + CRC_LEN; }

struct ConfigInfo
{
    uint32_t clkin_hz;
    uint16_t osr;
    uint8_t gain[4];
    uint8_t mux;
    uint8_t dcblock;
    uint8_t pwr;
    uint16_t block_samples;
};

uint16_t crc16_ccitt(const uint8_t* data, std::size_t n, uint16_t crc = 0xFFFF);

/// Pacote DATA completo em `out` (tamanho data_packet_size(n)). Retorna o tamanho.
std::size_t build_data(uint8_t* out, uint32_t first_index, uint16_t n, uint8_t flags, const uint8_t* samples);
std::size_t build_text(uint8_t* out, const char* text);
std::size_t build_config(uint8_t* out, const ConfigInfo& cfg);

} // namespace pearl::proto
