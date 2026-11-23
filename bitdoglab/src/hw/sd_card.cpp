#include "sd_card.hpp"

#include "hardware/gpio.h"
#include "pico/time.h"
#include <cstdio>

#include "config.hpp"
#include "diskio.h"
#include "ff.h"
#include "pio_spi.hpp"

namespace pearl::sd
{

namespace
{
constexpr uint8_t CMD0 = 0, CMD1 = 1, CMD8 = 8, CMD9 = 9, CMD12 = 12, CMD16 = 16, CMD17 = 17, CMD18 = 18,
                  CMD24 = 24, CMD25 = 25, CMD55 = 55, CMD58 = 58, CMD59 = 59;
constexpr uint8_t ACMD23 = 0x80 | 23, ACMD41 = 0x80 | 41;

Type g_type = NONE;
bool g_ready = false;
uint32_t g_sectors = 0;
uint32_t g_crc_errors = 0, g_retries = 0;
const char* g_err = "nao iniciado";
bool g_initializing = false;
absolute_time_t g_init_deadline;

bool init_expired() { return g_initializing && time_reached(g_init_deadline); }

struct InitBudget {
    InitBudget() {
        g_init_deadline = make_timeout_time_ms(cfg::SD_INIT_TIMEOUT_MS);
        g_initializing = true;
    }
    ~InitBudget() { g_initializing = false; }
};

inline uint8_t spi(uint8_t b) { return pio_spi::xfer_byte(b); }

struct CrcTable { uint16_t values[256]; };
constexpr CrcTable make_crc_table()
{
    CrcTable table{};
    for (unsigned i = 0; i < 256; ++i) {
        uint16_t c = static_cast<uint16_t>(i << 8);
        for (unsigned bit = 0; bit < 8; ++bit)
            c = static_cast<uint16_t>((c << 1) ^ ((c & 0x8000) ? 0x1021 : 0));
        table.values[i] = c;
    }
    return table;
}
constexpr auto CRC_TABLE = make_crc_table();

uint16_t data_crc(const uint8_t* data, unsigned n)
{
    uint16_t crc = 0; // SD: CRC-16/CCITT com semente zero
    while (n--) crc = static_cast<uint16_t>((crc << 8) ^ CRC_TABLE.values[(crc >> 8) ^ *data++]);
    return crc;
}

uint8_t command_crc(const uint8_t* data)
{
    uint8_t crc = 0;
    for (unsigned i = 0; i < 5; ++i) {
        crc ^= data[i];
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = static_cast<uint8_t>((crc << 1) ^ ((crc & 0x80) ? 0x12 : 0));
    }
    return crc | 1;
}

void deselect()
{
    gpio_put(cfg::SD_PIN_CS, true);
    spi(0xFF); // 1 byte de clock com CS alto libera o DO do cartao
}

bool wait_ready(uint32_t ms)
{
    absolute_time_t to = make_timeout_time_ms(ms);
    do {
        if (spi(0xFF) == 0xFF) return true;
    } while (!time_reached(to) && !init_expired());
    return false;
}

bool select()
{
    gpio_put(cfg::SD_PIN_CS, false);
    spi(0xFF);
    if (wait_ready(cfg::SD_BUSY_TIMEOUT_MS)) return true;
    deselect();
    return false;
}

uint8_t send_cmd(uint8_t cmd, uint32_t arg)
{
    if (init_expired()) return 0xFF;
    if (cmd & 0x80) { // ACMD = CMD55 + CMD
        cmd &= 0x7F;
        uint8_t r = send_cmd(CMD55, 0);
        if (r > 1) return r;
    }
    if (cmd != CMD12) {
        deselect();
        if (cmd == CMD0) {
            // CMD0 e o reset: nao espere DO=1 antes de entrar no modo SPI.
            // Apos reset do MCU o cartao pode estar busy ou aguardando dados.
            gpio_put(cfg::SD_PIN_CS, false);
            spi(0xFF);
        } else if (!select()) return 0xFF;
    }
    uint8_t f[6];
    f[0] = static_cast<uint8_t>(0x40 | cmd);
    f[1] = static_cast<uint8_t>(arg >> 24);
    f[2] = static_cast<uint8_t>(arg >> 16);
    f[3] = static_cast<uint8_t>(arg >> 8);
    f[4] = static_cast<uint8_t>(arg);
    f[5] = command_crc(f);
    pio_spi::xfer(f, nullptr, 6);
    if (cmd == CMD12) spi(0xFF); // byte de enchimento
    uint8_t r;
    int n = 16;
    do {
        r = spi(0xFF);
    } while ((r & 0x80) && --n);
    return r;
}

bool rx_block(uint8_t* buf, unsigned n)
{
    absolute_time_t to = make_timeout_time_ms(200);
    uint8_t token;
    do {
        token = spi(0xFF);
    } while (token == 0xFF && !time_reached(to) && !init_expired());
    if (token != 0xFE) return false;
    pio_spi::xfer(nullptr, buf, n);
    const uint16_t hi = spi(0xFF);
    const uint16_t received = static_cast<uint16_t>((hi << 8) | spi(0xFF));
    if (received == data_crc(buf, n)) return true;
    ++g_crc_errors;
    return false;
}

bool tx_block(const uint8_t* buf, uint8_t token)
{
    if (!wait_ready(cfg::SD_BUSY_TIMEOUT_MS)) return false;
    spi(token);
    if (token == 0xFD) return true; // token de parada (multi-bloco)
    pio_spi::xfer(buf, nullptr, 512);
    const uint16_t crc = data_crc(buf, 512);
    spi(static_cast<uint8_t>(crc >> 8));
    spi(static_cast<uint8_t>(crc));
    uint8_t resp = spi(0xFF);
    return (resp & 0x1F) == 0x05; // dado aceito
}

uint32_t read_sectors_from_csd()
{
    uint8_t csd[16];
    if (send_cmd(CMD9, 0) != 0 || !rx_block(csd, 16)) return 0;
    if ((csd[0] >> 6) == 1) { // CSD v2.0 (SDHC/SDXC)
        uint32_t csize = csd[9] + (static_cast<uint32_t>(csd[8]) << 8) + (static_cast<uint32_t>(csd[7] & 63) << 16) + 1;
        return csize << 10;
    }
    unsigned n = (csd[5] & 15) + ((csd[10] & 128) >> 7) + ((csd[9] & 3) << 1) + 2;
    uint32_t csize = (csd[8] >> 6) + (static_cast<uint32_t>(csd[7]) << 2) + (static_cast<uint32_t>(csd[6] & 3) << 10) + 1;
    return csize << (n - 9);
}
} // namespace

void hw_init()
{
    gpio_init(cfg::SD_PIN_CS);
    gpio_put(cfg::SD_PIN_CS, true);
    gpio_set_dir(cfg::SD_PIN_CS, GPIO_OUT);
    pio_spi::init(cfg::SD_PIN_SCK, cfg::SD_PIN_MOSI, cfg::SD_PIN_MISO, cfg::SD_INIT_HZ);
}

namespace
{
char g_diag[48] = "nao iniciado";

/// Uma tentativa completa de inicializacao com o clock `hz` (<= 400 kHz).
Type init_once(uint32_t hz, uint8_t& r0_out, int& cmd0_tries)
{
    pio_spi::set_hz(hz);
    // Recuperacao: se o MCU reiniciou sem desligar o cartao (o modulo continua alimentado pelo 3V3),
    // o cartao pode ter ficado no meio de uma escrita multi-bloco esperando dados,
    // ignorando comandos. Token de parada (0xFD) + >512 bytes de clock + CMD12.
    gpio_put(cfg::SD_PIN_CS, false);
    spi(0xFD);
    for (int i = 0; i < 600; ++i) spi(0xFF);
    send_cmd(CMD12, 0);
    gpio_put(cfg::SD_PIN_CS, true);
    spi(0xFF);
    // >= 74 clocks com CS e MOSI altos (SD spec 6.4.1); damos 160 e 1 ms de folga
    for (int i = 0; i < 20; ++i) spi(0xFF);
    sleep_ms(1);

    // CMD0 ate 20 vezes: cartao recem-energizado, ou que ficou no meio de uma
    // transacao (ou em modo SD de outro host), pode ignorar as primeiras
    uint8_t r0 = 0xFF;
    for (cmd0_tries = 1; cmd0_tries <= 20; ++cmd0_tries) {
        if (init_expired()) break;
        r0 = send_cmd(CMD0, 0);
        if (r0 == 1) break;
        deselect();
        for (int i = 0; i < 2; ++i) spi(0xFF);
        sleep_ms(10);
    }
    r0_out = r0;
    if (r0 != 1) {
        g_err = r0 == 0xFF ? "sem resposta (MISO=1)" : "CMD0 resposta errada";
        return NONE;
    }

    Type ty = NONE;
    absolute_time_t to = make_timeout_time_ms(2000); // spec: ACMD41 pode levar ate 1 s
    const uint8_t r8 = send_cmd(CMD8, 0x1AA);
    if (r8 == 1) { // SD v2
        uint8_t ocr[4];
        for (auto& b : ocr) b = spi(0xFF);
        if (ocr[2] == 0x01 && ocr[3] == 0xAA) {
            while (!time_reached(to) && !init_expired() && send_cmd(ACMD41, 1u << 30)) sleep_us(500);
            if (!time_reached(to) && send_cmd(CMD58, 0) == 0) {
                for (auto& b : ocr) b = spi(0xFF);
                // OCR: power-up terminado e faixa de tensao 3,3 V suportada.
                if ((ocr[0] & 0x80) && (ocr[1] & 0x30))
                    ty = (ocr[0] & 0x40) ? SDHC : SDSC_V2;
                else g_err = "OCR/tensao invalida";
            } else {
                g_err = "ACMD41/CMD58 timeout";
            }
        } else {
            g_err = "CMD8 eco invalido";
        }
    } else if (r8 == 0x05) { // idle + illegal command: SD v1 (MMC nao suportado)
        uint8_t cmd = ACMD41;
        if (send_cmd(ACMD41, 0) > 1) cmd = CMD1;
        while (!time_reached(to) && !init_expired() && send_cmd(cmd, 0)) sleep_us(500);
        if (!time_reached(to) && cmd == ACMD41) ty = SDSC_V1;
        else g_err = "cartao v1/MMC sem resposta";
    } else {
        // Timeout/CRC nao identifica um cartao antigo: permite nova tentativa.
        g_err = r8 == 0xFF ? "CMD8 sem resposta" : "CMD8 resposta errada";
    }
    if (ty != NONE && ty != SDHC && send_cmd(CMD16, 512) != 0) {
        ty = NONE;
        g_err = "CMD16 falhou";
    }
    if (ty != NONE && send_cmd(CMD59, 1) != 0) {
        ty = NONE;
        g_err = "CMD59 CRC falhou";
    }
    deselect();
    return ty;
}
} // namespace

bool init()
{
    InitBudget budget;
    g_ready = false;
    g_type = NONE;
    g_sectors = 0;
    // Folga para a rampa de alimentacao no boot (nao substitui fonte estavel).
    uint32_t up = to_ms_since_boot(get_absolute_time());
    if (up < cfg::SD_POWER_SETTLE_MS) sleep_ms(cfg::SD_POWER_SETTLE_MS - up);

    // Tentativas limitadas por um prazo total, inclusive com MISO preso em zero.
    static const uint32_t init_hz[] = {cfg::SD_INIT_HZ, 200'000, 100'000};
    Type ty = NONE;
    uint8_t r0 = 0xFF;
    int tries = 0, attempt = 0;
    for (attempt = 0; attempt < 3 && ty == NONE && !init_expired(); ++attempt) {
        ty = init_once(init_hz[attempt], r0, tries);
        if (ty == NONE) sleep_ms(50);
    }
    if (ty == NONE) {
        std::snprintf(g_diag, sizeof(g_diag), "%s", g_err);
        g_err = g_diag;
        return false;
    }

    g_type = ty;
    if (!retune()) {
        g_type = NONE;
        return false;
    }
    g_ready = true;
    std::snprintf(g_diag, sizeof(g_diag), "ok %lukHz", static_cast<unsigned long>(pio_spi::hz() / 1000));
    g_err = g_diag;
    return true;
}

bool retune()
{
    // Valida o transporte sem alterar o clock do ADC.
    static const uint32_t run_hz[] = {cfg::SD_RUN_HZ, 2'000'000, 1'000'000};
    g_sectors = 0;
    for (uint32_t hz : run_hz) {
        pio_spi::set_hz(hz);
        g_sectors = read_sectors_from_csd();
        deselect();
        if (g_sectors) {
            // O CSD tem apenas 16 bytes; confirme tambem um setor inteiro.
            uint8_t probe[512];
            const bool ok = send_cmd(CMD17, 0) == 0 && rx_block(probe, sizeof(probe));
            deselect();
            if (ok) break;
            g_sectors = 0;
        }
    }
    if (!g_sectors) {
        g_err = "CSD/setor ilegivel";
        g_ready = false;
        return false;
    }
    g_ready = true;
    std::snprintf(g_diag, sizeof(g_diag), "ok %lukHz", static_cast<unsigned long>(pio_spi::hz() / 1000));
    g_err = g_diag;
    return true;
}

void invalidate() { g_ready = false; }

bool ready() { return g_ready; }
Type type() { return g_type; }
uint32_t sectors() { return g_sectors; }
uint32_t crc_errors() { return g_crc_errors; }
uint32_t retries() { return g_retries; }
const char* last_error() { return g_err; }

static bool read_raw(uint8_t* buf, uint32_t lba, uint32_t count)
{
    if (!g_ready || !buf || !count || lba >= g_sectors || count > g_sectors - lba) return false;
    if (g_type != SDHC) lba *= 512;
    bool ok = false;
    if (count == 1) {
        ok = send_cmd(CMD17, lba) == 0 && rx_block(buf, 512);
    } else if (send_cmd(CMD18, lba) == 0) {
        do {
            if (!rx_block(buf, 512)) break;
            buf += 512;
        } while (--count);
        send_cmd(CMD12, 0);
        ok = count == 0;
    }
    deselect();
    if (!ok) g_err = "falha de leitura";
    return ok;
}

static bool write_raw(const uint8_t* buf, uint32_t lba, uint32_t count)
{
    if (!g_ready || !buf || !count || lba >= g_sectors || count > g_sectors - lba) return false;
    if (g_type != SDHC) lba *= 512;
    bool ok = false;
    if (count == 1) {
        ok = send_cmd(CMD24, lba) == 0 && tx_block(buf, 0xFE);
    } else {
        send_cmd(ACMD23, count); // pre-apagamento (dica de desempenho)
        if (send_cmd(CMD25, lba) == 0) {
            do {
                if (!tx_block(buf, 0xFC)) break;
                buf += 512;
            } while (--count);
            if (!tx_block(nullptr, 0xFD)) count = 1;
            ok = count == 0;
        }
    }
    // O token aceito confirma a recepcao, nao o termino da programacao flash.
    // Mantem CS ativo e fornece clocks ate sair de busy, inclusive apos STOP.
    if (ok) ok = wait_ready(cfg::SD_BUSY_TIMEOUT_MS);
    deselect();
    if (!ok) g_err = "falha de escrita/busy";
    return ok;
}

// Em falha, repete uma vez com metade do clock (minimo 1 MHz): tolera fiacao marginal.
bool read(uint8_t* buf, uint32_t lba, uint32_t count)
{
    if (!g_ready || !buf || !count || lba >= g_sectors || count > g_sectors - lba) return false;
    if (read_raw(buf, lba, count)) { g_err = "ok"; return true; }
    ++g_retries;
    if (pio_spi::hz() > 1'000'000) pio_spi::set_hz(pio_spi::hz() / 2);
    const bool ok = read_raw(buf, lba, count);
    if (ok) g_err = "ok";
    return ok;
}

bool write(const uint8_t* buf, uint32_t lba, uint32_t count)
{
    if (!g_ready || !buf || !count || lba >= g_sectors || count > g_sectors - lba) return false;
    if (write_raw(buf, lba, count)) { g_err = "ok"; return true; }
    ++g_retries;
    if (pio_spi::hz() > 1'000'000) pio_spi::set_hz(pio_spi::hz() / 2);
    const bool ok = write_raw(buf, lba, count);
    if (ok) g_err = "ok";
    return ok;
}

bool sync()
{
    if (!g_ready) return false;
    bool ok = select();
    deselect();
    return ok;
}

void pin_test(void (*show)(const char*, const char*, const char*))
{
    char a[24], b[24], c[24];
    const unsigned miso = cfg::SD_PIN_MISO, mosi = cfg::SD_PIN_MOSI, sck = cfg::SD_PIN_SCK, cs = cfg::SD_PIN_CS;
    const unsigned ins[] = {miso, mosi, sck};
    for (unsigned p : ins) {
        gpio_init(p);
        gpio_set_dir(p, GPIO_IN);
    }
    auto probe = [&](int& pd, int& pu) {
        gpio_set_pulls(miso, false, true);
        sleep_ms(2);
        pd = gpio_get(miso);
        gpio_set_pulls(miso, true, false);
        sleep_ms(2);
        pu = gpio_get(miso);
    };
    int h_pd, h_pu, l_pd, l_pu;
    gpio_put(cs, true);
    probe(h_pd, h_pu);
    gpio_put(cs, false);
    probe(l_pd, l_pu);
    gpio_put(cs, true);
    std::snprintf(a, sizeof(a), "MISO GP%u pd/pu:", miso);
    std::snprintf(b, sizeof(b), "CS alto %d/%d baixo %d/%d", h_pd, h_pu, l_pd, l_pu);
    std::snprintf(c, sizeof(c), "0/1=solto 1/1=puxado");
    for (int i = 0; i < 5; ++i) {
        show(a, b, c);
        sleep_ms(1000);
    }
    const struct
    {
        unsigned pin;
        const char* name;
    } outs[] = {{mosi, "MOSI"}, {sck, "SCK"}, {cs, "CS"}};
    for (auto& o : outs) {
        gpio_init(o.pin);
        gpio_set_dir(o.pin, GPIO_OUT);
        for (int rep = 0; rep < 2; ++rep) {
            for (int lvl = 1; lvl >= 0; --lvl) {
                gpio_put(o.pin, lvl);
                std::snprintf(a, sizeof(a), "GP%u = %s %s", o.pin, o.name, lvl ? "ALTO" : "BAIXO");
                std::snprintf(b, sizeof(b), "No pino %s do modulo", o.name);
                std::snprintf(c, sizeof(c), "deve dar %s", lvl ? "~3,3 V" : "~0 V");
                for (int i = 0; i < 3; ++i) {
                    show(a, b, c);
                    sleep_ms(1000);
                }
            }
        }
    }
    // restaura: CS alto como GPIO, demais de volta ao PIO
    gpio_init(cs);
    gpio_put(cs, true);
    gpio_set_dir(cs, GPIO_OUT);
    pio_spi::reattach_pins(sck, mosi, miso);
    g_ready = false;
}

} // namespace pearl::sd

// ---------------------------------------------------------------------------
// FatFs: camada de disco
// ---------------------------------------------------------------------------
extern "C" {

DSTATUS disk_status(BYTE pdrv)
{
    if (pdrv) return STA_NOINIT;
    return pearl::sd::ready() ? 0 : STA_NOINIT;
}

DSTATUS disk_initialize(BYTE pdrv)
{
    if (pdrv) return STA_NOINIT;
    if (pearl::sd::ready()) return 0; // ja inicializado (ex.: pelo SPI de hardware no boot)
    return pearl::sd::init() ? 0 : STA_NOINIT;
}

DRESULT disk_read(BYTE pdrv, BYTE* buff, LBA_t sector, UINT count)
{
    if (pdrv || !count) return RES_PARERR;
    if (!pearl::sd::ready()) return RES_NOTRDY;
    return pearl::sd::read(buff, static_cast<uint32_t>(sector), count) ? RES_OK : RES_ERROR;
}

DRESULT disk_write(BYTE pdrv, const BYTE* buff, LBA_t sector, UINT count)
{
    if (pdrv || !count) return RES_PARERR;
    if (!pearl::sd::ready()) return RES_NOTRDY;
    return pearl::sd::write(buff, static_cast<uint32_t>(sector), count) ? RES_OK : RES_ERROR;
}

DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void* buff)
{
    if (pdrv) return RES_PARERR;
    if (!pearl::sd::ready()) return RES_NOTRDY;
    switch (cmd) {
    case CTRL_SYNC: return pearl::sd::sync() ? RES_OK : RES_ERROR;
    case GET_SECTOR_COUNT: *static_cast<LBA_t*>(buff) = pearl::sd::sectors(); return RES_OK;
    case GET_SECTOR_SIZE: *static_cast<WORD*>(buff) = 512; return RES_OK;
    case GET_BLOCK_SIZE: *static_cast<DWORD*>(buff) = 1; return RES_OK;
    default: return RES_PARERR;
    }
}

} // extern "C"
