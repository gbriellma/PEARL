/**
 * Testes no PC (sem hardware) do codigo portavel do firmware:
 *   1. CRC do protocolo (vetor de referencia)
 *   2. Settings: serializa -> le de volta -> igual
 *   3. SimGen -> LiveStats e Spectrum: RMS e picos nas frequencias/niveis inseridos
 *   4. Recorder + FatFs num "cartao" em RAM (FAT32, 64 MB): 75 s de dados
 *      simulados com divisao a cada 1 min e uma lacuna proposital; extrai os
 *      arquivos para o disco para o conversor Python validar
 *   5. UI: renderiza telas/menus em PBM (previas)
 *
 * Uso: host_test <pasta_saida>
 */
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "diskio.h"
#include "ff.h"
#include "gfx.hpp"
#include "live.hpp"
#include "protocol.hpp"
#include "recorder.hpp"
#include "settings.hpp"
#include "simgen.hpp"
#include "ui.hpp"

using namespace pearl;

static int g_fail = 0;
#define CHECK(cond, ...)                                                                                               \
    do {                                                                                                               \
        if (cond) {                                                                                                    \
            std::printf("  ok   ");                                                                                    \
        } else {                                                                                                       \
            std::printf("  FALHA ");                                                                                   \
            ++g_fail;                                                                                                  \
        }                                                                                                              \
        std::printf(__VA_ARGS__);                                                                                      \
        std::printf("\n");                                                                                             \
    } while (0)

// ---------------------------------------------------------------------------
// cartao em RAM
// ---------------------------------------------------------------------------
static std::vector<uint8_t> g_disk;
static uint64_t g_fake_us = 0;
static uint64_t now_us() { return g_fake_us; }

extern "C" {
DSTATUS disk_status(BYTE) { return 0; }
DSTATUS disk_initialize(BYTE) { return 0; }
DRESULT disk_read(BYTE, BYTE* b, LBA_t s, UINT n)
{
    std::memcpy(b, g_disk.data() + s * 512, n * 512);
    return RES_OK;
}
DRESULT disk_write(BYTE, const BYTE* b, LBA_t s, UINT n)
{
    if ((s + n) * 512 > g_disk.size()) return RES_ERROR;
    std::memcpy(g_disk.data() + s * 512, b, n * 512);
    return RES_OK;
}
DRESULT disk_ioctl(BYTE, BYTE cmd, void* buff)
{
    switch (cmd) {
    case CTRL_SYNC: return RES_OK;
    case GET_SECTOR_COUNT: *static_cast<LBA_t*>(buff) = static_cast<LBA_t>(g_disk.size() / 512); return RES_OK;
    case GET_SECTOR_SIZE: *static_cast<WORD*>(buff) = 512; return RES_OK;
    case GET_BLOCK_SIZE: *static_cast<DWORD*>(buff) = 1; return RES_OK;
    }
    return RES_PARERR;
}
DWORD get_fattime(void) { return (static_cast<DWORD>(2026 - 1980) << 25) | (10u << 21) | (8u << 16); }
}

// ---------------------------------------------------------------------------
static void test_protocol()
{
    std::puts("[1] protocolo");
    const uint8_t v[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
    CHECK(proto::crc16_ccitt(v, 9) == 0x29B1, "CRC-16/CCITT-FALSE('123456789') = 0x%04X (esperado 0x29B1)",
          proto::crc16_ccitt(v, 9));
}

static void test_settings()
{
    std::puts("[2] settings");
    Settings a;
    a.source = Source::Sim;
    a.gain[2] = 8;
    a.osr = 128;
    a.dcblock = 5;
    a.mux = 1;
    str_copy(a.label, sizeof(a.label), "VAZAMENTO");
    a.trial = 42;
    a.position = 7;
    a.duration_s = 600;
    a.split_min = 5;
    a.spec_ref_db = -30;
    a.joy_inv_y = 1;
    char buf[1536];
    settings_to_text(a, buf, sizeof(buf));
    Settings b;
    int n = settings_from_text(b, buf);
    bool same = b.source == a.source && !std::memcmp(b.gain, a.gain, 4) && b.osr == a.osr && b.dcblock == a.dcblock &&
                b.mux == a.mux && !std::strcmp(b.label, a.label) && b.trial == a.trial && b.position == a.position &&
                b.duration_s == a.duration_s && b.split_min == a.split_min && b.spec_ref_db == a.spec_ref_db &&
                b.joy_inv_y == a.joy_inv_y;
    CHECK(same, "ida e volta de %d chaves", n);
    Settings c;
    settings_from_text(c, "osr=999\ngain0=3\nlabel=a b/c\n");
    CHECK(c.osr == 512 && c.gain[0] == 32 && !std::strcmp(c.label, "a_b_c"), "valores invalidos rejeitados/saneados");

    // canais ligados/desligados
    Settings d;
    CHECK(ch_mask(d) == 0x0F && d.view_ch == 0, "padrao: CH0-CH3 ligados (mascara 0x%X)", ch_mask(d));
    d.ch_en[1] = 1;
    d.ch_en[0] = 0;
    d.ch_en[2] = 0;
    d.view_ch = 0;
    settings_to_text(d, buf, sizeof(buf));
    Settings e;
    settings_from_text(e, buf);
    CHECK(ch_mask(e) == 0x0A && e.view_ch == 1, "ch0=0/ch2=0 ida e volta: mascara 0x%X, canal visto %u", ch_mask(e),
          e.view_ch);
    char l[12];
    CHECK(!std::strcmp(ch_list(ch_mask(e), l, sizeof(l)), "1,3"), "lista de canais = \"%s\"", l);
    Settings f;
    settings_from_text(f, "ch0=0\nch1=0\nch2=0\nch3=0\nch4=0\nch1=7\n");
    CHECK(ch_mask(f) == 0x0F, "todos desligados -> saneado para todos ligados (0x%X)", ch_mask(f));

    // rede: padrao UDP; ida e volta; valores invalidos rejeitados
    Settings g;
    CHECK(g.link == Link::Udp && !std::strcmp(g.wifi_ssid, "PEARL_REDE") && g.udp_port == 5000 && !g.udp_host[0],
          "padrao de rede: link=UDP, PEARL_REDE, gateway:5000");
    g.link = Link::Usb;
    str_copy(g.wifi_ssid, sizeof(g.wifi_ssid), "Minha Rede");
    str_copy(g.wifi_pass, sizeof(g.wifi_pass), "s3nh@ 123");
    str_copy(g.udp_host, sizeof(g.udp_host), "192.168.4.1");
    g.udp_port = 6000;
    std::size_t len = settings_to_text(g, buf, sizeof(buf));
    Settings h;
    settings_from_text(h, buf);
    CHECK(len < sizeof(buf) - 1 && h.link == Link::Usb && !std::strcmp(h.wifi_ssid, "Minha Rede") &&
              !std::strcmp(h.wifi_pass, "s3nh@ 123") && !std::strcmp(h.udp_host, "192.168.4.1") && h.udp_port == 6000,
          "rede ida e volta (%u bytes de texto)", static_cast<unsigned>(len));
    Settings k;
    settings_from_text(k, "link=xyz\nudp_host=300.1.1.1\nudp_port=0\nwifi_ssid=\n");
    CHECK(k.link == Link::Udp && !k.udp_host[0] && k.udp_port == 5000 && !std::strcmp(k.wifi_ssid, "PEARL_REDE"),
          "rede: valores invalidos rejeitados");
    CHECK(ipv4_valid("") && ipv4_valid("10.42.0.1") && !ipv4_valid("1.2.3") && !ipv4_valid("1.2.3.4.") &&
              !ipv4_valid("a.b.c.d") && !ipv4_valid("1.2.3.4.5"),
          "validacao de IPv4");
}

static void fill_block(SimGen& g, Block& b, uint32_t first, uint16_t n, uint8_t flags = proto::FLAG_SIMULATED)
{
    b.first_index = first;
    b.n = n;
    b.flags = flags;
    for (uint16_t i = 0; i < n; ++i) g.next(b.data + i * cfg::SAMPLE_BYTES);
}

static void test_dsp()
{
    std::puts("[3] SimGen + LiveStats + Spectrum");
    const double fs = 7812.5;
    SimGen::init_table();
    SimGen g;
    g.configure(fs);
    LiveStats st;
    st.configure(fs, 0.5);
    static Spectrum sp[4];
    for (int c = 0; c < 4; ++c) sp[c].configure(c, 4, fs);
    static Block b;
    uint32_t idx = 0;
    for (int k = 0; k < 40; ++k) {
        fill_block(g, b, idx, 256);
        idx += 256;
        st.add(b);
        for (auto& s : sp) s.add(b, true);
        for (auto& s : sp) s.process();
    }
    const double FS = 8388608.0;
    double r1 = st.level(1).rms_ac / FS;
    CHECK(std::fabs(r1 - 0.5 / std::sqrt(2.0)) < 0.002, "CH1 RMS = %.4f FS (esperado 0.3536 = 0,5/sqrt2)", r1);
    double r0 = st.level(0).rms_ac / FS;
    double e0 = std::sqrt(0.2 * 0.2 / 2 + 0.05 * 0.05 / 2 + 0.002 * 0.002 / 3);
    CHECK(std::fabs(r0 - e0) < 0.002, "CH0 RMS = %.4f FS (esperado %.4f)", r0, e0);
    double r2 = st.level(2).rms_ac / FS;
    CHECK(std::fabs(r2 - 0.01 / std::sqrt(3.0)) < 0.0005, "CH2 ruido RMS = %.5f FS (esperado %.5f = 0,01/sqrt3)", r2,
          0.01 / std::sqrt(3.0));
    CHECK(std::fabs(st.level(3).peak_frac - 0.8) < 0.003, "CH3 pico = %.3f FS (impulso de 0,8)",
          static_cast<double>(st.level(3).peak_frac));

    auto peak = [&](const Spectrum& s, double flo, double fhi, double& f, double& db) {
        int k0 = static_cast<int>(flo / s.bin_hz()), k1 = static_cast<int>(fhi / s.bin_hz()) + 1;
        int kp = k0;
        for (int k = k0; k <= k1 && k < Spectrum::BINS; ++k)
            if (s.dbfs()[k] > s.dbfs()[kp]) kp = k;
        f = kp * s.bin_hz();
        db = s.dbfs()[kp];
    };
    double f, db;
    // A janela de Hann espalha o tom entre bins: o maximo do bin fica ate ~1,4 dB abaixo
    // (perda de "scalloping"), entao a tolerancia e assimetrica.
    peak(sp[0], 900, 1100, f, db);
    CHECK(std::fabs(f - 1000) <= sp[0].bin_hz() && db < -13.98 + 0.3 && db > -13.98 - 1.6,
          "CH0 pico %.1f Hz %.2f dBFS (esperado 1000 Hz, -13,98 dBFS)", f, db);
    peak(sp[0], 40, 80, f, db);
    CHECK(std::fabs(f - 60) <= sp[0].bin_hz() && db < -26.02 + 0.3 && db > -26.02 - 1.6,
          "CH0 pico %.1f Hz %.2f dBFS (esperado 60 Hz, -26,02 dBFS)", f, db);
    peak(sp[1], 200, 300, f, db);
    CHECK(std::fabs(f - 250) <= sp[1].bin_hz() && db < -6.02 + 0.3 && db > -6.02 - 1.6,
          "CH1 pico %.1f Hz %.2f dBFS (esperado 250 Hz, -6,02 dBFS)", f, db);
    // ruido branco (variancia s2, em FS^2): E[A_k^2] = 4 s2 sum(w^2) / (sum w)^2 = 6 s2 / N para Hann
    double var = (0.01 * 0.01) / 3.0;
    double expect = 10 * std::log10(6.0 * var / Spectrum::N);
    double acc = 0;
    int cnt = 0;
    for (int k = 10; k < Spectrum::BINS; ++k) {
        acc += std::pow(10.0, sp[2].dbfs()[k] / 10.0);
        ++cnt;
    }
    double meas = 10 * std::log10(acc / cnt);
    CHECK(std::fabs(meas - expect) < 1.0, "CH2 nivel medio do ruido %.2f dBFS/bin (teoria %.2f)", meas, expect);
}

// ---------------------------------------------------------------------------
static void dump_file(const char* sdpath, const std::string& out)
{
    FIL f;
    if (f_open(&f, sdpath, FA_READ) != FR_OK) return;
    FILE* o = std::fopen(out.c_str(), "wb");
    uint8_t buf[4096];
    UINT br;
    while (f_read(&f, buf, sizeof(buf), &br) == FR_OK && br) std::fwrite(buf, 1, br, o);
    std::fclose(o);
    f_close(&f);
}

static void test_recorder(const std::string& outdir)
{
    std::puts("[4] Recorder + FatFs (cartao em RAM)");
    g_disk.assign(64u * 1024 * 1024, 0);
    static FATFS fatfs;
    static uint8_t work[4096];
    MKFS_PARM opt = {FM_FAT32, 0, 0, 0, 0};
    FRESULT r = f_mkfs("", &opt, work, sizeof(work));
    CHECK(r == FR_OK, "f_mkfs FAT32: %s", fresult_str(r));
    r = f_mount(&fatfs, "", 1);
    CHECK(r == FR_OK, "f_mount: %s", fresult_str(r));
    f_mkdir(cfg::SD_DIR);
    CHECK(Recorder::next_session(cfg::SD_DIR) == 1, "primeira sessao = 1");

    static Recorder rec(now_us);
    RecMeta m{};
    m.session = Recorder::next_session(cfg::SD_DIR);
    str_copy(m.label, sizeof(m.label), "TESTE");
    m.trial = 3;
    m.position = 1;
    m.source = Source::Sim;
    m.clkin_hz = 8000000;
    m.osr = 512;
    for (auto& gg : m.gain) gg = 32;
    m.split_min = 1;
    str_copy(m.start_time, sizeof(m.start_time), "2026-10-08T23:00:00");
    str_copy(m.uid, sizeof(m.uid), "HOSTTEST");
    r = rec.start(m);
    CHECK(r == FR_OK, "start: %s (%s)", fresult_str(r), rec.file_name());

    const double fs = 7812.5;
    SimGen g;
    g.configure(fs);
    static Block b;
    uint32_t idx = 0;
    uint64_t written = 0;
    const uint64_t total = static_cast<uint64_t>(75 * fs);
    bool gap_done = false;
    uint32_t gap_at = 0;
    while (written < total) {
        uint16_t n = 256;
        uint8_t fl = proto::FLAG_SIMULATED;
        if (!gap_done && written > static_cast<uint64_t>(20 * fs)) { // lacuna proposital de 1000 amostras
            idx += 1000;
            gap_at = idx;
            gap_done = true;
            fl |= proto::FLAG_GAP;
            n = 100; // bloco parcial (como o timeout de 50 ms produziria)
        }
        fill_block(g, b, idx, n, fl);
        r = rec.write_block(b);
        if (r != FR_OK) break;
        idx += n;
        written += n;
        g_fake_us += static_cast<uint64_t>(n / fs * 1e6);
        rec.service();
    }
    CHECK(r == FR_OK, "75 s escritos (%llu amostras), lacuna em %u", static_cast<unsigned long long>(written), gap_at);
    r = rec.stop("motivo_fim=teste\nperdidas_tempo=1000\n");
    CHECK(r == FR_OK, "stop: %s; partes=%u; maior escrita=%u us", fresult_str(r), rec.part(), rec.max_write_us());
    CHECK(rec.part() == 2, "divisao a cada 1 min -> 2 partes");
    CHECK(Recorder::next_session(cfg::SD_DIR) == 2, "proxima sessao = 2");

    DIR d;
    FILINFO fi;
    f_opendir(&d, cfg::SD_DIR);
    while (f_readdir(&d, &fi) == FR_OK && fi.fname[0]) {
        std::printf("       %-40s %10llu B\n", fi.fname, static_cast<unsigned long long>(fi.fsize));
        std::string sd = std::string(cfg::SD_DIR) + "/" + fi.fname;
        dump_file(sd.c_str(), outdir + "/" + fi.fname);
    }
    f_closedir(&d);
    // imagem do cartao (para inspecao com outras ferramentas)
    FILE* img = std::fopen((outdir + "/cartao_fat32.img").c_str(), "wb");
    std::fwrite(g_disk.data(), 1, g_disk.size(), img);
    std::fclose(img);
}

// ---------------------------------------------------------------------------
// UI com controlador falso
// ---------------------------------------------------------------------------
class FakeHost : public ui::Host
{
public:
    ui::Model m;
    Settings s;
    LabelList labels;
    std::vector<ui::Cmd> cmds;
    ui::Model& model() override { return m; }
    Settings& settings() override { return s; }
    void command(ui::Cmd c) override { cmds.push_back(c); }
    void toast(const char* msg) override
    {
        str_copy(m.toast, sizeof(m.toast), msg);
        m.toast_until_ms = m.now_ms + 2000;
    }
};

static void save_pbm(const Gfx& g, const std::string& path)
{
    FILE* f = std::fopen(path.c_str(), "wb");
    std::fprintf(f, "P1\n%d %d\n", Gfx::W, Gfx::H);
    for (int y = 0; y < Gfx::H; ++y) {
        for (int x = 0; x < Gfx::W; ++x) std::fputc(g.get(x, y) ? '1' : '0', f);
        std::fputc('\n', f);
    }
    std::fclose(f);
}

static void test_ui(const std::string& outdir)
{
    std::puts("[5] UI (previas em PBM)");
    static FakeHost h;
    h.labels.set_defaults();
    h.m.labels = &h.labels;
    h.m.sys_hz = 128000000;
    h.m.clkin_hz = 8000000;
    h.m.fs = 7812.5;
    str_copy(h.m.uid, sizeof(h.m.uid), "E6614C311B2A3B2C");
    str_copy(h.m.time_str, sizeof(h.m.time_str), "2026-10-08 23:10:00");
    h.m.adc_ok = true;
    h.m.adc_id = 0x2410;
    h.m.sd_mounted = true;
    h.m.sd_type = 3;
    h.m.sd_total_mb = 30436;
    h.m.sd_free_mb = 30102;
    str_copy(h.m.sd_status, sizeof(h.m.sd_status), "FAT32 ok");
    h.m.next_session = 13;
    h.m.usb_connected = true;
    h.m.acq_running = true;
    h.m.ring_cap = 32;
    h.m.now_ms = 1000;

    // dados reais do simulador
    const double fs = 7812.5;
    SimGen g;
    g.configure(fs);
    LiveStats st;
    st.configure(fs, 0.5);
    static Scope sc;
    sc.configure(fs, 20, 0);
    static Spectrum sp;
    sp.configure(0, 4, fs);
    static Block b;
    uint32_t idx = 0;
    for (int k = 0; k < 40; ++k) {
        fill_block(g, b, idx, 256);
        idx += 256;
        st.add(b);
        sc.add(b);
        sp.add(b, true);
        sp.process();
    }
    for (int c = 0; c < 4; ++c) h.m.lvl[c] = st.level(c);
    h.m.lvl_updates = st.updates();
    h.m.scope_n = sc.snapshot(h.m.scope_min, h.m.scope_max);
    h.m.scope_window_s = sc.window_s();
    h.m.spec_db = sp.dbfs();
    h.m.spec_frames = sp.frames();
    h.m.spec_bin_hz = sp.bin_hz();
    h.m.drdy = 312500;
    h.m.frames = 312484;

    static ui::Ui u;
    u.init(&h);
    static Gfx gfx;
    auto shot = [&](const char* name) {
        u.render(gfx);
        save_pbm(gfx, outdir + "/" + name + ".pbm");
    };
    shot("01_painel");
    u.on_key(ui::Key::Right);
    shot("02_niveis");
    u.on_key(ui::Key::Right);
    shot("03_osciloscopio");
    u.on_key(ui::Key::Right);
    shot("04_espectro");
    u.on_key(ui::Key::Right);
    shot("05_gravacao_parado");
    // gravando
    h.m.recording = true;
    h.m.rec_session = 13;
    str_copy(h.m.rec_file, sizeof(h.m.rec_file), "S0013_E001_SEM_VAZAMENTO_P01_002.bin");
    h.m.rec_part = 2;
    h.m.rec_elapsed_s = 754.2;
    h.m.rec_remaining_s = 1045.8;
    h.m.rec_bytes = 72ull * 1024 * 1024;
    h.m.rec_kBs = 96.4f;
    h.m.rec_max_write_us = 41000;
    h.m.ring_used = 1;
    shot("06_gravando");
    h.m.recording = false;
    // menu
    u.on_key(ui::Key::J);
    shot("07_menu");
    u.on_key(ui::Key::A); // Aquisicao
    shot("08_menu_aquisicao");
    for (int i = 0; i < 6; ++i) u.on_key(ui::Key::Down); // OSR
    u.on_key(ui::Key::A);
    u.on_key(ui::Key::Up);
    shot("09_editando_osr");
    u.on_key(ui::Key::A);
    CHECK(h.s.osr == 1024 && !h.cmds.empty() && h.cmds.back() == ui::Cmd::ApplyAcq,
          "editar OSR 512 -> 1024 gera ApplyAcq");
    u.on_key(ui::Key::B);
    u.on_key(ui::Key::Down); // Gravacao
    u.on_key(ui::Key::A);
    shot("10_menu_gravacao");
    u.on_key(ui::Key::B);
    u.on_key(ui::Key::Down);
    u.on_key(ui::Key::Down);
    u.on_key(ui::Key::Down); // Diagnostico
    u.on_key(ui::Key::A);
    u.on_key(ui::Key::A); // Estatisticas
    shot("11_estatisticas");
    u.on_key(ui::Key::B);
    u.on_key(ui::Key::Down);
    u.on_key(ui::Key::Down); // Piso de ruido
    h.m.noise_valid = true;
    h.m.noise_uv[0] = 0.512f;
    h.m.noise_uv[1] = 0.498f;
    h.m.noise_uv[2] = 0.505f;
    h.m.noise_uv[3] = 0.521f;
    u.on_key(ui::Key::A);
    shot("12_piso_ruido");
    u.on_key(ui::Key::B);
    u.on_key(ui::Key::B);
    u.on_key(ui::Key::Down); // Sistema
    u.on_key(ui::Key::A);
    u.on_key(ui::Key::Down);
    u.on_key(ui::Key::A); // Restaurar padrao (confirmacao)
    shot("13_confirmacao");
    u.on_key(ui::Key::B);
    u.on_key(ui::Key::BLong);
    h.m.toast_until_ms = 0;
    // paginas de SD / diagnostico / sistema
    h.m.n_files = 3;
    str_copy(h.m.files[0].name, sizeof(h.m.files[0].name), "S0012_E003_VAZAMENTO_P01.txt");
    h.m.files[0].size_kb = 1;
    str_copy(h.m.files[1].name, sizeof(h.m.files[1].name), "S0012_E003_VAZAMENTO_P01_002.bin");
    h.m.files[1].size_kb = 18000;
    str_copy(h.m.files[2].name, sizeof(h.m.files[2].name), "S0012_E003_VAZAMENTO_P01_001.bin");
    h.m.files[2].size_kb = 56300;
    h.m.bench_valid = true;
    h.m.bench_write_kBs = 612;
    h.m.bench_read_kBs = 880;
    h.m.bench_max_ms = 38.5f;
    str_copy(h.m.adc_regs, sizeof(h.m.adc_regs),
             "ID=2410 ST=0500 MODE=0511 CLK=0F0A GAIN=5555 CFG=0600 THL=0000 C0=0000 C1=0000 C2=0000 C3=0000 ");
    h.m.joy_raw_x = 2050;
    h.m.joy_raw_y = 3900;
    h.m.btn_b = true;
    u.on_key(ui::Key::J);
    for (int i = 0; i < 3; ++i) u.on_key(ui::Key::Down);
    u.on_key(ui::Key::A); // Cartao SD
    u.on_key(ui::Key::A);
    shot("15_sd_info");
    u.on_key(ui::Key::B);
    u.on_key(ui::Key::Down);
    u.on_key(ui::Key::A);
    shot("16_sd_arquivos");
    u.on_key(ui::Key::B);
    u.on_key(ui::Key::Down);
    u.on_key(ui::Key::A);
    shot("17_sd_teste");
    u.on_key(ui::Key::B);
    u.on_key(ui::Key::B);
    u.on_key(ui::Key::Down); // Diagnostico
    u.on_key(ui::Key::A);
    u.on_key(ui::Key::Down);
    u.on_key(ui::Key::A);
    shot("18_adc_regs");
    u.on_key(ui::Key::B);
    u.on_key(ui::Key::Down);
    u.on_key(ui::Key::Down);
    u.on_key(ui::Key::A);
    shot("19_entradas");
    u.on_key(ui::Key::B);
    u.on_key(ui::Key::B);
    u.on_key(ui::Key::Down); // Sistema
    u.on_key(ui::Key::A);
    u.on_key(ui::Key::Up); // ultimo item = Sobre
    u.on_key(ui::Key::A);
    shot("20_sobre");
    u.on_key(ui::Key::B);
    u.on_key(ui::Key::BLong);
    // ADC ausente
    h.m.adc_ok = false;
    h.m.acq_running = false;
    h.m.lvl_updates = 0;
    h.toast("ADC nao detectado");
    shot("14_sem_adc");
    CHECK(true, "20 telas renderizadas");
}

static void test_peak_indicator()
{
    std::puts("[6] pico e saturacao (nao acumulados)");
    LiveStats stats;
    stats.configure(32.0, 0.5); // janela de 16 amostras
    Block b{};
    b.n = 16;
    for (unsigned i = 0; i < b.n; ++i) {
        put_int24_be(b.data + i * 12, -8388608);
        put_int24_be(b.data + i * 12 + 3, -4194304);
        put_int24_be(b.data + i * 12 + 6, i & 1 ? 2097152 : -2097152);
        put_int24_be(b.data + i * 12 + 9, 0);
    }
    stats.add(b);
    CHECK(stats.level(0).peak_frac == 1.0f && stats.level(0).clips == 16,
          "limite negativo: Pk 100%%, 16 amostras saturadas");
    CHECK(stats.level(0).rms_ac == 0.0,
          "sinal DC saturado pode ter RMS AC zero e Pk 100%%");
    CHECK(stats.level(1).peak_frac == 0.5f && stats.level(1).clips == 0 && stats.level(1).rms_ac == 0.0,
          "DC de meia escala: Pk 50%%, sem saturacao, RMS AC zero");
    CHECK(stats.level(2).peak_frac == 0.25f && std::abs(stats.level(2).rms_ac - 2097152.0) < 0.01,
          "alternancia +/-25%%: pico e RMS corretos");
    std::memset(b.data, 0, sizeof(b.data));
    stats.add(b);
    CHECK(stats.level(0).peak_frac == 0.0f && stats.level(0).clips == 0,
          "proxima janela zerada: pico e saturacao deixam de indicar 100%%");
}

int main(int argc, char** argv)
{
    std::string out = argc > 1 ? argv[1] : ".";
    test_protocol();
    test_settings();
    test_dsp();
    test_recorder(out);
    test_ui(out);
    test_peak_indicator();
    std::printf("\n%s (%d falha(s))\n", g_fail ? "FALHOU" : "TUDO OK", g_fail);
    return g_fail ? 1 : 0;
}
