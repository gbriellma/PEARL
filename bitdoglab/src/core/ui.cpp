#include "ui.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace pearl::ui
{

// ===========================================================================
// formatadores
// ===========================================================================
void fmt_hz(char* out, std::size_t n, double hz)
{
    if (hz < 1000.0) std::snprintf(out, n, "%.1fHz", hz);
    else if (hz < 10000.0) std::snprintf(out, n, "%.3gk", hz / 1000.0);
    else std::snprintf(out, n, "%.1fk", hz / 1000.0);
}

void fmt_volts(char* out, std::size_t n, double v)
{
    double a = std::fabs(v);
    if (a < 1e-6) std::snprintf(out, n, "%.0fnV", v * 1e9);
    else if (a < 1e-3) std::snprintf(out, n, "%.3g\x85V", v * 1e6);
    else if (a < 1.0) std::snprintf(out, n, "%.3gmV", v * 1e3);
    else std::snprintf(out, n, "%.3gV", v);
}

void fmt_hms(char* out, std::size_t n, double seconds)
{
    if (seconds < 0) seconds = 0;
    unsigned long s = static_cast<unsigned long>(seconds);
    std::snprintf(out, n, "%02lu:%02lu:%02lu", s / 3600, (s / 60) % 60, s % 60);
}

void fmt_bytes(char* out, std::size_t n, uint64_t b)
{
    if (b < 1024ull * 1024) std::snprintf(out, n, "%.1fkB", static_cast<double>(b) / 1024.0);
    else if (b < 1024ull * 1024 * 1024) std::snprintf(out, n, "%.1fMB", static_cast<double>(b) / 1048576.0);
    else std::snprintf(out, n, "%.2fGB", static_cast<double>(b) / 1073741824.0);
}

// ===========================================================================
// tabelas de menu
// ===========================================================================
enum class Kind : uint8_t { Sub, Value, Action, Page };

struct Item
{
    const char* label = nullptr;
    Kind kind = Kind::Action;
    const Menu* sub = nullptr;
    int (*get)(Ui&) = nullptr;
    void (*set)(Ui&, int) = nullptr;
    int lo = 0;
    int (*hi)(Ui&) = nullptr;
    void (*fmt)(Ui&, int, char*, std::size_t) = nullptr;
    Cmd cmd = Cmd::None;  ///< Action: comando; Value: comando apos alterar; Page: comando ao abrir
    bool confirm = false;
    bool lock_rec = false; ///< bloqueado durante a gravacao
    Ui::PageFn page = nullptr;
    Ui::PageKeyFn page_key = nullptr;
    int step = 1;
};

struct Menu
{
    const char* title;
    const Item* items;
    int n;
};

namespace
{
constexpr Item SUB(const char* l, const Menu* m)
{
    Item i{};
    i.label = l;
    i.kind = Kind::Sub;
    i.sub = m;
    return i;
}
constexpr Item VAL(const char* l, int (*get)(Ui&), void (*set)(Ui&, int), int lo, int (*hi)(Ui&),
                   void (*fmt)(Ui&, int, char*, std::size_t), Cmd after, bool lock_rec, int step = 1)
{
    Item i{};
    i.label = l;
    i.kind = Kind::Value;
    i.get = get;
    i.set = set;
    i.lo = lo;
    i.hi = hi;
    i.fmt = fmt;
    i.cmd = after;
    i.lock_rec = lock_rec;
    i.step = step;
    return i;
}
constexpr Item ACT(const char* l, Cmd c, bool confirm = false, bool lock_rec = false)
{
    Item i{};
    i.label = l;
    i.kind = Kind::Action;
    i.cmd = c;
    i.confirm = confirm;
    i.lock_rec = lock_rec;
    return i;
}
constexpr Item PAGE(const char* l, Ui::PageFn f, Ui::PageKeyFn k = nullptr, Cmd on_open = Cmd::None)
{
    Item i{};
    i.label = l;
    i.kind = Kind::Page;
    i.page = f;
    i.page_key = k;
    i.cmd = on_open;
    return i;
}

// ---- formatadores de valor ----
void f_onoff(Ui&, int v, char* o, std::size_t n) { std::snprintf(o, n, "%s", v ? "sim" : "nao"); }
void f_int(Ui&, int v, char* o, std::size_t n) { std::snprintf(o, n, "%d", v); }
void f_gain(Ui&, int v, char* o, std::size_t n) { std::snprintf(o, n, "%u", GAIN_VALUES[v]); }
void f_osr(Ui& u, int v, char* o, std::size_t n)
{
    char hz[12];
    fmt_hz(hz, sizeof(hz), sample_rate_hz(u.m().clkin_hz ? u.m().clkin_hz : cfg::CLKIN_TARGET_HZ, OSR_VALUES[v]));
    std::snprintf(o, n, "%u %s", OSR_VALUES[v], hz);
}
void f_dcb(Ui& u, int v, char* o, std::size_t n)
{
    if (!v) {
        std::snprintf(o, n, "off");
        return;
    }
    double fc = dcblock_cutoff_hz(static_cast<uint8_t>(v), u.m().fs > 0 ? u.m().fs : 7812.5);
    if (fc >= 1.0) std::snprintf(o, n, "%d %.3gHz", v, fc);
    else std::snprintf(o, n, "%d %.2gHz", v, fc);
}
void f_mux(Ui&, int v, char* o, std::size_t n) { std::snprintf(o, n, "%s", v ? "CURTO" : "normal"); }
void f_src(Ui&, int v, char* o, std::size_t n) { std::snprintf(o, n, "%s", v ? "SIMULADO" : "ADC"); }
void f_label(Ui& u, int v, char* o, std::size_t n)
{
    const LabelList* L = u.m().labels;
    if (L && v >= 0 && static_cast<std::size_t>(v) < L->count) std::snprintf(o, n, "%s", L->names[v]);
    else std::snprintf(o, n, "%s", u.s().label);
}
void f_dur(Ui&, int v, char* o, std::size_t n)
{
    uint32_t d = DURATIONS_S[v];
    if (!d) std::snprintf(o, n, "continuo");
    else if (d < 60) std::snprintf(o, n, "%lus", static_cast<unsigned long>(d));
    else if (d < 3600) std::snprintf(o, n, "%lumin", static_cast<unsigned long>(d / 60));
    else std::snprintf(o, n, "%luh", static_cast<unsigned long>(d / 3600));
}
void f_split(Ui&, int v, char* o, std::size_t n)
{
    if (!SPLITS_MIN[v]) std::snprintf(o, n, "nao");
    else std::snprintf(o, n, "%umin", SPLITS_MIN[v]);
}
void f_recdisp(Ui&, int v, char* o, std::size_t n)
{
    static const char* t[] = {"normal", "eco 1Hz", "apagada"};
    std::snprintf(o, n, "%s", t[v]);
}
void f_ch(Ui&, int v, char* o, std::size_t n) { std::snprintf(o, n, "CH%d", v); }
void f_win(Ui&, int v, char* o, std::size_t n)
{
    unsigned ms = SCOPE_WINDOWS_MS[v];
    if (ms < 1000) std::snprintf(o, n, "%ums", ms);
    else std::snprintf(o, n, "%us", ms / 1000);
}
void f_scale(Ui&, int v, char* o, std::size_t n)
{
    uint32_t p = SCOPE_SCALES_PPM[v];
    if (!p) std::snprintf(o, n, "auto");
    else std::snprintf(o, n, "+-%g%%", p / 10000.0);
}
void f_band(Ui& u, int v, char* o, std::size_t n)
{
    double fs = u.m().fs > 0 ? u.m().fs : 7812.5;
    static const int div[] = {2, 8, 32};
    char hz[12];
    fmt_hz(hz, sizeof(hz), fs / div[v]);
    std::snprintf(o, n, "0-%s", hz);
}
void f_avg(Ui&, int v, char* o, std::size_t n) { std::snprintf(o, n, "%u", SPEC_AVERAGES[v]); }
void f_ref(Ui&, int v, char* o, std::size_t n) { std::snprintf(o, n, "%ddBFS", -10 * v); }

int index_of_gain(uint8_t g)
{
    for (std::size_t i = 0; i < N_GAIN; ++i)
        if (GAIN_VALUES[i] == g) return static_cast<int>(i);
    return 5;
}
int index_of_osr(uint16_t o)
{
    for (std::size_t i = 0; i < N_OSR; ++i)
        if (OSR_VALUES[i] == o) return static_cast<int>(i);
    return 2;
}

int hi1(Ui&) { return 1; }
int hi2(Ui&) { return 2; }
int hi3(Ui&) { return 3; }
int hi15(Ui&) { return 15; }
int hi_gain(Ui&) { return static_cast<int>(N_GAIN) - 1; }
int hi_osr(Ui&) { return static_cast<int>(N_OSR) - 1; }
int hi_labels(Ui& u) { return u.m().labels && u.m().labels->count ? static_cast<int>(u.m().labels->count) - 1 : 0; }
int hi_trial(Ui&) { return 999; }
int hi_pos(Ui&) { return 99; }
int hi_dur(Ui&) { return static_cast<int>(N_DURATIONS) - 1; }
int hi_split(Ui&) { return static_cast<int>(N_SPLITS) - 1; }
int hi_win(Ui&) { return static_cast<int>(N_SCOPE_WINDOWS) - 1; }
int hi_scale(Ui&) { return static_cast<int>(N_SCOPE_SCALES) - 1; }
int hi_avg(Ui&) { return static_cast<int>(N_SPEC_AVERAGES) - 1; }
int hi_ref(Ui&) { return 10; }

template <int CH> int get_gain_ch(Ui& u) { return index_of_gain(u.s().gain[CH]); }
template <int CH> void set_gain_ch(Ui& u, int v) { u.s().gain[CH] = GAIN_VALUES[v]; }
template <int CH> int get_ch_on(Ui& u) { return u.s().ch_en[CH] ? 1 : 0; }
/// Liga/desliga o canal; o ultimo canal ligado nao pode ser desligado.
template <int CH> void set_ch_on(Ui& u, int v)
{
    if (!v && ch_mask(u.s()) == (1u << CH)) return;
    u.s().ch_en[CH] = static_cast<uint8_t>(v ? 1 : 0);
}
void f_chon(Ui&, int v, char* o, std::size_t n) { std::snprintf(o, n, "%s", v ? "ligado" : "deslig."); }

// ---------------------------------------------------------------------------
// paginas (telas de informacao dentro do menu)
// ---------------------------------------------------------------------------
void page_title(Gfx& g, const char* t)
{
    g.fill_rect(0, 0, Gfx::W, 9);
    g.text(2, 1, t, 1, false);
}

void page_sd(Ui& u, Gfx& g)
{
    Model& m = u.m();
    page_title(g, "Cartao SD");
    static const char* types[] = {"-", "SDSC v1", "SDSC v2", "SDHC/XC"};
    g.textf(0, 12, "Estado: %s", m.sd_mounted ? "montado" : "ausente");
    g.textf(0, 21, "Tipo:   %s", types[m.sd_type & 3]);
    g.textf(0, 30, "Total:  %lu MB", static_cast<unsigned long>(m.sd_total_mb));
    g.textf(0, 39, "Livre:  %lu MB", static_cast<unsigned long>(m.sd_free_mb));
    g.textf(0, 48, "%s", m.sd_status);
    if (m.sd_mounted) g.textf(0, 56, "Prox. sessao S%04lu", static_cast<unsigned long>(m.next_session));
}

void page_files(Ui& u, Gfx& g)
{
    Model& m = u.m();
    page_title(g, "Arquivos /PEARL");
    if (!m.sd_mounted) {
        g.text(0, 20, "Sem cartao montado");
        return;
    }
    if (!m.n_files) {
        g.text(0, 20, "Nenhum arquivo");
        return;
    }
    if (u.page_scroll > m.n_files - 1) u.page_scroll = m.n_files - 1;
    if (u.page_scroll < 0) u.page_scroll = 0;
    int row = 0;
    for (int i = u.page_scroll; i < m.n_files && row < 3; ++i, ++row) {
        char nm[24];
        const char* fn = m.files[i].name;
        std::size_t L = std::strlen(fn);
        if (L <= 21) std::snprintf(nm, sizeof(nm), "%.21s", fn);
        else std::snprintf(nm, sizeof(nm), "%.9s~%s", fn, fn + L - 11); // inicio + final (parte/extensao)
        g.text(0, 11 + row * 18, nm);
        char sz[12];
        fmt_bytes(sz, sizeof(sz), static_cast<uint64_t>(m.files[i].size_kb) * 1024u);
        g.textf(8, 19 + row * 18, "%s", sz);
    }
    g.textf(110, 56, "%d", m.n_files);
}
bool key_files(Ui& u, Key k)
{
    if (k == Key::Up || k == Key::Left) { --u.page_scroll; return true; }
    if (k == Key::Down || k == Key::Right) { ++u.page_scroll; return true; }
    if (k == Key::A) { u.host()->command(Cmd::SdList); return true; }
    return false;
}

void page_bench(Ui& u, Gfx& g)
{
    Model& m = u.m();
    page_title(g, "Teste do cartao");
    g.text(0, 12, "Grava e le 1 MB em");
    g.text(0, 20, "/PEARL/_bench.tmp");
    if (m.bench_valid) {
        g.textf(0, 31, "Escrita %.0f kB/s", m.bench_write_kBs);
        g.textf(0, 40, "Leitura %.0f kB/s", m.bench_read_kBs);
        g.textf(0, 49, "Pior escrita %.0f ms", m.bench_max_ms);
    }
    g.text(0, 57, "A: executar  B: sair");
}
bool key_bench(Ui& u, Key k)
{
    if (k == Key::A) {
        if (u.m().recording) u.host()->toast("Pare a gravacao");
        else u.host()->command(Cmd::SdBench);
        return true;
    }
    return false;
}

void page_stats(Ui& u, Gfx& g)
{
    Model& m = u.m();
    page_title(g, "Estatisticas");
    g.textf(0, 10, "DRDY %lu", static_cast<unsigned long>(m.drdy));
    g.textf(0, 18, "amostras %lu", static_cast<unsigned long>(m.frames));
    g.textf(0, 26, "perd %lu cheio %lu", static_cast<unsigned long>(m.lost), static_cast<unsigned long>(m.ring_full));
    g.textf(0, 34, "CRC ADC %lu  SD %lums", static_cast<unsigned long>(m.crc_err),
            static_cast<unsigned long>(m.rec_max_write_us / 1000));
    g.textf(0, 42, "buffer %lu/%lu max %lu", static_cast<unsigned long>(m.ring_used),
            static_cast<unsigned long>(m.ring_cap), static_cast<unsigned long>(m.ring_hw));
    g.textf(0, 50, "USB %s desc %lu", m.usb_streaming ? "on" : "off", static_cast<unsigned long>(m.usb_drops));
    g.textf(0, 57, "WiFi %s", m.wifi_up ? m.wifi_ip : "off");
}

void page_regs(Ui& u, Gfx& g)
{
    Model& m = u.m();
    page_title(g, "ADC registradores");
    if (!m.adc_ok && !m.adc_regs[0]) {
        g.text(0, 14, "ADC nao detectado");
        g.text(0, 24, "(ID diferente 0x24xx)");
        return;
    }
    // quebra o texto "NOME=XXXX NOME=XXXX ..." em linhas de 21 caracteres
    const char* p = m.adc_regs;
    int y = 11;
    char line[22];
    while (*p && y < 64) {
        int n = 0;
        while (*p == ' ') ++p;
        const char* lastsp = nullptr;
        const char* q = p;
        while (*q && n < 21) {
            if (*q == ' ') lastsp = q;
            ++q;
            ++n;
        }
        int len = (*q && lastsp) ? static_cast<int>(lastsp - p) : static_cast<int>(q - p);
        std::memcpy(line, p, static_cast<std::size_t>(len));
        line[len] = '\0';
        g.text(0, y, line);
        y += 8;
        p += len;
    }
}

void page_noise(Ui& u, Gfx& g)
{
    Model& m = u.m();
    page_title(g, "Piso de ruido");
    if (m.noise_running) {
        g.text(0, 20, "Medindo (entradas");
        g.text(0, 28, "em curto, 2 s)...");
        return;
    }
    if (!m.noise_valid) {
        g.text(0, 12, "Curto-circuita as");
        g.text(0, 20, "entradas (MUX=curto)");
        g.text(0, 28, "e mede o RMS 2 s.");
        g.text(0, 40, "Usa ganhos atuais.");
        g.text(0, 56, "A: medir  B: sair");
        return;
    }
    for (int c = 0; c < 4; ++c) {
        char v[16];
        fmt_volts(v, sizeof(v), m.noise_uv[c] * 1e-6);
        if (!ch_on(u.s(), static_cast<unsigned>(c))) g.textf(0, 11 + c * 9, "CH%d desligado", c);
        else g.textf(0, 11 + c * 9, "CH%d G%-3u %s rms", c, u.s().gain[c], v);
    }
    g.text(0, 56, "A: repetir B: sair");
}
bool key_noise(Ui& u, Key k)
{
    if (k == Key::A) {
        if (u.m().recording) u.host()->toast("Pare a gravacao");
        else u.host()->command(Cmd::NoiseTest);
        return true;
    }
    return false;
}

void page_inputs(Ui& u, Gfx& g)
{
    Model& m = u.m();
    page_title(g, "Entradas");
    g.textf(0, 12, "Joy X %4u  Y %4u", m.joy_raw_x, m.joy_raw_y);
    g.textf(0, 21, "A %s  B %s  J %s", m.btn_a ? "ON " : "off", m.btn_b ? "ON " : "off", m.btn_j ? "ON " : "off");
    // ponto do joystick
    g.rect(88, 30, 34, 34);
    int px = 88 + 1 + static_cast<int>(m.joy_raw_x) * 31 / 4095;
    int py = 30 + 1 + 31 - static_cast<int>(m.joy_raw_y) * 31 / 4095;
    g.fill_rect(px - 1, py - 1, 3, 3);
    g.text(0, 32, "Mova p/ cima:");
    g.text(0, 40, "o ponto sobe?");
    g.text(0, 48, "Senao: Sistema");
    g.text(0, 56, "> Joy inverter");
}
bool key_inputs(Ui&, Key k)
{
    // so B sai (B longo tambem); demais teclas sao "engolidas" para teste
    return k != Key::B && k != Key::BLong;
}

void page_about(Ui& u, Gfx& g)
{
    Model& m = u.m();
    page_title(g, "Sobre");
    g.textf(0, 10, "PEARL fw %s", cfg::FW_VERSION);
    g.textf(0, 18, "clk %luMHz ADC %04X", static_cast<unsigned long>(m.sys_hz / 1000000u), m.adc_id);
    g.textf(0, 26, "boot %lums SD %lums", static_cast<unsigned long>(m.boot_ms), static_cast<unsigned long>(m.boot_sd_ms));
    g.textf(0, 34, "%.21s", m.uid);
    g.textf(0, 42, "%s", m.time_str[0] ? m.time_str : "hora nao ajustada");
    g.textf(0, 50, "reset: %.13s", m.reset_str);
}

// ---------------------------------------------------------------------------
// menus
// ---------------------------------------------------------------------------
extern const Menu M_ACQ, M_REC, M_VIEW, M_SD, M_DIAG, M_SYS;

const Item ACQ_ITEMS[] = {
    VAL("Fonte", [](Ui& u) { return u.s().source == Source::Sim ? 1 : 0; },
        [](Ui& u, int v) { u.s().source = v ? Source::Sim : Source::Adc; }, 0, hi1, f_src, Cmd::ApplyAcq, true),
    VAL("Ganho todos", [](Ui& u) { return index_of_gain(u.s().gain[0]); },
        [](Ui& u, int v) { for (auto& g : u.s().gain) g = GAIN_VALUES[v]; }, 0, hi_gain, f_gain, Cmd::ApplyAcq, true),
    VAL("Ganho CH0", get_gain_ch<0>, set_gain_ch<0>, 0, hi_gain, f_gain, Cmd::ApplyAcq, true),
    VAL("Ganho CH1", get_gain_ch<1>, set_gain_ch<1>, 0, hi_gain, f_gain, Cmd::ApplyAcq, true),
    VAL("Ganho CH2", get_gain_ch<2>, set_gain_ch<2>, 0, hi_gain, f_gain, Cmd::ApplyAcq, true),
    VAL("Ganho CH3", get_gain_ch<3>, set_gain_ch<3>, 0, hi_gain, f_gain, Cmd::ApplyAcq, true),
    VAL("OSR", [](Ui& u) { return index_of_osr(u.s().osr); }, [](Ui& u, int v) { u.s().osr = OSR_VALUES[v]; }, 0,
        hi_osr, f_osr, Cmd::ApplyAcq, true),
    VAL("DC-block", [](Ui& u) { return static_cast<int>(u.s().dcblock); },
        [](Ui& u, int v) { u.s().dcblock = static_cast<uint8_t>(v); }, 0, hi15, f_dcb, Cmd::ApplyAcq, true),
    VAL("Entrada", [](Ui& u) { return static_cast<int>(u.s().mux); },
        [](Ui& u, int v) { u.s().mux = static_cast<uint8_t>(v); }, 0, hi1, f_mux, Cmd::ApplyAcq, true),
    VAL("CH0", get_ch_on<0>, set_ch_on<0>, 0, hi1, f_chon, Cmd::ApplyAcq, true),
    VAL("CH1", get_ch_on<1>, set_ch_on<1>, 0, hi1, f_chon, Cmd::ApplyAcq, true),
    VAL("CH2", get_ch_on<2>, set_ch_on<2>, 0, hi1, f_chon, Cmd::ApplyAcq, true),
    VAL("CH3", get_ch_on<3>, set_ch_on<3>, 0, hi1, f_chon, Cmd::ApplyAcq, true),
    ACT("Ao vivo liga/desl.", Cmd::AcqToggle, false, true),
    ACT("Reiniciar ADC", Cmd::AdcReinit, false, true),
};
const Menu M_ACQ{"Aquisicao", ACQ_ITEMS, static_cast<int>(sizeof(ACQ_ITEMS) / sizeof(Item))};

const Item REC_ITEMS[] = {
    VAL("Rotulo", [](Ui& u) { return u.m().labels ? u.m().labels->find(u.s().label) : 0; },
        [](Ui& u, int v) {
            if (u.m().labels && static_cast<std::size_t>(v) < u.m().labels->count)
                str_copy(u.s().label, sizeof(u.s().label), u.m().labels->names[v]);
        },
        0, hi_labels, f_label, Cmd::None, true),
    VAL("Ensaio", [](Ui& u) { return static_cast<int>(u.s().trial); },
        [](Ui& u, int v) { u.s().trial = static_cast<uint16_t>(v); }, 1, hi_trial, f_int, Cmd::None, true),
    VAL("Posicao", [](Ui& u) { return static_cast<int>(u.s().position); },
        [](Ui& u, int v) { u.s().position = static_cast<uint8_t>(v); }, 0, hi_pos, f_int, Cmd::None, true),
    VAL("Duracao",
        [](Ui& u) {
            for (std::size_t i = 0; i < N_DURATIONS; ++i)
                if (DURATIONS_S[i] == u.s().duration_s) return static_cast<int>(i);
            return 0;
        },
        [](Ui& u, int v) { u.s().duration_s = DURATIONS_S[v]; }, 0, hi_dur, f_dur, Cmd::None, true),
    VAL("Dividir arq.",
        [](Ui& u) {
            for (std::size_t i = 0; i < N_SPLITS; ++i)
                if (SPLITS_MIN[i] == u.s().split_min) return static_cast<int>(i);
            return 0;
        },
        [](Ui& u, int v) { u.s().split_min = SPLITS_MIN[v]; }, 0, hi_split, f_split, Cmd::None, true),
    VAL("Tela grav.", [](Ui& u) { return static_cast<int>(u.s().rec_display); },
        [](Ui& u, int v) { u.s().rec_display = static_cast<uint8_t>(v); }, 0, hi2, f_recdisp, Cmd::None, false),
    VAL("USB junto", [](Ui& u) { return static_cast<int>(u.s().usb_stream); },
        [](Ui& u, int v) { u.s().usb_stream = static_cast<uint8_t>(v); }, 0, hi1, f_onoff, Cmd::None, false),
    ACT("Iniciar gravacao", Cmd::RecStart),
    ACT("Parar gravacao", Cmd::RecStop, true),
};
const Menu M_REC{"Gravacao", REC_ITEMS, static_cast<int>(sizeof(REC_ITEMS) / sizeof(Item))};

const Item VIEW_ITEMS[] = {
    VAL("Canal", [](Ui& u) { return static_cast<int>(u.s().view_ch); },
        [](Ui& u, int v) {
            // canal fora de uso: avanca para o proximo em uso
            for (int k = 0; k < 4 && !ch_on(u.s(), static_cast<unsigned>(v)); ++k) v = (v + 1) & 3;
            u.s().view_ch = static_cast<uint8_t>(v);
        }, 0, hi3, f_ch, Cmd::ApplyView, false),
    VAL("Osc. janela", [](Ui& u) { return static_cast<int>(u.s().scope_win); },
        [](Ui& u, int v) { u.s().scope_win = static_cast<uint8_t>(v); }, 0, hi_win, f_win, Cmd::ApplyView, false),
    VAL("Osc. escala", [](Ui& u) { return static_cast<int>(u.s().scope_scale); },
        [](Ui& u, int v) { u.s().scope_scale = static_cast<uint8_t>(v); }, 0, hi_scale, f_scale, Cmd::ApplyView, false),
    VAL("Esp. faixa", [](Ui& u) { return static_cast<int>(u.s().spec_band); },
        [](Ui& u, int v) { u.s().spec_band = static_cast<uint8_t>(v); }, 0, hi2, f_band, Cmd::ApplyView, false),
    VAL("Esp. medias", [](Ui& u) { return static_cast<int>(u.s().spec_avg); },
        [](Ui& u, int v) { u.s().spec_avg = static_cast<uint8_t>(v); }, 0, hi_avg, f_avg, Cmd::ApplyView, false),
    VAL("Esp. topo", [](Ui& u) { return -u.s().spec_ref_db / 10; },
        [](Ui& u, int v) { u.s().spec_ref_db = static_cast<int8_t>(-10 * v); }, 0, hi_ref, f_ref, Cmd::ApplyView, false),
};
const Menu M_VIEW{"Visualizacao", VIEW_ITEMS, static_cast<int>(sizeof(VIEW_ITEMS) / sizeof(Item))};

const Item SD_ITEMS[] = {
    PAGE("Info do cartao", page_sd),
    PAGE("Arquivos", page_files, key_files, Cmd::SdList),
    PAGE("Teste velocidade", page_bench, key_bench),
    ACT("Montar de novo", Cmd::SdMount, false, true),
    ACT("Teste pinos SD", Cmd::SdPinTest, false, true),
    ACT("Teste SD SPI hw", Cmd::SdHwTest, false, true),
    ACT("Recarregar rotulos", Cmd::ReloadLabels, false, true),
};
const Menu M_SD{"Cartao SD", SD_ITEMS, static_cast<int>(sizeof(SD_ITEMS) / sizeof(Item))};

const Item DIAG_ITEMS[] = {
    PAGE("Estatisticas", page_stats),
    PAGE("ADC registradores", page_regs, nullptr, Cmd::AdcRegs),
    PAGE("Piso de ruido", page_noise, key_noise),
    PAGE("Teste entradas", page_inputs, key_inputs),
};
const Menu M_DIAG{"Diagnostico", DIAG_ITEMS, static_cast<int>(sizeof(DIAG_ITEMS) / sizeof(Item))};

const Item SYS_ITEMS[] = {
    ACT("Salvar config SD", Cmd::SaveSettings),
    ACT("Restaurar padrao", Cmd::LoadDefaults, true, true),
    VAL("Som", [](Ui& u) { return static_cast<int>(u.s().sound); },
        [](Ui& u, int v) { u.s().sound = static_cast<uint8_t>(v); }, 0, hi1, f_onoff, Cmd::ApplySystem, false),
    VAL("LED", [](Ui& u) { return static_cast<int>(u.s().led); },
        [](Ui& u, int v) { u.s().led = static_cast<uint8_t>(v); }, 0, hi1, f_onoff, Cmd::ApplySystem, false),
    VAL("Joy trocar eixos", [](Ui& u) { return static_cast<int>(u.s().joy_swap); },
        [](Ui& u, int v) { u.s().joy_swap = static_cast<uint8_t>(v); }, 0, hi1, f_onoff, Cmd::ApplySystem, false),
    VAL("Joy inverter X", [](Ui& u) { return static_cast<int>(u.s().joy_inv_x); },
        [](Ui& u, int v) { u.s().joy_inv_x = static_cast<uint8_t>(v); }, 0, hi1, f_onoff, Cmd::ApplySystem, false),
    VAL("Joy inverter Y", [](Ui& u) { return static_cast<int>(u.s().joy_inv_y); },
        [](Ui& u, int v) { u.s().joy_inv_y = static_cast<uint8_t>(v); }, 0, hi1, f_onoff, Cmd::ApplySystem, false),
    VAL("Ao ligar: ao vivo", [](Ui& u) { return static_cast<int>(u.s().auto_live); },
        [](Ui& u, int v) { u.s().auto_live = static_cast<uint8_t>(v); }, 0, hi1, f_onoff, Cmd::None, false),
    VAL("Tela 180 graus", [](Ui& u) { return static_cast<int>(u.s().oled_flip); },
        [](Ui& u, int v) { u.s().oled_flip = static_cast<uint8_t>(v); }, 0, hi1, f_onoff, Cmd::ApplySystem, false),
    PAGE("Sobre", page_about),
};
const Menu M_SYS{"Sistema", SYS_ITEMS, static_cast<int>(sizeof(SYS_ITEMS) / sizeof(Item))};

const Item MAIN_ITEMS[] = {
    SUB("Aquisicao", &M_ACQ), SUB("Gravacao", &M_REC),    SUB("Visualizacao", &M_VIEW),
    SUB("Cartao SD", &M_SD),  SUB("Diagnostico", &M_DIAG), SUB("Sistema", &M_SYS),
};
const Menu M_MAIN{"Menu", MAIN_ITEMS, static_cast<int>(sizeof(MAIN_ITEMS) / sizeof(Item))};

constexpr int MENU_ROWS = 6; // linhas visiveis abaixo do titulo

} // namespace

// ===========================================================================
// Ui
// ===========================================================================
void Ui::init(Host* host)
{
    host_ = host;
    screen_ = SCR_PANEL;
    depth_ = 0;
    editing_ = false;
    confirm_ = nullptr;
    page_ = nullptr;
}

void Ui::set_screen(int s)
{
    screen_ = (s % SCR_COUNT + SCR_COUNT) % SCR_COUNT;
    host_->command(Cmd::ApplyView);
}

void Ui::open_page(PageFn draw, PageKeyFn key)
{
    page_ = draw;
    page_key_ = key;
    page_scroll = 0;
}

void Ui::on_key(Key k)
{
    if (k == Key::None) return;
    if (confirm_) {
        const Item* it = confirm_;
        if (k == Key::A || k == Key::J) {
            confirm_ = nullptr;
            host_->command(it->cmd);
        } else if (k == Key::B || k == Key::BLong) {
            confirm_ = nullptr;
        }
        return;
    }
    if (page_) {
        if (page_key_ && page_key_(*this, k)) return;
        if (k == Key::B || k == Key::BLong || k == Key::J) page_ = nullptr;
        return;
    }
    if (depth_ > 0) menu_key(k);
    else view_key(k);
}

void Ui::view_key(Key k)
{
    Settings& st = s();
    Model& md = m();
    switch (k) {
    case Key::Left: set_screen(screen_ - 1); break;
    case Key::Right: set_screen(screen_ + 1); break;
    case Key::J:
        depth_ = 1;
        stack_[0] = &M_MAIN;
        sel_[0] = top_[0] = 0;
        break;
    case Key::A:
        if (md.recording) host_->toast("Segure A p/ parar");
        else host_->command(Cmd::RecStart);
        break;
    case Key::ALong:
        if (md.recording) host_->command(Cmd::RecStop);
        break;
    case Key::B:
        if (screen_ == SCR_SCOPE || screen_ == SCR_SPECTRUM || screen_ == SCR_LEVELS) {
            do st.view_ch = static_cast<uint8_t>((st.view_ch + 1) & 3);
            while (!ch_on(st, st.view_ch)); // pula canais desligados
            host_->command(Cmd::ApplyView);
        } else if (screen_ == SCR_PANEL) {
            if (md.recording) host_->toast("Gravando");
            else host_->command(Cmd::AcqToggle);
        }
        break;
    case Key::BLong:
        if (screen_ == SCR_SCOPE) {
            st.scope_scale = static_cast<uint8_t>((st.scope_scale + 1) % N_SCOPE_SCALES);
            host_->command(Cmd::ApplyView);
        } else if (screen_ == SCR_SPECTRUM) {
            st.spec_avg = static_cast<uint8_t>((st.spec_avg + 1) % N_SPEC_AVERAGES);
            host_->command(Cmd::ApplyView);
        }
        break;
    case Key::Up:
    case Key::Down: {
        int d = (k == Key::Up) ? 1 : -1;
        if (screen_ == SCR_SCOPE) {
            int w = st.scope_win + d;
            if (w >= 0 && w < static_cast<int>(N_SCOPE_WINDOWS)) st.scope_win = static_cast<uint8_t>(w);
            host_->command(Cmd::ApplyView);
        } else if (screen_ == SCR_SPECTRUM) {
            int b = st.spec_band + d;
            if (b >= 0 && b <= 2) st.spec_band = static_cast<uint8_t>(b);
            host_->command(Cmd::ApplyView);
        }
        break;
    }
    default: break;
    }
}

void Ui::menu_key(Key k)
{
    const Menu* mn = stack_[depth_ - 1];
    int& sel = sel_[depth_ - 1];
    int& top = top_[depth_ - 1];
    const Item& it = mn->items[sel];

    if (editing_) {
        int hi = it.hi ? it.hi(*this) : 0;
        switch (k) {
        case Key::Up:
        case Key::Right:
            edit_value_ += it.step;
            if (edit_value_ > hi) edit_value_ = it.lo; // da a volta
            break;
        case Key::Down:
        case Key::Left:
            edit_value_ -= it.step;
            if (edit_value_ < it.lo) edit_value_ = hi;
            break;
        case Key::A:
        case Key::J: finish_edit(true); break;
        case Key::B:
        case Key::BLong: finish_edit(false); break;
        default: break;
        }
        return;
    }

    switch (k) {
    case Key::Up:
    case Key::Left: sel = (sel - 1 + mn->n) % mn->n; break;
    case Key::Down:
    case Key::Right: sel = (sel + 1) % mn->n; break;
    case Key::A:
    case Key::J: activate(it); break;
    case Key::B: --depth_; break;
    case Key::BLong: depth_ = 0; break;
    case Key::ALong:
        if (m().recording) host_->command(Cmd::RecStop);
        break;
    default: break;
    }
    if (depth_ > 0) {
        int& s2 = sel_[depth_ - 1];
        int& t2 = top_[depth_ - 1];
        if (s2 < t2) t2 = s2;
        if (s2 >= t2 + MENU_ROWS) t2 = s2 - MENU_ROWS + 1;
    }
    (void)top;
}

void Ui::activate(const Item& it)
{
    if (it.lock_rec && m().recording) {
        host_->toast("Pare a gravacao");
        return;
    }
    switch (it.kind) {
    case Kind::Sub:
        if (depth_ < MAX_DEPTH) {
            stack_[depth_] = it.sub;
            sel_[depth_] = top_[depth_] = 0;
            ++depth_;
        }
        break;
    case Kind::Value:
        editing_ = true;
        edit_value_ = it.get(*this);
        if (edit_value_ < it.lo) edit_value_ = it.lo;
        break;
    case Kind::Action:
        if (it.confirm) confirm_ = &it;
        else host_->command(it.cmd);
        break;
    case Kind::Page:
        if (it.cmd != Cmd::None) host_->command(it.cmd);
        open_page(it.page, it.page_key);
        break;
    }
}

void Ui::finish_edit(bool commit)
{
    const Item& it = stack_[depth_ - 1]->items[sel_[depth_ - 1]];
    editing_ = false;
    if (!commit) return;
    if (it.get(*this) == edit_value_) return;
    it.set(*this, edit_value_);
    if (it.cmd != Cmd::None) host_->command(it.cmd);
}

// ===========================================================================
// desenho
// ===========================================================================
namespace
{

void header(Ui& u, Gfx& g, const char* title)
{
    Model& m = u.m();
    g.fill_rect(0, 0, Gfx::W, 9);
    g.text(1, 1, title, 1, false);
    int x = Gfx::W - 1;
    auto tag = [&](const char* t) {
        x -= Gfx::text_width(t) + 3;
        g.text(x + 1, 1, t, 1, false);
    };
    if (m.recording && ((m.now_ms / 500) & 1u)) tag("\x84");
    else if (m.recording) tag(" ");
    if (m.usb_connected) tag(m.usb_streaming ? "U>" : "U");
    if (m.wifi_up) tag(m.udp_streaming ? "W>" : "W");
    if (m.sd_mounted) tag("SD");
    if (u.s().source == Source::Sim) tag("SIM");
    else if (m.adc_ok) tag(m.drdy_alarm ? "AD!" : "AD");
}

double ch_dbfs(double rms_counts)
{
    if (rms_counts < 1e-3) return -200.0;
    return 20.0 * std::log10(rms_counts / FULL_SCALE_COUNTS);
}

void draw_panel(Ui& u, Gfx& g)
{
    Model& m = u.m();
    Settings& s = u.s();
    // estado no titulo
    char st[22];
    if (m.recording) {
        char t[16];
        fmt_hms(t, sizeof(t), m.rec_elapsed_s);
        std::snprintf(st, sizeof(st), "REC %s", t);
    } else if (m.acq_running) {
        std::snprintf(st, sizeof(st), "AO VIVO");
    } else {
        std::snprintf(st, sizeof(st), "PARADO");
    }
    header(u, g, st);
    char hz[12];
    fmt_hz(hz, sizeof(hz), m.fs);
    bool same = s.gain[0] == s.gain[1] && s.gain[1] == s.gain[2] && s.gain[2] == s.gain[3];
    if (s.source == Source::Sim) g.text(0, 10, "Fonte SIMULADA");
    else if (m.adc_ok) g.textf(0, 10, "ADC ok id %04X", m.adc_id);
    else g.text(0, 10, "ADC NAO DETECTADO");
    if (s.mux) g.text_right(Gfx::W, 10, "CURTO");
    else if (s.dcblock) g.text_right(Gfx::W, 10, "DCB");
    if (same) g.textf(0, 19, "G%u OSR%u %sHz", s.gain[0], s.osr, hz);
    else g.textf(0, 19, "G%u/%u/%u/%u %s", s.gain[0], s.gain[1], s.gain[2], s.gain[3], hz);

    if (!m.acq_running || !m.lvl_updates) {
        g.text(0, 32, m.acq_running ? "aguardando dados..." : "B: ligar ao vivo");
        g.text(0, 42, "A: gravar no SD");
        g.text(0, 52, "\x83 \x82 telas  J: menu");
        return;
    }
    for (int c = 0; c < 4; ++c) {
        const ChannelLevel& L = m.lvl[c];
        int y = 28 + c * 9;
        if (!ch_on(s, static_cast<unsigned>(c))) {
            g.textf(0, y, "%d OFF", c);
            continue;
        }
        char v[14];
        fmt_volts(v, sizeof(v), L.rms_ac * lsb_volts(s.gain[c]));
        g.textf(0, y, "%d %s", c, v);
        g.textf(70, y, "pk%3.0f%%%s", L.peak_frac * 100.0, L.clips ? "!" : "");
    }
}

void draw_levels(Ui& u, Gfx& g)
{
    Model& m = u.m();
    Settings& s = u.s();
    header(u, g, "Niveis dBFS");
    for (int c = 0; c < 4; ++c) {
        const ChannelLevel& L = m.lvl[c];
        int y = 10 + c * 13;
        if (!ch_on(s, static_cast<unsigned>(c))) {
            g.textf(0, y, " %d OFF (desligado)", c);
            continue;
        }
        double db = ch_dbfs(L.rms_ac);
        char v[14];
        fmt_volts(v, sizeof(v), L.rms_ac * lsb_volts(s.gain[c]));
        if (m.acq_running && m.lvl_updates) {
            g.textf(0, y, "%c%d %5.1f %s", c == s.view_ch ? '\x82' : ' ', c, db < -199 ? -199.0 : db, v);
            g.textf(104, y, "%3.0f%%", L.peak_frac * 100.0);
        } else {
            g.textf(0, y, " %d ---", c);
        }
        // barra RMS de -120 a 0 dBFS e marca de pico
        int x0 = 0, w = 128, by = y + 8;
        g.rect(x0, by, w, 4);
        if (m.acq_running && m.lvl_updates) {
            int fillw = static_cast<int>((db + 120.0) / 120.0 * (w - 2));
            if (fillw < 0) fillw = 0;
            if (fillw > w - 2) fillw = w - 2;
            g.fill_rect(x0 + 1, by + 1, fillw, 2);
            double pkdb = L.peak_frac > 0 ? 20.0 * std::log10(L.peak_frac) : -200.0;
            int px = static_cast<int>((pkdb + 120.0) / 120.0 * (w - 2));
            if (px >= 0 && px < w - 1) g.vline(x0 + 1 + px, by - 1, by + 4);
            if (L.clips) g.fill_rect(w - 6, by, 6, 4);
        }
    }
}

void draw_scope(Ui& u, Gfx& g)
{
    Model& m = u.m();
    Settings& s = u.s();
    char ttl[24];
    char win[10];
    double ws = m.scope_window_s;
    if (ws < 1.0) std::snprintf(win, sizeof(win), "%.0fms", ws * 1000.0);
    else std::snprintf(win, sizeof(win), "%.1fs", ws);
    std::snprintf(ttl, sizeof(ttl), "CH%u %s", s.view_ch, win);
    header(u, g, ttl);

    constexpr int Y0 = 10, H = 54;
    const int n = m.scope_n;
    if (!m.acq_running || n == 0) {
        g.text_center(32, "sem dados (B no Painel)");
        return;
    }
    int32_t gmin = INT32_MAX, gmax = INT32_MIN;
    for (int i = 0; i < n; ++i) {
        if (m.scope_min[i] < gmin) gmin = m.scope_min[i];
        if (m.scope_max[i] > gmax) gmax = m.scope_max[i];
    }
    double center, half;
    uint32_t ppm = SCOPE_SCALES_PPM[s.scope_scale];
    if (ppm == 0) {
        center = (static_cast<double>(gmin) + gmax) / 2.0;
        half = (static_cast<double>(gmax) - gmin) / 2.0 * 1.1;
        if (half < 8) half = 8;
    } else {
        center = 0;
        half = static_cast<double>(ppm) * FULL_SCALE_COUNTS / 1e6;
    }
    // rotulo da escala (meia altura) em volts
    char v[14];
    fmt_volts(v, sizeof(v), half * lsb_volts(s.gain[s.view_ch]));
    char lab[20];
    std::snprintf(lab, sizeof(lab), "%s+-%s", ppm ? "" : "A", v);
    // eixo central e bordas
    int ymid = Y0 + H / 2;
    g.dotted_hline(0, Gfx::W - 1, ymid, 4);
    auto ymap = [&](double x) {
        double r = (x - center) / half; // -1..1
        int y = ymid - static_cast<int>(r * (H / 2 - 1));
        if (y < Y0) y = Y0;
        if (y > Y0 + H - 1) y = Y0 + H - 1;
        return y;
    };
    int x0 = Scope::COLS - n;
    int prev = -1;
    for (int i = 0; i < n; ++i) {
        int ya = ymap(m.scope_max[i]);
        int yb = ymap(m.scope_min[i]);
        // liga a coluna anterior (senao uma senoide com poucas amostras vira pontos soltos)
        if (prev >= 0) {
            if (prev < ya) ya = prev;
            if (prev > yb) yb = prev;
        }
        g.vline(x0 + i, ya, yb);
        prev = (ymap(m.scope_max[i]) + ymap(m.scope_min[i])) / 2;
    }
    int lw = Gfx::text_width(lab) + 2;
    g.fill_rect(0, Y0, lw, 9, false);
    g.text(1, Y0 + 1, lab);
}

void draw_spectrum(Ui& u, Gfx& g)
{
    Model& m = u.m();
    Settings& s = u.s();
    static const int div[] = {1, 4, 16};
    const int bins = Spectrum::BINS / div[s.spec_band % 3];
    char ttl[24];
    std::snprintf(ttl, sizeof(ttl), "CH%u FFT", s.view_ch);
    header(u, g, ttl);
    constexpr int Y0 = 18, H = 46;
    if (!m.spec_db || m.spec_frames == 0) {
        g.text_center(32, m.acq_running ? "calculando..." : "sem dados (B no Painel)");
        return;
    }
    const float* db = m.spec_db;
    const double ref = s.spec_ref_db;
    const double span = 100.0;
    auto ymap = [&](double d) {
        int y = Y0 + static_cast<int>((ref - d) / span * (H - 1));
        if (y < Y0) y = Y0;
        if (y > Y0 + H - 1) y = Y0 + H - 1;
        return y;
    };
    // pico (ignora bins 0..1 por causa do DC residual)
    int kp = 2;
    for (int k = 2; k < bins; ++k)
        if (db[k] > db[kp]) kp = k;
    for (int x = 0; x < Gfx::W; ++x) {
        int k0 = x * bins / Gfx::W, k1 = (x + 1) * bins / Gfx::W;
        if (k1 <= k0) k1 = k0 + 1;
        float mx = -300.0f;
        for (int k = k0; k < k1 && k < bins; ++k)
            if (db[k] > mx) mx = db[k];
        g.vline(x, ymap(mx), Y0 + H - 1);
    }
    // grade a cada 20 dB
    for (int d = 20; d < 100; d += 20) g.dotted_hline(0, Gfx::W - 1, Y0 + static_cast<int>(d / span * (H - 1)), 6);
    char a[12], b[12];
    fmt_hz(a, sizeof(a), kp * m.spec_bin_hz);
    fmt_hz(b, sizeof(b), bins * m.spec_bin_hz);
    g.textf(0, 9, "pk %s %.0fdB", a, static_cast<double>(db[kp]));
    g.text_right(Gfx::W, 9, b);
    // marca do pico
    int xp = kp * Gfx::W / bins;
    g.text(xp > 122 ? 122 : xp - 2, ymap(db[kp]) - 8 < Y0 ? Y0 : ymap(db[kp]) - 8, "\x81");
    char r[10];
    std::snprintf(r, sizeof(r), "%d", s.spec_ref_db);
    (void)r;
}

void draw_record(Ui& u, Gfx& g)
{
    Model& m = u.m();
    Settings& s = u.s();
    if (m.recording) {
        g.fill_rect(0, 0, Gfx::W, 9);
        g.text(1, 1, ((m.now_ms / 500) & 1u) ? "\x84 GRAVANDO" : "  GRAVANDO", 1, false);
        char p[16];
        std::snprintf(p, sizeof(p), "p%lu", static_cast<unsigned long>(m.rec_part));
        g.text(Gfx::W - Gfx::text_width(p) - 2, 1, p, 1, false);
        char nm[22];
        std::snprintf(nm, sizeof(nm), "%.21s", m.rec_file);
        g.text(0, 10, nm);
        char t[16];
        fmt_hms(t, sizeof(t), m.rec_elapsed_s);
        g.text_center(19, t, 2);
        char line[24];
        if (m.rec_remaining_s >= 0) {
            char r[16];
            fmt_hms(r, sizeof(r), m.rec_remaining_s);
            std::snprintf(line, sizeof(line), "faltam %s", r);
        } else {
            std::snprintf(line, sizeof(line), "continuo");
        }
        g.text(0, 36, line);
        char by[12];
        fmt_bytes(by, sizeof(by), m.rec_bytes);
        g.textf(0, 44, "%s %.1fkB/s", by, static_cast<double>(m.rec_kBs));
        g.textf(0, 52, "perd %lu buf%3lu%% sd%lums", static_cast<unsigned long>(m.rec_lost),
                static_cast<unsigned long>(m.ring_cap ? m.ring_used * 100 / m.ring_cap : 0),
                static_cast<unsigned long>(m.rec_max_write_us / 1000));
        return;
    }
    header(u, g, "Gravacao");
    g.textf(0, 10, "%s", s.label);
    g.textf(0, 18, "Ensaio %u  Pos %u", s.trial, s.position);
    char d[16];
    if (s.duration_s) {
        fmt_hms(d, sizeof(d), s.duration_s);
        g.textf(0, 26, "Duracao %s", d);
    } else {
        g.text(0, 26, "Duracao: continuo");
    }
    if (s.split_min) g.textf(0, 34, "Arquivo a cada %umin", s.split_min);
    else g.text(0, 34, "Arquivo unico");
    if (!m.sd_mounted) g.text(0, 44, "SEM CARTAO SD");
    else g.textf(0, 44, "S%04lu  livre %luMB", static_cast<unsigned long>(m.next_session),
                 static_cast<unsigned long>(m.sd_free_mb));
    g.text(0, 56, "A: gravar  J: menu");
}

void draw_toast(Ui& u, Gfx& g)
{
    Model& m = u.m();
    if (!m.toast[0] || static_cast<int32_t>(m.toast_until_ms - m.now_ms) <= 0) return;
    int w = Gfx::text_width(m.toast) + 6;
    if (w > Gfx::W) w = Gfx::W;
    int x = (Gfx::W - w) / 2;
    g.fill_rect(x, 26, w, 13, false);
    g.rect(x, 26, w, 13);
    g.text(x + 3, 29, m.toast);
}

} // namespace

void Ui::render(Gfx& g)
{
    g.clear();
    if (page_) page_(*this, g);
    else if (depth_ > 0) render_menu(g);
    else render_view(g);
    if (confirm_) render_confirm(g);
    draw_toast(*this, g);
}

void Ui::render_view(Gfx& g)
{
    switch (screen_) {
    case SCR_PANEL: draw_panel(*this, g); break;
    case SCR_LEVELS: draw_levels(*this, g); break;
    case SCR_SCOPE: draw_scope(*this, g); break;
    case SCR_SPECTRUM: draw_spectrum(*this, g); break;
    default: draw_record(*this, g); break;
    }
}

void Ui::render_menu(Gfx& g)
{
    const Menu* mn = stack_[depth_ - 1];
    int sel = sel_[depth_ - 1];
    int top = top_[depth_ - 1];
    g.fill_rect(0, 0, Gfx::W, 9);
    g.text(2, 1, mn->title, 1, false);
    char pos[12];
    std::snprintf(pos, sizeof(pos), "%d/%d", (sel + 1) % 100, mn->n % 100);
    g.text(Gfx::W - Gfx::text_width(pos) - 2, 1, pos, 1, false);
    for (int r = 0; r < MENU_ROWS && top + r < mn->n; ++r) {
        const Item& it = mn->items[top + r];
        int y = 10 + r * 9;
        bool selected = (top + r) == sel;
        char lab[22];
        std::snprintf(lab, sizeof(lab), "%s%s", it.label, it.kind == Kind::Sub ? " \x82" : "");
        g.text(2, y + 1, lab);
        if (it.kind == Kind::Value) {
            int v = (selected && editing_) ? edit_value_ : it.get(*this);
            char val[16];
            it.fmt(*this, v, val, sizeof(val));
            int w = Gfx::text_width(val);
            if (selected && editing_) {
                g.fill_rect(Gfx::W - w - 4, y, w + 4, 9, false);
                g.text(Gfx::W - w - 2, y + 1, val);
                g.invert_rect(Gfx::W - w - 4, y, w + 4, 9);
            } else {
                // valor alinhado a direita (sobrepoe rotulo longo)
                g.fill_rect(Gfx::W - w - 3, y, w + 3, 9, false);
                g.text(Gfx::W - w - 1, y + 1, val);
            }
        }
        if (selected && !editing_) g.invert_rect(0, y, Gfx::W, 9);
        else if (selected) g.rect(0, y, Gfx::W, 9);
    }
}

void Ui::render_confirm(Gfx& g)
{
    g.fill_rect(8, 16, 112, 34, false);
    g.rect(8, 16, 112, 34);
    g.text_center(20, confirm_->label);
    g.text_center(30, "Confirmar?");
    g.text_center(40, "A: sim   B: nao");
}

} // namespace pearl::ui
