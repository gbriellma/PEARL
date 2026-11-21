#include "inputs.hpp"

#include "hardware/adc.h"
#include "hardware/gpio.h"

#include "config.hpp"

namespace pearl::inputs
{

using ui::Key;

namespace
{
constexpr uint32_t DEBOUNCE_MS = 20;
constexpr uint32_t LONG_MS = 700;
constexpr uint32_t REPEAT_FIRST_MS = 450;
constexpr uint32_t REPEAT_MS = 150;
constexpr int JOY_ON = 1100;  // deflexao para ativar (de ~2048)
constexpr int JOY_OFF = 600;  // deflexao para soltar

struct Button
{
    unsigned pin;
    Key shrt, lng;
    bool stable = false;   // pressionado (debounced)
    bool last_raw = false;
    uint32_t t_change = 0;
    uint32_t t_press = 0;
    bool long_sent = false;
};

Button g_btn[3] = {{cfg::BTN_A_PIN, Key::A, Key::ALong},
                   {cfg::BTN_B_PIN, Key::B, Key::BLong},
                   {cfg::JOY_SW_PIN, Key::J, Key::JLong}};

int g_cx = 2048, g_cy = 2048;
uint16_t g_rx = 2048, g_ry = 2048;
bool g_swap = false, g_inv_x = false, g_inv_y = false;
Key g_dir = Key::None;
uint32_t g_dir_t = 0, g_dir_next = 0;
uint32_t g_last_adc = 0;
uint32_t g_activity = 0;

Key g_q[8];
unsigned g_qh = 0, g_qt = 0;
void push(Key k)
{
    if (g_qh - g_qt < 8) g_q[g_qh++ & 7] = k;
}

uint16_t read_axis(unsigned ch)
{
    adc_select_input(ch);
    return adc_read();
}
} // namespace

void init()
{
    for (auto& b : g_btn) {
        gpio_init(b.pin);
        gpio_set_dir(b.pin, GPIO_IN);
        gpio_pull_up(b.pin);
    }
    adc_init();
    adc_gpio_init(cfg::JOY_X_PIN);
    adc_gpio_init(cfg::JOY_Y_PIN);
    uint32_t sx = 0, sy = 0;
    for (int i = 0; i < 16; ++i) {
        sx += read_axis(cfg::JOY_X_ADC);
        sy += read_axis(cfg::JOY_Y_ADC);
    }
    g_cx = static_cast<int>(sx / 16);
    g_cy = static_cast<int>(sy / 16);
    // centro absurdo (joystick segurado no boot) -> usa o nominal
    if (g_cx < 1200 || g_cx > 2900) g_cx = 2048;
    if (g_cy < 1200 || g_cy > 2900) g_cy = 2048;
}

void set_mapping(bool swap_xy, bool invert_x, bool invert_y)
{
    g_swap = swap_xy;
    g_inv_x = invert_x;
    g_inv_y = invert_y;
}

Key poll(uint32_t now)
{
    // ---- botoes ----
    for (auto& b : g_btn) {
        bool raw = !gpio_get(b.pin); // ativo em nivel baixo
        if (raw != b.last_raw) {
            b.last_raw = raw;
            b.t_change = now;
        }
        if (raw != b.stable && (now - b.t_change) >= DEBOUNCE_MS) {
            b.stable = raw;
            g_activity = now;
            if (raw) {
                b.t_press = now;
                b.long_sent = false;
            } else if (!b.long_sent) {
                push(b.shrt);
            }
        }
        if (b.stable && !b.long_sent && (now - b.t_press) >= LONG_MS) {
            b.long_sent = true;
            push(b.lng);
        }
    }

    // ---- joystick (a cada 10 ms) ----
    if (now - g_last_adc >= 10) {
        g_last_adc = now;
        g_rx = read_axis(cfg::JOY_X_ADC);
        g_ry = read_axis(cfg::JOY_Y_ADC);
        int dx = static_cast<int>(g_rx) - g_cx;
        int dy = static_cast<int>(g_ry) - g_cy;
        if (g_swap) {
            int t = dx;
            dx = dy;
            dy = t;
        }
        if (g_inv_x) dx = -dx;
        if (g_inv_y) dy = -dy;
        int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
        Key d = Key::None;
        int th = (g_dir == Key::None) ? JOY_ON : JOY_OFF;
        if (ax >= ay && ax > th) d = dx > 0 ? Key::Right : Key::Left;
        else if (ay > ax && ay > th) d = dy > 0 ? Key::Up : Key::Down;
        if (d != g_dir) {
            g_dir = d;
            g_dir_t = now;
            if (d != Key::None) {
                push(d);
                g_activity = now;
                g_dir_next = now + REPEAT_FIRST_MS;
            }
        } else if (d != Key::None && static_cast<int32_t>(now - g_dir_next) >= 0) {
            push(d);
            g_activity = now;
            g_dir_next = now + REPEAT_MS;
        }
    }

    if (g_qh != g_qt) return g_q[g_qt++ & 7];
    return Key::None;
}

void raw(uint16_t& x, uint16_t& y, bool& a, bool& b, bool& j)
{
    x = g_rx;
    y = g_ry;
    a = g_btn[0].stable;
    b = g_btn[1].stable;
    j = g_btn[2].stable;
}

uint32_t last_activity_ms() { return g_activity; }

} // namespace pearl::inputs
