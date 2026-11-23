#include "acquisition.hpp"

#include "hardware/gpio.h"
#include "hardware/structs/io_bank0.h"
#include "hardware/structs/sio.h"
#include "hardware/structs/timer.h"
#include "hardware/sync.h"
#include "pico/multicore.h"
#include "pico/stdlib.h"

#include "ads131m04.hpp"
#include "ads131m04_regs.hpp"
#include "protocol.hpp"
#include "simgen.hpp"

namespace pearl::acq
{

namespace
{
constexpr uint32_t MASK = cfg::RING_BLOCKS - 1;

Block g_ring[cfg::RING_BLOCKS];
volatile uint32_t g_head = 0; // escrito pelo core1
volatile uint32_t g_tail = 0; // escrito pelo core0

volatile bool g_req_run = false; // core0 -> core1
volatile bool g_running = false; // core1 -> core0

struct Params
{
    Source src;
    uint32_t period_ns;
    uint16_t discard;
    bool check_crc;
    double fs;
} g_p;

volatile uint32_t s_drdy, s_samples, s_lost, s_full, s_crc, s_nodrdy, s_hw, s_maxdt;
volatile bool s_alarm = false;

uint16_t g_crc_tab[256];
/// 0xFF = byte de canal ligado, 0x00 = desligado (montado em start()).
uint8_t g_keep[12] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
SimGen g_sim;

// ---------------------------------------------------------------- produtor (core1)
Block* g_cur = nullptr;
uint32_t g_blk_t0 = 0;
bool g_pending_gap = false;

inline uint32_t now_us() { return timer_hw->timerawl; }

void __no_inline_not_in_flash_func(publish)()
{
    if (g_cur && g_cur->n) {
        __dmb(); // dados do bloco visiveis antes do indice
        g_head = g_head + 1;
        uint32_t used = g_head - g_tail;
        if (used > s_hw) s_hw = used;
    }
    g_cur = nullptr;
}

inline bool __not_in_flash_func(push)(const uint8_t* s12, uint32_t idx, uint32_t t, uint8_t flags)
{
    if (!g_cur) {
        if (g_head - g_tail >= cfg::RING_BLOCKS) {
            ++s_full;
            g_pending_gap = true;
            return false;
        }
        g_cur = &g_ring[g_head & MASK];
        g_cur->first_index = idx;
        g_cur->n = 0;
        g_cur->flags = static_cast<uint8_t>((g_pending_gap ? proto::FLAG_GAP : 0) |
                                            (g_p.src == Source::Sim ? proto::FLAG_SIMULATED : 0));
        g_cur->t_first_us = t;
        g_blk_t0 = t;
        g_pending_gap = false;
    }
    uint8_t* d = g_cur->data + static_cast<uint32_t>(g_cur->n) * cfg::SAMPLE_BYTES;
    // Canal desligado sai como 0, seja qual for a palavra do ADC.
    for (int i = 0; i < 12; ++i) d[i] = static_cast<uint8_t>(s12[i] & g_keep[i]);
    g_cur->flags |= flags;
    ++g_cur->n;
    ++s_samples;
    if (g_cur->n >= cfg::BLOCK_SAMPLES) publish();
    return true;
}

uint16_t __not_in_flash_func(crc16)(const uint8_t* p, int n)
{
    uint16_t c = 0xFFFF;
    while (n--) c = static_cast<uint16_t>((c << 8) ^ g_crc_tab[static_cast<uint8_t>((c >> 8) ^ *p++)]);
    return c;
}

void __no_inline_not_in_flash_func(run_adc)()
{
    // O pulso de DRDY dura so 4 tCLKIN = 0,5 us (SBAS890D, tabela 6.7, tw(DRL)).
    // Em vez de depender da velocidade do polling, usa a deteccao de borda do
    // proprio banco de GPIO: o bit EDGE_LOW do registrador INTR "bruto" fica
    // travado ate ser apagado, mesmo sem a interrupcao habilitada.
    io_rw_32* intr = &io_bank0_hw->intr[cfg::ADS_PIN_DRDY / 8];
    const uint32_t edge = static_cast<uint32_t>(GPIO_IRQ_EDGE_FALL) << (4 * (cfg::ADS_PIN_DRDY % 8));
    const uint32_t period_ns = g_p.period_ns;
    uint8_t rx[ADS_FRAME_BYTES];
    uint32_t discard = g_p.discard;
    uint32_t idx = 0;
    uint32_t t_last = 0;
    bool have_last = false;
    uint32_t t_alive = now_us();
    *intr = edge; // descarta borda antiga

    while (g_req_run) {
        uint32_t t = now_us();
        if (*intr & edge) { // houve borda de descida do DRDY
            *intr = edge;   // escrever 1 apaga
            ads::frame(nullptr, rx);
            ++s_drdy;
            t_alive = t;
            s_alarm = false;
            if (discard) {
                --discard;
                t_last = t;
                have_last = true;
                continue;
            }
            if (have_last) {
                uint32_t dt = t - t_last;
                if (dt > s_maxdt) s_maxdt = dt;
                // dt ~ k periodos -> k-1 conversoes perdidas (o ADC pula um pulso se
                // uma leitura nao acontece; SBAS890D 8.5.1.5)
                if (dt >= 1'000'000u || dt * 2000u >= 3u * period_ns) {
                    uint32_t k = static_cast<uint32_t>((static_cast<uint64_t>(dt) * 1000u + period_ns / 2) / period_ns);
                    if (k > 1) {
                        s_lost += k - 1;
                        idx += k - 1;
                        publish();
                        g_pending_gap = true;
                    }
                }
            }
            t_last = t;
            have_last = true;
            uint8_t fl = 0;
            if (g_p.check_crc) {
                // CRC-CCITT, semente FFFFh, sobre todas as palavras antes do CRC (SBAS890D 8.3.12)
                uint16_t got = static_cast<uint16_t>((rx[15] << 8) | rx[16]);
                if (crc16(rx, 15) != got) {
                    ++s_crc;
                    fl = proto::FLAG_ADC_CRC;
                }
            }
            push(rx + 3, idx, t, fl); // anel cheio: amostra perdida, proximo bloco marca GAP
            ++idx;
        } else {
            if (g_cur && (t - g_blk_t0) >= cfg::BLOCK_TIMEOUT_US) publish();
            if ((t - t_alive) >= cfg::DRDY_TIMEOUT_US) {
                ++s_nodrdy;
                s_alarm = true;
                t_alive = t;
            }
        }
    }
    publish();
}

void run_sim()
{
    g_sim.configure(g_p.fs);
    const uint64_t period_ns = g_p.period_ns;
    uint64_t t_next = time_us_64() * 1000u;
    uint32_t idx = 0;
    uint8_t s12[12];
    while (g_req_run) {
        uint64_t now = time_us_64() * 1000u;
        if (now < t_next) {
            uint32_t t = now_us();
            if (g_cur && (t - g_blk_t0) >= cfg::BLOCK_TIMEOUT_US) publish();
            continue;
        }
        t_next += period_ns;
        if (now > t_next + 1000u * period_ns) { // atraso enorme: ressincroniza e conta perdas
            uint64_t k = (now - t_next) / period_ns;
            s_lost += static_cast<uint32_t>(k);
            idx += static_cast<uint32_t>(k);
            t_next += k * period_ns;
            publish();
            g_pending_gap = true;
        }
        g_sim.next(s12);
        ++s_drdy;
        push(s12, idx, now_us(), 0);
        ++idx;
    }
    publish();
}

void core1_main()
{
    for (int i = 0; i < 256; ++i) {
        uint16_t c = static_cast<uint16_t>(i << 8);
        for (int b = 0; b < 8; ++b) c = (c & 0x8000) ? static_cast<uint16_t>((c << 1) ^ 0x1021) : static_cast<uint16_t>(c << 1);
        g_crc_tab[i] = c;
    }
    for (;;) {
        while (!g_req_run) tight_loop_contents();
        __dmb();
        g_running = true;
        g_cur = nullptr;
        g_pending_gap = false;
        if (g_p.src == Source::Adc) run_adc();
        else run_sim();
        __dmb();
        g_running = false;
        while (g_req_run) tight_loop_contents();
    }
}
} // namespace

void launch()
{
    SimGen::init_table();
    multicore_launch_core1(core1_main);
}

bool start(Source src, double fs_hz, uint16_t discard, bool check_crc, uint8_t ch_mask)
{
    if (g_req_run) stop();
    if (fs_hz <= 0) return false;
    g_head = 0;
    g_tail = 0;
    s_drdy = s_samples = s_lost = s_full = s_crc = s_nodrdy = s_hw = s_maxdt = 0;
    s_alarm = false;
    g_p.src = src;
    g_p.fs = fs_hz;
    g_p.period_ns = static_cast<uint32_t>(1e9 / fs_hz + 0.5);
    g_p.discard = src == Source::Adc ? discard : 0;
    g_p.check_crc = check_crc;
    for (int i = 0; i < 12; ++i) g_keep[i] = ((ch_mask >> (i / 3)) & 1u) ? 0xFF : 0x00;
    __dmb();
    g_req_run = true;
    absolute_time_t to = make_timeout_time_ms(100);
    while (!g_running && !time_reached(to)) tight_loop_contents();
    return g_running;
}

void stop()
{
    g_req_run = false;
    absolute_time_t to = make_timeout_time_ms(100);
    while (g_running && !time_reached(to)) tight_loop_contents();
}

bool running() { return g_req_run && g_running; }

const Block* peek()
{
    uint32_t t = g_tail;
    if (g_head == t) return nullptr;
    __dmb();
    return &g_ring[t & MASK];
}

void pop() { g_tail = g_tail + 1; }

uint32_t used() { return g_head - g_tail; }

Stats stats()
{
    Stats s{};
    s.drdy = s_drdy;
    s.samples = s_samples;
    s.lost = s_lost;
    s.ring_full = s_full;
    s.crc_err = s_crc;
    s.no_drdy = s_nodrdy;
    s.ring_hw = s_hw;
    s.max_dt_us = s_maxdt;
    return s;
}

bool drdy_alarm() { return s_alarm && g_running; }

} // namespace pearl::acq
