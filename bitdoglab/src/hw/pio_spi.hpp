#pragma once
/**
 * @file pio_spi.hpp
 * @brief SPI mestre modo 0 (CPOL=0, CPHA=0) implementado no PIO, para pinos
 *        arbitrarios (o microSD esta em GP0..GP3, que tambem podem usar SPI0;
 *        esse periferico ja pertence ao ADC, portanto o SD usa o PIO).
 *
 * Programa (2 instrucoes, 4 ciclos de SM por bit; o mesmo do pico-examples
 * "spi_cpha0"):
 *     out pins, 1  side 0 [1]   ; MOSI muda com SCK baixo
 *     in  pins, 1  side 1 [1]   ; SCK sobe e o MISO e amostrado
 * autopull/autopush de 8 bits, MSB primeiro. SCK = clk_sys / (4 * div).
 */
#include <cstddef>
#include <cstdint>

namespace pearl::pio_spi
{

void init(unsigned pin_sck, unsigned pin_mosi, unsigned pin_miso, uint32_t hz);
/// Muda a frequencia (divisor inteiro, nunca acima de `hz`). Retorna a real.
uint32_t set_hz(uint32_t hz);
uint32_t hz();
/// Transferencia full-duplex. tx == nullptr envia 0xFF; rx == nullptr descarta.
void xfer(const uint8_t* tx, uint8_t* rx, std::size_t n);
uint8_t xfer_byte(uint8_t b);
/// Devolve os pinos ao PIO depois de um teste que os usou como GPIO comum.
void reattach_pins(unsigned pin_sck, unsigned pin_mosi, unsigned pin_miso);
/// Modo de TESTE: passa o transporte do SD para o SPI0 de hardware nos pinos
/// do SD (modo 0), liberando os pinos do ADC (GP16/18/19 viram GPIO de entrada).
/// Desligar devolve o SPI0 ao ADC (modo 1) e os pinos do SD ao PIO.
void use_hw_spi0(bool on);
bool hw_mode();

} // namespace pearl::pio_spi
