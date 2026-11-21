/**
 * P.E.A.R.L. - firmware de aquisicao para BitDogLab v6 (RP2040)
 * ADS131M04 (4 canais, 24 bits) + microSD + OLED/botoes/joystick + USB.
 *
 *   core1: aquisicao (DRDY -> SPI0 -> anel de blocos)        src/hw/acquisition.cpp
 *   core0: tela, entradas, gravacao FatFs, USB, comandos      src/app/controller.cpp
 */
#include "hardware/clocks.h"
#include "pico/stdlib.h"

#include "config.hpp"
#include "controller.hpp"
#include "resetinfo.hpp"

static pearl::Controller g_controller;

int main()
{
    // 128 MHz = 16 x 8 MHz: CLKIN do ADC por divisao inteira (antes da USB/stdio)
    pearl::resetinfo::capture(); // antes de qualquer coisa: por que reiniciou?
    set_sys_clock_khz(pearl::cfg::SYS_CLOCK_KHZ, true);
    stdio_init_all();
    g_controller.boot();
    g_controller.run();
}
