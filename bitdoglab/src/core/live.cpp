#include "live.hpp"

#include <cmath>
#include <cstring>

#include "protocol.hpp"

namespace pearl
{

// ===========================================================================
// LiveStats
// ===========================================================================
void LiveStats::configure(double fs_hz, double window_s)
{
    double n = fs_hz * window_s;
    window_n_ = n < 16 ? 16u : static_cast<uint32_t>(n);
    reset();
}

void LiveStats::reset()
{
    n_ = 0;
    for (int c = 0; c < 4; ++c) {
        sum_[c] = 0;
        sumsq_[c] = 0;
        min_[c] = INT32_MAX;
        max_[c] = INT32_MIN;
        clips_[c] = 0;
        clips_total_[c] = 0;
        peak_total_[c] = 0;
        level_[c] = ChannelLevel{};
        offset_[c] = 0;
    }
    updates_ = 0;
}

void LiveStats::add(const Block& b)
{
    for (std::size_t i = 0; i < b.n; ++i) {
        const uint8_t* s = b.data + i * cfg::SAMPLE_BYTES;
        for (int c = 0; c < 4; ++c) {
            int32_t x = int24_be(s + 3 * c);
            if (n_ == 0 && updates_ == 0) offset_[c] = x;
            // soma deslocada: evita cancelamento catastrofico com DC grande
            int64_t d = static_cast<int64_t>(x) - offset_[c];
            sum_[c] += d;
            sumsq_[c] += static_cast<uint64_t>(d * d);
            if (x < min_[c]) min_[c] = x;
            if (x > max_[c]) max_[c] = x;
            if (x >= CLIP_COUNTS || x <= -CLIP_COUNTS) ++clips_[c];
        }
        if (++n_ >= window_n_) publish();
    }
}

void LiveStats::publish()
{
    for (int c = 0; c < 4; ++c) {
        double n = static_cast<double>(n_);
        double m = static_cast<double>(sum_[c]) / n;
        double var = static_cast<double>(sumsq_[c]) / n - m * m;
        ChannelLevel& L = level_[c];
        L.mean = m + offset_[c];
        L.rms_ac = var > 0 ? std::sqrt(var) : 0.0;
        L.min = min_[c];
        L.max = max_[c];
        int32_t pk = max_[c] > -min_[c] ? max_[c] : -min_[c];
        L.peak_frac = static_cast<float>(pk) / static_cast<float>(FULL_SCALE_COUNTS);
        L.clips = clips_[c];
        clips_total_[c] += clips_[c];
        if (L.peak_frac > peak_total_[c]) peak_total_[c] = L.peak_frac;
        // proxima janela: desloca pela media atual
        offset_[c] = static_cast<int32_t>(L.mean);
        sum_[c] = 0;
        sumsq_[c] = 0;
        min_[c] = INT32_MAX;
        max_[c] = INT32_MIN;
        clips_[c] = 0;
    }
    n_ = 0;
    ++updates_;
}

// ===========================================================================
// Scope
// ===========================================================================
void Scope::configure(double fs_hz, uint16_t window_ms, int channel)
{
    ch_ = channel & 3;
    double spc = fs_hz * window_ms / 1000.0 / COLS;
    spc_ = spc < 1.0 ? 1u : static_cast<uint32_t>(spc + 0.5);
    window_s_ = fs_hz > 0 ? (static_cast<double>(spc_) * COLS / fs_hz) : 0;
    acc_n_ = 0;
    head_ = 0;
    filled_ = 0;
}

void Scope::add(const Block& b)
{
    for (std::size_t i = 0; i < b.n; ++i) {
        int32_t x = sample_at(b, i, static_cast<std::size_t>(ch_));
        if (acc_n_ == 0) {
            acc_min_ = acc_max_ = x;
        } else {
            if (x < acc_min_) acc_min_ = x;
            if (x > acc_max_) acc_max_ = x;
        }
        if (++acc_n_ >= spc_) {
            mins_[head_] = acc_min_;
            maxs_[head_] = acc_max_;
            head_ = (head_ + 1) % COLS;
            if (filled_ < COLS) ++filled_;
            acc_n_ = 0;
        }
    }
}

int Scope::snapshot(int32_t* mins, int32_t* maxs) const
{
    int start = (head_ - filled_ + COLS) % COLS;
    for (int k = 0; k < filled_; ++k) {
        int j = (start + k) % COLS;
        mins[k] = mins_[j];
        maxs[k] = maxs_[j];
    }
    return filled_;
}

// ===========================================================================
// Spectrum
// ===========================================================================
Spectrum::Spectrum()
{
    constexpr double PI = 3.14159265358979323846;
    window_sum_ = 0;
    for (int i = 0; i < N; ++i) {
        // Hann periodica (adequada para FFT)
        window_[i] = static_cast<float>(0.5 - 0.5 * std::cos(2.0 * PI * i / N));
        window_sum_ += window_[i];
    }
    for (int k = 0; k < N / 2; ++k) {
        cos_[k] = static_cast<float>(std::cos(2.0 * PI * k / N));
        sin_[k] = static_cast<float>(-std::sin(2.0 * PI * k / N));
    }
    int bits = 0;
    while ((1 << bits) < N) ++bits;
    for (int i = 0; i < N; ++i) {
        unsigned r = 0;
        for (int b = 0; b < bits; ++b)
            if (i & (1 << b)) r |= 1u << (bits - 1 - b);
        rev_[i] = static_cast<uint16_t>(r);
    }
    for (int k = 0; k < BINS; ++k) {
        pow_avg_[k] = 0;
        db_[k] = -200.0f;
    }
}

void Spectrum::configure(int channel, int averages, double fs_hz)
{
    ch_ = channel & 3;
    averages_ = averages < 1 ? 1 : averages;
    fs_ = fs_hz;
    fill_ = 0;
    full_ = false;
    frames_ = 0;
    avg_count_ = 0;
    for (int k = 0; k < BINS; ++k) {
        pow_avg_[k] = 0;
        db_[k] = -200.0f;
    }
}

void Spectrum::add(const Block& b, bool armed)
{
    if (!armed || full_) return;
    // so aceita amostras contiguas: um salto de indice reinicia o quadro
    if (fill_ > 0 && b.first_index != next_index_) fill_ = 0;
    for (std::size_t i = 0; i < b.n && fill_ < N; ++i)
        buf_[fill_++] = static_cast<float>(sample_at(b, i, static_cast<std::size_t>(ch_)));
    next_index_ = b.first_index + b.n;
    if (fill_ >= N) full_ = true;
}

void Spectrum::fft(float* re, float* im)
{
    for (int i = 0; i < N; ++i) {
        int j = rev_[i];
        if (j > i) {
            float t = re[i];
            re[i] = re[j];
            re[j] = t;
            t = im[i];
            im[i] = im[j];
            im[j] = t;
        }
    }
    for (int len = 2; len <= N; len <<= 1) {
        int half = len >> 1;
        int step = N / len;
        for (int i = 0; i < N; i += len) {
            for (int k = 0; k < half; ++k) {
                float wr = cos_[k * step], wi = sin_[k * step];
                int a = i + k, b = a + half;
                float xr = re[b] * wr - im[b] * wi;
                float xi = re[b] * wi + im[b] * wr;
                re[b] = re[a] - xr;
                im[b] = im[a] - xi;
                re[a] += xr;
                im[a] += xi;
            }
        }
    }
}

bool Spectrum::process()
{
    if (!full_) return false;
    float mean = 0;
    for (int i = 0; i < N; ++i) mean += buf_[i];
    mean /= N;
    for (int i = 0; i < N; ++i) {
        re_[i] = (buf_[i] - mean) * window_[i];
        im_[i] = 0;
    }
    fill_ = 0;
    full_ = false;
    fft(re_, im_);

    // Amplitude de pico de uma senoide: A = 2|X|/sum(w). 0 dBFS = senoide de 2^23.
    const float scale = 2.0f / (window_sum_ * static_cast<float>(FULL_SCALE_COUNTS));
    if (avg_count_ < averages_) ++avg_count_;
    const float alpha = 1.0f / static_cast<float>(avg_count_);
    for (int k = 0; k < BINS; ++k) {
        float a = std::sqrt(re_[k] * re_[k] + im_[k] * im_[k]) * scale;
        if (k == 0) a *= 0.5f;
        float p = a * a;
        pow_avg_[k] += alpha * (p - pow_avg_[k]);
        db_[k] = pow_avg_[k] > 1e-20f ? 10.0f * std::log10(pow_avg_[k]) : -200.0f;
    }
    ++frames_;
    return true;
}

} // namespace pearl
