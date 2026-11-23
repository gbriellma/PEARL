#include "usb_link.hpp"

#include <cstring>

#include "pico/stdio.h"
#include "pico/stdio/driver.h"
#include "pico/stdio_usb.h"
#include "pico/stdlib.h"
#include "tusb.h"

#include "config.hpp"

namespace pearl::usb
{

namespace
{
uint8_t g_buf[cfg::USB_STAGING_BYTES];
std::size_t g_head = 0; // inicio dos dados pendentes
std::size_t g_len = 0;  // bytes pendentes
uint32_t g_drops = 0;

char g_line[96];
std::size_t g_line_n = 0;
} // namespace

bool connected() { return stdio_usb_connected(); }

bool send(const uint8_t* p, std::size_t n)
{
    if (!connected()) return false;
    if (g_len + n > sizeof(g_buf)) {
        ++g_drops;
        return false;
    }
    // compacta para manter os dados contiguos
    if (g_head + g_len + n > sizeof(g_buf)) {
        std::memmove(g_buf, g_buf + g_head, g_len);
        g_head = 0;
    }
    std::memcpy(g_buf + g_head + g_len, p, n);
    g_len += n;
    return true;
}

void service()
{
    if (!g_len) return;
    if (!connected()) {
        g_head = g_len = 0; // ninguem ouvindo: descarta
        return;
    }
    uint32_t avail = tud_cdc_write_available();
    if (!avail) return;
    std::size_t n = g_len < avail ? g_len : avail;
    // driver da stdio (sem traducao CR/LF); com n <= avail nao bloqueia
    stdio_usb.out_chars(reinterpret_cast<const char*>(g_buf + g_head), static_cast<int>(n));
    g_head += n;
    g_len -= n;
    if (!g_len) g_head = 0;
}

uint32_t drops() { return g_drops; }
void clear_drops() { g_drops = 0; }
std::size_t pending() { return g_len; }

bool read_line(char* out, std::size_t cap)
{
    for (int guard = 0; guard < 64; ++guard) {
        int c = getchar_timeout_us(0);
        if (c < 0) return false;
        if (c == '\r' || c == '\n') {
            if (!g_line_n) continue;
            std::size_t n = g_line_n < cap - 1 ? g_line_n : cap - 1;
            std::memcpy(out, g_line, n);
            out[n] = '\0';
            g_line_n = 0;
            return true;
        }
        if (g_line_n < sizeof(g_line) - 1) g_line[g_line_n++] = static_cast<char>(c);
        else g_line_n = 0; // linha longa demais: descarta
    }
    return false;
}

} // namespace pearl::usb
