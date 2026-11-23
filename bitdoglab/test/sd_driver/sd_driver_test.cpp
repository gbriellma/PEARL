// Executa o driver real contra respostas SPI simuladas, sem hardware.
#include <cassert>
#include <cstdio>
#include <cstring>
#include <deque>
#include <vector>
#include "../../../src/hw/sd_card.cpp"

namespace {
std::deque<uint8_t> responses;
std::vector<uint8_t> commands;
uint32_t clock_hz = 0;
uint8_t cmd8_response = 1;
bool valid_ocr = true, stuck_busy = false, programming = false, fail_fast_read = false;
bool hold_miso_until_cmd0 = false, miso_stuck_low = false;
bool corrupt_read_crc = false;
void append_crc(const uint8_t* bytes, unsigned n) {
    unsigned crc = 0;
    for (unsigned i = 0; i < n; ++i) {
        crc ^= unsigned(bytes[i]) << 8;
        for (unsigned b = 0; b < 8; ++b) crc = (crc << 1) ^ ((crc & 0x8000) ? 0x1021 : 0);
    }
    responses.push_back((crc >> 8) & 255); responses.push_back(crc & 255);
}
unsigned busy_clocks = 0;
void reset_fake() {
    responses.clear(); commands.clear(); fake_us = 0;
    cmd8_response = 1; valid_ocr = true;
    stuck_busy = programming = fail_fast_read = false; busy_clocks = 0;
    hold_miso_until_cmd0 = miso_stuck_low = false;
    corrupt_read_crc = false;
    pearl::sd::invalidate();
}
}

namespace pearl::pio_spi {
void init(unsigned, unsigned, unsigned, uint32_t hz) { clock_hz = hz; }
uint32_t set_hz(uint32_t hz) { return clock_hz = hz; }
uint32_t hz() { return clock_hz; }
void reattach_pins(unsigned, unsigned, unsigned) {}
uint8_t xfer_byte(uint8_t b) {
    if (miso_stuck_low) return 0;
    if (!responses.empty()) {
        auto r = responses.front(); responses.pop_front(); return r;
    }
    if (programming && b == 0xFF) {
        ++busy_clocks;
        if (stuck_busy || busy_clocks < 5) return 0;
        programming = false;
    }
    return hold_miso_until_cmd0 ? 0 : 0xFF;
}
void xfer(const uint8_t* tx, uint8_t* rx, std::size_t n) {
    if (tx && n == 6 && (tx[0] & 0xC0) == 0x40) {
        const auto cmd = tx[0] & 63;
        commands.push_back(cmd);
        switch (cmd) {
        case 12: responses = {0xFF, 0}; break; // stuff byte + R1
        case 0: hold_miso_until_cmd0 = false; responses = {1}; break;
        case 8:
            responses = {cmd8_response};
            if (cmd8_response == 1) responses.insert(responses.end(), {0, 0, 1, 0xAA});
            break;
        case 55: responses = {1}; break;
        case 17:
            responses = {0};
            if (!fail_fast_read || clock_hz <= 2'000'000) {
                responses.push_back(0xFE);
                responses.insert(responses.end(), 514, 0); // CRC de zeros = zero
                if (corrupt_read_crc && clock_hz > 2'000'000) responses.back() = 1;
            }
            break;
        case 41: case 16: case 24: responses = {0}; break;
        case 58: responses = {0, static_cast<uint8_t>(valid_ocr ? 0xC0 : 0x40), 0xFF, 0x80, 0}; break;
        case 9: {
            responses = {0, 0xFE};
            uint8_t csd[16] = {0x40}; csd[8] = 0x3F; csd[9] = 0xFF;
            for (auto b : csd) responses.push_back(b);
            append_crc(csd, sizeof(csd));
            break;
        }
        default: responses = {0}; break;
        }
        return;
    }
    if (tx && n == 512) {
        responses = {0xFF, 0xFF, 0x05}; // CRC bytes, data accepted
        programming = true;
    }
    for (std::size_t i = 0; i < n; ++i) if (rx) rx[i] = xfer_byte(0xFF);
}
} // namespace pearl::pio_spi

int main() {
    using namespace pearl;
    assert(sd::data_crc(reinterpret_cast<const uint8_t*>("123456789"), 9) == 0x31C3);
    const uint8_t cmd0[5] = {0x40, 0, 0, 0, 0}, cmd8[5] = {0x48, 0, 0, 1, 0xAA};
    assert(sd::command_crc(cmd0) == 0x95 && sd::command_crc(cmd8) == 0x87);
    reset_fake(); sd::hw_init();
    assert(sd::init());
    assert(sd::type() == sd::SDHC && sd::sectors() == 16'777'216);
    assert(pio_spi::hz() == cfg::SD_RUN_HZ);
    assert(fake_us >= cfg::SD_POWER_SETTLE_MS * 1000ull);

    reset_fake(); hold_miso_until_cmd0 = true;
    assert(sd::init()); // reset enviado mesmo se DO nao sinaliza ready

    reset_fake(); miso_stuck_low = true;
    assert(!sd::init());
    assert(fake_us < (cfg::SD_INIT_TIMEOUT_MS + 100) * 1000ull);

    reset_fake(); fail_fast_read = true;
    assert(sd::init() && pio_spi::hz() == 2'000'000);

    reset_fake(); assert(sd::init()); corrupt_read_crc = true;
    const auto crc_before = sd::crc_errors(), retries_before = sd::retries();
    uint8_t read_block[512]{};
    assert(sd::read(read_block, 0, 1));
    assert(sd::crc_errors() == crc_before + 1 && sd::retries() == retries_before + 1);
    assert(pio_spi::hz() == 2'000'000 && std::strcmp(sd::last_error(), "ok") == 0);

    reset_fake(); cmd8_response = 0xFF;
    assert(!sd::init());
    for (auto cmd : commands) assert(cmd != 41 && cmd != 1);

    reset_fake(); cmd8_response = 0x05;
    uint8_t r0; int tries;
    assert(sd::init_once(100'000, r0, tries) == sd::SDSC_V1);

    reset_fake(); valid_ocr = false;
    assert(!sd::init());

    reset_fake(); assert(sd::init());
    uint8_t block[512]{};
    assert(sd::write(block, 0, 1));
    assert(busy_clocks >= 5 && !programming);
    auto command_count = commands.size();
    assert(!sd::write(block, sd::sectors(), 1));
    assert(!sd::read(block, sd::sectors() - 1, 2));
    assert(commands.size() == command_count);
    assert(pio_spi::hz() == cfg::SD_RUN_HZ);

    reset_fake(); assert(sd::init()); stuck_busy = true;
    assert(!sd::write(block, 0, 1));
    assert(pio_spi::hz() == cfg::SD_RUN_HZ / 2);
    std::puts("PASS: SDHC, legacy SD, CMD8 timeout, OCR, write busy, bounds, clock fallback");
}
