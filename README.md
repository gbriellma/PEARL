# P.E.A.R.L.

**Acoustic leak detection for water distribution networks, from the sensor to the edge.**

![Platform](https://img.shields.io/badge/platform-RP2040%20%2F%20Pico%20W-blue)
![Firmware](https://img.shields.io/badge/firmware-PlatformIO%20%2F%20Pico%20SDK-orange)
![Language](https://img.shields.io/badge/C%2B%2B-17-00599C)
![Pipeline](https://img.shields.io/badge/pipeline-Python%203.14%2B-3776AB)
![License](https://img.shields.io/badge/license-MIT-green)

> **Repository status.** `main` contains the validated acquisition/recording firmware
> (**v1.0.15**) and the offline training/validation pipeline. The on-device TinyML
> detector (**v1.2.0**) is implemented on
> [`feat/bitdoglab-tinyml-standalone`](https://github.com/douglas-wesley/PEARL/tree/feat/bitdoglab-tinyml-standalone)
> and is **not merged into `main` yet**. Sections that apply only to that branch are
> explicitly marked.
>
> **Fork context.** This repository is a fork of the upstream P.E.A.R.L. project.
> The upstream publishes only the firmware branch; this fork keeps the full
> development history, including the training/validation pipeline.

---

## Contents

1. [Overview](#1-overview)
2. [Problem and motivation](#2-problem-and-motivation)
3. [System architecture](#3-system-architecture)
4. [Hardware and pinout](#4-hardware-and-pinout)
5. [Firmware: acquisition, storage and USB](#5-firmware-acquisition-storage-and-usb)
6. [Signal processing and models](#6-signal-processing-and-models)
7. [Validation and results](#7-validation-and-results)
8. [Repository layout](#8-repository-layout)
9. [Getting started](#9-getting-started)
10. [Configuration reference](#10-configuration-reference)
11. [Troubleshooting](#11-troubleshooting)
12. [Limitations and roadmap](#12-limitations-and-roadmap)
13. [Team](#13-team)
14. [Citation](#14-citation)
15. [License](#15-license)

---

## 1. Overview

P.E.A.R.L. is an end-to-end platform for detecting leaks in pressurized water networks
by analysing the acoustic signature of the flow. It combines:

- a **BitDogLab v6** board (RP2040 / Pico W) with an **ADS131M04** four-channel,
  24-bit simultaneous-sampling ADC;
- a **dual-core firmware**: Core 1 acquires samples on DRDY interrupts and publishes
  256-sample blocks through a ring buffer; Core 0 runs the OLED UI, buttons, FAT file
  system, USB CDC link and digital signal processing;
- **on-device inference** on the TinyML branch: a 1024-point FFT engine feeding a
  three-feature logistic regression classifier, with pump-state gating, warm-up and
  temporal smoothing;
- a **Raspberry Pi side** for collecting data, visualising spectra and training or
  validating models offline;
- an **ESP32 prototype** that streams piezo data over Wi-Fi/UDP to the Raspberry Pi.
  This is a separate, earlier acquisition path; the BitDogLab firmware itself has no
  Wi-Fi or MQTT code.

The two inference pipelines are documented separately: the committed checkpoint in
`raspberry/treinamento/checkpoints/` is an eight-feature Random Forest baseline, while
the embedded logistic detector lives on the TinyML branch. They are not the same model
and their reported numbers are not directly comparable.

---

## 2. Problem and motivation

Non-revenue water is a persistent problem in Brazil. According to **SINISA 2024**,
approximately **39.5 %** of water is lost nationally, rising to **43.4 %** in
Pernambuco. Acoustic monitoring is attractive because leaks generate turbulence and
cavitation signatures that propagate along the pipe, but practical systems must be
cheap, autonomous and able to run close to the sensor.

P.E.A.R.L. was built around four design constraints:

| Constraint | Design response |
|---|---|
| Low cost | Off-the-shelf RP2040 board, ADS131M04 shield and microSD |
| Four synchronized channels | 24-bit simultaneous sampling with a common CLKIN |
| Field operation | OLED + buttons/joystick, FAT32 session files, periodic `f_sync()` |
| Edge inference | Fixed-point-friendly spectral features and a tiny logistic model |

The project was a finalist at **SBESC 2026 / ESC**.

---

## 3. System architecture

### 3.1 Data flow

```mermaid
flowchart LR
    subgraph Field["Field / sensing"]
        PZ["Piezo / hydrophone"]
        ADC["ADS131M04<br/>4 ch · 24 bit · PGA · OSR"]
    end

    subgraph Board["BitDogLab v6 — RP2040 @ 128 MHz"]
        C1["Core 1<br/>DRDY → SPI0 → 32 × 256 ring"]
        C0["Core 0<br/>UI · FAT32 · USB · DSP"]
        ML["TinyML detector<br/>branch v1.2.0"]
        C1 --> C0
        C0 --> ML
    end

    SD[("microSD<br/>/PEARL/*.bin + *.txt")]
    OLED["SSD1306 128×64"]
    USB["USB CDC<br/>A5 5A binary packets"]
    RPi["Raspberry Pi 4<br/>collector + dashboard"]
    TRAIN["Python training / validation"]
    ESP["ESP32 soft-AP<br/>legacy UDP path"]

    PZ --> ADC --> C1
    C0 --> SD
    C0 --> OLED
    C0 --> USB --> RPi
    RPi --> TRAIN
    TRAIN -. "exported C++ header" .-> ML
    PZ -. "analogue piezo input" .-> ESP
    ESP -. "UDP :5000" .-> RPi
```

### 3.2 Acquisition front-ends

1. **Standalone BitDogLab (main path).** The ADS131M04 is sampled on the board;
   sessions are written to SD and can be streamed over USB. No network is needed.
2. **ESP32 + Raspberry Pi (legacy wireless prototype).**
   [`esp32/sketch_sep9a.ino`](esp32/sketch_sep9a.ino) creates a Wi-Fi access point,
   samples a piezo on GPIO 4 at 8 kHz (12-bit ADC) and sends 2052-byte UDP packets
   to the Raspberry Pi.
   [`raspberry/coletores/coletor_udp.py`](raspberry/coletores/coletor_udp.py)
   binds `0.0.0.0:5000`, checks packet size and sequence numbers, and appends
   8 000-sample labelled windows to a CSV.
3. **Raspberry Pi gateway.** Serial and MQTT collectors also exist for prototype
   experiments; see [`raspberry/coletores/`](raspberry/coletores/).

### 3.3 Operating modes

| Mode | Command / state | Result |
|---|---|---|
| Live monitoring | `START`, or `auto_live=1` at boot | OLED scope/levels/spectrum, optional USB stream |
| Manual recording | `REC [seconds]`, then `RECSTOP` (or hold button A) | `/PEARL/Snnnn_Eeee_<LABEL>_Ppp_kkk.bin` |
| Auto recording (TinyML branch) | `ml_autorec=1` | Recording starts when a leak is confirmed |
| Simulated signal | `SOURCE SIM` | Internal generator; packets flagged `FLAG_SIMULATED` |
| Offline training | Python scripts on collected `.bin` | Versioned checkpoint + C++ header |

---

## 4. Hardware and pinout

### 4.1 Main components

| Block | Component | Notes |
|---|---|---|
| MCU | BitDogLab v6 / Raspberry Pi Pico W (RP2040) | Dual core, 128 MHz system clock |
| ADC | TI ADS131M04 | 4 simultaneous channels, 24-bit, PGA 1–128, OSR 128–16,256 |
| Storage | microSD module, 3.3 V | PIO-based SPI at 4 MHz |
| Display | SSD1306 OLED 128×64 | I²C1, address `0x3C` |
| Inputs | Buttons A/B and KY-023 joystick | Active low |
| Indicators | RGB LED and buzzer | PWM / GPIO |
| Edge model | TinyML branch only | Logistic regression on three spectral ratios |
| Host / gateway | Raspberry Pi 4 | Collection, dashboard, training and validation |
| Prototype front-end | ESP32 | Wi-Fi AP + UDP piezo streamer |

### 4.2 Pinout

All numbers are centralised in
[`bitdoglab/include/config.hpp`](bitdoglab/include/config.hpp); do not scatter
hardware constants across other source files.

| Function | RP2040 GPIO | Peripheral / detail |
|---|---|---|
| ADC `DOUT` → MCU `MISO` | GP16 | SPI0 RX, mode 1, 8 MHz |
| ADC `CS` | GP17 | GPIO chip select, pull-up on shield |
| ADC `SCLK` | GP18 | SPI0 SCK |
| ADC `DIN` ← MCU `MOSI` | GP19 | SPI0 TX |
| ADC `DRDY` | GP20 | Edge-latched interrupt on Core 1 |
| ADC `CLKIN` | GP9 | PWM, integer division from 128 MHz → 8 MHz |
| microSD `MISO / CS / SCK / MOSI` | GP0 / GP1 / GP2 / GP3 | Independent PIO SPI, mode 0, 4 MHz |
| OLED `SDA / SCL` | GP14 / GP15 | I²C1 @ 400 kHz |
| Button A / B | GP5 / GP6 | Active low |
| Joystick `SW` | GP22 | Active low |
| Joystick X / Y | GP27 (ADC1) / GP26 (ADC0) | Axes swapped on the physical board |
| RGB LED R / G / B | GP13 / GP11 / GP12 | Indicators |
| Buzzer | GP21 | Non-blocking alarm beep (TinyML branch) |
| ESP32 piezo input | GPIO 4 | 12-bit ADC, 8 kHz (prototype only) |

The ADC shield uses a 2×7 IDC connector: `DOUT` pin 11, `CS` pin 9, `SCLK` pin 14,
`DIN` pin 12, `DRDY` pin 10 and `CLKIN` pin 6. `SYNC/RESET` is pulled up on the
shield and is driven by SPI command, not by a dedicated MCU pin.

> Mechanical/CAD files (KiCad board and PETG mounts) are referenced in firmware
> comments but are **not included in this repository**. The table above is the
> authoritative electrical interface available here.

Use only 3.3 V for the SD module. The piezo front-end needs an external clamp:
ADC attenuation does not protect the input against high-voltage transients.

---

## 5. Firmware: acquisition, storage and USB

### 5.1 Dual-core acquisition

- **Core 1** waits for a DRDY edge on GP20, reads one 18-byte ADS frame over SPI0,
  checks the ADC CRC-16 (CCITT-FALSE) and writes four signed 24-bit samples into a
  ring of 32 blocks × 256 samples (96 KiB). CRC errors and index gaps are flagged,
  not silently dropped.
- **Core 0** consumes complete blocks for the OLED, live FFT/scope, USB streaming and
  SD recording. A partial block is published after 50 ms so low sample rates still
  feel responsive.

Sampling parameters (`main`):

| Quantity | Value |
|---|---|
| System clock | 128 MHz |
| ADC CLKIN | 8.000 MHz (integer division) |
| PGA gain | 32 (default for all four channels) |
| OSR | 512 |
| Output rate | `8 MHz / (2 × 512) = 7 812.5 samples/s` |
| Block | 256 samples; `256 / 7 812.5 ≈ 32.77 ms` |
| Decision window | 8 192 samples ≈ 1.049 s |
| Sample encoding | 4 × signed int24, big-endian = 12 bytes/sample |
| SD staging | 16 384 bytes, `f_sync()` every 2 000 ms |

### 5.2 Session files and packet format

Recordings live in `/PEARL` on a FAT32 card:

```
Snnnn_Eeee_<LABEL>_Ppp_kkk.bin    # data parts: kkk = 001, 002, ...
Snnnn_Eeee_<LABEL>_Ppp.txt        # human-readable summary, written at stop
```

`n` is the session number, `e` the trial, `p` the sensor position and `LABEL` a
sanitised condition name such as `SEM_VAZAMENTO` or `VAZAMENTO`.

Each `.bin` file is a sequence of self-contained packets, so a truncated file
remains readable up to the last intact packet:

```
A5 5A | type | reserved | u16 length (LE) | payload | CRC-16/CCITT-FALSE (LE)
```

CRC is computed over `type … payload` with polynomial `0x1021` and initial value
`0xFFFF`.

| Type | Name | Payload |
|---|---|---|
| 1 | DATA | `u32 first_index`, `u16 n`, `u8 flags`, `u8 reserved`, `n × 12 bytes` |
| 2 | TEXT | ASCII; carries `META …`, `END …`, `SUM …` and TinyML `ML …` lines |
| 3 | CONFIG | CLKIN, OSR, gains, mux, DC-block, power mode, block size |

DATA flags: bit 0 = ADC CRC error in the block, bit 1 = simulated data,
bit 2 = gap after lost samples. The same packet format is used on USB and on SD,
so one Python parser serves both.

### 5.3 USB control

The firmware uses **binary USB CDC**, not a text-only serial monitor. Send ASCII
commands; DATA packets may be interleaved while streaming. Use `STOP` to return to
a text-only console. During recording, set `usb_stream=0` in `/PEARL/config.txt`
if you do not want DATA packets to share the USB link with the log.

Selected commands (`HELP` prints the full list):

| Command | Meaning |
|---|---|
| `START` / `STOP` | Start/stop live acquisition and USB streaming |
| `INFO`, `STATUS`, `REGS`, `ADCDIAG` | Board, ADC and acquisition diagnostics |
| `GAIN [ch] <g>`, `OSR <n>`, `CH <ch> ON/OFF` | Configure ADC |
| `MUX NORMAL/SHORT`, `DCBLOCK <0..15>` | Input mode and DC-block |
| `SOURCE ADC/SIM` | Real ADC or internal generator |
| `REC [s]`, `RECSTOP`, `LABEL <name>`, `TRIAL <n>`, `POS <n>` | Recording metadata |
| `TIME <epoch>`, `SAVE`, `LS`, `SDINFO`, `SDBENCH`, `NOISE` | System and SD tools |
| `ML STATUS / ON / OFF / RESET / THRESH <10..90> / WARMUP <0/1> / SIM …` | TinyML branch only |
| `REBOOT` | Watchdog reboot |

---

## 6. Signal processing and models

### 6.1 Common spectral preprocessing

For an 8 192-sample window `x[n]` at `fs = 7 812.5 Hz`, the training pipeline

1. removes the mean, `x₀[n] = x[n] − mean(x)`;
2. applies a Hann window `w[n]`;
3. computes `X[k] = Σ x₀[n] w[n] e^(−j2πkn/N)` with `N = 8 192`;
4. normalises the magnitude by `Σ w[n]` and forms power
   `P[k] = |X[k]|² / (Σ w[n])²`;
5. integrates power in fixed frequency bands.

For each band `b`, `E_b = Σ_{k: f_k ∈ b} P[k]` and `L_b = 10 log10(E_b + 10⁻¹²)`.

### 6.2 Random Forest baseline (committed checkpoint)

The eight features consumed by `ModeloVazamento.h` are, in this exact order:

| # | Feature | Definition |
|---|---|---|
| 0–4 | `banda_*_dB` | `L_b` for 20–200, 200–800, 800–1800, 1800–3000 and 3000–3800 Hz |
| 5 | `rms_dB` | `20 log10(RMS(x₀))` |
| 6 | `crest_factor_dB` | `20 log10(peak_abs(x₀) / RMS(x₀))` |
| 7 | `frac_alta_freq_dB` | `10 log10((E_1800-3000 + E_3000-3800) / ΣE)` |

Classifier: `RandomForestClassifier(n_estimators=12, max_depth=5,
min_samples_leaf=5, random_state=42)`, exported to C++ with `micromlgen`.
The checkpoint records 12 trees, 154 nodes, 83 leaves, maximum depth 5 and an
estimated flash footprint of about **1 350 bytes**.

> The eight-feature extraction is implemented in
> [`raspberry/treinamento/pearl_dados.py`](raspberry/treinamento/pearl_dados.py),
> but **not** in the `main` firmware. Do not assume that the Random Forest header
> can be plugged into the `main` build.

### 6.3 Embedded logistic detector (TinyML branch only)

The branch adds `bitdoglab/src/core/fft1024.cpp` / `.hpp`,
`bitdoglab/src/core/tinyml.cpp` / `.hpp` and the generated
`bitdoglab/src/core/pearl_modelo_gerado.h`.

A decision window is eight 1 024-sample frames (8 192 samples ≈ 1.049 s). Frames
0, 2, 4 and 6 are used (frame step 2). A periodic Hann window is applied and two
real channels are packed into the real and imaginary parts of one complex FFT;
Hermitian separation then recovers both spectra. This produces eight 1 024-point
FFTs per window while keeping at most one FFT call per pushed sample.

Only the 250–1 260 Hz band (bins 33–165 at 7 812.5 Hz) is used for the spatial
features. Let `E_c` be the mean band energy of channel `c` over the processed
frames. The three features are adjacent-channel logarithmic ratios:

```
r1 = log10(E1 / E0)
r2 = log10(E2 / E1)
r3 = log10(E3 / E2)
```

They are standardised with the constants stored in the generated header and fed
to a logistic model (`C = 0.1` during training):

```
z_i = (r_i − μ_i) / σ_i
p   = 1 / (1 + exp(−(β0 + Σ β_i z_i)))
```

| `i` | `μ_i` | `σ_i` | `β_i` |
|---:|---:|---:|---:|
| 0 | −1.09521083 | 0.200207563 | 1.34853265 |
| 1 | −0.69332731 | 0.166387147 | 1.18667744 |
| 2 | 0.930850989 | 0.340390327 | 5.31727091 |

`β0 = 1.79175739` and the probability threshold is `0.5`.

Two temporal mechanisms suppress false positives:

- **Pump gate.** `log10(E₀,total + ε) > −0.9` over the 15–3 900 Hz range means the
  pump is running. Otherwise the history is cleared.
- **Warm-up + majority.** The first 57 windows (≈ 60 s) after pump start are
  ignored; afterwards an alarm requires at least 3 positive decisions among the
  last 5 windows (`SUAVIZACAO = 5`). Alarms are edge-triggered.

### 6.4 Memory footprint

| Component | Approximate static RAM |
|---|---:|
| Detector sample buffers `4 × 1024 × int32` | 16 KiB |
| Shared 1 024-point FFT engine (Hann, sin/cos, bit-reversal, working buffers) | ~18 KiB |
| **Total** | **~34 kB** |

The detector header itself describes the detector object as about 16 KiB; the
~34 kB figure includes the shared FFT tables. There is no dynamic allocation.

Compatibility is strictly checked by `tinyml::config_compatible()`: all four
channels enabled, gain 32 on every channel, OSR 512, `dcblock = 0`, `mux = 0`
and source `ADC`. `ML STATUS` reports `cfg_ok=1` when these hold.

---

## 7. Validation and results

### 7.1 Committed Random Forest checkpoint

From
[`metadata.json`](raspberry/treinamento/checkpoints/20261025_221334_canal0/metadata.json)
and [`validacao.json`](raspberry/treinamento/checkpoints/20261025_221334_canal0/validacao.json):

| Check | Result |
|---|---|
| Temporal holdout (25 %, 5-window gap) | Balanced accuracy **0.9919** |
| Confusion matrix `[Normal, Vazamento]` | `[[432, 0], [7, 424]]` |
| 5-fold validation on contiguous blocks | 0.9913, 1.0000, 1.0000, 1.0000, 0.9957 |
| Frame integrity | 0 CRC errors, 0 gaps in the four `.bin` parts |
| Streaming filter | 3-of-5 windows; 0 false alarms/hour |
| Detection latency | 3.15 s |
| Leak windows alarmed | 99.54 % |
| C++ / Python parity | 3 451 / 3 451 identical predictions |
| Footprint | 12 trees, 154 nodes, 83 leaves, depth 5, ~1 350 B flash |

### 7.2 On-device TinyML detector

| Check | Result |
|---|---|
| Session-wise evaluation | Balanced accuracy **0.90 ± 0.14** (mean ± SD across held-out sessions) |
| Model | Logistic regression, `C = 0.1`, on three 250–1 260 Hz channel-energy ratios |
| Decision window | 8 192 samples ≈ 1.049 s |
| Temporal filtering | 57-window warm-up + 3-of-5 majority |
| Training sessions (model header) | `S0002`, `S0001E002`, `S0002E002` (2026-11-22) |
| Dominant residual error | Pump operating point / rotation changes between sessions |

The session-wise figure is the one reported for the final standalone TinyML model,
because pump rotation varied between sessions. It is intentionally reported
separately from the pooled temporal metrics of the Random Forest baseline above.

### 7.3 Interpretation and limitations

- The checkpoint used only **one session per class**; its near-perfect temporal
  score is encouraging but can partly reflect session-specific artefacts.
- The Random Forest features are not implemented in `main` firmware (see
  [`raspberry/treinamento/README.md`](raspberry/treinamento/README.md)); the
  TinyML branch implements a different, much smaller model.
- One normal recording contains 157 saturated samples; the DC headroom is about
  24 %. Gain and pipe mounting must be chosen to avoid clipping.
- The pump warm-up is deliberate: reducing it increases false alarms at start-up.
- Results are acoustic/ML validation only; hydraulic ground truth and longer
  field deployments are still required before operational use.

---

## 8. Repository layout

```text
PEARL/
├── bitdoglab/                        # RP2040 firmware
│   ├── include/config.hpp            # pins, clocks, buffers, defaults
│   ├── platformio.ini                # primary build/flash configuration
│   ├── CMakeLists.txt                # alternative Pico SDK build
│   ├── pico_sdk_import.cmake
│   ├── scripts/cxx17.py              # forces C++17 in PlatformIO
│   ├── lib/fatfs/                    # vendored FatFs R0.15 (+ license)
│   ├── src/
│   │   ├── main.cpp                  # clock setup + controller boot/run
│   │   ├── app/controller.*          # core0 orchestration, SD, USB, commands
│   │   ├── core/                     # portable protocol, recorder, settings, UI, DSP
│   │   │   ├── fft1024.*             # TinyML branch only
│   │   │   ├── tinyml.*              # TinyML branch only
│   │   │   └── pearl_modelo_gerado.h # TinyML branch only
│   │   └── hw/                       # ADS131M04, acquisition, PIO-SPI, SD, OLED, inputs
│   └── test/
│       ├── host/                     # PC tests for portable core + FatFs
│       └── sd_driver/                # simulated SD protocol test
├── esp32/
│   └── sketch_sep9a.ino              # ESP32 soft-AP + UDP piezo streamer
├── raspberry/
│   ├── coletores/                    # serial, UDP and MQTT collectors
│   │   ├── coletor.py
│   │   ├── coletor_udp.py
│   │   └── coletor-mqtt.py
│   ├── dashboard/
│   │   ├── dsp.py                    # numpy-only spectral helpers
│   │   └── painel.py                 # generates a self-contained offline HTML panel
│   ├── datas/
│   │   └── .gitkeep                  # keeps the collector output directory in git
│   ├── ferramentas/                  # synthetic dataset generators
│   │   ├── gerar_dataset_demo.py
│   │   └── gerar_dataset_v2.py
│   └── treinamento/
│       ├── pearl_dados.py            # .bin parser + feature extraction
│       ├── treinamento_base.py       # temporal split + checkpoint export
│       ├── validacao_modelo.py       # integrity, temporal, streaming, parity, footprint
│       ├── README.md                 # Portuguese pipeline notes
│       └── checkpoints/
│           └── 20261025_221334_canal0/
│               ├── ModeloVazamento.h
│               ├── metadata.json
│               └── validacao.json
├── requirements.txt                  # pinned Python analysis environment
├── .gitignore
└── LICENSE                           # MIT
```

Raw experiments (`Ensaio*/`), generated CSVs, `modelo.joblib`, `checkpoints/latest`
and build outputs are intentionally ignored.

---

## 9. Getting started

### 9.1 Prerequisites

- **PlatformIO Core** (`pio`) for the primary firmware build. The platform is pinned
  to a specific `maxgerhardt/platform-raspberrypi` commit in `platformio.ini`.
- A BitDogLab v6 / Pico W board, ADS131M04 shield, FAT32 microSD card and USB cable.
- Python 3.14+ in a virtual environment for the training scripts (the committed
  checkpoint was produced with Python 3.14.8).
- Optional: Pico SDK for the CMake build, `cmake` and a C++17 compiler for host tests.

### 9.2 Clone

```bash
git clone https://github.com/douglas-wesley/PEARL.git
cd PEARL
```

### 9.3 Build and flash the firmware

From the `bitdoglab/` directory:

```bash
cd bitdoglab
pio run                 # build only
pio run -t upload       # build and flash with picotool
```

`platformio.ini` uses `upload_protocol = picotool`. If the board is not detected,
hold **BOOTSEL** while connecting USB and retry, or copy the generated
`firmware.uf2` to the `RPI-RP2` drive. The USB link is binary; do not expect
meaningful output from a plain serial monitor while streaming.

Alternative build with the official Pico SDK (requires `PICO_SDK_PATH`):

```bash
cd bitdoglab
mkdir -p build && cd build
cmake .. -DPICO_BOARD=pico_w
make -j
```

### 9.4 First boot

1. Insert a FAT32-formatted microSD card. The firmware creates `/PEARL` if needed.
2. Power the board via USB. The OLED shows the splash screen and then the live panel.
3. Connect a terminal to the USB CDC device (e.g. `screen /dev/ttyACM0 115200`) and
   send `HELP` to list commands, or `INFO` to check firmware version, CLKIN and fs.
4. Start a labelled session:

   ```text
   LABEL SEM_VAZAMENTO
   TRIAL 1
   POS 1
   REC 60
   STATUS
   ```

   Or press button A on the board to start/stop recording.

To keep the console text-only, do not send `START` (or send `STOP` to stop an
active stream). If you want to record without interleaving DATA packets on USB,
create/edit `/PEARL/config.txt` with `usb_stream=0` and reboot.

### 9.5 Host tests

Portable core + FatFs tests (the host build enables `FF_USE_MKFS` via
`PEARL_HOST=1`):

```bash
cd bitdoglab
cmake -S test/host -B build_host
cmake --build build_host
mkdir -p saida
./build_host/host_test saida/
```

The last line should be `TUDO OK (0 falha(s))`. Create the output directory first;
`host_test` writes extracted `.bin`/`.txt` files into it.

Without CMake, the same test can be compiled directly (ASan/UBSan enabled):

```bash
cd bitdoglab
g++ -std=c++17 -Wall -Wextra -Wno-missing-field-initializers \
    -fsanitize=address,undefined -D PEARL_HOST=1 \
    -Iinclude -Isrc/core -Isrc/hw -Isrc/app -Ilib/fatfs/src \
    test/host/host_test.cpp src/core/*.cpp \
    lib/fatfs/src/ff.c lib/fatfs/src/ffunicode.c -o /tmp/pearl_host_test
mkdir -p saida
/tmp/pearl_host_test saida/
```

Simulated SD protocol test:

```bash
cd bitdoglab
g++ -std=c++17 -Wall -Wextra \
    -Itest/sd_driver/stubs -Iinclude -Isrc/hw -Ilib/fatfs/src \
    test/sd_driver/sd_driver_test.cpp -o /tmp/pearl_sd_test
/tmp/pearl_sd_test
```

Expected summary: `PASS: SDHC, legacy SD, CMD8 timeout, OCR, write busy, bounds,
clock fallback`.

### 9.6 Python environment

```bash
python3 -m venv .venv
source .venv/bin/activate
python -m pip install -r requirements.txt
```

`requirements.txt` also pins the collector dependencies (`pyserial` for the serial
collector and `paho-mqtt` for the MQTT collector), so the command above is enough
for the serial, UDP and MQTT scripts.

### 9.7 Collecting data

For the UDP prototype:

1. Edit the three network constants at the top of
   `esp32/sketch_sep9a.ino`: `ssidAP`, `passwordAP` and `ipRaspUnicast`.
   Use your own values, e.g. `YOUR_WIFI_SSID`, `YOUR_WIFI_PASSWORD` and
   `<RASPBERRY_PI_IP>`; never commit real credentials.
2. Flash the sketch with Arduino IDE or `arduino-cli`.
3. On the Raspberry Pi:

   ```bash
   python3 raspberry/coletores/coletor_udp.py
   ```

   The collector appends to `raspberry/datas/dataset_wireless_v2.csv`. Set
   `CLASSE_ATUAL` to `0` (normal) or `1` (leak) before each capture. The
   `raspberry/datas/` directory is tracked with a `.gitkeep` and the collectors
   create it automatically if it is missing.

The serial collector reads `/dev/ttyUSB0` at 921 600 baud and writes
`raspberry/datas/dataset_vazamento.csv`; the MQTT collector subscribes to
`sbesc/pearl/sensor_1` on a local broker at `localhost:1883`.

Synthetic datasets for interface testing are available from
`raspberry/ferramentas/gerar_dataset_demo.py` and
`raspberry/ferramentas/gerar_dataset_v2.py`. They are **not** field measurements.

### 9.8 Dashboard

```bash
python3 raspberry/dashboard/painel.py raspberry/datas/dataset_wireless_v2.csv
```

This writes `raspberry/dashboard/painel.html`, a self-contained page with waveform,
Hann-windowed dB spectrum, RMS envelope and basic statistics. Open it in a browser;
no CDN or web server is required.

### 9.9 Training and validation

Place the recorded `.bin` parts at the repository root:

```text
Ensaio 1/Sem_Vazamento/S*.bin
Ensaio 1/Vazamento/S*.bin
```

Then:

```bash
python3 raspberry/treinamento/treinamento_base.py --canal 0
python3 raspberry/treinamento/validacao_modelo.py --checkpoint <checkpoint-name>
python3 raspberry/treinamento/validacao_modelo.py --todos-canais
```

Training writes a versioned `checkpoints/<AAAAMMDD_HHMMSS>_canal<N>/` directory with
`ModeloVazamento.h`, `modelo.joblib` and `metadata.json`, and updates the
`checkpoints/latest` symlink. Validation checks DSP consistency, CRC/gaps,
5-fold contiguous-block robustness, streaming K-of-N behaviour, C++ parity and
model footprint.

The committed checkpoint contains the exported header and JSON reports but **not**
`modelo.joblib` (which is git-ignored). To validate it, retrain first or supply the
matching `modelo.joblib` in that folder.

### 9.10 TinyML branch workflow

```bash
git switch --track origin/feat/bitdoglab-tinyml-standalone
cd bitdoglab
pio run -t upload
```

On that branch the detector is enabled by default, all four channels are enabled,
and firmware version is `1.2.0`. Verify with:

```text
ML STATUS
```

`cfg_ok=1` confirms the required settings. After the pump starts, allow the
~60 s warm-up before trusting alarms. Useful test commands:

```text
ML SIM NORMAL      # synthetic normal flow
ML SIM VAZAMENTO   # synthetic leak
ML THRESH 50
ML WARMUP 1
ML RESET
```

The generated model header states that it was produced by
`analise/etapa2_modelo/treinar_final.py`; that training script is **not** part of
this repository. The committed header is the deployable artefact.

---

## 10. Configuration reference

Settings are stored as `key=value` lines in `/PEARL/config.txt`; unknown keys are
ignored and out-of-range values are sanitised at boot. Use `SAVE` to persist the
current settings.

| Key | Default (`main`) | Meaning |
|---|---|---|
| `source` | `ADC` | `ADC` or `SIM` |
| `gain0..gain3` | `32` | PGA gain, one of 1, 2, 4, …, 128 |
| `osr` | `512` | Oversampling ratio; `fs = CLKIN / (2 × OSR)` |
| `dcblock` | `0` | Digital DC-block setting (0 = off) |
| `mux` | `NORMAL` | `NORMAL` inputs or `SHORT` for noise-floor measurement |
| `ch0..ch3` | `0,1,1,1` | Enabled channels on `main` (CH0 off by default) |
| `label`, `trial`, `position` | `SEM_VAZAMENTO`, `1`, `1` | Recording metadata |
| `duration_s`, `split_min` | `0`, `10` | Continuous recording; new part every 10 min |
| `usb_stream` | `1` | Send binary DATA packets over USB while acquiring |
| `auto_live` | `1` | Start live view at boot |
| `ml_en`, `ml_thresh`, `ml_warmup` | branch: `1`, `50`, `1` | Detector enable, probability threshold (10–90 %), warm-up |
| `ml_beep`, `ml_autorec` | branch: `0`, `0` | Buzzer alarm and automatic leak recording |

For the TinyML model, the branch changes the channel defaults to `1,1,1,1` and
uses `view_ch=0`. If you reuse a `/PEARL/config.txt` saved by `main` (where
`ch0=0`) on the TinyML branch, run `CH 0 ON` (and `SAVE`) before enabling the
detector; otherwise `ML STATUS` will report `cfg_ok=0`.

---

## 11. Troubleshooting

| Symptom | Check |
|---|---|
| `ADC nao detectado` | 3.3 V and IDC orientation; `ADCDIAG`, `REGS`; verify GP9 CLKIN and GP20 DRDY |
| SD mount failure | FAT32 card, 3.3 V module, GP0–GP3, `SDINFO`, `SDHWTEST`; try `SDMOUNT` before `START` |
| `pio run -t upload` cannot find board | Hold BOOTSEL, use a data cable, or copy `firmware.uf2` manually |
| Garbled USB console | DATA packets are binary; send `STOP`, or set `usb_stream=0` for recording |
| `host_test` crashes on start | Create the output directory first: `mkdir -p saida` |
| `ModuleNotFoundError: numpy/scipy/sklearn` | Activate the virtualenv and install `requirements.txt` |
| `ModuleNotFoundError: serial/paho` | Run `python -m pip install -r requirements.txt`; both are pinned there |
| Training cannot find `.bin` files | Create `Ensaio 1/Sem_Vazamento/` and `Ensaio 1/Vazamento/` at the repo root |
| Validation fails to load model | Regenerate `modelo.joblib` with `treinamento_base.py` |
| `ML STATUS` shows `cfg_ok=0` | All 4 channels on, gain 32, OSR 512, `DCBLOCK 0`, `MUX NORMAL`, source `ADC` |
| False alarms right after pump start | Expected: keep the 57-window warm-up enabled |

---

## 12. Limitations and roadmap

- Merge `feat/bitdoglab-tinyml-standalone` into `main` so the default firmware
  includes the detector.
- Add the KiCad board/shield files and mechanical mounts to the repository, or
  publish them in a companion hardware repository.
- Expand training to multiple independent sessions and sites; the current RF
  checkpoint uses one session per class.
- Automate host and Python tests in CI.
- Replace hardcoded network values in the ESP32 sketch with build-time
  configuration or placeholders.
- Validate on more pump operating points and pipe configurations; pump rotation
  is the main source of session-to-session confusion.

---

## 13. Team

Developed by the **P.E.A.R.L. team** at the Universidade Federal Rural de
Pernambuco (UFRPE). Contributors visible in the repository history include
**Douglas Wesley** and **Gabriel Lima da Silva**.

Finalist project, **SBESC 2026 / ESC**.

---

## 14. Citation

If you use this repository in academic work, please cite the software and update
the entry with the final SBESC 2026 paper DOI when it becomes available:

```bibtex
@misc{pearl2026,
  author       = {Wesley, Douglas and Lima da Silva, Gabriel and {P.E.A.R.L. Team}},
  title        = {{P.E.A.R.L.}: Acoustic Leak Detection Platform for Water Distribution Networks},
  year         = {2026},
  howpublished = {\url{https://github.com/douglas-wesley/PEARL}},
  note         = {Software repository: firmware v1.0.15 on main; TinyML detector v1.2.0
                  on feat/bitdoglab-tinyml-standalone}
}
```

---

## 15. License

P.E.A.R.L. is released under the [MIT License](LICENSE). The vendored FatFs code
in `bitdoglab/lib/fatfs/` carries its own `LICENSE.txt`. See those files for the
full terms.
