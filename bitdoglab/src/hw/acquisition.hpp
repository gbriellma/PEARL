#pragma once
/**
 * @file acquisition.hpp
 * @brief Motor de aquisicao no core1 (dedicado).
 *
 *   ADC:  core1 espera a borda de descida do DRDY (GP20, pulso de 0,5 us,
 *         travada no registrador INTR do GPIO) -> le o quadro de
 *         18 bytes no SPI0 (codigo na RAM) -> copia os 12 bytes de amostra
 *         para o bloco atual do anel -> publica o bloco (cheio, 50 ms ou salto).
 *   SIM:  mesmo caminho, mas as amostras vem do SimGen em ritmo de fs.
 *
 * O instante de amostragem e definido pelo ADC (CLKIN / 2*OSR); o core1 so
 * transporta. Cada DRDY recebe um timestamp de 1 us; se o intervalo entre
 * dois DRDY for ~k periodos (k > 1), k-1 conversoes foram perdidas: o indice
 * salta e o proximo bloco leva FLAG_GAP. O core0 (tela, SD, USB) consome os
 * blocos pelo anel SPSC sem travas.
 */
#include <cstdint>

#include "block.hpp"
#include "settings.hpp"

namespace pearl::acq
{

struct Stats
{
    uint32_t drdy;        ///< DRDY vistos desde o start (inclui descartados)
    uint32_t samples;     ///< amostras entregues ao anel
    uint32_t lost;        ///< conversoes perdidas (por tempo entre DRDY)
    uint32_t ring_full;   ///< amostras descartadas porque o anel estava cheio
    uint32_t crc_err;     ///< quadros com CRC do ADC incorreto
    uint32_t no_drdy;     ///< eventos de >200 ms sem DRDY
    uint32_t ring_hw;     ///< ocupacao maxima do anel (blocos)
    uint32_t max_dt_us;   ///< maior intervalo entre DRDY observado
};

/// Inicia o core1 (uma vez, no boot).
void launch();

/// Inicia a aquisicao. fs_hz define o periodo esperado (deteccao de perdas e
/// ritmo do simulador). Para o ADC, chame ads::flush_fifo() antes.
/// ch_mask: canais ligados (bit n = CHn); canal desligado sai como 0 nos blocos.
bool start(Source src, double fs_hz, uint16_t discard, bool check_crc, uint8_t ch_mask = 0x0F);
/// Para e espera o core1 publicar o ultimo bloco parcial.
void stop();
bool running();

/// Consumidor (core0): bloco mais antigo ou nullptr.
const Block* peek();
void pop();
uint32_t used();
constexpr uint32_t capacity() { return static_cast<uint32_t>(cfg::RING_BLOCKS); }

Stats stats();
bool drdy_alarm();

} // namespace pearl::acq
