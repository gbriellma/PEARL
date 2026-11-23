#include "ssd1306.hpp"

#include <cstring>

#include "hardware/gpio.h"
#include "hardware/i2c.h"

#include "config.hpp"

namespace pearl::oled
{

namespace
{
inline i2c_inst_t* bus() { return cfg::OLED_I2C_INDEX == 0 ? i2c0 : i2c1; }

bool g_present = false;
bool g_on = true;
uint8_t g_sent[Gfx::PAGES][Gfx::W];
uint8_t g_next[Gfx::PAGES][Gfx::W];
uint8_t g_dirty = 0; // 1 bit por pagina
bool g_force = true;

bool cmds(const uint8_t* c, unsigned n)
{
    uint8_t buf[32];
    buf[0] = 0x00; // Co=0, D/C#=0 -> comandos
    std::memcpy(buf + 1, c, n);
    int r = i2c_write_timeout_us(bus(), cfg::OLED_ADDR, buf, n + 1, false, 20000);
    return r == static_cast<int>(n + 1);
}

bool cmd1(uint8_t c) { return cmds(&c, 1); }
} // namespace

bool init(bool flip)
{
    i2c_init(bus(), cfg::OLED_I2C_HZ);
    gpio_set_function(cfg::OLED_PIN_SDA, GPIO_FUNC_I2C);
    gpio_set_function(cfg::OLED_PIN_SCL, GPIO_FUNC_I2C);
    gpio_pull_up(cfg::OLED_PIN_SDA);
    gpio_pull_up(cfg::OLED_PIN_SCL);

    // Sequencia de inicializacao do datasheet SSD1306 (128x64, bomba de carga interna)
    const uint8_t seq[] = {
        0xAE,       // display off
        0xD5, 0x80, // clock
        0xA8, 0x3F, // multiplex 64
        0xD3, 0x00, // offset
        0x40,       // linha inicial 0
        0x8D, 0x14, // charge pump on
        0x20, 0x00, // enderecamento horizontal
        0xA1,       // segment remap
        0xC8,       // varredura COM invertida
        0xDA, 0x12, // pinos COM
        0x81, 0xCF, // contraste
        0xD9, 0xF1, // pre-carga
        0xDB, 0x40, // VCOMH
        0xA4,       // segue a RAM
        0xA6,       // normal (nao invertido)
    };
    g_present = cmds(seq, sizeof(seq));
    if (!g_present) return false;
    set_flip(flip);
    std::memset(g_sent, 0, sizeof(g_sent));
    g_force = true;
    g_dirty = 0xFF;
    cmd1(0xAF); // display on
    g_on = true;
    return true;
}

bool present() { return g_present; }

void set_flip(bool flip)
{
    if (!g_present) return;
    cmd1(flip ? 0xA0 : 0xA1);
    cmd1(flip ? 0xC0 : 0xC8);
    g_force = true;
    g_dirty = 0xFF;
}

void set_power(bool on)
{
    if (!g_present || on == g_on) return;
    cmd1(on ? 0xAF : 0xAE);
    g_on = on;
}

bool powered() { return g_on; }

void submit(const Gfx& g)
{
    for (int p = 0; p < Gfx::PAGES; ++p) {
        std::memcpy(g_next[p], g.page(p), Gfx::W);
        if (g_force || std::memcmp(g_next[p], g_sent[p], Gfx::W) != 0) g_dirty |= static_cast<uint8_t>(1u << p);
    }
    g_force = false;
}

bool flush_step()
{
    if (!g_present || !g_dirty) return false;
    int p = 0;
    while (!(g_dirty & (1u << p))) ++p;
    const uint8_t win[] = {0x21, 0, 127, 0x22, static_cast<uint8_t>(p), static_cast<uint8_t>(p)};
    if (cmds(win, sizeof(win))) {
        uint8_t buf[Gfx::W + 1];
        buf[0] = 0x40; // dados
        std::memcpy(buf + 1, g_next[p], Gfx::W);
        if (i2c_write_timeout_us(bus(), cfg::OLED_ADDR, buf, sizeof(buf), false, 20000) == static_cast<int>(sizeof(buf)))
            std::memcpy(g_sent[p], g_next[p], Gfx::W);
    }
    g_dirty &= static_cast<uint8_t>(~(1u << p));
    return g_dirty != 0;
}

bool busy() { return g_dirty != 0; }

} // namespace pearl::oled
