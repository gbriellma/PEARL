#pragma once
/**
 * @file resetinfo.hpp
 * @brief Por que a placa reiniciou? Le os registradores de causa de reset do
 *        RP2040 e uma "migalha" (fase do laco principal) gravada no registrador
 *        SCRATCH0 do watchdog, que sobrevive a um reset do watchdog. Assim, se
 *        o watchdog disparar, sabemos em qual parte do codigo o laco travou.
 */
#include <cstdint>

namespace pearl::resetinfo
{

enum Phase : uint8_t {
    PH_BOOT = 1, PH_USB_CMD, PH_BLOCKS, PH_DEFERRED, PH_INPUTS, PH_FFT, PH_DISPLAY, PH_USB_OUT, PH_LED,
    PH_SD_MOUNT = 20, PH_SD_BENCH, PH_REC_START, PH_REC_STOP, PH_ACQ, PH_ADC_INIT,
};

/// Chamar no inicio do main(), antes de habilitar o watchdog.
void capture();
/// Texto curto: "energia", "RUN/reset", "WDT fase 7 (3x)", "reboot sw".
const char* text();
bool was_watchdog();

namespace detail { void mark(uint8_t p); }
inline void mark(Phase p) { detail::mark(static_cast<uint8_t>(p)); }

} // namespace pearl::resetinfo
