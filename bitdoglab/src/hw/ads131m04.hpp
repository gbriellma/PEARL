#pragma once
/**
 * @file ads131m04.hpp
 * @brief Driver do ADS131M04 no SPI0 do RP2040 (modo 1, palavras de 24 bits,
 *        quadro de 6 palavras = 18 bytes). Acesso a registradores por polling,
 *        SOMENTE com a aquisicao parada (o core1 usa o mesmo SPI ao adquirir).
 */
#include <cstddef>
#include <cstdint>

namespace pearl::ads
{

struct Config
{
    uint8_t gain[4];  ///< 1..128
    uint16_t osr;     ///< 128..16256
    uint8_t mux;      ///< 0 entradas, 1 curto
    uint8_t dcblock;  ///< 0..15
    uint8_t pwr;      ///< 2 = alta resolucao
    uint8_t ch_mask;  ///< canais ligados (bit n = CHn -> CHn_EN)
};

/// SPI0 + CS + DRDY. Chamar depois do CLKIN estar rodando.
void hw_init();

/// Quadro completo (18 bytes) com CS baixo. Executa da RAM (usado pelo core1).
void frame(const uint8_t* tx, uint8_t* rx);
/// Nivel do pino DRDY.
bool drdy_level();

/// Reset por comando + ID + programacao completa. Mensagem curta em `log`.
bool begin(const Config& c, char* log, std::size_t cap);
/// Reprograma ganho/OSR/MUX/DC-block (sem reset).
bool apply(const Config& c);
bool read_reg(uint8_t addr, uint16_t* v);
bool write_reg(uint8_t addr, uint16_t v); ///< confirma por ACK e leitura de volta
/// Le 2 quadros: esvazia o FIFO de 2 amostras do ADC (SBAS890D 8.5.1.9.1).
void flush_fifo();
uint16_t last_id();
bool present(); ///< ultimo ID lido tinha o byte alto 0x24
void dump(char* out, std::size_t cap);
/// Diagnostico eletrico quando o ADC nao responde (aquisicao PARADA):
/// niveis dos pinos com pull-up/pull-down internos, pulsos de DRDY, CLKIN,
/// e leitura do ID a 1 MHz e a 8 MHz. Texto compacto (cabe no OLED).
void diagnose(char* out, std::size_t cap);

} // namespace pearl::ads
