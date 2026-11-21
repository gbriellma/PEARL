#include "pio_spi.hpp"

#include "hardware/clocks.h"
#include "hardware/gpio.h"
#include "hardware/pio.h"
#include "hardware/spi.h"

#include "config.hpp"

namespace pearl::pio_spi
{

namespace
{
// Montado a mao (equivale ao pioasm do programa no cabecalho):
//   out pins,1 side 0 [1] = 011 00001 000 00001 = 0x6101
//   in  pins,1 side 1 [1] = 010 10001 000 00001 = 0x5101
const uint16_t PROGRAM[] = {0x6101, 0x5101};
pio_program_t make_program()
{
    pio_program_t p{}; // campos extras (pio_version, ...) ficam em zero em qualquer versao do SDK
    p.instructions = PROGRAM;
    p.length = 2;
    p.origin = -1;
    return p;
}
const pio_program_t PROG = make_program();

PIO g_pio = pio0;
uint g_sm = 0;
uint g_offset = 0;
uint32_t g_hz = 0;
bool g_hw = false;
uint32_t g_pio_hz = 0;
} // namespace

uint32_t set_hz(uint32_t hz)
{
    if (g_hw) {
        g_hz = spi_set_baudrate(spi0, hz);
        return g_hz;
    }
    const uint32_t sys = clock_get_hz(clk_sys);
    uint32_t div = (sys + 4 * hz - 1) / (4 * hz); // arredonda para cima -> nunca acima de hz
    if (div < 1) div = 1;
    if (div > 65535) div = 65535;
    pio_sm_set_enabled(g_pio, g_sm, false);
    pio_sm_set_clkdiv_int_frac(g_pio, g_sm, static_cast<uint16_t>(div), 0);
    pio_sm_clkdiv_restart(g_pio, g_sm);
    pio_sm_set_enabled(g_pio, g_sm, true);
    g_hz = sys / (4 * div);
    return g_hz;
}

uint32_t hz() { return g_hz; }

void init(unsigned pin_sck, unsigned pin_mosi, unsigned pin_miso, uint32_t hz_req)
{
    g_sm = static_cast<uint>(pio_claim_unused_sm(g_pio, true));
    g_offset = pio_add_program(g_pio, &PROG);

    pio_sm_config c = pio_get_default_sm_config();
    sm_config_set_wrap(&c, g_offset, g_offset + 1);
    sm_config_set_sideset(&c, 1, false, false);
    sm_config_set_out_pins(&c, pin_mosi, 1);
    sm_config_set_in_pins(&c, pin_miso);
    sm_config_set_sideset_pins(&c, pin_sck);
    sm_config_set_out_shift(&c, false, true, 8); // MSB primeiro, autopull de 8 bits
    sm_config_set_in_shift(&c, false, true, 8);  // MSB primeiro, autopush de 8 bits

    pio_sm_set_pins_with_mask(g_pio, g_sm, (1u << pin_mosi), (1u << pin_sck) | (1u << pin_mosi));
    pio_sm_set_pindirs_with_mask(g_pio, g_sm, (1u << pin_sck) | (1u << pin_mosi),
                                 (1u << pin_sck) | (1u << pin_mosi) | (1u << pin_miso));
    pio_gpio_init(g_pio, pin_mosi);
    pio_gpio_init(g_pio, pin_miso);
    pio_gpio_init(g_pio, pin_sck);
    gpio_pull_up(pin_miso); // SD exige pull-up no DO durante a inicializacao

    pio_sm_init(g_pio, g_sm, g_offset, &c);
    set_hz(hz_req);
}

void xfer(const uint8_t* tx, uint8_t* rx, std::size_t n)
{
    if (g_hw) {
        for (std::size_t i = 0; i < n; ++i) {
            uint8_t o = tx ? tx[i] : 0xFF, r = 0;
            spi_write_read_blocking(spi0, &o, &r, 1);
            if (rx) rx[i] = r;
        }
        return;
    }
    io_rw_8* txf = reinterpret_cast<io_rw_8*>(&g_pio->txf[g_sm]);
    const io_ro_8* rxf = reinterpret_cast<const io_ro_8*>(&g_pio->rxf[g_sm]);
    std::size_t tx_left = n, rx_left = n;
    while (tx_left || rx_left) {
        // no maximo 4 bytes "em voo" (profundidade do FIFO de recepcao)
        if (tx_left && !pio_sm_is_tx_fifo_full(g_pio, g_sm) && (rx_left - tx_left) < 4) {
            *txf = tx ? *tx++ : 0xFF;
            --tx_left;
        }
        if (rx_left && !pio_sm_is_rx_fifo_empty(g_pio, g_sm)) {
            uint8_t b = *rxf;
            if (rx) *rx++ = b;
            --rx_left;
        }
    }
}

uint8_t xfer_byte(uint8_t b)
{
    uint8_t r = 0;
    xfer(&b, &r, 1);
    return r;
}

void reattach_pins(unsigned pin_sck, unsigned pin_mosi, unsigned pin_miso)
{
    pio_sm_set_pins_with_mask(g_pio, g_sm, (1u << pin_mosi), (1u << pin_sck) | (1u << pin_mosi));
    pio_sm_set_pindirs_with_mask(g_pio, g_sm, (1u << pin_sck) | (1u << pin_mosi),
                                 (1u << pin_sck) | (1u << pin_mosi) | (1u << pin_miso));
    pio_gpio_init(g_pio, pin_mosi);
    pio_gpio_init(g_pio, pin_miso);
    pio_gpio_init(g_pio, pin_sck);
    gpio_pull_up(pin_miso);
}

void use_hw_spi0(bool on)
{
    using namespace pearl::cfg;
    if (on == g_hw) return;
    if (on) {
        g_pio_hz = g_hz;
        pio_sm_set_enabled(g_pio, g_sm, false);
        // ADC fora do SPI0
        const unsigned adc[] = {ADS_PIN_MISO, ADS_PIN_SCK, ADS_PIN_MOSI};
        for (unsigned p : adc) {
            gpio_init(p);
            gpio_set_dir(p, GPIO_IN);
        }
        spi_init(spi0, 400000); // pode ser chamado antes do driver do ADC (no boot)
        spi_set_format(spi0, 8, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST); // SD = modo 0
        gpio_set_function(SD_PIN_MISO, GPIO_FUNC_SPI);
        gpio_set_function(SD_PIN_SCK, GPIO_FUNC_SPI);
        gpio_set_function(SD_PIN_MOSI, GPIO_FUNC_SPI);
        gpio_pull_up(SD_PIN_MISO);
        g_hw = true;
        set_hz(400000);
    } else {
        g_hw = false;
        const unsigned sdp[] = {SD_PIN_MISO, SD_PIN_SCK, SD_PIN_MOSI};
        for (unsigned p : sdp) gpio_init(p);
        spi_set_format(spi0, 8, SPI_CPOL_0, SPI_CPHA_1, SPI_MSB_FIRST); // ADC = modo 1
        spi_set_baudrate(spi0, ADS_SPI_HZ);
        gpio_set_function(ADS_PIN_MISO, GPIO_FUNC_SPI);
        gpio_set_function(ADS_PIN_SCK, GPIO_FUNC_SPI);
        gpio_set_function(ADS_PIN_MOSI, GPIO_FUNC_SPI);
        gpio_pull_up(ADS_PIN_MISO);
        reattach_pins(SD_PIN_SCK, SD_PIN_MOSI, SD_PIN_MISO);
        pio_sm_set_enabled(g_pio, g_sm, true);
        set_hz(g_pio_hz ? g_pio_hz : 400000);
    }
}

bool hw_mode() { return g_hw; }

} // namespace pearl::pio_spi
