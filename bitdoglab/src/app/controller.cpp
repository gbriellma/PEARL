#include "controller.hpp"

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <strings.h>

#include "hardware/clocks.h"
#include "hardware/watchdog.h"
#include "pico/stdlib.h"

#include "acquisition.hpp"
#include "ads131m04.hpp"
#include "board.hpp"
#include "config.hpp"
#include "inputs.hpp"
#include "protocol.hpp"
#include "pio_spi.hpp"
#include "resetinfo.hpp"
#include "sd_card.hpp"
#include "ssd1306.hpp"
#include "usb_link.hpp"
#include "wifi_link.hpp"

namespace pearl
{

using ui::Cmd;

namespace
{
// objetos grandes fora da pilha
LiveStats g_stats;
Scope g_scope;
Spectrum g_spec;
uint64_t now_us_fn() { return time_us_64(); }
Recorder g_rec(now_us_fn);
uint8_t g_pkt[proto::data_packet_size(cfg::BLOCK_SAMPLES)];
uint8_t g_txt[proto::text_packet_max()];
uint8_t g_bench[8192];

constexpr char CONFIG_PATH[] = "/PEARL/config.txt";
constexpr char LABELS_PATH[] = "/PEARL/labels.txt";

inline uint32_t now_ms() { return to_ms_since_boot(get_absolute_time()); }

ads::Config ads_cfg(const Settings& s)
{
    ads::Config c{};
    for (int i = 0; i < 4; ++i) c.gain[i] = s.gain[i];
    c.osr = s.osr;
    c.mux = s.mux;
    c.dcblock = s.dcblock;
    c.pwr = 2;
    c.ch_mask = ch_mask(s);
    return c;
}

char* next_tok(char** p)
{
    char* s = *p;
    while (*s == ' ' || *s == '\t' || *s == ',' || *s == ';') ++s;
    if (!*s) {
        *p = s;
        return nullptr;
    }
    char* t = s;
    while (*s && *s != ' ' && *s != '\t' && *s != ',' && *s != ';') ++s;
    if (*s) *s++ = '\0';
    *p = s;
    return t;
}
} // namespace

// ===========================================================================
// boot
// ===========================================================================
void Controller::boot()
{
    board::led_init();
    board::led_set(board::Led::Blue);
    board::buzzer_init();
    inputs::init();

    settings_ = Settings{};
    labels_.set_defaults();
    model_.labels = &labels_;
    board::unique_id(model_.uid);

    bool oled_ok = oled::init(false);
    const uint32_t splash_start = now_ms();
    if (oled_ok) {
        gfx_.clear();
        gfx_.text_center(24, "P.E.A.R.L", 2);
        oled::submit(gfx_);
        while (oled::flush_step()) {
        }
    }

    // SD primeiro: pode trazer a configuracao salva
    sd::hw_init();
    const uint64_t t_sd = time_us_64();
    bool sd_ok = sd_mount(true);
    model_.boot_sd_ms = static_cast<uint32_t>((time_us_64() - t_sd) / 1000u);
    if (sd_ok) {
        load_labels();
        load_settings();
    }
    apply_system();

    // CLKIN antes de qualquer conversa com o ADC (o ADS131M04 nao tem oscilador)
    board::clkin_start(cfg::CLKIN_TARGET_HZ);
    ads::hw_init();
    sleep_ms(5);
    adc_init();

    // A marca permanece visivel inclusive se o cartao falhar ou montar rapido.
    const uint32_t splash_elapsed = now_ms() - splash_start;
    if (oled_ok && splash_elapsed < 1500) sleep_ms(1500 - splash_elapsed);

    acq::launch();
    g_stats.configure(fs());
    configure_views();
    ui_.init(this);

    str_copy(model_.reset_str, sizeof(model_.reset_str), resetinfo::text());
    if (settings_.sound) board::beep(2700, 60);
    if (resetinfo::was_watchdog()) toast(resetinfo::text());
    else if (!adc_ok_ && settings_.source == Source::Adc) toast("ADC nao detectado");
    else if (!sd_mounted_) toast("Sem cartao SD");

    // Wi-Fi (enlace padrao UDP): liga o radio aqui, antes do watchdog (init ~0,3 s)
    wifi_apply();

    // ja comeca mostrando dados (se houver fonte: ADC detectado ou simulado)
    if (settings_.auto_live && (settings_.source == Source::Sim || adc_ok_)) {
        live_ui_ = true;
        update_acq();
    }
    model_.boot_ms = static_cast<uint32_t>(time_us_64() / 1000u);

    if (cfg::WATCHDOG_ENABLED) {
        watchdog_enable(cfg::WATCHDOG_TIMEOUT_MS, true);
        wdg_on_ = true;
    }
}

bool Controller::adc_init()
{
    ads::Config c = ads_cfg(settings_);
    bool cfg_ok = ads::begin(c, adc_log_, sizeof(adc_log_));
    adc_ok_ = ads::present();
    if (!adc_ok_) {
        // nao respondeu: diagnostico eletrico (e uma 2a tentativa a 1 MHz dentro dele)
        ads::diagnose(adc_diag_, sizeof(adc_diag_));
        if (ads::present()) {
            cfg_ok = ads::apply(c);
            adc_ok_ = true;
        }
    } else {
        adc_diag_[0] = '\0';
    }
    model_.adc_id = ads::last_id();
    if (adc_ok_ && !cfg_ok) toast("ADC: config falhou");
    return adc_ok_;
}

double Controller::fs() const
{
    uint32_t ck = board::clkin_hz() ? board::clkin_hz() : cfg::CLKIN_TARGET_HZ;
    return sample_rate_hz(ck, settings_.osr);
}

// ===========================================================================
// aquisicao
// ===========================================================================
void Controller::update_acq()
{
    bool need = live_ui_ || usb_stream_ || udp_streaming() || recording_ || noise_phase_ > 0;
    if (need && !acq_on_) acq_start();
    else if (!need && acq_on_) acq_stop();
}

bool Controller::acq_start()
{
    if (acq_on_) acq_stop();
    if (settings_.source == Source::Adc) {
        if (!adc_ok_ && !adc_init()) {
            toast("ADC ausente (use SIM)");
            live_ui_ = false;
            return false;
        }
        ads::flush_fifo(); // FIFO de 2 amostras -> DRDY previsivel
    }
    g_stats.configure(fs());
    configure_views();
    acq_on_ = acq::start(settings_.source, fs(), cfg::ADS_DISCARD_SAMPLES, cfg::ADS_CHECK_CRC, ch_mask(settings_));
    if (!acq_on_) toast("Falha ao iniciar");
    return acq_on_;
}

void Controller::acq_stop()
{
    acq::stop();
    while (const Block* b = acq::peek()) { // consome o resto (ja publicado)
        process_block(*b);
        acq::pop();
    }
    acq_on_ = false;
}

void Controller::configure_views()
{
    const double f = fs();
    g_scope.configure(f, SCOPE_WINDOWS_MS[settings_.scope_win % N_SCOPE_WINDOWS], settings_.view_ch);
    g_spec.configure(settings_.view_ch, SPEC_AVERAGES[settings_.spec_avg % N_SPEC_AVERAGES], f);
}

void Controller::process_block(const Block& b)
{
    g_stats.add(b);
    g_scope.add(b);
    g_spec.add(b, ui_.wants_spectrum());
    if (noise_phase_) noise_service(b);

    if (recording_ && !rec_stop_reason_) {
        FRESULT r = g_rec.write_block(b);
        if (r != FR_OK) {
            sd_error_ = true;
            rec_stop_reason_ = "erro SD";
        } else if (rec_target_samples_ && g_rec.samples() >= rec_target_samples_) {
            rec_stop_reason_ = "duracao";
        }
    }
    if (recording_ && !settings_.usb_stream) return; // "USB junto" desligado: so o SD
    if (usb_stream_) {
        std::size_t n = proto::build_data(g_pkt, b.first_index, b.n, b.flags, b.data);
        usb::send(g_pkt, n);
    }
    if (udp_streaming()) udp_send_block(b);
}

// ===========================================================================
// UDP (Wi-Fi)
// ===========================================================================
bool Controller::udp_streaming() const
{
    return settings_.link == Link::Udp && !udp_paused_ && wifi::up();
}

void Controller::udp_send_block(const Block& b)
{
    // Partes de ate UDP_SAMPLES_PER_PACKET amostras: cada uma e um pacote DATA
    // completo (indice da 1a amostra ajustado), cabendo num quadro sem fragmentar.
    static uint8_t pkt[proto::data_packet_size(cfg::UDP_SAMPLES_PER_PACKET)];
    static_assert(sizeof(pkt) <= wifi::MAX_DATAGRAM, "datagrama UDP grande demais");
    for (uint16_t off = 0; off < b.n;) {
        uint16_t n = static_cast<uint16_t>(b.n - off);
        if (n > cfg::UDP_SAMPLES_PER_PACKET) n = static_cast<uint16_t>(cfg::UDP_SAMPLES_PER_PACKET);
        // perda (FLAG_GAP) so vale para a 1a parte; as demais continuam o indice
        uint8_t flags = off ? static_cast<uint8_t>(b.flags & ~proto::FLAG_GAP) : b.flags;
        std::size_t len = proto::build_data(pkt, b.first_index + off, n, flags, b.data + off * cfg::SAMPLE_BYTES);
        wifi::send(pkt, len);
        off = static_cast<uint16_t>(off + n);
    }
}

void Controller::link_send(const uint8_t* p, std::size_t n, bool usb_ok, bool udp_ok)
{
    if (usb_ok && usb::connected()) usb::send(p, n);
    if (udp_ok && settings_.link == Link::Udp && wifi::up()) wifi::send(p, n);
}

void Controller::wifi_apply()
{
    if (settings_.link == Link::Udp) {
        if (!wifi::init()) {
            toast("WiFi: radio falhou");
            return;
        }
        wifi::start(settings_.wifi_ssid, settings_.wifi_pass, settings_.udp_host, settings_.udp_port);
    } else {
        wifi::stop();
    }
    wifi_was_up_ = false;
    update_acq();
}

void Controller::wifi_service(uint32_t now)
{
    wifi::service(now);
    const bool up = wifi::up();
    if (up != wifi_was_up_) {
        wifi_was_up_ = up;
        if (up) {
            char t[40];
            std::snprintf(t, sizeof(t), "WiFi %s", wifi::ip_text());
            toast(t);
            last_udp_cfg_ = 0; // manda CONFIG ja
        }
        update_acq(); // liga/desliga a aquisicao para o fluxo UDP
    }
    if (up && settings_.link == Link::Udp && now - last_udp_cfg_ >= cfg::UDP_CONFIG_PERIOD_MS) {
        last_udp_cfg_ = now;
        proto::ConfigInfo ci{};
        ci.clkin_hz = board::clkin_hz();
        ci.osr = settings_.osr;
        for (int i = 0; i < 4; ++i) ci.gain[i] = settings_.gain[i];
        ci.mux = settings_.mux;
        ci.dcblock = settings_.dcblock;
        ci.pwr = 2;
        ci.block_samples = static_cast<uint16_t>(cfg::UDP_SAMPLES_PER_PACKET);
        wifi::send(g_txt, proto::build_config(g_txt, ci));
    }
}

// ===========================================================================
// gravacao
// ===========================================================================
void Controller::rec_start()
{
    if (recording_) return;
    if (noise_phase_) {
        toast("Aguarde o teste");
        return;
    }
    if (!sd_mounted_ && !sd_mount()) {
        toast("Sem cartao SD");
        if (settings_.sound) board::beep(400, 300);
        return;
    }
    if (settings_.source == Source::Adc && !adc_ok_ && !adc_init()) {
        toast("ADC ausente (use SIM)");
        if (settings_.sound) board::beep(400, 300);
        return;
    }
    // reinicia a aquisicao: a gravacao comeca no indice 0, apos o descarte do sinc3
    if (acq_on_) acq_stop();

    RecMeta m{};
    m.session = Recorder::next_session(cfg::SD_DIR);
    str_copy(m.label, sizeof(m.label), settings_.label);
    m.trial = settings_.trial;
    m.position = settings_.position;
    m.source = settings_.source;
    m.clkin_hz = board::clkin_hz();
    m.osr = settings_.osr;
    for (int i = 0; i < 4; ++i) m.gain[i] = settings_.gain[i];
    m.dcblock = settings_.dcblock;
    m.mux = settings_.mux;
    m.ch_mask = ch_mask(settings_);
    m.pwr = 2;
    m.duration_s = settings_.duration_s;
    m.split_min = settings_.split_min;
    board::time_iso(m.start_time, sizeof(m.start_time));
    str_copy(m.uid, sizeof(m.uid), model_.uid);

    FRESULT r = g_rec.start(m);
    if (r != FR_OK) {
        char t[24];
        std::snprintf(t, sizeof(t), "SD: %s", fresult_str(r));
        toast(t);
        sd_error_ = true;
        update_acq();
        return;
    }
    sd_error_ = false;
    recording_ = true;
    rec_stop_reason_ = nullptr;
    rec_t0_us_ = time_us_64();
    rec_target_samples_ = settings_.duration_s ? static_cast<uint64_t>(fs() * settings_.duration_s + 0.5) : 0;
    rec_last_bytes_ = 0;
    rec_rate_t_ = now_ms();
    rec_kBs_ = 0;
    usb::clear_drops();
    if (!acq_start()) {
        g_rec.stop("motivo=falha ao iniciar aquisicao\n");
        recording_ = false;
        return;
    }
    rec_lost0_ = 0;
    ui_.set_screen(ui::SCR_RECORD);
    usb_text("REC START %s", g_rec.file_name());
}

void Controller::make_summary(char* out, std::size_t cap, const char* reason)
{
    acq::Stats st = acq::stats();
    char tend[24];
    board::time_iso(tend, sizeof(tend));
    int n = std::snprintf(out, cap,
                          "motivo_fim=%s\nfim=%s\ndrdy=%lu\namostras_entregues=%lu\nperdidas_tempo=%lu\n"
                          "perdidas_anel_cheio=%lu\ncrc_adc_erros=%lu\neventos_sem_drdy=%lu\n"
                          "maior_intervalo_drdy_us=%lu\nanel_max_blocos=%lu/%lu\nusb_descartes=%lu\n",
                          reason, tend, static_cast<unsigned long>(st.drdy), static_cast<unsigned long>(st.samples),
                          static_cast<unsigned long>(st.lost), static_cast<unsigned long>(st.ring_full),
                          static_cast<unsigned long>(st.crc_err), static_cast<unsigned long>(st.no_drdy),
                          static_cast<unsigned long>(st.max_dt_us), static_cast<unsigned long>(st.ring_hw),
                          static_cast<unsigned long>(acq::capacity()), static_cast<unsigned long>(usb::drops()));
    for (int c = 0; c < 4 && n > 0 && static_cast<std::size_t>(n) < cap; ++c) {
        n += std::snprintf(out + n, cap - static_cast<std::size_t>(n), "ch%d_pico_fs=%.4f ch%d_saturadas=%llu\n", c,
                           static_cast<double>(g_stats.session_peak(c)), c,
                           static_cast<unsigned long long>(g_stats.session_clips(c)));
    }
}

void Controller::rec_stop(const char* reason)
{
    if (!recording_) return;
    // drena o anel: tudo o que o ADC ja entregou vai para o arquivo
    bool keep_acq = live_ui_ || usb_stream_;
    acq::stop();
    while (const Block* b = acq::peek()) {
        process_block(*b);
        acq::pop();
    }
    acq_on_ = false;
    static char summary[900];
    make_summary(summary, sizeof(summary), reason);
    FRESULT r = g_rec.stop(summary);
    recording_ = false;
    rec_stop_reason_ = nullptr;
    char t[24];
    if (r == FR_OK) std::snprintf(t, sizeof(t), "Salvo S%04lu", static_cast<unsigned long>(g_rec.meta().session));
    else std::snprintf(t, sizeof(t), "SD: %s", fresult_str(r));
    toast(t);
    usb_text("REC STOP %s motivo=%s amostras=%llu", g_rec.base_name(), reason,
             static_cast<unsigned long long>(g_rec.samples()));
    if (settings_.sound) board::beep(r == FR_OK ? 2700 : 400, r == FR_OK ? 120 : 400);
    sd_refresh_free();
    if (keep_acq) acq_start();
}

// ===========================================================================
// SD
// ===========================================================================
bool Controller::sd_mount(bool boot)
{
    // A 1a contagem de espaco livre num FAT32 grande pode levar segundos
    // (le a FAT inteira): o watchdog fica pausado so durante a montagem.
    const bool wdg = cfg::WATCHDOG_ENABLED && wdg_on_;
    if (wdg) watchdog_disable();
    bool ok = sd_mount_inner(boot);
    if (wdg) watchdog_enable(cfg::WATCHDOG_TIMEOUT_MS, true);
    return ok;
}

bool Controller::sd_mount_inner(bool hw_first)
{
    resetinfo::mark(resetinfo::PH_SD_MOUNT);
    f_mount(nullptr, "", 0);
    sd::invalidate();
    const bool can_hw = !acq_on_ && !recording_;
    bool tried_hw = false;
    if (hw_first && can_hw) {
        // No boot (cartao possivelmente recem-energizado) a inicializacao pelo SPI0 de
        // hardware e a que funciona de primeira. Depois o
        // transporte volta ao PIO e o clock de operacao e reajustado.
        tried_hw = true;
        pio_spi::use_hw_spi0(true);
        bool hw = sd::init();
        pio_spi::use_hw_spi0(false);
        if (hw && !sd::retune()) sd::invalidate();
    }
    FRESULT r = f_mount(&fs_, "", 1); // se o cartao ja esta pronto, nao reinicializa
    if (r != FR_OK && !tried_hw && !sd::ready() && can_hw) {
        // plano B: o mesmo, quando a inicializacao pelo PIO falhou
        pio_spi::use_hw_spi0(true);
        bool hw = sd::init();
        pio_spi::use_hw_spi0(false);
        if (hw && sd::retune()) r = f_mount(&fs_, "", 1);
    }
    sd_mounted_ = r == FR_OK;
    if (!sd_mounted_) {
        std::snprintf(model_.sd_status, sizeof(model_.sd_status), "%s",
                      sd::ready() ? fresult_str(r) : sd::last_error());
        model_.sd_type = 0;
        return false;
    }
    FRESULT rd = f_mkdir(cfg::SD_DIR);
    (void)rd;
    model_.sd_type = static_cast<uint8_t>(sd::type());
    std::snprintf(model_.sd_status, sizeof(model_.sd_status), "FAT%s ok",
                  fs_.fs_type == FS_EXFAT ? "ex" : (fs_.fs_type == FS_FAT32 ? "32" : "16"));
    model_.next_session = Recorder::next_session(cfg::SD_DIR);
    free_pending_ = true; // f_getfree pode ler a FAT inteira: fica para depois do boot
    return true;
}

void Controller::sd_refresh_free()
{
    if (!sd_mounted_) return;
    DWORD fre = 0;
    FATFS* pfs = nullptr;
    if (f_getfree("", &fre, &pfs) == FR_OK && pfs) {
        uint64_t cl = static_cast<uint64_t>(pfs->csize) * 512u;
        model_.sd_free_mb = static_cast<uint32_t>(fre * cl / 1048576u);
        model_.sd_total_mb = static_cast<uint32_t>((pfs->n_fatent - 2) * cl / 1048576u);
    }
    model_.next_session = Recorder::next_session(cfg::SD_DIR);
}

void Controller::sd_list()
{
    model_.n_files = 0;
    if (!sd_mounted_) return;
    DIR d;
    FILINFO fi;
    if (f_opendir(&d, cfg::SD_DIR) != FR_OK) return;
    constexpr int CAP = static_cast<int>(sizeof(model_.files) / sizeof(model_.files[0]));
    int total = 0;
    for (;;) {
        if (f_readdir(&d, &fi) != FR_OK || !fi.fname[0]) break;
        if (fi.fattrib & AM_DIR) continue;
        // mantem os CAP ultimos (ordem do diretorio ~ ordem de criacao)
        int slot;
        if (total < CAP) slot = total;
        else {
            std::memmove(&model_.files[0], &model_.files[1], sizeof(model_.files[0]) * (CAP - 1));
            slot = CAP - 1;
        }
        str_copy(model_.files[slot].name, sizeof(model_.files[slot].name), fi.fname);
        model_.files[slot].size_kb = static_cast<uint32_t>((fi.fsize + 1023) / 1024);
        ++total;
    }
    f_closedir(&d);
    model_.n_files = total < CAP ? total : CAP;
    // mais recente primeiro
    for (int i = 0, j = model_.n_files - 1; i < j; ++i, --j) {
        ui::FileEntry t = model_.files[i];
        model_.files[i] = model_.files[j];
        model_.files[j] = t;
    }
}

void Controller::sd_bench()
{
    if (recording_) return;
    if (!sd_mounted_ && !sd_mount()) {
        toast("Sem cartao SD");
        return;
    }
    bool was = acq_on_;
    if (was) acq_stop();
    for (std::size_t i = 0; i < sizeof(g_bench); ++i) g_bench[i] = static_cast<uint8_t>(i * 7 + 3);
    constexpr char PATH[] = "/PEARL/_bench.tmp";
    constexpr int N = 128; // 128 x 8 KiB = 1 MiB
    FIL f{};
    model_.bench_valid = false;
    FRESULT r = f_open(&f, PATH, FA_WRITE | FA_CREATE_ALWAYS);
    const bool opened = r == FR_OK;
    uint64_t worst = 0, t0 = time_us_64();
    for (int i = 0; i < N && r == FR_OK; ++i) {
        UINT bw = 0;
        uint64_t a = time_us_64();
        r = f_write(&f, g_bench, sizeof(g_bench), &bw);
        uint64_t dt = time_us_64() - a;
        if (dt > worst) worst = dt;
        if (bw != sizeof(g_bench)) r = FR_DENIED;
        watchdog_update();
    }
    if (opened) {
        const FRESULT closed = f_close(&f);
        if (r == FR_OK) r = closed;
    }
    uint64_t tw = time_us_64() - t0;
    uint64_t tr = 0;
    if (r == FR_OK && (r = f_open(&f, PATH, FA_READ)) == FR_OK) {
        t0 = time_us_64();
        for (int i = 0; i < N && r == FR_OK; ++i) {
            UINT br = 0;
            r = f_read(&f, g_bench, sizeof(g_bench), &br);
            if (r == FR_OK && br != sizeof(g_bench)) {
                usb_text("SDBENCH leitura curta bloco=%d bytes=%u esperado=%u", i, br, unsigned(sizeof(g_bench)));
                r = FR_INT_ERR;
            }
            if (r == FR_OK) {
                for (std::size_t j = 0; j < sizeof(g_bench); ++j) {
                    if (g_bench[j] != static_cast<uint8_t>(j * 7 + 3)) {
                        usb_text("SDBENCH dados diferentes bloco=%d byte=%u esperado=%u recebido=%u", i,
                                 unsigned(j), unsigned(static_cast<uint8_t>(j * 7 + 3)), unsigned(g_bench[j]));
                        r = FR_INT_ERR;
                        break;
                    }
                }
            }
            watchdog_update();
        }
        tr = time_us_64() - t0;
        const FRESULT closed = f_close(&f);
        if (r == FR_OK) r = closed;
    }
    f_unlink(PATH);
    if (r == FR_OK) {
        const double kib = N * sizeof(g_bench) / 1024.0;
        model_.bench_write_kBs = static_cast<float>(kib / (tw / 1e6));
        model_.bench_read_kBs = static_cast<float>(kib / (tr / 1e6));
        model_.bench_max_ms = static_cast<float>(worst / 1000.0);
        model_.bench_valid = true;
        usb_text("SDBENCH escrita=%.0fkB/s leitura=%.0fkB/s pior=%.1fms", static_cast<double>(model_.bench_write_kBs),
                 static_cast<double>(model_.bench_read_kBs), static_cast<double>(model_.bench_max_ms));
    } else {
        char t[24];
        std::snprintf(t, sizeof(t), "SD: %s", fresult_str(r));
        toast(t);
        usb_text("SDBENCH FALHOU: %s | %s", fresult_str(r), sd::last_error());
    }
    if (was) acq_start();
}

void Controller::load_labels()
{
    static char buf[512];
    if (fs_read_text(LABELS_PATH, buf, sizeof(buf)) > 0) {
        LabelList l;
        if (l.parse(buf) > 0) labels_ = l;
    } else {
        // cria um modelo editavel no PC
        char text[256];
        int n = std::snprintf(text, sizeof(text), "# Um rotulo por linha (max 15 caracteres, A-Z 0-9 _ -)\n");
        for (std::size_t i = 0; i < labels_.count && n > 0 && static_cast<std::size_t>(n) < sizeof(text); ++i)
            n += std::snprintf(text + n, sizeof(text) - static_cast<std::size_t>(n), "%s\n", labels_.names[i]);
        fs_write_text(LABELS_PATH, text);
    }
}

void Controller::save_settings()
{
    if (!sd_mounted_ && !sd_mount()) {
        toast("Sem cartao SD");
        return;
    }
    static char buf[1536];
    settings_to_text(settings_, buf, sizeof(buf));
    FRESULT r = fs_write_text(CONFIG_PATH, buf);
    toast(r == FR_OK ? "Config salva" : "Falha ao salvar");
}

bool Controller::load_settings()
{
    static char buf[1536];
    if (fs_read_text(CONFIG_PATH, buf, sizeof(buf)) <= 0) return false;
    settings_from_text(settings_, buf);
    return true;
}

// ===========================================================================
// piso de ruido (MUX = entradas em curto)
// ===========================================================================
void Controller::noise_start()
{
    if (recording_ || noise_phase_) return;
    if (settings_.source != Source::Adc) {
        toast("So com fonte ADC");
        return;
    }
    if (!adc_ok_ && !adc_init()) {
        toast("ADC ausente");
        return;
    }
    noise_restart_ = acq_on_;
    if (acq_on_) acq_stop();
    noise_saved_mux_ = settings_.mux;
    ads::Config c = ads_cfg(settings_);
    c.mux = 1;
    if (!ads::apply(c)) {
        toast("ADC: falha MUX");
        return;
    }
    noise_phase_ = 1;
    noise_t0_ = now_ms();
    model_.noise_valid = false;
    model_.noise_running = true;
    acq_start();
}

void Controller::noise_service(const Block& b)
{
    if (noise_phase_ == 1) {
        if (now_ms() - noise_t0_ < 300) return; // assentamento
        noise_phase_ = 2;
        noise_n_ = 0;
        for (int c = 0; c < 4; ++c) {
            noise_sum_[c] = noise_sq_[c] = 0;
            noise_off_[c] = sample_at(b, 0, static_cast<std::size_t>(c));
        }
    }
    if (noise_phase_ != 2) return;
    for (std::size_t i = 0; i < b.n; ++i) {
        for (int c = 0; c < 4; ++c) {
            double d = sample_at(b, i, static_cast<std::size_t>(c)) - noise_off_[c];
            noise_sum_[c] += d;
            noise_sq_[c] += d * d;
        }
        ++noise_n_;
    }
    if (noise_n_ >= static_cast<uint32_t>(2.0 * fs())) noise_done_ = true;
}

// ===========================================================================
// aplicacao de configuracoes
// ===========================================================================
void Controller::apply_acq()
{
    if (recording_) {
        toast("Pare a gravacao");
        return;
    }
    settings_sanitize(settings_);
    bool was = acq_on_;
    if (was) acq_stop();
    if (settings_.source == Source::Adc) {
        if (adc_ok_) {
            bool ok = ads::apply(ads_cfg(settings_));
            toast(ok ? "ADC configurado" : "ADC: falha config");
        } else {
            toast("ADC ausente");
        }
    }
    g_stats.configure(fs());
    configure_views();
    if (was) acq_start();
}

void Controller::apply_system()
{
    inputs::set_mapping(settings_.joy_swap, settings_.joy_inv_x, settings_.joy_inv_y);
    oled::set_flip(settings_.oled_flip);
    led_service();
}

// ===========================================================================
// comandos da UI
// ===========================================================================
void Controller::command(Cmd c)
{
    switch (c) {
    case Cmd::AcqToggle:
        if (recording_) break;
        live_ui_ = !live_ui_;
        update_acq();
        toast(acq_on_ ? "Ao vivo ligado" : "Aquisicao parada");
        break;
    case Cmd::RecStart: rec_start(); break;
    case Cmd::RecStop: rec_stop("manual"); break;
    case Cmd::ApplyAcq: apply_acq(); break;
    case Cmd::ApplyView: configure_views(); break;
    case Cmd::ApplySystem: apply_system(); break;
    case Cmd::SaveSettings: save_settings(); break;
    case Cmd::LoadDefaults: {
        settings_ = Settings{};
        apply_system();
        apply_acq();
        toast("Padrao restaurado");
        break;
    }
    case Cmd::SdMount:
        toast(sd_mount() ? "SD montado" : "SD: falhou");
        if (sd_mounted_) load_labels();
        break;
    case Cmd::SdBench: sd_bench(); break;
    case Cmd::SdHwTest: {
        // Mesmo cartao, mesmos pinos, mas pelo SPI0 de hardware (ADC fora do barramento):
        // separa "problema no SPI pelo PIO" de "problema no modulo/cartao".
        if (recording_) break;
        bool was = acq_on_;
        if (was) acq_stop();
        f_mount(nullptr, "", 0);
        pio_spi::use_hw_spi0(true);
        bool hw_ok = sd::init();
        char hw_msg[24];
        std::snprintf(hw_msg, sizeof(hw_msg), "%s", sd::last_error());
        pio_spi::use_hw_spi0(false);
        bool pio_ok = sd_mount();
        std::snprintf(model_.sd_status, sizeof(model_.sd_status), "HW:%s PIO:%s", hw_ok ? "ok" : "X", pio_ok ? "ok" : "X");
        char t[24];
        std::snprintf(t, sizeof(t), "HW %.20s", hw_ok ? "ok" : hw_msg);
        toast(t);
        usb_text("SDHWTEST hw=%s (%s) pio=%s (%s)", hw_ok ? "ok" : "falhou", hw_msg, pio_ok ? "ok" : "falhou",
                 sd::last_error());
        if (was) acq_start();
        break;
    }
    case Cmd::SdPinTest: {
        if (recording_) break;
        bool was = acq_on_;
        if (was) acq_stop();
        static Gfx* sg = nullptr;
        sg = &gfx_;
        sd::pin_test([](const char* a, const char* b, const char* c) {
            sg->clear();
            sg->fill_rect(0, 0, Gfx::W, 9);
            sg->text(2, 1, "Teste pinos SD", 1, false);
            sg->text(0, 16, a);
            sg->text(0, 30, b);
            sg->text(0, 44, c);
            oled::submit(*sg);
            while (oled::flush_step()) {
            }
            watchdog_update();
        });
        last_render_ = 0;
        toast(sd_mount() ? "SD montado" : "SD: falhou");
        if (was) acq_start();
        break;
    }
    case Cmd::SdList: sd_list(); break;
    case Cmd::NoiseTest: noise_start(); break;
    case Cmd::AdcReinit: {
        if (recording_) break;
        bool was = acq_on_;
        if (was) acq_stop();
        toast(adc_init() ? "ADC ok" : "ADC nao detectado");
        if (was) acq_start();
        break;
    }
    case Cmd::AdcRegs:
        if (acq_on_) {
            std::snprintf(model_.adc_regs, sizeof(model_.adc_regs), "Pare a aquisicao p/ ler (B no Painel). %s",
                          adc_log_);
        } else if (adc_ok_) {
            ads::dump(model_.adc_regs, sizeof(model_.adc_regs));
        } else {
            adc_init(); // nova tentativa + diagnostico atualizado
            if (adc_ok_) ads::dump(model_.adc_regs, sizeof(model_.adc_regs));
            else std::snprintf(model_.adc_regs, sizeof(model_.adc_regs), "%s", adc_diag_);
        }
        break;
    case Cmd::ReloadLabels:
        if (sd_mounted_) {
            load_labels();
            toast("Rotulos lidos");
        }
        break;
    default: break;
    }
}

void Controller::toast(const char* msg)
{
    str_copy(model_.toast, sizeof(model_.toast), msg);
    model_.toast_until_ms = now_ms() + 2000;
}

// ===========================================================================
// USB
// ===========================================================================
void Controller::usb_text(const char* fmt, ...)
{
    if (!usb::connected() && !wifi::up()) return;
    char buf[proto::TEXT_MAX + 1];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    link_send(g_txt, proto::build_text(g_txt, buf), true, true);
}

void Controller::usb_config()
{
    if (!usb::connected() && !wifi::up()) return;
    proto::ConfigInfo ci{};
    ci.clkin_hz = board::clkin_hz();
    ci.osr = settings_.osr;
    for (int i = 0; i < 4; ++i) ci.gain[i] = settings_.gain[i];
    ci.mux = settings_.mux;
    ci.dcblock = settings_.dcblock;
    ci.pwr = 2;
    ci.block_samples = static_cast<uint16_t>(cfg::BLOCK_SAMPLES);
    link_send(g_txt, proto::build_config(g_txt, ci), true, true);
}

void Controller::usb_command(char* line)
{
    char* p = line;
    char* t0 = next_tok(&p);
    if (!t0) return;
    auto reconf = [this]() {
        if (recording_) {
            usb_text("ERR: gravando - use RECSTOP antes");
            return;
        }
        apply_acq();
        usb_config();
        usb_text("OK");
    };

    if (!strcasecmp(t0, "START")) {
        if (!acq_on_ && settings_.source == Source::Adc && !adc_ok_ && !adc_init()) {
            usb_text("ERR: ADC nao detectado (%s). Use SOURCE SIM para testar.", adc_log_);
            return;
        }
        usb_stream_ = true;
        udp_paused_ = false;
        update_acq();
        usb_config();
        usb_text(acq_on_ ? "OK START" : "ERR: aquisicao nao iniciou");
    } else if (!strcasecmp(t0, "STOP")) {
        usb_stream_ = false;
        udp_paused_ = true; // UDP tambem para (START retoma)
        live_ui_ = false; // STOP deve permitir ADCDIAG/REGS, como indica a ajuda.
        update_acq();
        usb_text(recording_ ? "OK STOP (gravacao no SD continua)" : "OK STOP");
    } else if (!strcasecmp(t0, "INFO")) {
        char hz[16];
        std::snprintf(hz, sizeof(hz), "%.4f", fs());
        usb_text("RESET: %s | boot %lums (SD %lums)", resetinfo::text(), static_cast<unsigned long>(model_.boot_ms),
                 static_cast<unsigned long>(model_.boot_sd_ms));
        usb_text("BOOT: %s | fw=%s sys=%luHz clkin=%luHz fs=%s src=%s sd=%d rec=%d", adc_log_, cfg::FW_VERSION,
                 static_cast<unsigned long>(clock_get_hz(clk_sys)), static_cast<unsigned long>(board::clkin_hz()), hz,
                 settings_.source == Source::Sim ? "SIM" : "ADC", sd_mounted_ ? 1 : 0, recording_ ? 1 : 0);
        usb_config();
    } else if (!strcasecmp(t0, "ADCDIAG")) {
        if (acq_on_ || recording_) {
            usb_text("ERR: pare a aquisicao antes (STOP)");
            return;
        }
        adc_init();
        usb_text("ADCDIAG ok=%d %s | %s", adc_ok_ ? 1 : 0, adc_log_, adc_ok_ ? "" : adc_diag_);
        if (adc_ok_) {
            char regs[160];
            ads::dump(regs, sizeof(regs));
            usb_text("REGS: %s", regs);
        }
    } else if (!strcasecmp(t0, "REGS")) {
        if (acq_on_) {
            usb_text("ERR: pare a aquisicao antes (STOP)");
            return;
        }
        char regs[160];
        ads::dump(regs, sizeof(regs));
        usb_text("REGS: %s", regs);
    } else if (!strcasecmp(t0, "RESET")) {
        if (recording_) {
            usb_text("ERR: gravando");
            return;
        }
        bool was = acq_on_;
        if (was) acq_stop();
        adc_init();
        usb_text("%s", adc_log_);
        usb_config();
        if (was) acq_start();
    } else if (!strcasecmp(t0, "GAIN")) {
        char* a = next_tok(&p);
        char* b = next_tok(&p);
        if (!a) {
            usb_text("ERR: GAIN <g> | GAIN <ch> <g>");
            return;
        }
        if (!b) {
            int g = std::atoi(a);
            if (!gain_valid(static_cast<unsigned>(g))) {
                usb_text("ERR: ganho invalido (1,2,4,...,128)");
                return;
            }
            for (auto& x : settings_.gain) x = static_cast<uint8_t>(g);
        } else {
            int ch = std::atoi(a), g = std::atoi(b);
            if (ch < 0 || ch > 3 || !gain_valid(static_cast<unsigned>(g))) {
                usb_text("ERR: canal 0..3 / ganho invalido");
                return;
            }
            settings_.gain[ch] = static_cast<uint8_t>(g);
        }
        reconf();
    } else if (!strcasecmp(t0, "CH")) {
        // CH                -> lista;  CH <n> ON|OFF|1|0
        char* a = next_tok(&p);
        char* b = next_tok(&p);
        char lst[12];
        if (!a) {
            usb_text("CH ligados=%s", ch_list(ch_mask(settings_), lst, sizeof(lst)));
            return;
        }
        int ch = std::atoi(a);
        int on = !b ? -1 : (!strcasecmp(b, "ON") || !strcmp(b, "1")) ? 1 : (!strcasecmp(b, "OFF") || !strcmp(b, "0")) ? 0 : -1;
        if (ch < 0 || ch > 3 || on < 0) {
            usb_text("ERR: CH <0..3> ON|OFF");
            return;
        }
        if (recording_) { usb_text("ERR: gravando"); return; }
        if (!on && ch_mask(settings_) == (1u << ch)) {
            usb_text("ERR: pelo menos um canal precisa ficar ligado");
            return;
        }
        settings_.ch_en[ch] = static_cast<uint8_t>(on);
        settings_sanitize(settings_);
        usb_text("CH ligados=%s", ch_list(ch_mask(settings_), lst, sizeof(lst)));
        reconf();
    } else if (!strcasecmp(t0, "OSR")) {
        char* a = next_tok(&p);
        int o = a ? std::atoi(a) : 0;
        if (!osr_valid(static_cast<unsigned>(o))) {
            usb_text("ERR: OSR invalido (128..16256)");
            return;
        }
        settings_.osr = static_cast<uint16_t>(o);
        reconf();
    } else if (!strcasecmp(t0, "MUX")) {
        char* a = next_tok(&p);
        if (a && !strcasecmp(a, "SHORT")) settings_.mux = 1;
        else if (a && !strcasecmp(a, "NORMAL")) settings_.mux = 0;
        else {
            usb_text("ERR: MUX NORMAL|SHORT");
            return;
        }
        reconf();
    } else if (!strcasecmp(t0, "DCBLOCK")) {
        char* a = next_tok(&p);
        int d = a ? std::atoi(a) : -1;
        if (d < 0 || d > 15) {
            usb_text("ERR: DCBLOCK 0..15");
            return;
        }
        settings_.dcblock = static_cast<uint8_t>(d);
        reconf();
    } else if (!strcasecmp(t0, "SOURCE")) {
        char* a = next_tok(&p);
        if (a && !strcasecmp(a, "SIM")) settings_.source = Source::Sim;
        else if (a && !strcasecmp(a, "ADC")) settings_.source = Source::Adc;
        else {
            usb_text("ERR: SOURCE ADC|SIM");
            return;
        }
        reconf();
    } else if (!strcasecmp(t0, "REC")) {
        char* a = next_tok(&p);
        if (a) {
            long s = std::atol(a);
            if (s < 0) s = 0;
            settings_.duration_s = static_cast<uint32_t>(s); // duracao livre via USB
        }
        rec_start();
        if (!recording_) usb_text("ERR: gravacao nao iniciou (%s)", model_.toast);
    } else if (!strcasecmp(t0, "RECSTOP")) {
        rec_stop("usb");
    } else if (!strcasecmp(t0, "LABEL")) {
        char* a = next_tok(&p);
        if (!a) {
            usb_text("ERR: LABEL <texto>");
            return;
        }
        str_copy(settings_.label, sizeof(settings_.label), a);
        label_sanitize(settings_.label);
        usb_text("OK label=%s", settings_.label);
    } else if (!strcasecmp(t0, "TRIAL") || !strcasecmp(t0, "POS")) {
        char* a = next_tok(&p);
        long v = a ? std::atol(a) : -1;
        bool trial = !strcasecmp(t0, "TRIAL");
        if (v < 0 || v > (trial ? 9999 : 99)) {
            usb_text("ERR: valor invalido");
            return;
        }
        if (trial) settings_.trial = static_cast<uint16_t>(v);
        else settings_.position = static_cast<uint8_t>(v);
        usb_text("OK");
    } else if (!strcasecmp(t0, "TIME")) {
        char* a = next_tok(&p);
        long long e = a ? std::atoll(a) : 0;
        if (e < 1600000000LL) {
            usb_text("ERR: TIME <epoch local em s>");
            return;
        }
        board::time_set_epoch(e);
        char iso[24];
        board::time_iso(iso, sizeof(iso));
        usb_text("OK hora=%s", iso);
    } else if (!strcasecmp(t0, "SAVE")) {
        save_settings();
        usb_text("%s", model_.toast);
    } else if (!strcasecmp(t0, "LS")) {
        sd_list();
        for (int i = 0; i < model_.n_files; ++i)
            usb_text("FILE %s %lukB", model_.files[i].name, static_cast<unsigned long>(model_.files[i].size_kb));
        usb_text("OK %d arquivos (mais recentes)", model_.n_files);
    } else if (!strcasecmp(t0, "NOISE")) {
        noise_start();
        if (!noise_phase_) usb_text("ERR: %s", model_.toast);
        else usb_text("OK medindo 2 s com entradas em curto...");
    } else if (!strcasecmp(t0, "SDBENCH")) {
        sd_bench();
    } else if (!strcasecmp(t0, "STATUS")) {
        acq::Stats st = acq::stats();
        usb_text("STATUS acq=%d rec=%d src=%s adc=%d sd=%d livre=%luMB amostras=%lu perdidas=%lu cheio=%lu crc=%lu "
                 "arq=%s",
                 acq_on_ ? 1 : 0, recording_ ? 1 : 0, settings_.source == Source::Sim ? "SIM" : "ADC", adc_ok_ ? 1 : 0,
                 sd_mounted_ ? 1 : 0, static_cast<unsigned long>(model_.sd_free_mb),
                 static_cast<unsigned long>(st.samples), static_cast<unsigned long>(st.lost),
                 static_cast<unsigned long>(st.ring_full), static_cast<unsigned long>(st.crc_err),
                 recording_ ? g_rec.file_name() : "-");
    } else if (!strcasecmp(t0, "SDINFO")) {
        usb_text("SD mounted=%d ready=%d type=%u sectors=%lu clock=%luHz crc=%lu retries=%lu error=%s", sd_mounted_, sd::ready(),
                 static_cast<unsigned>(sd::type()), static_cast<unsigned long>(sd::sectors()),
                 static_cast<unsigned long>(pio_spi::hz()), static_cast<unsigned long>(sd::crc_errors()),
                 static_cast<unsigned long>(sd::retries()), sd::last_error());
    } else if (!strcasecmp(t0, "SDMOUNT")) {
        if (recording_) { usb_text("ERR: gravando"); return; }
        bool was = acq_on_;
        if (was) acq_stop();
        const bool ok = sd_mount(true);
        usb_text("SDMOUNT %s: %s | %s", ok ? "OK" : "FALHOU", model_.sd_status, sd::last_error());
        if (was) acq_start();
    } else if (!strcasecmp(t0, "SDHWTEST")) {
        command(Cmd::SdHwTest);
    } else if (!strcasecmp(t0, "SCREEN")) {
        // Captura a mesma imagem enviada ao OLED, para diagnostico pela USB.
        for (unsigned part = 0; part < 32; ++part) {
            char hex[65];
            const char digits[] = "0123456789ABCDEF";
            for (unsigned i = 0; i < 32; ++i) {
                const uint8_t b = gfx_.data()[part * 32 + i];
                hex[2*i] = digits[b >> 4]; hex[2*i+1] = digits[b & 15];
            }
            hex[64] = '\0';
            usb_text("OLED%02u:%s", part, hex);
        }
        usb_text("OLED present=%d powered=%d", oled::present(), oled::powered());
    } else if (!strcasecmp(t0, "REBOOT")) {
        if (recording_) { usb_text("ERR: gravando"); return; }
        watchdog_reboot(0, 0, 0); // imediato: o laco nao pode realimentar este reset
        for (;;) tight_loop_contents();
    } else if (!strcasecmp(t0, "LINK")) {
        // LINK -> estado;  LINK UDP|USB -> troca o enlace (SAVE grava no cartao)
        char* a = next_tok(&p);
        if (a) {
            if (!strcasecmp(a, "UDP") || !strcasecmp(a, "WIFI")) settings_.link = Link::Udp;
            else if (!strcasecmp(a, "USB")) settings_.link = Link::Usb;
            else {
                usb_text("ERR: LINK UDP|USB");
                return;
            }
            udp_paused_ = false;
            wifi_apply();
        }
        usb_text("LINK %s wifi=%s ssid=%s ip=%s destino=%s rssi=%d enviados=%lu descartes=%lu",
                 settings_.link == Link::Udp ? "UDP" : "USB", wifi::state_text(), settings_.wifi_ssid, wifi::ip_text(),
                 wifi::dest_text(), wifi::rssi(), static_cast<unsigned long>(wifi::sent()),
                 static_cast<unsigned long>(wifi::drops()));
    } else if (!strcasecmp(t0, "WIFI")) {
        // WIFI <ssid> [senha]  (sem espacos; para nomes com espaco edite o config.txt)
        char* a = next_tok(&p);
        char* b = next_tok(&p);
        if (!a) {
            usb_text("WIFI %s ssid=%s ip=%s destino=%s rssi=%d", wifi::state_text(), settings_.wifi_ssid,
                     wifi::ip_text(), wifi::dest_text(), wifi::rssi());
            return;
        }
        str_copy(settings_.wifi_ssid, sizeof(settings_.wifi_ssid), a);
        str_copy(settings_.wifi_pass, sizeof(settings_.wifi_pass), b ? b : "");
        wifi_apply();
        usb_text("OK WIFI %s (SAVE para gravar)", settings_.wifi_ssid);
    } else if (!strcasecmp(t0, "UDPHOST")) {
        // UDPHOST <ip|GW> [porta]
        char* a = next_tok(&p);
        char* b = next_tok(&p);
        const char* host = (a && strcasecmp(a, "GW")) ? a : "";
        long port = b ? std::atol(b) : settings_.udp_port;
        if (!a || !ipv4_valid(host) || port < 1 || port > 65535) {
            usb_text("ERR: UDPHOST <ip|GW> [porta]");
            return;
        }
        str_copy(settings_.udp_host, sizeof(settings_.udp_host), host);
        settings_.udp_port = static_cast<uint16_t>(port);
        wifi_apply();
        usb_text("OK UDPHOST %s:%u (SAVE para gravar)", host[0] ? host : "gateway", settings_.udp_port);
    } else if (!strcasecmp(t0, "HELP")) {
        usb_text("START STOP INFO REGS RESET GAIN CH OSR MUX DCBLOCK SOURCE ADC|SIM REC [s] RECSTOP LABEL TRIAL POS "
                 "TIME <epoch> SAVE LS SDBENCH NOISE ADCDIAG STATUS SDINFO SDMOUNT SDHWTEST SCREEN REBOOT "
                 "LINK [UDP|USB] WIFI [ssid senha] UDPHOST <ip|GW> [porta]");
    } else {
        usb_text("ERR: comando desconhecido (HELP)");
    }
}

void Controller::usb_periodic(uint32_t now)
{
    if ((!usb_stream_ && !udp_streaming()) || now - last_stat_ < 1000) return;
    last_stat_ = now;
    acq::Stats st = acq::stats();
    usb_text("STAT drdy=%lu frames=%lu overrun=%lu full=%lu dmaerr=0 adccrc=%lu ring_hw=%lu usbdrop=%lu",
             static_cast<unsigned long>(st.drdy), static_cast<unsigned long>(st.samples),
             static_cast<unsigned long>(st.lost), static_cast<unsigned long>(st.ring_full),
             static_cast<unsigned long>(st.crc_err), static_cast<unsigned long>(st.ring_hw),
             static_cast<unsigned long>(usb::drops()));
    if (udp_streaming())
        usb_text("NET ip=%s destino=%s rssi=%d enviados=%lu descartes=%lu", wifi::ip_text(), wifi::dest_text(),
                 wifi::rssi(), static_cast<unsigned long>(wifi::sent()), static_cast<unsigned long>(wifi::drops()));
}

// ===========================================================================
// tela
// ===========================================================================
void Controller::fill_model(uint32_t now)
{
    ui::Model& m = model_;
    m.now_ms = now;
    m.sys_hz = clock_get_hz(clk_sys);
    m.clkin_hz = board::clkin_hz();
    m.fs = fs();
    m.usb_connected = usb::connected();
    m.usb_streaming = usb_stream_;
    m.usb_drops = usb::drops();
    m.wifi_up = wifi::up();
    m.udp_streaming = udp_streaming();
    str_copy(m.wifi_ip, sizeof(m.wifi_ip), wifi::ip_text());
    m.adc_ok = adc_ok_;
    m.drdy_alarm = acq::drdy_alarm();
    m.acq_running = acq_on_;
    acq::Stats st = acq::stats();
    m.drdy = st.drdy;
    m.frames = st.samples;
    m.lost = st.lost;
    m.ring_full = st.ring_full;
    m.crc_err = st.crc_err;
    m.ring_used = acq::used();
    m.ring_hw = st.ring_hw;
    m.ring_cap = acq::capacity();
    for (int c = 0; c < 4; ++c) m.lvl[c] = g_stats.level(c);
    m.lvl_updates = g_stats.updates();
    if (ui_.wants_scope()) m.scope_n = g_scope.snapshot(m.scope_min, m.scope_max);
    m.scope_window_s = g_scope.window_s();
    m.spec_db = g_spec.dbfs();
    m.spec_frames = g_spec.frames();
    m.spec_bin_hz = g_spec.bin_hz();
    m.sd_mounted = sd_mounted_;
    m.recording = recording_;
    if (recording_) {
        m.rec_session = g_rec.meta().session;
        str_copy(m.rec_file, sizeof(m.rec_file), g_rec.file_name());
        m.rec_part = g_rec.part();
        double f = fs();
        m.rec_elapsed_s = f > 0 ? static_cast<double>(g_rec.samples()) / f : 0;
        m.rec_remaining_s = rec_target_samples_ ? (static_cast<double>(rec_target_samples_) - g_rec.samples()) / f : -1;
        m.rec_bytes = g_rec.bytes();
        if (now - rec_rate_t_ >= 1000) {
            rec_kBs_ = static_cast<float>((g_rec.bytes() - rec_last_bytes_) / 1024.0 / ((now - rec_rate_t_) / 1000.0));
            rec_last_bytes_ = g_rec.bytes();
            rec_rate_t_ = now;
        }
        m.rec_kBs = rec_kBs_;
        m.rec_max_write_us = g_rec.max_write_us();
        m.rec_lost = st.lost + st.ring_full;
    }
    m.noise_running = noise_phase_ > 0;
    inputs::raw(m.joy_raw_x, m.joy_raw_y, m.btn_a, m.btn_b, m.btn_j);
    if (board::time_valid()) board::time_iso(m.time_str, sizeof(m.time_str), false);
    else m.time_str[0] = '\0';
}

void Controller::display_service(uint32_t now)
{
    if (!oled::present()) return;
    uint32_t period = 100;
    bool want_off = false;
    if (recording_) {
        if (settings_.rec_display == 1) period = 1000;
        if (settings_.rec_display == 2 && now - inputs::last_activity_ms() > 5000) want_off = true;
    }
    if (want_off != screen_off_) {
        screen_off_ = want_off;
        oled::set_power(!want_off);
    }
    if (!screen_off_ && now - last_render_ >= period) {
        last_render_ = now;
        fill_model(now);
        ui_.render(gfx_);
        oled::submit(gfx_);
    }
    oled::flush_step();
}

void Controller::led_service()
{
    if (!settings_.led) {
        board::led_set(board::Led::Off);
        return;
    }
    if (sd_error_ || (settings_.source == Source::Adc && !adc_ok_ && (live_ui_ || usb_stream_)))
        board::led_set(board::Led::Yellow);
    else if (recording_) board::led_set(board::Led::Red);
    else if (acq_on_) board::led_set(settings_.source == Source::Sim ? board::Led::Cyan : board::Led::Green);
    else board::led_set(board::Led::Blue);
}

// ===========================================================================
// laco principal
// ===========================================================================
void Controller::run()
{
    char line[96];
    uint32_t last_led = 0;
    for (;;) {
        const uint32_t now = now_ms();
        if (cfg::WATCHDOG_ENABLED) watchdog_update();

        resetinfo::mark(resetinfo::PH_USB_CMD);
        // 1) comandos da USB
        while (usb::read_line(line, sizeof(line))) usb_command(line);
        while (wifi::read_line(line, sizeof(line))) usb_command(line);
        if (usb_stream_ && !usb::connected()) { // PC fechou a porta
            usb_stream_ = false;
            update_acq();
        }

        resetinfo::mark(resetinfo::PH_BLOCKS);
        // 2) blocos do core1 (limita o lote para manter a tela/entradas responsivas)
        for (int k = 0; k < 8; ++k) {
            const Block* b = acq::peek();
            if (!b) break;
            process_block(*b);
            acq::pop();
        }

        resetinfo::mark(resetinfo::PH_DEFERRED);
        // 3) acoes adiadas
        if (rec_stop_reason_) rec_stop(rec_stop_reason_);
        if (recording_) {
            FRESULT r = g_rec.service();
            if (r != FR_OK) {
                sd_error_ = true;
                rec_stop("erro SD (sync)");
            }
        }
        if (noise_done_) {
            noise_done_ = false;
            for (int c = 0; c < 4; ++c) {
                double n = noise_n_ ? noise_n_ : 1;
                double mean = noise_sum_[c] / n;
                double var = noise_sq_[c] / n - mean * mean;
                double rms = var > 0 ? std::sqrt(var) : 0;
                model_.noise_uv[c] = static_cast<float>(rms * lsb_volts(settings_.gain[c]) * 1e6);
            }
            model_.noise_valid = true;
            model_.noise_running = false;
            noise_phase_ = 0;
            acq_stop();
            ads::apply(ads_cfg(settings_)); // restaura o MUX
            usb_text("NOISE uVrms ch0=%.3f ch1=%.3f ch2=%.3f ch3=%.3f (G=%u/%u/%u/%u, OSR %u)",
                     static_cast<double>(model_.noise_uv[0]), static_cast<double>(model_.noise_uv[1]),
                     static_cast<double>(model_.noise_uv[2]), static_cast<double>(model_.noise_uv[3]),
                     settings_.gain[0], settings_.gain[1], settings_.gain[2], settings_.gain[3], settings_.osr);
            (void)noise_saved_mux_;
            (void)noise_restart_;
            update_acq(); // volta ao estado anterior (ao vivo/USB) se era o caso
        }

        if (free_pending_ && sd_mounted_ && !recording_ && now > 1500) {
            free_pending_ = false;
            if (wdg_on_) watchdog_disable();
            sd_refresh_free();
            if (wdg_on_) watchdog_enable(cfg::WATCHDOG_TIMEOUT_MS, true);
        }
        resetinfo::mark(resetinfo::PH_INPUTS);
        // 4) entradas
        for (ui::Key k = inputs::poll(now); k != ui::Key::None; k = inputs::poll(now)) {
            if (screen_off_) { // primeira tecla so acorda a tela
                screen_off_ = false;
                oled::set_power(true);
                last_render_ = 0;
                continue;
            }
            ui_.on_key(k);
        }

        resetinfo::mark(resetinfo::PH_FFT);
        // 5) espectro (FFT de 1024 pontos ~20 ms: no maximo 4x/s e so com a tela aberta)
        if (ui_.wants_spectrum() && now - last_spec_ >= 250) {
            if (g_spec.process()) last_spec_ = now;
        }

        // 6) tela, USB, indicadores
        resetinfo::mark(resetinfo::PH_DISPLAY);
        display_service(now);
        resetinfo::mark(resetinfo::PH_USB_OUT);
        usb::service();
        wifi_service(now);
        usb_periodic(now);
        board::buzzer_service();
        if (now - last_led >= 200) {
            last_led = now;
            led_service();
        }
    }
}

} // namespace pearl
