#pragma once
/**
 * @file ssd1306.hpp
 * @brief OLED SSD1306 128x64 por I2C com envio INCREMENTAL: cada chamada de
 *        `flush_step()` envia no maximo UMA pagina (128 B, ~3 ms a 400 kHz)
 *        e so as paginas que mudaram. Assim o laco principal nunca fica
 *        bloqueado ~25 ms pelo quadro inteiro (o SD continua sendo atendido)
 *        e o trafego I2C (fonte de interferencia digital) cai ao minimo.
 */
#include <cstdint>

#include "gfx.hpp"

namespace pearl::oled
{

bool init(bool flip);
bool present();
void set_flip(bool flip);
void set_power(bool on);
bool powered();
/// Copia o framebuffer e marca as paginas alteradas.
void submit(const Gfx& g);
/// Envia uma pagina pendente. Retorna true se ainda ha paginas pendentes.
bool flush_step();
bool busy();

} // namespace pearl::oled
