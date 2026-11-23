#pragma once
/**
 * @file controller.hpp
 * @brief Orquestra o sistema no core0: ADC, aquisicao (core1), gravacao no SD,
 *        USB, tela e entradas. Implementa ui::Host (a UI so le o Model e pede
 *        comandos; quem mexe no hardware e o controlador).
 */
#include <cstddef>
#include <cstdint>

#include "ff.h"
#include "gfx.hpp"
#include "live.hpp"
#include "recorder.hpp"
#include "settings.hpp"
#include "ui.hpp"

namespace pearl
{

class Controller final : public ui::Host
{
public:
    void boot();
    [[noreturn]] void run();

    // ui::Host
    ui::Model& model() override { return model_; }
    Settings& settings() override { return settings_; }
    void command(ui::Cmd c) override;
    void toast(const char* msg) override;

private:
    // aquisicao
    bool adc_init();
    double fs() const;
    void update_acq();
    bool acq_start();
    void acq_stop();
    void configure_views();
    void process_block(const Block& b);

    // gravacao
    void rec_start();
    void rec_stop(const char* reason);
    void make_summary(char* out, std::size_t cap, const char* reason);

    // SD
    bool sd_mount(bool boot = false);
    bool sd_mount_inner(bool hw_first);
    void sd_refresh_free();
    void sd_list();
    void sd_bench();
    void load_labels();
    void save_settings();
    bool load_settings();

    // diagnostico
    void noise_start();
    void noise_service(const Block& b);

    // aplicacao de configuracoes
    void apply_acq();
    void apply_system();

    // USB e UDP (as respostas/textos vao para os dois enlaces)
    void link_send(const uint8_t* p, std::size_t n, bool usb_ok, bool udp_ok);
    void udp_send_block(const Block& b);
    bool udp_streaming() const;
    void wifi_apply();
    void wifi_service(uint32_t now);
    void usb_text(const char* fmt, ...);
    void usb_config();
    void usb_command(char* line);
    void usb_periodic(uint32_t now);

    // tela
    void fill_model(uint32_t now);
    void display_service(uint32_t now);
    void led_service();

    Settings settings_{};
    LabelList labels_{};
    ui::Model model_{};
    ui::Ui ui_{};
    Gfx gfx_{};

    FATFS fs_{};
    bool sd_mounted_ = false;
    bool adc_ok_ = false;
    char adc_log_[64] = {};
    char adc_diag_[200] = {};

    bool live_ui_ = false;      ///< usuario ligou o "ao vivo" na tela
    bool usb_stream_ = false;   ///< PC pediu START
    bool recording_ = false;
    bool acq_on_ = false;
    bool sd_error_ = false;
    bool wdg_on_ = false;
    bool free_pending_ = false; ///< espaco livre ainda nao calculado (adiado no boot)
    bool udp_paused_ = false;   ///< STOP recebido: UDP para de transmitir ate START
    bool wifi_was_up_ = false;
    uint32_t last_udp_cfg_ = 0;

    // gravacao
    uint64_t rec_t0_us_ = 0;
    uint64_t rec_target_samples_ = 0;
    uint64_t rec_last_bytes_ = 0;
    uint32_t rec_rate_t_ = 0;
    float rec_kBs_ = 0;
    uint32_t rec_lost0_ = 0;

    // ruido
    int noise_phase_ = 0; ///< 0 ocioso, 1 assentando, 2 medindo
    uint32_t noise_t0_ = 0;
    uint8_t noise_saved_mux_ = 0;
    bool noise_restart_ = false;
    double noise_sum_[4] = {}, noise_sq_[4] = {};
    uint32_t noise_n_ = 0;
    int32_t noise_off_[4] = {};

    // acoes adiadas (nao podem rodar enquanto um bloco do anel esta em uso)
    const char* rec_stop_reason_ = nullptr;
    bool noise_done_ = false;

    // tela
    uint32_t last_render_ = 0;
    uint32_t last_stat_ = 0;
    uint32_t last_spec_ = 0;
    bool screen_off_ = false;
};

} // namespace pearl
