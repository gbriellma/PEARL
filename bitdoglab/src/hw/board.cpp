#include "board.hpp"

#include <cstdio>

#include "hardware/clocks.h"
#include "hardware/gpio.h"
#include "hardware/pwm.h"
#include "pico/time.h"
#include "pico/unique_id.h"

#include "config.hpp"
#include "ff.h"

namespace pearl::board
{

// ---------------------------------------------------------------------------
// CLKIN
// ---------------------------------------------------------------------------
namespace
{
uint32_t g_clkin = 0;
}

uint32_t clkin_start(uint32_t target_hz)
{
    const uint32_t sys = clock_get_hz(clk_sys);
    uint32_t n = (sys + target_hz / 2) / target_hz;
    if (n < 2) n = 2;
    while (sys / n > cfg::CLKIN_MAX_HZ) ++n; // nunca acima do maximo do ADC
    const unsigned pin = cfg::ADS_PIN_CLKIN;
    const unsigned slice = pwm_gpio_to_slice_num(pin);
    pwm_config c = pwm_get_default_config();
    pwm_config_set_clkdiv_int(&c, 1);
    pwm_config_set_wrap(&c, static_cast<uint16_t>(n - 1));
    pwm_init(slice, &c, false);
    pwm_set_gpio_level(pin, static_cast<uint16_t>(n / 2)); // duty ~50 % (40..60 % exigido)
    gpio_set_function(pin, GPIO_FUNC_PWM);
    gpio_set_slew_rate(pin, GPIO_SLEW_RATE_FAST);
    gpio_set_drive_strength(pin, GPIO_DRIVE_STRENGTH_4MA);
    pwm_set_enabled(slice, true);
    g_clkin = (sys + n / 2) / n;
    return g_clkin;
}

uint32_t clkin_hz() { return g_clkin; }

// ---------------------------------------------------------------------------
// LED RGB (catodo comum, ativo em nivel alto)
// ---------------------------------------------------------------------------
void led_init()
{
    const unsigned pins[] = {cfg::LED_R_PIN, cfg::LED_G_PIN, cfg::LED_B_PIN};
    for (unsigned p : pins) {
        gpio_init(p);
        gpio_set_dir(p, GPIO_OUT);
        gpio_put(p, false);
    }
}

void led_set(Led c)
{
    bool r = false, g = false, b = false;
    switch (c) {
    case Led::Blue: b = true; break;
    case Led::Green: g = true; break;
    case Led::Red: r = true; break;
    case Led::Yellow: r = g = true; break;
    case Led::Cyan: g = b = true; break;
    case Led::Magenta: r = b = true; break;
    case Led::White: r = g = b = true; break;
    default: break;
    }
    gpio_put(cfg::LED_R_PIN, r);
    gpio_put(cfg::LED_G_PIN, g);
    gpio_put(cfg::LED_B_PIN, b);
}

// ---------------------------------------------------------------------------
// Buzzer (PWM, duty 50 %)
// ---------------------------------------------------------------------------
namespace
{
absolute_time_t g_beep_end;
bool g_beeping = false;
} // namespace

void buzzer_init()
{
    gpio_init(cfg::BUZZER_PIN);
    gpio_set_dir(cfg::BUZZER_PIN, GPIO_OUT);
    gpio_put(cfg::BUZZER_PIN, false);
}

void beep(uint32_t freq_hz, uint32_t ms)
{
    if (!cfg::BEEPS_ENABLED) return;
    const unsigned pin = cfg::BUZZER_PIN;
    const unsigned slice = pwm_gpio_to_slice_num(pin);
    const uint32_t sys = clock_get_hz(clk_sys);
    // divisor para caber em 16 bits: f = sys / (div * (wrap+1))
    uint32_t div = sys / (freq_hz * 4096u) + 1u;
    if (div > 255) div = 255;
    uint32_t wrap = sys / (div * freq_hz) - 1u;
    if (wrap > 65535u) wrap = 65535u;
    pwm_config c = pwm_get_default_config();
    pwm_config_set_clkdiv_int(&c, div);
    pwm_config_set_wrap(&c, static_cast<uint16_t>(wrap));
    pwm_init(slice, &c, false);
    pwm_set_gpio_level(pin, static_cast<uint16_t>(wrap / 2));
    gpio_set_function(pin, GPIO_FUNC_PWM);
    pwm_set_enabled(slice, true);
    g_beep_end = make_timeout_time_ms(ms);
    g_beeping = true;
}

void buzzer_service()
{
    if (g_beeping && time_reached(g_beep_end)) {
        pwm_set_enabled(pwm_gpio_to_slice_num(cfg::BUZZER_PIN), false);
        gpio_init(cfg::BUZZER_PIN);
        gpio_set_dir(cfg::BUZZER_PIN, GPIO_OUT);
        gpio_put(cfg::BUZZER_PIN, false);
        g_beeping = false;
    }
}

// ---------------------------------------------------------------------------
// Relogio de parede
// ---------------------------------------------------------------------------
namespace
{
bool g_time_valid = false;
int64_t g_epoch_at_set = 0;
uint64_t g_us_at_set = 0;

// dias desde 1970-01-01 -> data civil (H. Hinnant, "chrono-Compatible Low-Level Date Algorithms")
void civil_from_days(int64_t z, int& y, unsigned& m, unsigned& d)
{
    z += 719468;
    const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = static_cast<unsigned>(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const int64_t yy = static_cast<int64_t>(yoe) + era * 400;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    d = doy - (153 * mp + 2) / 5 + 1;
    m = mp < 10 ? mp + 3 : mp - 9;
    y = static_cast<int>(yy + (m <= 2));
}

struct Civil
{
    int y;
    unsigned mo, d, h, mi, s;
};

Civil to_civil(int64_t epoch)
{
    Civil c{};
    int64_t days = epoch / 86400;
    int64_t rem = epoch % 86400;
    if (rem < 0) {
        rem += 86400;
        --days;
    }
    civil_from_days(days, c.y, c.mo, c.d);
    c.h = static_cast<unsigned>(rem / 3600);
    c.mi = static_cast<unsigned>((rem / 60) % 60);
    c.s = static_cast<unsigned>(rem % 60);
    return c;
}
} // namespace

void time_set_epoch(int64_t epoch_s)
{
    g_epoch_at_set = epoch_s;
    g_us_at_set = time_us_64();
    g_time_valid = true;
}

bool time_valid() { return g_time_valid; }

int64_t time_epoch()
{
    if (!g_time_valid) return 0;
    return g_epoch_at_set + static_cast<int64_t>((time_us_64() - g_us_at_set) / 1000000u);
}

void time_iso(char* out, std::size_t n, bool with_T)
{
    if (!g_time_valid) {
        std::snprintf(out, n, "nao_definido");
        return;
    }
    Civil c = to_civil(time_epoch());
    std::snprintf(out, n, "%04d-%02u-%02u%c%02u:%02u:%02u", c.y, c.mo, c.d, with_T ? 'T' : ' ', c.h, c.mi, c.s);
}

void unique_id(char* out17)
{
    pico_get_unique_board_id_string(out17, 17);
}

} // namespace pearl::board

// FatFs: carimbo de data/hora dos arquivos (FAT: ano desde 1980, segundos/2)
extern "C" DWORD get_fattime(void)
{
    using namespace pearl::board;
    if (!time_valid()) return (static_cast<DWORD>(2026 - 1980) << 25) | (1u << 21) | (1u << 16);
    char buf[24];
    time_iso(buf, sizeof(buf));
    int y = 0;
    unsigned mo = 1, d = 1, h = 0, mi = 0, s = 0;
    std::sscanf(buf, "%d-%u-%uT%u:%u:%u", &y, &mo, &d, &h, &mi, &s);
    if (y < 1980) y = 1980;
    return (static_cast<DWORD>(y - 1980) << 25) | (static_cast<DWORD>(mo) << 21) | (static_cast<DWORD>(d) << 16) |
           (static_cast<DWORD>(h) << 11) | (static_cast<DWORD>(mi) << 5) | (static_cast<DWORD>(s / 2));
}
