#pragma once
/**
 * @file inputs.hpp
 * @brief Botoes A/B, botao do joystick e eixos do joystick -> eventos de tecla.
 *  - debounce de 20 ms; toque curto (< 700 ms) ao soltar; toque longo ao atingir 700 ms
 *  - joystick: centro calibrado no boot, histerese, repeticao (450 ms, depois 150 ms)
 */
#include <cstdint>

#include "ui.hpp"

namespace pearl::inputs
{

void init();
void set_mapping(bool swap_xy, bool invert_x, bool invert_y);
/// Atualiza o estado e devolve o proximo evento (Key::None se nao houver).
ui::Key poll(uint32_t now_ms);
void raw(uint16_t& x, uint16_t& y, bool& a, bool& b, bool& j);
/// Instante (ms) da ultima atividade do usuario.
uint32_t last_activity_ms();

} // namespace pearl::inputs
