#include "settings.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace pearl
{

bool gain_valid(unsigned g)
{
    for (auto v : GAIN_VALUES)
        if (v == g) return true;
    return false;
}

uint8_t ch_mask(const Settings& s)
{
    uint8_t m = 0;
    for (unsigned c = 0; c < 4; ++c)
        if (s.ch_en[c]) m = static_cast<uint8_t>(m | (1u << c));
    return m;
}

unsigned first_on_ch(const Settings& s)
{
    for (unsigned c = 0; c < 4; ++c)
        if (s.ch_en[c]) return c;
    return 0;
}

const char* ch_list(uint8_t mask, char* out, std::size_t cap)
{
    if (!cap) return out;
    out[0] = '\0';
    int n = 0;
    for (unsigned c = 0; c < 4; ++c)
        if ((mask >> c) & 1u) {
            int k = std::snprintf(out + n, cap - n, n ? ",%u" : "%u", c);
            if (k < 0 || static_cast<std::size_t>(n + k) >= cap) break;
            n += k;
        }
    if (!n) std::snprintf(out, cap, "nenhum");
    return out;
}

bool osr_valid(unsigned osr)
{
    for (auto v : OSR_VALUES)
        if (v == osr) return true;
    return false;
}

bool ipv4_valid(const char* s)
{
    if (!s || !*s) return true;
    int parts = 0;
    while (*s) {
        if (*s < '0' || *s > '9') return false;
        long v = 0;
        int digits = 0;
        while (*s >= '0' && *s <= '9') {
            v = v * 10 + (*s++ - '0');
            if (++digits > 3) return false;
        }
        if (v > 255) return false;
        ++parts;
        if (*s == '.') {
            ++s;
            if (!*s) return false;
        } else if (*s) {
            return false;
        }
    }
    return parts == 4;
}

void str_copy(char* dst, std::size_t cap, const char* src)
{
    if (!cap) return;
    std::size_t i = 0;
    if (src)
        for (; i + 1 < cap && src[i]; ++i) dst[i] = src[i];
    dst[i] = '\0';
}

void label_sanitize(char* s)
{
    for (; *s; ++s) {
        char c = *s;
        bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
        if (!ok) *s = '_';
    }
}

void settings_sanitize(Settings& s)
{
    if (s.source != Source::Adc && s.source != Source::Sim) s.source = Source::Adc;
    for (auto& g : s.gain)
        if (!gain_valid(g)) g = 32;
    if (!osr_valid(s.osr)) s.osr = 512;
    if (s.dcblock > 15) s.dcblock = 0;
    if (s.mux > 1) s.mux = 0;
    for (auto& e : s.ch_en) e = e ? 1 : 0;
    // ADC sem nenhum canal ligado nao gera DRDY (SBAS890D: DRDY segue o canal ligado mais atrasado)
    if (!ch_mask(s)) for (auto& e : s.ch_en) e = 1;
    s.label[sizeof(s.label) - 1] = '\0';
    label_sanitize(s.label);
    if (!s.label[0]) str_copy(s.label, sizeof(s.label), "TESTE");
    if (s.trial > 9999) s.trial = 9999;
    if (s.position > 99) s.position = 99;
    {
        bool ok = false;
        for (auto d : DURATIONS_S) ok |= (d == s.duration_s);
        if (!ok) s.duration_s = 0;
    }
    {
        bool ok = false;
        for (auto d : SPLITS_MIN) ok |= (d == s.split_min);
        if (!ok) s.split_min = 10;
    }
    if (s.rec_display > 2) s.rec_display = 1;
    s.usb_stream = s.usb_stream ? 1 : 0;
    if (s.view_ch > 3 || !ch_on(s, s.view_ch)) s.view_ch = static_cast<uint8_t>(first_on_ch(s));
    if (s.scope_win >= N_SCOPE_WINDOWS) s.scope_win = 4;
    if (s.scope_scale >= N_SCOPE_SCALES) s.scope_scale = 0;
    if (s.spec_band > 2) s.spec_band = 0;
    if (s.spec_avg >= N_SPEC_AVERAGES) s.spec_avg = 1;
    if (s.spec_ref_db > 0) s.spec_ref_db = 0;
    if (s.spec_ref_db < -100) s.spec_ref_db = -100;
    s.sound = s.sound ? 1 : 0;
    s.led = s.led ? 1 : 0;
    s.joy_swap = s.joy_swap ? 1 : 0;
    s.joy_inv_x = s.joy_inv_x ? 1 : 0;
    s.joy_inv_y = s.joy_inv_y ? 1 : 0;
    s.oled_flip = s.oled_flip ? 1 : 0;
    s.auto_live = s.auto_live ? 1 : 0;
    if (s.link != Link::Usb && s.link != Link::Udp) s.link = Link::Udp;
    s.wifi_ssid[sizeof(s.wifi_ssid) - 1] = '\0';
    s.wifi_pass[sizeof(s.wifi_pass) - 1] = '\0';
    s.udp_host[sizeof(s.udp_host) - 1] = '\0';
    if (!ipv4_valid(s.udp_host)) s.udp_host[0] = '\0';
    if (!s.udp_port) s.udp_port = 5000;
}

double sample_rate_hz(uint32_t clkin_hz, uint16_t osr)
{
    return osr ? static_cast<double>(clkin_hz) / (2.0 * osr) : 0.0;
}

double lsb_volts(uint8_t gain)
{
    return 1.2 / (static_cast<double>(gain ? gain : 1) * 8388608.0);
}

double dcblock_cutoff_hz(uint8_t dcblock, double fs_hz)
{
    // SBAS890D Tabela 8-4 (CLKIN 8,192 MHz, fDATA 4 kSPS). Valores 9..15 seguem
    // a progressao ~1/2 por passo da propria tabela.
    static const double table[16] = {0,      181.0,  84.8,   41.1,   20.2,    10.0,    4.99,    2.49,
                                     1.24,   0.622,  0.311,  0.155,  0.0777,  0.0388,  0.0194,  0.00971};
    if (dcblock == 0 || dcblock > 15) return 0.0;
    return table[dcblock] * (fs_hz / 4000.0);
}

// ---------------------------------------------------------------------------
// texto
// ---------------------------------------------------------------------------
std::size_t settings_to_text(const Settings& s, char* out, std::size_t cap)
{
    int n = std::snprintf(out, cap,
                          "# P.E.A.R.L. - configuracao (chave=valor). Linhas com # sao ignoradas.\n"
                          "source=%s\n"
                          "gain0=%u\ngain1=%u\ngain2=%u\ngain3=%u\n"
                          "osr=%u\n"
                          "dcblock=%u\n"
                          "mux=%s\n"
                          "ch0=%u\nch1=%u\nch2=%u\nch3=%u\n"
                          "label=%s\n"
                          "trial=%u\n"
                          "position=%u\n"
                          "duration_s=%lu\n"
                          "split_min=%u\n"
                          "rec_display=%u\n"
                          "usb_stream=%u\n"
                          "view_ch=%u\n"
                          "scope_win=%u\n"
                          "scope_scale=%u\n"
                          "spec_band=%u\n"
                          "spec_avg=%u\n"
                          "spec_ref_db=%d\n"
                          "sound=%u\n"
                          "led=%u\n"
                          "joy_swap=%u\n"
                          "joy_inv_x=%u\n"
                          "joy_inv_y=%u\n"
                          "oled_flip=%u\n"
                          "auto_live=%u\n"
                          "# rede: link=UDP (Wi-Fi, padrao) ou USB; udp_host vazio = gateway (Raspberry Pi)\n"
                          "link=%s\n"
                          "wifi_ssid=%s\n"
                          "wifi_pass=%s\n"
                          "udp_host=%s\n"
                          "udp_port=%u\n",
                          s.source == Source::Sim ? "SIM" : "ADC", s.gain[0], s.gain[1], s.gain[2], s.gain[3], s.osr,
                          s.dcblock, s.mux ? "SHORT" : "NORMAL", s.ch_en[0], s.ch_en[1], s.ch_en[2], s.ch_en[3], s.label, s.trial, s.position,
                          static_cast<unsigned long>(s.duration_s), s.split_min, s.rec_display, s.usb_stream,
                          s.view_ch, s.scope_win, s.scope_scale, s.spec_band, s.spec_avg, s.spec_ref_db, s.sound,
                          s.led, s.joy_swap, s.joy_inv_x, s.joy_inv_y, s.oled_flip, s.auto_live,
                          s.link == Link::Usb ? "USB" : "UDP", s.wifi_ssid, s.wifi_pass, s.udp_host, s.udp_port);
    if (n < 0) return 0;
    return (static_cast<std::size_t>(n) < cap) ? static_cast<std::size_t>(n) : cap - 1;
}

static bool ieq(const char* a, const char* b)
{
    for (; *a && *b; ++a, ++b) {
        char x = *a, y = *b;
        if (x >= 'a' && x <= 'z') x = static_cast<char>(x - 32);
        if (y >= 'a' && y <= 'z') y = static_cast<char>(y - 32);
        if (x != y) return false;
    }
    return *a == *b;
}

static bool parse_long(const char* v, long& out)
{
    char* end = nullptr;
    long x = std::strtol(v, &end, 10);
    if (end == v) return false;
    out = x;
    return true;
}

int settings_from_text(Settings& s, const char* text)
{
    int applied = 0;
    char line[96];
    const char* p = text;
    while (p && *p) {
        std::size_t n = 0;
        while (p[n] && p[n] != '\n') ++n;
        std::size_t m = n < sizeof(line) - 1 ? n : sizeof(line) - 1;
        std::memcpy(line, p, m);
        line[m] = '\0';
        p += n;
        if (*p == '\n') ++p;

        // remove \r e espacos finais
        for (std::size_t k = std::strlen(line); k > 0 && (line[k - 1] == '\r' || line[k - 1] == ' ' || line[k - 1] == '\t'); --k)
            line[k - 1] = '\0';
        char* l = line;
        while (*l == ' ' || *l == '\t') ++l;
        if (!*l || *l == '#') continue;
        char* eq = std::strchr(l, '=');
        if (!eq) continue;
        *eq = '\0';
        char* key = l;
        char* val = eq + 1;
        for (std::size_t k = std::strlen(key); k > 0 && (key[k - 1] == ' ' || key[k - 1] == '\t'); --k) key[k - 1] = '\0';
        while (*val == ' ' || *val == '\t') ++val;

        long x = 0;
        bool ok = true;
        if (ieq(key, "source")) {
            if (ieq(val, "SIM")) s.source = Source::Sim;
            else if (ieq(val, "ADC")) s.source = Source::Adc;
            else ok = false;
        } else if ((key[0] == 'g' || key[0] == 'G') && !std::strncmp(key + 1, "ain", 3) && key[4] >= '0' && key[4] <= '3' && !key[5]) {
            ok = parse_long(val, x) && gain_valid(static_cast<unsigned>(x));
            if (ok) s.gain[key[4] - '0'] = static_cast<uint8_t>(x);
        } else if (ieq(key, "osr")) {
            ok = parse_long(val, x) && osr_valid(static_cast<unsigned>(x));
            if (ok) s.osr = static_cast<uint16_t>(x);
        } else if (ieq(key, "dcblock")) {
            ok = parse_long(val, x) && x >= 0 && x <= 15;
            if (ok) s.dcblock = static_cast<uint8_t>(x);
        } else if (ieq(key, "mux")) {
            if (ieq(val, "SHORT")) s.mux = 1;
            else if (ieq(val, "NORMAL")) s.mux = 0;
            else ok = false;
        } else if ((key[0] == 'c' || key[0] == 'C') && (key[1] == 'h' || key[1] == 'H') && key[2] >= '0' &&
                   key[2] <= '3' && !key[3]) {
            ok = parse_long(val, x) && (x == 0 || x == 1);
            if (ok) s.ch_en[key[2] - '0'] = static_cast<uint8_t>(x);
        } else if (ieq(key, "link")) {
            if (ieq(val, "UDP") || ieq(val, "WIFI")) s.link = Link::Udp;
            else if (ieq(val, "USB")) s.link = Link::Usb;
            else ok = false;
        } else if (ieq(key, "wifi_ssid")) {
            ok = val[0] != '\0';
            if (ok) str_copy(s.wifi_ssid, sizeof(s.wifi_ssid), val);
        } else if (ieq(key, "wifi_pass")) {
            str_copy(s.wifi_pass, sizeof(s.wifi_pass), val);
        } else if (ieq(key, "udp_host")) {
            ok = ipv4_valid(val) && std::strlen(val) < sizeof(s.udp_host);
            if (ok) str_copy(s.udp_host, sizeof(s.udp_host), val);
        } else if (ieq(key, "udp_port")) {
            ok = parse_long(val, x) && x >= 1 && x <= 65535;
            if (ok) s.udp_port = static_cast<uint16_t>(x);
        } else if (ieq(key, "label")) {
            str_copy(s.label, sizeof(s.label), val);
            label_sanitize(s.label);
            ok = s.label[0] != '\0';
        } else {
            struct
            {
                const char* k;
                long lo, hi;
                int kind; // 1:u8 2:u16 4:u32 8:i8
                void* dst;
            } nums[] = {
                {"trial", 0, 9999, 2, &s.trial},           {"position", 0, 99, 1, &s.position},
                {"duration_s", 0, 86400, 4, &s.duration_s}, {"split_min", 0, 60, 2, &s.split_min},
                {"rec_display", 0, 2, 1, &s.rec_display},  {"usb_stream", 0, 1, 1, &s.usb_stream},
                {"view_ch", 0, 3, 1, &s.view_ch},          {"scope_win", 0, 63, 1, &s.scope_win},
                {"scope_scale", 0, 63, 1, &s.scope_scale}, {"spec_band", 0, 2, 1, &s.spec_band},
                {"spec_avg", 0, 2, 1, &s.spec_avg},        {"spec_ref_db", -100, 0, 8, &s.spec_ref_db},
                {"sound", 0, 1, 1, &s.sound},              {"led", 0, 1, 1, &s.led},
                {"joy_swap", 0, 1, 1, &s.joy_swap},        {"joy_inv_x", 0, 1, 1, &s.joy_inv_x},
                {"joy_inv_y", 0, 1, 1, &s.joy_inv_y},      {"oled_flip", 0, 1, 1, &s.oled_flip},
                {"auto_live", 0, 1, 1, &s.auto_live},
            };
            ok = false;
            for (auto& d : nums) {
                if (!ieq(key, d.k)) continue;
                if (!parse_long(val, x) || x < d.lo || x > d.hi) break;
                switch (d.kind) {
                case 1: *static_cast<uint8_t*>(d.dst) = static_cast<uint8_t>(x); break;
                case 2: *static_cast<uint16_t*>(d.dst) = static_cast<uint16_t>(x); break;
                case 4: *static_cast<uint32_t*>(d.dst) = static_cast<uint32_t>(x); break;
                default: *static_cast<int8_t*>(d.dst) = static_cast<int8_t>(x); break;
                }
                ok = true;
                break;
            }
        }
        if (ok) ++applied;
    }
    settings_sanitize(s);
    return applied;
}

// ---------------------------------------------------------------------------
// rotulos
// ---------------------------------------------------------------------------
void LabelList::set_defaults()
{
    static const char* const def[] = {"SEM_VAZAMENTO", "VAZAMENTO", "BOMBA_DESLIG", "BOMBA_FORA",
                                      "RUIDO_CURTO",   "PIEZO_FALSO", "TESTE"};
    count = 0;
    for (auto d : def) str_copy(names[count++], LEN, d);
}

std::size_t LabelList::parse(const char* text)
{
    count = 0;
    const char* p = text;
    while (p && *p && count < MAX) {
        std::size_t n = 0;
        while (p[n] && p[n] != '\n') ++n;
        char buf[LEN];
        std::size_t start = 0;
        while (start < n && (p[start] == ' ' || p[start] == '\t')) ++start;
        std::size_t len = n - start;
        while (len && (p[start + len - 1] == '\r' || p[start + len - 1] == ' ' || p[start + len - 1] == '\t')) --len;
        if (len && p[start] != '#') {
            if (len > LEN - 1) len = LEN - 1;
            std::memcpy(buf, p + start, len);
            buf[len] = '\0';
            label_sanitize(buf);
            str_copy(names[count++], LEN, buf);
        }
        p += n;
        if (*p == '\n') ++p;
    }
    return count;
}

int LabelList::find(const char* name) const
{
    for (std::size_t i = 0; i < count; ++i)
        if (!std::strcmp(names[i], name)) return static_cast<int>(i);
    return -1;
}

} // namespace pearl
