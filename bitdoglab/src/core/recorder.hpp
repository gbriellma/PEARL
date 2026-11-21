#pragma once
/**
 * @file recorder.hpp
 * @brief Gravacao de sessoes no cartao (FatFs). Portavel: testado no PC com um
 *        "cartao" em RAM.
 *
 * Cada sessao gera, em /PEARL:
 *   Snnnn_Eeee_<ROTULO>_Ppp_kkk.bin  -> partes de dados (k = 001, 002, ...)
 *   Snnnn_Eeee_<ROTULO>_Ppp.txt      -> resumo legivel (escrito no fim)
 *
 * O .bin e uma sequencia de pacotes do protocolo USB (protocol.hpp), cada um
 * com CRC-16 proprio: CONFIG + TEXT "META ..." + DATA... + TEXT "END ...".
 * Assim um arquivo truncado (queda de energia) continua legivel ate o ultimo
 * pacote integro, e os mesmos parsers Python servem para USB e SD.
 */
#include <cstddef>
#include <cstdint>

#include "block.hpp"
#include "ff.h"
#include "settings.hpp"

namespace pearl
{

struct RecMeta
{
    uint32_t session = 0;
    char label[16] = {};
    uint16_t trial = 0;
    uint8_t position = 0;
    Source source = Source::Adc;
    uint32_t clkin_hz = 0;
    uint16_t osr = 0;
    uint8_t gain[4] = {};
    uint8_t dcblock = 0;
    uint8_t mux = 0;
    uint8_t ch_mask = 0x0F; ///< canais ligados (bit n = CHn)
    uint8_t pwr = 2;
    uint32_t duration_s = 0;
    uint16_t split_min = 0;
    char start_time[24] = {}; ///< ISO 8601 local ou "nao_definido"
    char uid[20] = {};
};

class Recorder
{
public:
    using NowUs = uint64_t (*)();

    explicit Recorder(NowUs now) : now_(now) {}

    /// Proximo numero de sessao livre em /PEARL (maior Snnnn + 1).
    static uint32_t next_session(const char* dir);

    FRESULT start(const RecMeta& meta);
    /// Acrescenta um bloco. Abre a proxima parte quando atinge o limite.
    FRESULT write_block(const Block& b);
    /// Chamar periodicamente: f_sync a cada cfg::SD_SYNC_INTERVAL_MS.
    FRESULT service();
    /// Fecha a sessao. `summary` (multilinha) vai para o .txt e para o "END".
    FRESULT stop(const char* summary);

    bool active() const { return active_; }
    FRESULT error() const { return err_; }
    uint64_t samples() const { return samples_total_; }
    uint64_t bytes() const { return bytes_total_; }
    uint32_t part() const { return part_; }
    uint32_t max_write_us() const { return max_write_us_; }
    uint32_t last_write_us() const { return last_write_us_; }
    uint32_t writes() const { return writes_; }
    const char* file_name() const { return name_; }   ///< nome da parte atual (sem diretorio)
    const char* base_name() const { return base_; }   ///< prefixo da sessao
    const RecMeta& meta() const { return meta_; }

private:
    FRESULT open_part();
    FRESULT close_part(bool last, const char* summary);
    FRESULT append(const uint8_t* p, std::size_t n);
    FRESULT flush_staging(bool all);
    FRESULT write_header();
    uint64_t split_samples() const;

    NowUs now_;
    RecMeta meta_{};
    FIL fil_{};
    bool active_ = false;
    bool open_ = false;
    FRESULT err_ = FR_OK;
    char base_[64] = {};
    char name_[80] = {};
    char path_[96] = {};
    uint32_t part_ = 0;
    uint64_t samples_total_ = 0;
    uint64_t samples_part_ = 0;
    uint64_t bytes_total_ = 0;
    uint32_t next_index_ = 0;
    bool have_index_ = false;
    uint32_t part_first_index_ = 0;
    uint64_t last_sync_us_ = 0;
    uint32_t max_write_us_ = 0;
    uint32_t last_write_us_ = 0;
    uint32_t writes_ = 0;
    std::size_t stage_n_ = 0;
    alignas(4) uint8_t stage_[cfg::SD_STAGING_BYTES + cfg::BLOCK_SAMPLES * cfg::SAMPLE_BYTES + 512];
};

/// Le um arquivo texto inteiro (ate cap-1 bytes). Retorna bytes lidos ou -1.
int fs_read_text(const char* path, char* buf, std::size_t cap);
/// Escreve (substitui) um arquivo texto.
FRESULT fs_write_text(const char* path, const char* text);
/// Mensagem curta em portugues para um FRESULT.
const char* fresult_str(FRESULT r);

} // namespace pearl
