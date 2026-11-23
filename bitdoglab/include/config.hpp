/**
 * @file config.hpp
 * @brief Configuracao central (pinos, clocks, buffers, padroes) do firmware
 *        P.E.A.R.L. para BitDogLab v6 + shield ADS131M04 + modulo microSD.
 *
 * Nenhum outro arquivo contem numeros de hardware. Fontes:
 *  - Pinagem da BitDogLab: KiCad bitdoglab_smd.kicad_pcb (rev 5.3/"V6"),
 *    conferida pad a pad (OLED1, J19 joystick, SW2/SW3, J2 IDC, J12/J20/J21).
 *  - Pinagem do shield: ADC_SHIELD_FRESADORA_v8 (J1 = IDC 2x7).
 *  - ADS131M04: TI SBAS890D.
 *  - SD em modo SPI: SD Physical Layer Simplified Spec (cap. 7).
 */
#pragma once

#include <cstddef>
#include <cstdint>

namespace pearl::cfg
{

// ===========================================================================
// Identidade
// ===========================================================================
constexpr char FW_NAME[] = "PEARL-ADS131M04";
constexpr char FW_VERSION[] = "1.1.0";
constexpr char BOARD_NAME[] = "BitDogLab v6 (Pico W, RP2040)";

// ===========================================================================
// Clocks
// ===========================================================================
/// clk_sys = 128 MHz = 16 x 8 MHz -> CLKIN do ADC sai EXATO por divisao inteira
/// (8,192 MHz nao e alcancavel pelo PLL a partir do cristal de 12 MHz).
/// PLL: 12 MHz x 128 = 1536 MHz (VCO) / 6 / 2 = 128 MHz.
constexpr uint32_t SYS_CLOCK_KHZ = 128'000;
/// CLKIN desejado. O firmware usa o divisor inteiro mais proximo e reporta
/// a frequencia REAL (fs = CLKIN_real / (2*OSR)).
constexpr uint32_t CLKIN_TARGET_HZ = 8'000'000;
/// Faixa aceita pelo ADS131M04 no modo de alta resolucao (SBAS890D, 0,3..8,4 MHz).
constexpr uint32_t CLKIN_MIN_HZ = 300'000;
constexpr uint32_t CLKIN_MAX_HZ = 8'400'000;

// ===========================================================================
// ADS131M04 (shield no IDC 2x7 da BitDogLab)
// ===========================================================================
//   DOUT  -> GP16 (SPI0 RX)    IDC 11
//   CS    <- GP17 (GPIO)       IDC 9   (pull-up 10k R4 no shield)
//   SCLK  <- GP18 (SPI0 SCK)   IDC 14
//   DIN   <- GP19 (SPI0 TX)    IDC 12
//   DRDY  -> GP20 (GPIO)       IDC 10
//   CLKIN <- GP9  (PWM4 B)     IDC 6   (R2 47 ohm em serie no shield)
//   SYNC/RESET: pull-up 10k no shield, SEM ligacao ao MCU -> reset por comando SPI.
constexpr unsigned ADS_SPI_INDEX = 0;
constexpr unsigned ADS_PIN_MISO = 16;
constexpr unsigned ADS_PIN_CS = 17;
constexpr unsigned ADS_PIN_SCK = 18;
constexpr unsigned ADS_PIN_MOSI = 19;
constexpr unsigned ADS_PIN_DRDY = 20;
constexpr unsigned ADS_PIN_CLKIN = 9;

/// Canais ligados/desligados: configuracao do usuario (Settings::ch_en, chaves
/// ch0..ch3 do config.txt, menu Aquisicao, comando USB "CH"). Canal desligado:
/// CHn_EN = 0 no registrador CLOCK e palavra gravada como 0. O quadro SPI continua
/// com 4 canais (SBAS890D Fig. 8-25), entao o formato .bin / USB nao muda.

static_assert(ADS_PIN_MISO == 0 || ADS_PIN_MISO == 4 || ADS_PIN_MISO == 16 || ADS_PIN_MISO == 20, "MISO nao e SPI0 RX");
static_assert(ADS_PIN_SCK == 2 || ADS_PIN_SCK == 6 || ADS_PIN_SCK == 18 || ADS_PIN_SCK == 22, "SCK nao e SPI0 SCK");
static_assert(ADS_PIN_MOSI == 3 || ADS_PIN_MOSI == 7 || ADS_PIN_MOSI == 19 || ADS_PIN_MOSI == 23, "MOSI nao e SPI0 TX");

/// SPI modo 1. Maximo do ADS131M04: 25 MHz. 8 MHz -> quadro de 18 B em ~18 us,
/// cabe folgado ate OSR 128 (periodo de 32 us). No SDK 2.x, clk_peri = 48 MHz
/// (PLL USB) apos set_sys_clock_khz -> 48/6 = 8 MHz exato.
constexpr uint32_t ADS_SPI_HZ = 8'000'000;

// ===========================================================================
// Modulo microSD (ligado em J12 / J20 / J21: GP0..GP3)
// ===========================================================================
// Modulo de 3,3 V sem regulador: VCC no 3V3 da BitDogLab, nunca em 5 V.
// Sinais de 3,3 V, pull-up interno no MISO.
// GP0..GP3 formam o SPI0: GP0=RX, GP1=CSn, GP2=SCK, GP3=TX.
// O ADC ja usa esse mesmo SPI0 em outros pinos e no modo 1. Para operar
// simultaneamente, o SD usa um SPI independente no PIO (modo 0).
// O driver normal usa o PIO (o SPI0 e do ADC); o "Teste SD via SPI hw" usa o
// SPI0 de hardware nesses pinos, com o ADC desligado, para comparar.
constexpr unsigned SD_PIN_MISO = 0; // SPI0 RX
constexpr unsigned SD_PIN_CS = 1;   // SPI0 CSn (usado como GPIO)
constexpr unsigned SD_PIN_SCK = 2;  // SPI0 SCK
constexpr unsigned SD_PIN_MOSI = 3; // SPI0 TX
/// Inicializacao do cartao: <= 400 kHz (SD spec 4.4).
constexpr uint32_t SD_INIT_HZ = 400'000;
/// Operacao: 4 MHz; na placa real 8 MHz produziu erros CRC de leitura.
/// Amostragem do MISO 6 ciclos de clk_sys
/// depois da borda de descida -> folga para o atraso de saida do cartao.
constexpr uint32_t SD_RUN_HZ = 4'000'000;
constexpr uint32_t SD_POWER_SETTLE_MS = 250;
constexpr uint32_t SD_BUSY_TIMEOUT_MS = 1000;
constexpr uint32_t SD_INIT_TIMEOUT_MS = 2500;

// ===========================================================================
// OLED SSD1306 128x64 (I2C1). KiCad: OLED1 pino 3 = GP15 (SCL), pino 4 = GP14 (SDA)
// ===========================================================================
constexpr unsigned OLED_I2C_INDEX = 1;
constexpr unsigned OLED_PIN_SDA = 14;
constexpr unsigned OLED_PIN_SCL = 15;
constexpr uint8_t OLED_ADDR = 0x3C;
constexpr uint32_t OLED_I2C_HZ = 400'000;

// ===========================================================================
// Entradas. KiCad: SW2 = GP5 (A), SW3 = GP6 (B), joystick KY-023 J19:
// VRx = GP26 (ADC0), VRy = GP27 (ADC1), SW = GP22. Todos ativos em nivel baixo.
// ===========================================================================
constexpr unsigned BTN_A_PIN = 5;
constexpr unsigned BTN_B_PIN = 6;
constexpr unsigned JOY_SW_PIN = 22;
// Na placa os eixos saem trocados em relacao ao rotulo VRx/VRy do KiCad:
// X = GP27 (ADC1), Y = GP26 (ADC0).
constexpr unsigned JOY_X_PIN = 27;
constexpr unsigned JOY_Y_PIN = 26;
constexpr unsigned JOY_X_ADC = 1;
constexpr unsigned JOY_Y_ADC = 0;

// ===========================================================================
// Indicadores
// ===========================================================================
constexpr unsigned LED_R_PIN = 13;
constexpr unsigned LED_G_PIN = 11;
constexpr unsigned LED_B_PIN = 12;
constexpr unsigned BUZZER_PIN = 21; ///< buzzer A
/// Bipes desligados durante o debug (true para reativar; ainda obedece Sistema > Som).
constexpr bool BEEPS_ENABLED = false;

// ===========================================================================
// Aquisicao (core1 -> core0)
// ===========================================================================
constexpr std::size_t SAMPLE_BYTES = 12;          ///< 4 canais x int24 big-endian
constexpr std::size_t BLOCK_SAMPLES = 256;        ///< amostras por bloco/pacote
constexpr std::size_t RING_BLOCKS = 32;           ///< 32 x 3 KiB = 96 KiB
static_assert((RING_BLOCKS & (RING_BLOCKS - 1)) == 0, "RING_BLOCKS deve ser potencia de 2");
/// Bloco parcial e publicado apos este tempo (latencia de tela/USB em fs baixo).
constexpr uint32_t BLOCK_TIMEOUT_US = 50'000;
/// Conversoes descartadas apos (re)configurar, enquanto o sinc3 assenta.
constexpr uint16_t ADS_DISCARD_SAMPLES = 16;
/// Confere o CRC-16 (CCITT, semente 0xFFFF) que o ADC anexa a cada quadro, sobre os
/// 15 bytes anteriores. So sinaliza (flag/contador), nunca descarta amostras.
/// Se TODOS os quadros acusarem erro desde o inicio, a hipotese do calculo e que
/// esta errada (nao os dados): desligue aqui e registre.
constexpr bool ADS_CHECK_CRC = true;
/// Sem DRDY por este tempo -> alarme "sem DRDY".
constexpr uint32_t DRDY_TIMEOUT_US = 200'000;

// ===========================================================================
// Gravacao em SD
// ===========================================================================
constexpr char SD_DIR[] = "/PEARL";
constexpr std::size_t SD_STAGING_BYTES = 16384;   ///< escrita em blocos de 32 setores
constexpr uint32_t SD_SYNC_INTERVAL_MS = 2000;    ///< f_sync periodico (perda maxima em queda de energia)

// ===========================================================================
// USB (protocolo binario compativel com as ferramentas do XIAO)
// ===========================================================================
constexpr std::size_t USB_STAGING_BYTES = 12288;

// ===========================================================================
// Wi-Fi (CYW43 do Pico W) -> UDP para o Raspberry Pi
// ===========================================================================
// O radio usa GP23/GP24/GP25/GP29 internos do Pico W (nada da BitDogLab) e um
// PIO livre (pio_claim): convive com o SPI do SD no PIO.
/// Amostras por datagrama: 6 + 8 + 112 x 12 + 2 = 1360 B (< 1472, sem fragmentar IP).
/// Um bloco de 256 vira 112 + 112 + 32, cada parte um pacote DATA valido.
constexpr std::size_t UDP_SAMPLES_PER_PACKET = 112;
constexpr uint32_t WIFI_CONNECT_TIMEOUT_MS = 20'000;
constexpr uint32_t WIFI_RETRY_MS = 5'000;
/// CONFIG repetido por UDP (o coletor pode entrar a qualquer momento).
constexpr uint32_t UDP_CONFIG_PERIOD_MS = 2'000;

// ===========================================================================
// Watchdog
// ===========================================================================
constexpr bool WATCHDOG_ENABLED = true;
constexpr uint32_t WATCHDOG_TIMEOUT_MS = 8000;

} // namespace pearl::cfg
