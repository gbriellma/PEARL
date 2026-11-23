#pragma once
/**
 * @file pearl_tinyml.hpp
 * @brief Detector de vazamento embarcado (P.E.A.R.L.) - caracteristicas + regressao logistica.
 *
 * Reproduz analise/etapa2_modelo/features.py (somente as grandezas usadas pelo modelo):
 *   janela de decisao = 8 quadros de 1024 amostras (1,049 s); usa os quadros 0,2,4,6.
 *   Por quadro e canal: volts, remove a media, Hann periodica, FFT 1024, |X|^2.
 *   E_c  = soma de |X|^2 nos bins 250-1260 Hz (media nos quadros usados) + EPS
 *   caract = { log10(E1/E0), log10(E2/E1), log10(E3/E2) }
 *   nivel_ch0 = log10(soma de |X|^2 no CH0, 15-3900 Hz) -> bomba ligada se > LIMIAR_BOMBA_LIGADA
 *   prob = 1 / (1 + exp(-(b + sum w_i (x_i - media_i)/desvio_i)))
 *
 * Custo: os 4 canais reais viram 2 FFTs complexas por quadro (canais em pares, separacao por
 * simetria hermitiana) -> 8 FFTs de 1024 por janela de 1,049 s, no maximo 1 FFT por chamada de push().
 * RAM ~ 34 kB (estatica no objeto). Supoe ganho 32, OSR 512 (fs 7812,5 Hz) e dcblock desligado, como no treino.
 * Nao usa alocacao dinamica. Cortex-M0+ (RP2040) sem FPU: float por software.
 */
#include <cmath>
#include <cstdint>
#include "pearl_modelo_gerado.h"

namespace pearl::tinyml
{
namespace g = gerado;

struct Resultado
{
    bool bomba_ligada = false;
    bool aquecendo = true;        ///< < ~60 s desde que a bomba ligou: nao confiar
    float caract[g::N_CARACT] = {};
    float nivel_ch0 = 0;
    float prob = 0;               ///< probabilidade instantanea de vazamento (janela atual)
    bool vazamento_inst = false;  ///< prob > LIMIAR_PROB
    bool vazamento = false;       ///< decisao final: maioria das ultimas SUAVIZACAO janelas, fora do aquecimento
};

class Detector
{
public:
    Detector() { init_tabelas(); reset(); }

    void reset()
    {
        n_ = 0; quadro_ = 0; nq_ = 0; pendente_ = false;
        for (int c = 0; c < 4; ++c) e_[c] = 0;
        tot0_ = 0; janelas_ligada_ = 0; hist_n_ = 0; hist_i_ = 0;
        for (int i = 0; i < g::SUAVIZACAO; ++i) hist_[i] = 0;
    }

    /// Descarta a janela em andamento (use quando o bloco vier com FLAG_GAP: amostras perdidas).
    /// Mantem o historico de suavizacao e a contagem de aquecimento.
    void descontinuidade()
    {
        n_ = 0; quadro_ = 0; nq_ = 0; pendente_ = false; tot0_ = 0;
        for (int c = 0; c < 4; ++c) e_[c] = 0;
    }

    /// Empurra uma amostra (4 canais, contagens do ADS131M04 ja com sinal). true = janela fechou e r foi preenchido.
    bool push(const int32_t s[4], Resultado& r)
    {
        if (pendente_) { par(2, 3); ++nq_; pendente_ = false; }   // 2a metade do quadro anterior, diluida
        if (quadro_ % g::PASSO_QUADRO == 0)
            for (int c = 0; c < 4; ++c) buf_[c][n_] = s[c];
        if (++n_ < g::NFFT) return false;
        n_ = 0;
        if (quadro_ % g::PASSO_QUADRO == 0) processa_quadro();
        if (++quadro_ < g::QUADROS_POR_JANELA) return false;
        if (pendente_) { par(2, 3); ++nq_; pendente_ = false; }   // (so ocorre se PASSO_QUADRO == 1)
        fecha_janela(r);
        quadro_ = 0; nq_ = 0; tot0_ = 0;
        for (int c = 0; c < 4; ++c) e_[c] = 0;
        return true;
    }

    /// Processa uma janela completa (8192 x 4, intercalado) a partir do estado zerado (reseta a suavizacao).
    /// Usado nos testes de equivalencia com o Python.
    void janela_isolada(const int32_t* amostras, Resultado& r)
    {
        reset();
        for (int i = 0; i < g::NFFT * g::QUADROS_POR_JANELA; ++i) push(&amostras[4 * i], r);
    }

private:
    int32_t buf_[4][g::NFFT];
    float re_[g::NFFT], im_[g::NFFT];
    float jan_[g::NFFT], cos_[g::NFFT / 2], sin_[g::NFFT / 2];
    uint16_t rev_[g::NFFT];
    double e_[4], tot0_;          // acumuladores em double: 8 somas por janela, custo desprezivel
    int n_, quadro_, nq_;
    bool pendente_ = false;
    int janelas_ligada_;
    uint8_t hist_[g::SUAVIZACAO]; int hist_n_, hist_i_;

    void init_tabelas()
    {
        const double PI = 3.14159265358979323846;
        for (int i = 0; i < g::NFFT; ++i) jan_[i] = static_cast<float>(0.5 - 0.5 * std::cos(2.0 * PI * i / g::NFFT));
        for (int k = 0; k < g::NFFT / 2; ++k)
        {
            cos_[k] = static_cast<float>(std::cos(2.0 * PI * k / g::NFFT));
            sin_[k] = static_cast<float>(-std::sin(2.0 * PI * k / g::NFFT));
        }
        int bits = 0;
        while ((1 << bits) < g::NFFT) ++bits;
        for (int i = 0; i < g::NFFT; ++i)
        {
            int r = 0;
            for (int b = 0; b < bits; ++b) r |= ((i >> b) & 1) << (bits - 1 - b);
            rev_[i] = static_cast<uint16_t>(r);
        }
    }

    void fft()
    {
        for (int i = 0; i < g::NFFT; ++i)
        {
            int j = rev_[i];
            if (j > i) { float t = re_[i]; re_[i] = re_[j]; re_[j] = t; t = im_[i]; im_[i] = im_[j]; im_[j] = t; }
        }
        for (int len = 2; len <= g::NFFT; len <<= 1)
        {
            int half = len >> 1, step = g::NFFT / len;
            for (int i = 0; i < g::NFFT; i += len)
                for (int k = 0; k < half; ++k)
                {
                    float wr = cos_[k * step], wi = sin_[k * step];
                    int a = i + k, b = a + half;
                    float xr = re_[b] * wr - im_[b] * wi, xi = re_[b] * wi + im_[b] * wr;
                    re_[b] = re_[a] - xr; im_[b] = im_[a] - xi;
                    re_[a] += xr; im_[a] += xi;
                }
        }
    }

    /// FFT de dois canais reais (ca -> parte real, cb -> parte imaginaria) e acumula as energias.
    void par(int ca, int cb)
    {
        double ma = 0, mb = 0;
        for (int i = 0; i < g::NFFT; ++i) { ma += buf_[ca][i]; mb += buf_[cb][i]; }
        ma /= g::NFFT; mb /= g::NFFT;
        for (int i = 0; i < g::NFFT; ++i)
        {
            re_[i] = static_cast<float>((buf_[ca][i] - ma) * g::LSB_V) * jan_[i];
            im_[i] = static_cast<float>((buf_[cb][i] - mb) * g::LSB_V) * jan_[i];
        }
        fft();
        const int k0 = g::BIN_TOT_INI < g::BIN_ESP_INI ? g::BIN_TOT_INI : g::BIN_ESP_INI;
        const int k1 = g::BIN_TOT_FIM > g::BIN_ESP_FIM ? g::BIN_TOT_FIM : g::BIN_ESP_FIM;
        double ea = 0, eb = 0, ta = 0;
        for (int k = k0; k <= k1; ++k)
        {
            int m = (g::NFFT - k) & (g::NFFT - 1);
            float sr = re_[k] + re_[m], si = im_[k] - im_[m];   // 2*A[k]
            float dr = re_[k] - re_[m], di = im_[k] + im_[m];   // 2j*B[k]
            float pa = 0.25f * (sr * sr + si * si), pb = 0.25f * (dr * dr + di * di);
            if (k >= g::BIN_ESP_INI && k <= g::BIN_ESP_FIM) { ea += pa; eb += pb; }
            if (k >= g::BIN_TOT_INI && k <= g::BIN_TOT_FIM) ta += pa;
        }
        e_[ca] += ea; e_[cb] += eb;
        if (ca == 0) tot0_ += ta;
    }

    /// CH0/CH1 agora; CH2/CH3 na proxima chamada de push (o quadro seguinte nao e armazenado,
    /// entao buf_ continua intacto) -> cada chamada bloqueia no maximo uma FFT de 1024.
    void processa_quadro()
    {
        par(0, 1);
        pendente_ = true;
    }

    void fecha_janela(Resultado& r)
    {
        double e[4];
        for (int c = 0; c < 4; ++c) e[c] = e_[c] / nq_ + g::EPS;
        r.caract[0] = static_cast<float>(std::log10(e[1] / e[0]));
        r.caract[1] = static_cast<float>(std::log10(e[2] / e[1]));
        r.caract[2] = static_cast<float>(std::log10(e[3] / e[2]));
        r.nivel_ch0 = static_cast<float>(std::log10(tot0_ / nq_ + g::EPS));
        float z = g::INTERCEPTO;
        for (int i = 0; i < g::N_CARACT; ++i) z += g::PESO[i] * (r.caract[i] - g::MEDIA[i]) / g::DESVIO[i];
        r.prob = 1.0f / (1.0f + std::exp(-z));
        r.vazamento_inst = r.prob > g::LIMIAR_PROB;
        r.bomba_ligada = r.nivel_ch0 > g::LIMIAR_BOMBA_LIGADA;
        if (!r.bomba_ligada) { janelas_ligada_ = 0; hist_n_ = 0; }
        else if (janelas_ligada_ < g::AQUECIMENTO_JANELAS) ++janelas_ligada_;
        r.aquecendo = r.bomba_ligada && janelas_ligada_ < g::AQUECIMENTO_JANELAS;
        if (r.bomba_ligada && !r.aquecendo)
        {
            hist_[hist_i_] = r.vazamento_inst ? 1 : 0;
            hist_i_ = (hist_i_ + 1) % g::SUAVIZACAO;
            if (hist_n_ < g::SUAVIZACAO) ++hist_n_;
        }
        int soma = 0;
        for (int i = 0; i < hist_n_; ++i) soma += hist_[i];
        r.vazamento = r.bomba_ligada && !r.aquecendo && hist_n_ == g::SUAVIZACAO && 2 * soma > g::SUAVIZACAO;
    }
};

} // namespace pearl::tinyml
