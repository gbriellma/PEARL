#pragma once
/**
 * @file board.hpp
 * @brief Perifericos simples da BitDogLab: CLKIN do ADC (PWM), LED RGB,
 *        buzzer, relogio de parede (ajustado pela USB) e ID unico.
 */
#include <cstddef>
#include <cstdint>

namespace pearl::board
{

/// Gera o CLKIN do ADS131M04 no GP9 com divisao INTEIRA de clk_sys (sem jitter
/// de divisor fracionario). Retorna a frequencia real em Hz.
uint32_t clkin_start(uint32_t target_hz);
uint32_t clkin_hz();

enum class Led : uint8_t { Off, Blue, Green, Red, Yellow, Cyan, Magenta, White };
void led_init();
void led_set(Led c);

void buzzer_init();
/// Bipe nao bloqueante (desligado por buzzer_service()).
void beep(uint32_t freq_hz, uint32_t ms);
void buzzer_service();

/// Relogio de parede: epoch Unix ajustado pelo comando TIME (sem RTC com bateria).
void time_set_epoch(int64_t epoch_s);
bool time_valid();
int64_t time_epoch();
/// "AAAA-MM-DDTHH:MM:SS" (ou "nao_definido").
void time_iso(char* out, std::size_t n, bool with_T = true);

void unique_id(char* out17);

} // namespace pearl::board
