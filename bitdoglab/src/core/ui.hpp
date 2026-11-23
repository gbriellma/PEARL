#pragma once
/**
 * @file ui.hpp
 * @brief Interface no OLED 128x64 com botoes A/B e joystick. Codigo portavel:
 *        o controlador (firmware) preenche um `Model` e executa `Cmd`s; o PC
 *        usa o mesmo codigo com um controlador falso para gerar previas.
 *
 * Telas (joystick esquerda/direita): Painel, Niveis, Osciloscopio, Espectro,
 * Gravacao. Joystick pressionado = Menu. A = gravar (segurar A = parar).
 */
#include <cstddef>
#include <cstdint>

#include "gfx.hpp"
#include "live.hpp"
#include "settings.hpp"

namespace pearl::ui
{

enum class Key : uint8_t { None, Up, Down, Left, Right, A, B, J, ALong, BLong, JLong };

enum class Cmd : uint8_t {
    None,
    AcqToggle,     ///< liga/desliga a aquisicao ao vivo (sem gravar)
    RecStart,
    RecStop,
    ApplyAcq,      ///< reprograma o ADC / fonte com os Settings atuais
    ApplyView,     ///< canal/janela/escala de visualizacao mudou
    ApplySystem,   ///< LED, som, joystick, OLED
    SaveSettings,
    LoadDefaults,
    SdMount,
    SdPinTest,
    SdHwTest,
    SdBench,
    SdList,
    NoiseTest,
    AdcReinit,
    AdcRegs,
    ReloadLabels,
};

struct FileEntry
{
    char name[48];
    uint32_t size_kb;
};

/// Instantaneo do estado do sistema, preenchido pelo controlador.
struct Model
{
    // ---- sistema ----
    uint32_t now_ms = 0;
    uint32_t sys_hz = 0;
    uint32_t clkin_hz = 0;
    double fs = 0;
    char uid[17] = {};
    char time_str[20] = {};   ///< "2026-10-08 23:10:00" ou vazio
    char reset_str[24] = {};  ///< causa do ultimo reset
    uint32_t boot_ms = 0, boot_sd_ms = 0;
    bool usb_connected = false;
    bool usb_streaming = false;
    uint32_t usb_drops = 0;
    bool wifi_up = false;        ///< Wi-Fi conectado com destino UDP
    bool udp_streaming = false;  ///< enviando dados por UDP
    char wifi_ip[16] = "-";

    // ---- ADC ----
    bool adc_ok = false;
    uint16_t adc_id = 0;
    bool drdy_alarm = false;
    char adc_regs[200] = {};

    // ---- aquisicao ----
    bool acq_running = false;
    uint32_t drdy = 0, frames = 0, lost = 0, ring_full = 0, crc_err = 0;
    uint32_t ring_used = 0, ring_hw = 0, ring_cap = 0;

    // ---- niveis / scope / espectro ----
    ChannelLevel lvl[4];
    uint32_t lvl_updates = 0;
    int scope_n = 0;
    int32_t scope_min[Scope::COLS] = {};
    int32_t scope_max[Scope::COLS] = {};
    double scope_window_s = 0;
    const float* spec_db = nullptr;
    int spec_frames = 0;
    double spec_bin_hz = 0;

    // ---- SD ----
    bool sd_mounted = false;
    uint8_t sd_type = 0; ///< 0 nenhum, 1 SDSC v1, 2 SDSC v2, 3 SDHC/SDXC
    uint32_t sd_total_mb = 0, sd_free_mb = 0;
    char sd_status[22] = {};
    FileEntry files[10];
    int n_files = 0;
    bool bench_valid = false;
    float bench_write_kBs = 0, bench_read_kBs = 0, bench_max_ms = 0;

    // ---- gravacao ----
    bool recording = false;
    uint32_t rec_session = 0;
    uint32_t next_session = 0;
    char rec_file[64] = {};
    uint32_t rec_part = 0;
    double rec_elapsed_s = 0;
    double rec_remaining_s = -1; ///< <0 = continuo
    uint64_t rec_bytes = 0;
    float rec_kBs = 0;
    uint32_t rec_max_write_us = 0;
    uint32_t rec_lost = 0;

    // ---- diagnostico ----
    bool noise_running = false;
    bool noise_valid = false;
    float noise_uv[4] = {};
    float noise_gain = 0;
    uint16_t joy_raw_x = 0, joy_raw_y = 0;
    bool btn_a = false, btn_b = false, btn_j = false;

    // ---- mensagens ----
    char toast[24] = {};
    uint32_t toast_until_ms = 0;

    const LabelList* labels = nullptr;
};

class Host
{
public:
    virtual ~Host() = default;
    virtual Model& model() = 0;
    virtual Settings& settings() = 0;
    virtual void command(Cmd c) = 0;
    virtual void toast(const char* msg) = 0;
};

enum Screen : uint8_t { SCR_PANEL = 0, SCR_LEVELS, SCR_SCOPE, SCR_SPECTRUM, SCR_RECORD, SCR_COUNT };

struct Menu;
struct Item;

class Ui
{
public:
    void init(Host* host);
    void on_key(Key k);
    void render(Gfx& g);

    int screen() const { return screen_; }
    void set_screen(int s);
    bool in_menu() const { return depth_ > 0 || page_ != nullptr; }
    bool wants_spectrum() const { return !in_menu() && screen_ == SCR_SPECTRUM; }
    bool wants_scope() const { return !in_menu() && screen_ == SCR_SCOPE; }

    // usados pelas tabelas de menu
    Host* host() { return host_; }
    Settings& s() { return host_->settings(); }
    Model& m() { return host_->model(); }
    int page_scroll = 0;

    using PageFn = void (*)(Ui&, Gfx&);
    using PageKeyFn = bool (*)(Ui&, Key);
    void open_page(PageFn draw, PageKeyFn key);

private:
    void render_view(Gfx& g);
    void render_menu(Gfx& g);
    void render_confirm(Gfx& g);
    void menu_key(Key k);
    void view_key(Key k);
    void activate(const Item& it);
    void finish_edit(bool commit);

    Host* host_ = nullptr;
    int screen_ = SCR_PANEL;

    static constexpr int MAX_DEPTH = 4;
    const Menu* stack_[MAX_DEPTH] = {};
    int sel_[MAX_DEPTH] = {};
    int top_[MAX_DEPTH] = {};
    int depth_ = 0;

    bool editing_ = false;
    int edit_value_ = 0;

    const Item* confirm_ = nullptr;
    PageFn page_ = nullptr;
    PageKeyFn page_key_ = nullptr;
};

// formatadores compartilhados -------------------------------------------------
void fmt_hz(char* out, std::size_t n, double hz);
void fmt_volts(char* out, std::size_t n, double v);
void fmt_hms(char* out, std::size_t n, double seconds);
void fmt_bytes(char* out, std::size_t n, uint64_t bytes);

} // namespace pearl::ui
