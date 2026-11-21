#pragma once
/**
 * @file sd_card.hpp
 * @brief Cartao SD/SDHC/SDXC em modo SPI sobre o PIO (SD Physical Layer
 *        Simplified Specification, cap. 7). Estrutura classica do "mmc" de
 *        ChaN: CMD0 -> CMD8 -> ACMD41 (HCS) -> CMD58 (CCS) -> CMD16.
 *        Leitura CMD17/CMD18, escrita CMD24/CMD25 (multi-bloco) com ACMD23.
 */
#include <cstdint>

namespace pearl::sd
{

enum Type : uint8_t { NONE = 0, SDSC_V1 = 1, SDSC_V2 = 2, SDHC = 3 };

/// Configura pinos e PIO (uma vez).
void hw_init();
/// Inicializa o cartao. true se pronto.
bool init();
bool ready();
/// Escolhe o clock de operacao (4/2/1 MHz) pelo transporte atual. Usado ao
/// voltar do SPI de hardware para o PIO.
bool retune();
/// Marca como nao inicializado (forca init completo no proximo f_mount).
void invalidate();
Type type();
uint32_t sectors();
uint32_t crc_errors();
uint32_t retries();
bool read(uint8_t* buf, uint32_t lba, uint32_t count);
bool write(const uint8_t* buf, uint32_t lba, uint32_t count);
bool sync();
const char* last_error();
/// Teste de fiacao (bloqueante, ~25 s): mede o MISO com pull-up/pull-down
/// (CS alto e baixo) e depois liga/desliga MOSI, SCK e CS um de cada vez,
/// devagar, para conferir com multimetro no modulo. `show` desenha 3 linhas.
void pin_test(void (*show)(const char*, const char*, const char*));

} // namespace pearl::sd
