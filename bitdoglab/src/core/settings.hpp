/**
 * @file settings.hpp
 * @brief Configuracao do usuario (aquisicao, gravacao, visualizacao, sistema),
 *        validacao e (de)serializacao em texto "chave=valor" (arquivo
 *        /PEARL/config.txt no cartao). Codigo portavel (testado no PC).
 */
#pragma once

#include <cstddef>
#include <cstdint>

namespace pearl
{

enum class Source : uint8_t { Adc = 0, Sim = 1 };
/// Enlace de dados com o Raspberry Pi. Udp = Wi-Fi (padrao), Usb = so a USB-CDC.
/// A USB continua aceitando comandos nos dois modos.
enum class Link : uint8_t { Usb = 0, Udp = 1 };

struct Settings
{
    // ---------------- aquisicao (ADS131M04) ----------------
    Source source = Source::Adc;
    uint8_t gain[4] = {32, 32, 32, 32}; ///< PGA: 1,2,4,...,128 (FS = +-1,2 V / G)
    uint16_t osr = 512;                 ///< 128..16256 -> fs = CLKIN/(2*OSR)
    uint8_t dcblock = 0;                ///< 0 = desligado, 1..15 (THRSHLD_LSB.DCBLOCK)
    uint8_t mux = 0;                    ///< 0 = entradas, 1 = entradas em curto (piso de ruido)
    /// canal ligado (1) / desligado (0); pelo menos 1 ligado. Padrao: CH0 desligado
    uint8_t ch_en[4] = {0, 1, 1, 1};

    // ---------------- gravacao ----------------
    char label[16] = "SEM_VAZAMENTO";   ///< rotulo/condicao do ensaio
    uint16_t trial = 1;                 ///< numero do ensaio
    uint8_t position = 1;               ///< posicao do sensor/montagem (0..99)
    uint32_t duration_s = 0;            ///< 0 = continuo (para manual)
    uint16_t split_min = 10;            ///< novo arquivo a cada N min (0 = nao divide)
    uint8_t rec_display = 1;            ///< tela durante gravacao: 0 normal, 1 economica, 2 desligada
    uint8_t usb_stream = 1;             ///< permite enviar dados pela USB durante a gravacao

    // ---------------- visualizacao ----------------
    uint8_t view_ch = 1;                ///< primeiro canal ligado no padrao
    uint8_t scope_win = 4;              ///< indice em SCOPE_WINDOWS_MS
    uint8_t scope_scale = 0;            ///< indice em SCOPE_SCALES (0 = auto)
    uint8_t spec_band = 0;              ///< 0: 0..fs/2, 1: 0..fs/8, 2: 0..fs/32
    uint8_t spec_avg = 1;               ///< indice em SPEC_AVERAGES
    int8_t spec_ref_db = 0;             ///< topo da escala (dBFS)

    // ---------------- sistema ----------------
    uint8_t sound = 1;
    uint8_t led = 1;
    uint8_t joy_swap = 0;
    uint8_t joy_inv_x = 0;
    uint8_t joy_inv_y = 0;
    uint8_t oled_flip = 0;
    uint8_t auto_live = 1;              ///< liga o "ao vivo" no boot (se houver ADC ou SIM)

    // ---------------- rede (Wi-Fi do Pico W -> UDP) ----------------
    Link link = Link::Udp;              ///< enlace padrao: UDP pelo Wi-Fi
    char wifi_ssid[33] = "PEARL_REDE";  ///< rede (hotspot do Raspberry Pi)
    char wifi_pass[64] = "SENHA_GENERICA"; ///< vazio = rede aberta
    char udp_host[16] = "";             ///< IPv4 do coletor; vazio = gateway da rede (o Pi no modo hotspot)
    uint16_t udp_port = 5000;           ///< porta do coletor e porta local de comandos
};

// Tabelas usadas pela UI e pelo firmware -----------------------------------
constexpr uint16_t SCOPE_WINDOWS_MS[] = {2, 5, 10, 20, 50, 100, 200, 500, 1000, 2000};
constexpr std::size_t N_SCOPE_WINDOWS = sizeof(SCOPE_WINDOWS_MS) / sizeof(SCOPE_WINDOWS_MS[0]);
/// Meia-escala vertical do osciloscopio em ppm do fundo de escala (0 = automatico).
constexpr uint32_t SCOPE_SCALES_PPM[] = {0, 1'000'000, 250'000, 50'000, 10'000, 2'000, 500};
constexpr std::size_t N_SCOPE_SCALES = sizeof(SCOPE_SCALES_PPM) / sizeof(SCOPE_SCALES_PPM[0]);
constexpr uint8_t SPEC_AVERAGES[] = {1, 4, 16};
constexpr std::size_t N_SPEC_AVERAGES = 3;
constexpr uint32_t DURATIONS_S[] = {0, 10, 30, 60, 300, 600, 1800, 3600, 7200};
constexpr std::size_t N_DURATIONS = sizeof(DURATIONS_S) / sizeof(DURATIONS_S[0]);
constexpr uint16_t SPLITS_MIN[] = {0, 1, 5, 10, 30, 60};
constexpr std::size_t N_SPLITS = sizeof(SPLITS_MIN) / sizeof(SPLITS_MIN[0]);
constexpr uint16_t OSR_VALUES[] = {128, 256, 512, 1024, 2048, 4096, 8192, 16256};
constexpr std::size_t N_OSR = 8;
constexpr uint8_t GAIN_VALUES[] = {1, 2, 4, 8, 16, 32, 64, 128};
constexpr std::size_t N_GAIN = 8;

bool gain_valid(unsigned g);
/// Mascara de canais ligados (bit n = CHn).
uint8_t ch_mask(const Settings& s);
inline bool ch_on(const Settings& s, unsigned ch) { return ch < 4 && s.ch_en[ch]; }
/// Primeiro canal ligado (0 se nenhum).
unsigned first_on_ch(const Settings& s);
/// "0,1,2,3" -> canais ligados como texto (buffer >= 8 bytes).
const char* ch_list(uint8_t mask, char* out, std::size_t cap);
bool osr_valid(unsigned osr);
/// "a.b.c.d" valido (ou vazio = gateway)?
bool ipv4_valid(const char* s);
/// Corrige campos fora da faixa (arquivo editado a mao, versao antiga...).
void settings_sanitize(Settings& s);
/// Frequencia de amostragem real [Hz].
double sample_rate_hz(uint32_t clkin_hz, uint16_t osr);
/// Volts por LSB = 1,2 V / (G * 2^23).
double lsb_volts(uint8_t gain);
/// Frequencia de corte (-3 dB) aproximada do DC-block (Tabela 8-4 do SBAS890D,
/// definida para 8,192 MHz / 4 kSPS; escala com fs). 0 se desligado.
double dcblock_cutoff_hz(uint8_t dcblock, double fs_hz);

/// Serializa em texto (linhas chave=valor). Retorna bytes escritos.
std::size_t settings_to_text(const Settings& s, char* out, std::size_t cap);
/// Le chaves conhecidas; chaves desconhecidas/invalidas sao ignoradas.
/// Retorna o numero de chaves aplicadas.
int settings_from_text(Settings& s, const char* text);

// ---------------------------------------------------------------------------
// Lista de rotulos (padrao ou /PEARL/labels.txt, uma por linha)
// ---------------------------------------------------------------------------
struct LabelList
{
    static constexpr std::size_t MAX = 16;
    static constexpr std::size_t LEN = 16;
    char names[MAX][LEN] = {};
    std::size_t count = 0;

    void set_defaults();
    /// Carrega de texto; linhas vazias e iniciadas por '#' sao ignoradas.
    /// Caracteres fora de [A-Za-z0-9_-] viram '_'. Retorna quantidade lida.
    std::size_t parse(const char* text);
    int find(const char* name) const;
};

/// Copia segura com terminador.
void str_copy(char* dst, std::size_t cap, const char* src);
/// Normaliza um rotulo para uso em nome de arquivo ([A-Za-z0-9_-]).
void label_sanitize(char* s);

} // namespace pearl
