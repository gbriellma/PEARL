#include "ads131m04.hpp"

#include <cstdio>
#include <cstring>

#include "hardware/gpio.h"
#include "hardware/spi.h"
#include "hardware/structs/io_bank0.h"
#include "pico/stdlib.h"

#include "ads131m04_regs.hpp"
#include "config.hpp"

namespace pearl::ads
{

namespace
{
uint16_t g_id = 0;

inline spi_inst_t* bus() { return cfg::ADS_SPI_INDEX == 0 ? spi0 : spi1; }

uint8_t gain_code(unsigned g)
{
    switch (g) {
    case 1: return 0;
    case 2: return 1;
    case 4: return 2;
    case 8: return 3;
    case 16: return 4;
    case 32: return 5;
    case 64: return 6;
    case 128: return 7;
    default: return 0xFF;
    }
}

uint8_t osr_code(unsigned o)
{
    switch (o) {
    case 128: return 0;
    case 256: return 1;
    case 512: return 2;
    case 1024: return 3;
    case 2048: return 4;
    case 4096: return 5;
    case 8192: return 6;
    case 16256: return 7;
    default: return 0xFF;
    }
}

void build(uint8_t* tx, uint16_t cmd, bool has_data, uint16_t data)
{
    std::memset(tx, 0, ADS_FRAME_BYTES);
    tx[0] = static_cast<uint8_t>(cmd >> 8);
    tx[1] = static_cast<uint8_t>(cmd & 0xFF);
    if (has_data) {
        tx[3] = static_cast<uint8_t>(data >> 8);
        tx[4] = static_cast<uint8_t>(data & 0xFF);
    }
}
} // namespace

void hw_init()
{
    spi_init(bus(), cfg::ADS_SPI_HZ);
    // ADS131M04: modo SPI 1 (CPOL=0, CPHA=1), MSB primeiro (SBAS890D 8.5.1)
    spi_set_format(bus(), 8, SPI_CPOL_0, SPI_CPHA_1, SPI_MSB_FIRST);
    gpio_set_function(cfg::ADS_PIN_MISO, GPIO_FUNC_SPI);
    gpio_set_function(cfg::ADS_PIN_SCK, GPIO_FUNC_SPI);
    gpio_set_function(cfg::ADS_PIN_MOSI, GPIO_FUNC_SPI);
    gpio_pull_up(cfg::ADS_PIN_MISO); // sem ADC: le 0xFF (nao flutua)

    gpio_init(cfg::ADS_PIN_CS);
    gpio_put(cfg::ADS_PIN_CS, true);
    gpio_set_dir(cfg::ADS_PIN_CS, GPIO_OUT);

    gpio_init(cfg::ADS_PIN_DRDY);
    gpio_set_dir(cfg::ADS_PIN_DRDY, GPIO_IN);
    gpio_pull_up(cfg::ADS_PIN_DRDY);
}

void __not_in_flash_func(frame)(const uint8_t* tx, uint8_t* rx)
{
    spi_hw_t* hw = spi_get_hw(cfg::ADS_SPI_INDEX == 0 ? spi0 : spi1);
    // descarta lixo eventual do FIFO de recepcao
    while (hw->sr & SPI_SSPSR_RNE_BITS) (void)hw->dr;
    sio_hw->gpio_clr = 1u << cfg::ADS_PIN_CS;
    __asm volatile("nop\nnop\nnop\nnop"); // td(CSSC) >= 16 ns
    std::size_t t = 0, r = 0;
    while (r < ADS_FRAME_BYTES) {
        if (t < ADS_FRAME_BYTES && (t - r) < 8 && (hw->sr & SPI_SSPSR_TNF_BITS)) {
            hw->dr = tx ? tx[t] : 0u;
            ++t;
        }
        if (hw->sr & SPI_SSPSR_RNE_BITS) rx[r++] = static_cast<uint8_t>(hw->dr);
    }
    while (hw->sr & SPI_SSPSR_BSY_BITS) {
    }
    __asm volatile("nop\nnop\nnop\nnop"); // td(SCCS)
    sio_hw->gpio_set = 1u << cfg::ADS_PIN_CS;
}

bool drdy_level() { return gpio_get(cfg::ADS_PIN_DRDY); }

bool read_reg(uint8_t addr, uint16_t* value)
{
    uint8_t tx[ADS_FRAME_BYTES], rx[ADS_FRAME_BYTES];
    build(tx, ADS_CMD_RREG(addr, 1), false, 0);
    frame(tx, rx); // o dado volta no quadro seguinte (palavra 0)
    build(tx, ADS_CMD_NULL, false, 0);
    frame(tx, rx);
    *value = static_cast<uint16_t>((rx[0] << 8) | rx[1]);
    return true;
}

bool write_reg(uint8_t addr, uint16_t value)
{
    uint8_t tx[ADS_FRAME_BYTES], rx[ADS_FRAME_BYTES];
    build(tx, ADS_CMD_WREG(addr, 1), true, value);
    frame(tx, rx);
    build(tx, ADS_CMD_NULL, false, 0);
    frame(tx, rx);
    uint16_t ack = static_cast<uint16_t>((rx[0] << 8) | rx[1]);
    if (ack != ADS_ACK_WREG(addr, 1)) return false;
    uint16_t back = 0;
    read_reg(addr, &back);
    return back == value;
}

void flush_fifo()
{
    uint8_t tx[ADS_FRAME_BYTES], rx[ADS_FRAME_BYTES];
    build(tx, ADS_CMD_NULL, false, 0);
    frame(tx, rx);
    frame(tx, rx);
}

bool apply(const Config& c)
{
    uint8_t oc = osr_code(c.osr);
    if (oc == 0xFF || c.pwr > 2 || c.mux > 3 || c.dcblock > 15 || !c.ch_mask || c.ch_mask > 0x0F) return false;
    uint16_t gc[4];
    for (int i = 0; i < 4; ++i) {
        uint8_t k = gain_code(c.gain[i]);
        if (k == 0xFF) return false;
        gc[i] = k;
    }
    bool ok = true;
    uint16_t v = 0;

    // MODE: limpa RESET, mantem WLENGTH=24 bits; DRDY em pulso (sempre ha borda por conversao)
    read_reg(ADS_REG_MODE, &v);
    v = static_cast<uint16_t>((v & ~ADS_MODE_RESET_FLAG) | ADS_MODE_DRDY_FMT);
    ok &= write_reg(ADS_REG_MODE, v);

    // CLOCK: CHx_EN pelos canais ligados; ajusta OSR e modo de potencia
    read_reg(ADS_REG_CLOCK, &v);
    v = static_cast<uint16_t>((v & ~(ADS_CLOCK_CHEN_MASK | ADS_CLOCK_OSR_MASK | ADS_CLOCK_PWR_MASK)) |
                              (static_cast<uint16_t>(c.ch_mask) << ADS_CLOCK_CHEN_SHIFT) |
                              (oc << ADS_CLOCK_OSR_SHIFT) | c.pwr);
    ok &= write_reg(ADS_REG_CLOCK, v);

    v = static_cast<uint16_t>(gc[0] | (gc[1] << 4) | (gc[2] << 8) | (gc[3] << 12));
    ok &= write_reg(ADS_REG_GAIN, v);

    read_reg(ADS_REG_THRSHLD_LSB, &v);
    v = static_cast<uint16_t>((v & ~ADS_THRSHLD_DCBLK_MASK) | c.dcblock);
    ok &= write_reg(ADS_REG_THRSHLD_LSB, v);

    for (int ch = 0; ch < 4; ++ch) {
        read_reg(static_cast<uint8_t>(ADS_REG_CH_CFG(ch)), &v);
        v = static_cast<uint16_t>((v & ~ADS_CH_MUX_MASK) | c.mux);
        ok &= write_reg(static_cast<uint8_t>(ADS_REG_CH_CFG(ch)), v);
    }
    return ok;
}

bool begin(const Config& c, char* log, std::size_t cap)
{
    uint8_t tx[ADS_FRAME_BYTES], rx[ADS_FRAME_BYTES];
    // SYNC/RESET nao esta ligado ao MCU (pull-up no shield) -> reset por comando
    build(tx, ADS_CMD_RESET, false, 0);
    frame(tx, rx);
    sleep_ms(20); // tREGACQ + folga
    build(tx, ADS_CMD_NULL, false, 0);
    frame(tx, rx);
    uint16_t resp = static_cast<uint16_t>((rx[0] << 8) | rx[1]);
    frame(tx, rx);

    uint16_t id = 0;
    read_reg(ADS_REG_ID, &id);
    g_id = id;
    bool id_ok = (id >> 8) == ADS_ID_M04_HIGH;
    if (!id_ok) {
        std::snprintf(log, cap, "ID=%04X (esperado 24xx) resp=%04X", id, resp);
        return false;
    }
    bool cfg_ok = apply(c);
    std::snprintf(log, cap, "ID=%04X reset=%04X cfg %s", id, resp, cfg_ok ? "OK" : "FALHOU");
    return cfg_ok;
}

uint16_t last_id() { return g_id; }
bool present() { return (g_id >> 8) == ADS_ID_M04_HIGH; }

void dump(char* out, std::size_t cap)
{
    static const struct
    {
        const char* name;
        uint8_t addr;
    } regs[] = {
        {"ID", ADS_REG_ID},          {"ST", ADS_REG_STATUS},      {"MODE", ADS_REG_MODE},
        {"CLK", ADS_REG_CLOCK},      {"GAIN", ADS_REG_GAIN},      {"CFG", ADS_REG_CFG},
        {"THL", ADS_REG_THRSHLD_LSB}, {"C0", ADS_REG_CH_CFG(0)},   {"C1", ADS_REG_CH_CFG(1)},
        {"C2", ADS_REG_CH_CFG(2)},   {"C3", ADS_REG_CH_CFG(3)},
    };
    out[0] = '\0';
    for (auto& r : regs) {
        uint16_t v = 0;
        read_reg(r.addr, &v);
        std::size_t len = std::strlen(out);
        if (len + 12 >= cap) break;
        std::snprintf(out + len, cap - len, "%s=%04X ", r.name, static_cast<unsigned>(v));
    }
}

namespace
{
// le o pino como entrada com pull-down e depois com pull-up -> "a/b"
// a/b = 0/1: pino flutuando (ninguem dirige)  |  1/1 ou 0/0: dirigido ou com resistor forte
void pull_probe(unsigned pin, int& with_pd, int& with_pu)
{
    gpio_set_pulls(pin, false, true);
    sleep_us(200);
    with_pd = gpio_get(pin) ? 1 : 0;
    gpio_set_pulls(pin, true, false);
    sleep_us(200);
    with_pu = gpio_get(pin) ? 1 : 0;
}

uint16_t read_id_at(uint32_t hz)
{
    spi_set_baudrate(bus(), hz);
    uint8_t tx[ADS_FRAME_BYTES], rx[ADS_FRAME_BYTES];
    build(tx, ADS_CMD_RESET, false, 0);
    frame(tx, rx);
    sleep_ms(5);
    build(tx, ADS_CMD_NULL, false, 0);
    frame(tx, rx);
    frame(tx, rx);
    uint16_t id = 0;
    read_reg(ADS_REG_ID, &id);
    spi_set_baudrate(bus(), cfg::ADS_SPI_HZ);
    return id;
}
} // namespace

void diagnose(char* out, std::size_t cap)
{
    // 1) CS: o shield tem pull-up de 10k (R4). Com pull-down interno (~50k) o
    //    pino ainda le 1 se o shield esta encaixado e o 3V3 do IDC chega nele.
    gpio_set_dir(cfg::ADS_PIN_CS, GPIO_IN);
    int cs_pd = 0, cs_pu = 0;
    pull_probe(cfg::ADS_PIN_CS, cs_pd, cs_pu);
    gpio_disable_pulls(cfg::ADS_PIN_CS);
    gpio_put(cfg::ADS_PIN_CS, true);
    gpio_set_dir(cfg::ADS_PIN_CS, GPIO_OUT);

    // 2) DRDY: saida push-pull do ADC, fica em 1 entre conversoes se alimentado.
    int dr_pd = 0, dr_pu = 0;
    pull_probe(cfg::ADS_PIN_DRDY, dr_pd, dr_pu);
    gpio_pull_up(cfg::ADS_PIN_DRDY);

    // 3) pulsos de DRDY em 50 ms (borda de descida travada no INTR)
    io_rw_32* intr = &io_bank0_hw->intr[cfg::ADS_PIN_DRDY / 8];
    const uint32_t edge = static_cast<uint32_t>(GPIO_IRQ_EDGE_FALL) << (4 * (cfg::ADS_PIN_DRDY % 8));
    *intr = edge;
    uint32_t pulses = 0;
    absolute_time_t to = make_timeout_time_ms(50);
    while (!time_reached(to)) {
        if (*intr & edge) {
            *intr = edge;
            ++pulses;
        }
    }

    // 4) MISO com CS alto (DOUT deve estar em alta impedancia) e com CS baixo (dirigido)
    gpio_set_function(cfg::ADS_PIN_MISO, GPIO_FUNC_SIO);
    gpio_set_dir(cfg::ADS_PIN_MISO, GPIO_IN);
    int mh_pd = 0, mh_pu = 0, ml_pd = 0, ml_pu = 0;
    pull_probe(cfg::ADS_PIN_MISO, mh_pd, mh_pu);
    gpio_put(cfg::ADS_PIN_CS, false);
    pull_probe(cfg::ADS_PIN_MISO, ml_pd, ml_pu);
    gpio_put(cfg::ADS_PIN_CS, true);
    gpio_pull_up(cfg::ADS_PIN_MISO);
    gpio_set_function(cfg::ADS_PIN_MISO, GPIO_FUNC_SPI);

    // 5) CLKIN: amostra o proprio pad do GP9 (confirma que o PWM esta rodando)
    unsigned highs = 0;
    for (int i = 0; i < 2000; ++i) highs += gpio_get(cfg::ADS_PIN_CLKIN) ? 1u : 0u;

    // 6) ID a 1 MHz e a 8 MHz
    uint16_t id1 = read_id_at(1'000'000);
    uint16_t id8 = read_id_at(cfg::ADS_SPI_HZ);
    if ((id8 >> 8) == ADS_ID_M04_HIGH) g_id = id8;
    else if ((id1 >> 8) == ADS_ID_M04_HIGH) g_id = id1;

    std::snprintf(out, cap,
                  "ID1M=%04X ID8M=%04X CSpd/pu=%d/%d DRDYpd/pu=%d/%d pulsos50ms=%lu MISOcs1=%d/%d MISOcs0=%d/%d "
                  "CLKINalto=%u%%",
                  id1, id8, cs_pd, cs_pu, dr_pd, dr_pu, static_cast<unsigned long>(pulses), mh_pd, mh_pu, ml_pd,
                  ml_pu, highs / 20u);
}

} // namespace pearl::ads
