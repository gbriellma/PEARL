#pragma once
/**
 * @file simgen.hpp
 * @brief Gerador de sinais SINTETICOS com conteudo conhecido, para validar a
 *        cadeia inteira (tela, FFT, SD, conversor Python) sem o ADC.
 *        Os dados simulados sao marcados (flag DATA bit1, META source=SIM,
 *        prefixo no resumo) para nunca serem confundidos com medicao.
 *
 *  CH0: 1000 Hz a 20 % FS + 60 Hz a 5 % FS + ruido uniforme +-0,2 % FS
 *  CH1: 250 Hz a 50 % FS
 *  CH2: ruido branco uniforme +-1 % FS
 *  CH3: impulso de +80 % FS a cada 0,5 s + ruido uniforme +-0,05 % FS
 *
 * Inteiro puro no caminho por amostra (core1, Cortex-M0+ sem FPU).
 */
#include <cstdint>

namespace pearl
{

class SimGen
{
public:
    static constexpr int TABLE_BITS = 10;
    /// Prepara a tabela de seno (usa ponto flutuante; chamar no core0).
    static void init_table();
    void configure(double fs_hz);
    /// Gera 1 amostra (4 canais) em int24 big-endian (12 bytes).
    void next(uint8_t* out12);

private:
    uint32_t ph_[3] = {};
    uint32_t inc_[3] = {};
    uint32_t rng_ = 0x12345678u;
    uint32_t imp_period_ = 3906;
    uint32_t imp_count_ = 0;
    uint32_t rnd() { rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5; return rng_; }
};

} // namespace pearl
