#include "resetinfo.hpp"

#include <cstdio>

#include "hardware/structs/vreg_and_chip_reset.h"
#include "hardware/structs/watchdog.h"

namespace pearl::resetinfo
{

namespace
{
constexpr uint32_t MAGIC = 0xB0C00000u;
char g_text[24] = "?";
bool g_wdt = false;
} // namespace

void capture()
{
    const uint32_t reason = watchdog_hw->reason;           // bit0 TIMER, bit1 FORCE
    const uint32_t chip = vreg_and_chip_reset_hw->chip_reset;
    const uint32_t crumb = watchdog_hw->scratch[0];
    uint32_t count = watchdog_hw->scratch[1];
    if ((count & 0xFFFF0000u) != MAGIC) count = MAGIC;

    const bool our_crumb = (crumb & 0xFFFF0000u) == MAGIC && (crumb & 0xFFu) != 0u;
    if ((reason & WATCHDOG_REASON_TIMER_BITS) && !our_crumb) {
        // o bootloader (gravacao UF2 / BOOTSEL) tambem reinicia pelo watchdog,
        // mas sem a nossa marca: nao e travamento do firmware
        std::snprintf(g_text, sizeof(g_text), "gravacao/BOOTSEL");
    } else if (reason & WATCHDOG_REASON_TIMER_BITS) {
        g_wdt = true;
        count = MAGIC | ((count + 1) & 0xFFFFu);
        unsigned phase = ((crumb & 0xFFFF0000u) == MAGIC) ? (crumb & 0xFFu) : 0u;
        std::snprintf(g_text, sizeof(g_text), "WDT fase %u (%lux)", phase,
                      static_cast<unsigned long>(count & 0xFFFFu));
    } else if (reason & WATCHDOG_REASON_FORCE_BITS) {
        std::snprintf(g_text, sizeof(g_text), "reboot sw/USB");
    } else if (chip & VREG_AND_CHIP_RESET_CHIP_RESET_HAD_RUN_BITS) {
        std::snprintf(g_text, sizeof(g_text), "pino RUN (reset)");
    } else if (chip & VREG_AND_CHIP_RESET_CHIP_RESET_HAD_POR_BITS) {
        std::snprintf(g_text, sizeof(g_text), "energia (POR/BOD)");
        count = MAGIC;
    } else {
        std::snprintf(g_text, sizeof(g_text), "outro %02lX/%06lX", static_cast<unsigned long>(reason),
                      static_cast<unsigned long>(chip));
    }
    watchdog_hw->scratch[1] = count;
    detail::mark(PH_BOOT);
}

const char* text() { return g_text; }
bool was_watchdog() { return g_wdt; }

namespace detail
{
void mark(uint8_t p) { watchdog_hw->scratch[0] = MAGIC | p; }
} // namespace detail

} // namespace pearl::resetinfo
