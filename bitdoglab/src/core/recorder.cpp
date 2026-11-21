#include "recorder.hpp"

#include <cstdio>
#include <cstring>

#include "protocol.hpp"

namespace pearl
{

namespace
{
const char* fw_version() { return cfg::FW_VERSION; }

bool is_digit(char c) { return c >= '0' && c <= '9'; }
} // namespace

const char* fresult_str(FRESULT r)
{
    switch (r) {
    case FR_OK: return "ok";
    case FR_DISK_ERR: return "erro de disco";
    case FR_INT_ERR: return "erro interno";
    case FR_NOT_READY: return "cartao nao pronto";
    case FR_NO_FILE: return "arquivo inexistente";
    case FR_NO_PATH: return "pasta inexistente";
    case FR_INVALID_NAME: return "nome invalido";
    case FR_DENIED: return "cartao cheio/negado";
    case FR_EXIST: return "ja existe";
    case FR_WRITE_PROTECTED: return "protegido";
    case FR_NOT_ENABLED: return "nao montado";
    case FR_NO_FILESYSTEM: return "sem FAT/exFAT";
    case FR_TIMEOUT: return "timeout";
    default: return "erro FatFs";
    }
}

int fs_read_text(const char* path, char* buf, std::size_t cap)
{
    FIL f;
    if (f_open(&f, path, FA_READ) != FR_OK) return -1;
    UINT br = 0;
    FRESULT r = f_read(&f, buf, static_cast<UINT>(cap - 1), &br);
    f_close(&f);
    if (r != FR_OK) return -1;
    buf[br] = '\0';
    return static_cast<int>(br);
}

FRESULT fs_write_text(const char* path, const char* text)
{
    FIL f;
    FRESULT r = f_open(&f, path, FA_WRITE | FA_CREATE_ALWAYS);
    if (r != FR_OK) return r;
    UINT bw = 0;
    UINT n = static_cast<UINT>(std::strlen(text));
    r = f_write(&f, text, n, &bw);
    if (r == FR_OK && bw != n) r = FR_DENIED;
    FRESULT r2 = f_close(&f);
    return r != FR_OK ? r : r2;
}

uint32_t Recorder::next_session(const char* dir)
{
    DIR d;
    FILINFO fi;
    uint32_t maxn = 0;
    if (f_opendir(&d, dir) != FR_OK) return 1;
    for (;;) {
        if (f_readdir(&d, &fi) != FR_OK || fi.fname[0] == '\0') break;
        const char* n = fi.fname;
        if ((n[0] == 'S' || n[0] == 's') && is_digit(n[1]) && is_digit(n[2]) && is_digit(n[3]) && is_digit(n[4])) {
            uint32_t v = static_cast<uint32_t>((n[1] - '0') * 1000 + (n[2] - '0') * 100 + (n[3] - '0') * 10 + (n[4] - '0'));
            if (v > maxn) maxn = v;
        }
    }
    f_closedir(&d);
    return maxn + 1 > 9999 ? 9999 : maxn + 1;
}

uint64_t Recorder::split_samples() const
{
    if (!meta_.split_min) return 0;
    double fs = sample_rate_hz(meta_.clkin_hz, meta_.osr);
    return static_cast<uint64_t>(fs * 60.0 * meta_.split_min);
}

FRESULT Recorder::start(const RecMeta& meta)
{
    if (active_) return FR_DENIED;
    meta_ = meta;
    err_ = FR_OK;
    part_ = 0;
    samples_total_ = samples_part_ = bytes_total_ = 0;
    have_index_ = false;
    max_write_us_ = last_write_us_ = writes_ = 0;
    stage_n_ = 0;

    FRESULT r = f_mkdir(cfg::SD_DIR);
    if (r != FR_OK && r != FR_EXIST) return err_ = r;

    std::snprintf(base_, sizeof(base_), "S%04lu_E%03u_%s_P%02u", static_cast<unsigned long>(meta_.session),
                  meta_.trial, meta_.label, meta_.position);
    r = open_part();
    if (r != FR_OK) return err_ = r;
    active_ = true;
    return FR_OK;
}

FRESULT Recorder::open_part()
{
    ++part_;
    std::snprintf(name_, sizeof(name_), "%s_%03lu.bin", base_, static_cast<unsigned long>(part_));
    std::snprintf(path_, sizeof(path_), "%s/%s", cfg::SD_DIR, name_);
    FRESULT r = f_open(&fil_, path_, FA_WRITE | FA_CREATE_NEW);
    if (r != FR_OK) return r;
    open_ = true;
    samples_part_ = 0;
    stage_n_ = 0;
    last_sync_us_ = now_();
    part_first_index_ = have_index_ ? next_index_ : 0;
    return write_header();
}

FRESULT Recorder::write_header()
{
    uint8_t pkt[proto::text_packet_max()];
    proto::ConfigInfo ci{};
    ci.clkin_hz = meta_.clkin_hz;
    ci.osr = meta_.osr;
    for (int i = 0; i < 4; ++i) ci.gain[i] = meta_.gain[i];
    ci.mux = meta_.mux;
    ci.dcblock = meta_.dcblock;
    ci.pwr = meta_.pwr;
    ci.block_samples = static_cast<uint16_t>(cfg::BLOCK_SAMPLES);
    FRESULT r = append(pkt, proto::build_config(pkt, ci));
    if (r != FR_OK) return r;

    char t[proto::TEXT_MAX + 1];
    std::snprintf(t, sizeof(t),
                  "META v=1 fw=%s session=%lu part=%lu label=%s trial=%u pos=%u source=%s start=%s uid=%s",
                  fw_version(), static_cast<unsigned long>(meta_.session), static_cast<unsigned long>(part_),
                  meta_.label, meta_.trial, meta_.position, meta_.source == Source::Sim ? "SIM" : "ADC",
                  meta_.start_time, meta_.uid);
    r = append(pkt, proto::build_text(pkt, t));
    if (r != FR_OK) return r;
    double fs = sample_rate_hz(meta_.clkin_hz, meta_.osr);
    char chs[12];
    std::snprintf(t, sizeof(t),
                  "META clkin=%lu osr=%u fs=%.4f gain=%u,%u,%u,%u dcblock=%u mux=%s pwr=%u block=%u split_min=%u "
                  "dur_s=%lu part_first_index=%lu board=BitDogLab adc=ADS131M04 canais=%s",
                  static_cast<unsigned long>(meta_.clkin_hz), meta_.osr, fs, meta_.gain[0], meta_.gain[1],
                  meta_.gain[2], meta_.gain[3], meta_.dcblock, meta_.mux ? "SHORT" : "NORMAL", meta_.pwr,
                  static_cast<unsigned>(cfg::BLOCK_SAMPLES), meta_.split_min,
                  static_cast<unsigned long>(meta_.duration_s), static_cast<unsigned long>(part_first_index_),
                  ch_list(meta_.ch_mask, chs, sizeof(chs)));
    return append(pkt, proto::build_text(pkt, t));
}

FRESULT Recorder::append(const uint8_t* p, std::size_t n)
{
    if (stage_n_ + n > sizeof(stage_)) {
        FRESULT r = flush_staging(true);
        if (r != FR_OK) return r;
    }
    std::memcpy(stage_ + stage_n_, p, n);
    stage_n_ += n;
    if (stage_n_ >= cfg::SD_STAGING_BYTES) return flush_staging(false);
    return FR_OK;
}

FRESULT Recorder::flush_staging(bool all)
{
    std::size_t n = all ? stage_n_ : (stage_n_ / cfg::SD_STAGING_BYTES) * cfg::SD_STAGING_BYTES;
    if (!n || !open_) return FR_OK;
    uint64_t t0 = now_();
    UINT bw = 0;
    FRESULT r = f_write(&fil_, stage_, static_cast<UINT>(n), &bw);
    uint64_t dt = now_() - t0;
    last_write_us_ = static_cast<uint32_t>(dt);
    if (last_write_us_ > max_write_us_) max_write_us_ = last_write_us_;
    ++writes_;
    if (r == FR_OK && bw != n) r = FR_DENIED; // cartao cheio
    if (r != FR_OK) return r;
    bytes_total_ += n;
    std::memmove(stage_, stage_ + n, stage_n_ - n);
    stage_n_ -= n;
    return FR_OK;
}

FRESULT Recorder::write_block(const Block& b)
{
    if (!active_) return FR_NOT_ENABLED;
    if (err_ != FR_OK) return err_;
    uint64_t lim = split_samples();
    if (lim && samples_part_ >= lim) {
        FRESULT r = close_part(false, nullptr);
        if (r == FR_OK) r = open_part();
        if (r != FR_OK) return err_ = r;
    }
    // constroi o pacote direto no staging (sem copia extra)
    std::size_t need = proto::data_packet_size(b.n);
    if (stage_n_ + need > sizeof(stage_)) {
        FRESULT r = flush_staging(true);
        if (r != FR_OK) return err_ = r;
    }
    stage_n_ += proto::build_data(stage_ + stage_n_, b.first_index, b.n, b.flags, b.data);
    if (stage_n_ >= cfg::SD_STAGING_BYTES) {
        FRESULT r = flush_staging(false);
        if (r != FR_OK) return err_ = r;
    }
    samples_total_ += b.n;
    samples_part_ += b.n;
    next_index_ = b.first_index + b.n;
    have_index_ = true;
    return FR_OK;
}

FRESULT Recorder::service()
{
    if (!active_ || !open_ || err_ != FR_OK) return err_;
    uint64_t t = now_();
    if (t - last_sync_us_ >= static_cast<uint64_t>(cfg::SD_SYNC_INTERVAL_MS) * 1000u) {
        last_sync_us_ = t;
        FRESULT r = f_sync(&fil_);
        uint32_t dt = static_cast<uint32_t>(now_() - t);
        if (dt > max_write_us_) max_write_us_ = dt;
        if (r != FR_OK) return err_ = r;
    }
    return FR_OK;
}

FRESULT Recorder::close_part(bool last, const char* summary)
{
    if (!open_) return FR_OK;
    char t[proto::TEXT_MAX + 1];
    uint8_t pkt[proto::text_packet_max()];
    std::snprintf(t, sizeof(t), "END part=%lu samples_part=%llu next_index=%lu last=%d",
                  static_cast<unsigned long>(part_), static_cast<unsigned long long>(samples_part_),
                  static_cast<unsigned long>(next_index_), last ? 1 : 0);
    FRESULT r = append(pkt, proto::build_text(pkt, t));
    if (last && summary && r == FR_OK) {
        // resumo em pacotes TEXT de uma linha cada
        const char* p = summary;
        while (*p && r == FR_OK) {
            std::size_t n = 0;
            while (p[n] && p[n] != '\n') ++n;
            std::size_t m = n < proto::TEXT_MAX - 4 ? n : proto::TEXT_MAX - 4;
            if (m) {
                std::memcpy(t, "SUM ", 4);
                std::memcpy(t + 4, p, m);
                t[4 + m] = '\0';
                r = append(pkt, proto::build_text(pkt, t));
            }
            p += n;
            if (*p == '\n') ++p;
        }
    }
    FRESULT r2 = flush_staging(true);
    FRESULT r3 = f_close(&fil_);
    open_ = false;
    if (r != FR_OK) return r;
    if (r2 != FR_OK) return r2;
    return r3;
}

FRESULT Recorder::stop(const char* summary)
{
    if (!active_) return FR_OK;
    FRESULT r = close_part(true, summary);
    active_ = false;
    // resumo legivel (.txt)
    char path[96];
    std::snprintf(path, sizeof(path), "%s/%s.txt", cfg::SD_DIR, base_);
    FIL f;
    FRESULT r2 = f_open(&f, path, FA_WRITE | FA_CREATE_ALWAYS);
    if (r2 == FR_OK) {
        char head[512];
        char chs[12];
        double fs = sample_rate_hz(meta_.clkin_hz, meta_.osr);
        int n = std::snprintf(
            head, sizeof(head),
            "P.E.A.R.L. - resumo da sessao\n"
            "firmware=%s\nsessao=%lu\nrotulo=%s\nensaio=%u\nposicao=%u\nfonte=%s\ninicio=%s\n"
            "clkin_Hz=%lu\nosr=%u\nfs_Hz=%.4f\nganhos=%u,%u,%u,%u\ncanais_ativos=%s\ndcblock=%u\nmux=%s\n"
            "partes=%lu\namostras=%llu\nduracao_s=%.3f\nbytes=%llu\nescrita_sd_max_us=%lu\nerro_sd=%s\n",
            fw_version(), static_cast<unsigned long>(meta_.session), meta_.label, meta_.trial, meta_.position,
            meta_.source == Source::Sim ? "SIMULADO (nao e sinal fisico)" : "ADC", meta_.start_time,
            static_cast<unsigned long>(meta_.clkin_hz), meta_.osr, fs, meta_.gain[0], meta_.gain[1], meta_.gain[2],
            meta_.gain[3], ch_list(meta_.ch_mask, chs, sizeof(chs)), meta_.dcblock, meta_.mux ? "SHORT" : "NORMAL",
            static_cast<unsigned long>(part_),
            static_cast<unsigned long long>(samples_total_), fs > 0 ? samples_total_ / fs : 0.0,
            static_cast<unsigned long long>(bytes_total_), static_cast<unsigned long>(max_write_us_),
            fresult_str(r != FR_OK ? r : err_));
        UINT bw = 0;
        if (n > 0) r2 = f_write(&f, head, static_cast<UINT>(n < static_cast<int>(sizeof(head)) ? n : sizeof(head) - 1), &bw);
        if (r2 == FR_OK && summary) r2 = f_write(&f, summary, static_cast<UINT>(std::strlen(summary)), &bw);
        FRESULT r3 = f_close(&f);
        if (r2 == FR_OK) r2 = r3;
    }
    if (r != FR_OK) return err_ = r;
    return r2;
}

} // namespace pearl
