#include "simgen.hpp"

#include <cmath>

#include "block.hpp"

namespace pearl
{

namespace
{
int16_t g_sin[1 << SimGen::TABLE_BITS];

// amplitude (contagens) aplicada a um valor Q15 sem multiplicacao de 64 bits:
// (A>>8) * s(Q15) >> 7  ->  A * s / 2^15 (erro < 2^-8 relativo)
inline int32_t amp_q15(int32_t a, int32_t s) { return ((a >> 8) * s) >> 7; }

constexpr int32_t FS = FULL_SCALE_COUNTS;
constexpr int32_t A0_1K = FS / 5;          // 20 %
constexpr int32_t A0_60 = FS / 20;         // 5 %
constexpr int32_t N0 = FS / 500;           // 0,2 %
constexpr int32_t A1 = FS / 2;             // 50 %
constexpr int32_t N2 = FS / 100;           // 1 %
constexpr int32_t IMP = (FS / 5) * 4;      // 80 %
constexpr int32_t N3 = FS / 2000;          // 0,05 %
} // namespace

void SimGen::init_table()
{
    constexpr double PI = 3.14159265358979323846;
    const int n = 1 << TABLE_BITS;
    for (int i = 0; i < n; ++i) g_sin[i] = static_cast<int16_t>(std::lround(32767.0 * std::sin(2.0 * PI * i / n)));
}

void SimGen::configure(double fs_hz)
{
    const double f[3] = {1000.0, 60.0, 250.0};
    for (int i = 0; i < 3; ++i) {
        double inc = f[i] / fs_hz * 4294967296.0;
        inc_[i] = inc >= 4294967295.0 ? 0u : static_cast<uint32_t>(inc + 0.5);
        ph_[i] = 0;
    }
    imp_period_ = static_cast<uint32_t>(fs_hz * 0.5 + 0.5);
    if (imp_period_ == 0) imp_period_ = 1;
    imp_count_ = 0;
    rng_ = 0x12345678u;
}

void SimGen::next(uint8_t* out)
{
    constexpr int SHIFT = 32 - TABLE_BITS;
    int32_t s1k = g_sin[ph_[0] >> SHIFT];
    int32_t s60 = g_sin[ph_[1] >> SHIFT];
    int32_t s250 = g_sin[ph_[2] >> SHIFT];
    for (int i = 0; i < 3; ++i) ph_[i] += inc_[i];

    auto noise = [this](int32_t a) {
        int32_t u = static_cast<int32_t>(rnd() >> 16) - 32768; // uniforme Q15 em [-1, 1)
        return amp_q15(a, u);
    };

    int32_t c0 = amp_q15(A0_1K, s1k) + amp_q15(A0_60, s60) + noise(N0);
    int32_t c1 = amp_q15(A1, s250);
    int32_t c2 = noise(N2);
    int32_t c3 = noise(N3);
    if (imp_count_ == 0) c3 += IMP;
    if (++imp_count_ >= imp_period_) imp_count_ = 0;

    put_int24_be(out + 0, c0);
    put_int24_be(out + 3, c1);
    put_int24_be(out + 6, c2);
    put_int24_be(out + 9, c3);
}

} // namespace pearl
