#pragma once
/**
 * @file live.hpp
 * @brief Analise ao vivo PARA VISUALIZACAO (nao substitui a analise offline):
 *  - LiveStats: media, RMS AC, pico e saturacao por canal em janelas de 0,5 s
 *  - Scope:     envoltoria min/max por coluna (128 colunas, modo "rolagem")
 *  - Spectrum:  FFT de 1024 pontos com janela de Hann, media de potencia, dBFS
 */
#include <cstddef>
#include <cstdint>

#include "block.hpp"

namespace pearl
{

struct ChannelLevel
{
    double mean = 0;      ///< media [contagens]
    double rms_ac = 0;    ///< desvio padrao [contagens]
    int32_t min = 0, max = 0;
    float peak_frac = 0;  ///< max(|min|,|max|) / 2^23
    uint32_t clips = 0;   ///< amostras saturadas na janela
};

class LiveStats
{
public:
    void configure(double fs_hz, double window_s = 0.5);
    void reset();
    void add(const Block& b);

    const ChannelLevel& level(int ch) const { return level_[ch]; }
    uint32_t updates() const { return updates_; }
    uint64_t session_clips(int ch) const { return clips_total_[ch]; }
    float session_peak(int ch) const { return peak_total_[ch]; }

private:
    void publish();
    uint32_t window_n_ = 3906;
    uint32_t n_ = 0;
    int32_t offset_[4] = {};
    int64_t sum_[4] = {};
    uint64_t sumsq_[4] = {};
    int32_t min_[4] = {}, max_[4] = {};
    uint32_t clips_[4] = {};
    ChannelLevel level_[4];
    uint32_t updates_ = 0;
    uint64_t clips_total_[4] = {};
    float peak_total_[4] = {};
};

class Scope
{
public:
    static constexpr int COLS = 128;
    void configure(double fs_hz, uint16_t window_ms, int channel);
    void add(const Block& b);
    /// Copia as colunas da mais antiga para a mais nova. Retorna colunas validas.
    int snapshot(int32_t* mins, int32_t* maxs) const;
    int channel() const { return ch_; }
    /// Janela efetiva na tela [s] (pode ser maior que a pedida em fs baixo).
    double window_s() const { return window_s_; }

private:
    int ch_ = 0;
    uint32_t spc_ = 1; ///< amostras por coluna
    uint32_t acc_n_ = 0;
    int32_t acc_min_ = 0, acc_max_ = 0;
    int32_t mins_[COLS] = {}, maxs_[COLS] = {};
    int head_ = 0, filled_ = 0;
    double window_s_ = 0;
};

class Spectrum
{
public:
    static constexpr int N = 1024;
    static constexpr int BINS = N / 2;

    Spectrum();
    void configure(int channel, int averages, double fs_hz);
    /// Acumula amostras; so captura quando `armed` (economiza CPU fora da tela).
    void add(const Block& b, bool armed);
    /// Se ha um quadro completo, calcula FFT e atualiza a media. true = atualizou.
    bool process();
    /// Espectro medio em dBFS (bin k = k*fs/N). Valido se frames() > 0.
    const float* dbfs() const { return db_; }
    int frames() const { return frames_; }
    int channel() const { return ch_; }
    double fs() const { return fs_; }
    double bin_hz() const { return fs_ / N; }

private:
    void fft(float* re, float* im);
    int ch_ = 0;
    int averages_ = 4;
    double fs_ = 7812.5;
    float buf_[N];
    int fill_ = 0;
    bool full_ = false;
    uint32_t next_index_ = 0;
    float window_[N];
    float window_sum_ = 0;
    float cos_[N / 2], sin_[N / 2];
    uint16_t rev_[N];
    float re_[N], im_[N];
    float pow_avg_[BINS];
    float db_[BINS];
    int frames_ = 0;
    int avg_count_ = 0;
};

} // namespace pearl
