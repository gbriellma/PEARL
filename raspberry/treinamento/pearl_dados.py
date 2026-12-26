"""
Módulo compartilhado do pipeline PEARL (treino + validação).

Centraliza:
  1. Leitura do formato binário dos ensaios (BitDogLab + ADS131M04).
  2. Extração de features TinyML (DSP).
  3. Janelamento dos sinais.

IMPORTANTE: qualquer alteração em `extrair_features_tinyml` precisa ser
replicada BIT A BIT no firmware embarcado, pois o modelo exportado
(ModeloVazamento.h) recebe exatamente esse vetor de features.

Formato do arquivo .bin (validado empiricamente nos ensaios):
  Frame = A5 5A | tipo(1) | reservado(1) | tam(2, LE) | payload(tam) | CRC16(2, LE)
  CRC   = CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF) sobre tipo..payload
  Tipos:
    1 -> bloco ADC: [indice_primeira_amostra u32 LE][n u16 LE][flags u8][reservado u8][n x 4 canais x int24 BIG-ENDIAN]
    2 -> texto META / END / SUM
    3 -> cabeçalho de sessão (CONFIG)
"""

from __future__ import annotations

import binascii
import glob
import os
from dataclasses import dataclass, field

import numpy as np
from scipy.fft import rfft, rfftfreq

# ==============================================================================
# CONFIGURAÇÃO DO SINAL
# ==============================================================================
FS = 7812.5  # Taxa de amostragem do ADS131M04 (clkin=8MHz, OSR=512)
TAMANHO_JANELA = 8192  # ~1,05 s. Potência de 2 -> FFT viável no microcontrolador
AMOSTRAS_POR_BLOCO = 256
N_CANAIS = 4
FULL_SCALE = 0x7FFFFF  # int24 positivo máximo (saturação do ADC)

BANDAS_FREQUENCIA = [
    (20, 200),  # Baixa: vibração mecânica basal / bomba
    (200, 800),  # Média-Baixa: ressonâncias estruturais
    (800, 1800),  # Média-Alta: atrito de fresta
    (1800, 3000),  # Alta: cavitação e turbulência de vazamento
    (3000, 3800),  # Ultra-Alta: ruído acústico fino
]

NOMES_FEATURES = [f"banda_{a}_{b}Hz_dB" for a, b in BANDAS_FREQUENCIA] + [
    "rms_dB",
    "crest_factor_dB",
    "frac_alta_freq_dB",
]

_SYNC = b"\xa5\x5a"
_TIPO_ADC = 1
_TIPO_TEXTO = 2
_TAM_BLOCO_ADC = 8 + AMOSTRAS_POR_BLOCO * N_CANAIS * 3  # 3080


# ==============================================================================
# 1. PARSER BINÁRIO
# ==============================================================================
def crc16_ccitt_false(data: bytes) -> int:
    # binascii.crc_hqx = poly 0x1021 implementado em C; init 0xFFFF -> CCITT-FALSE
    return binascii.crc_hqx(data, 0xFFFF)


@dataclass
class EnsaioBin:
    caminho: str
    sinal: np.ndarray  # (n_amostras, 4) int32 -> float32
    metas: list[str] = field(default_factory=list)
    indice_inicial: int = 0
    blocos_ok: int = 0
    blocos_crc_invalido: int = 0
    lacunas: int = 0  # descontinuidades no índice de amostra
    amostras_saturadas: int = 0

    @property
    def nome(self) -> str:
        return os.path.basename(self.caminho)

    def meta(self, chave: str, default: str | None = None) -> str | None:
        """Busca 'chave=valor' nas linhas META."""
        for linha in self.metas:
            for tok in linha.split():
                if tok.startswith(chave + "="):
                    return tok.split("=", 1)[1]
        return default


def ler_ensaio_bin(caminho_bin: str, validar_crc: bool = True) -> EnsaioBin:
    """
    Decodifica um arquivo .bin completo (todos os 4 canais).

    validar_crc=True é mais lento (CRC em Python puro), porém garante que
    frames corrompidos não entrem no dataset.
    """
    with open(caminho_bin, "rb") as f:
        data = f.read()

    blocos: list[np.ndarray] = []
    metas: list[str] = []
    idx, total = 0, len(data)
    crc_ruim = lacunas = 0
    prox_indice: int | None = None
    indice_inicial = 0

    while idx < total:
        pos = data.find(_SYNC, idx)
        if pos == -1 or pos + 6 > total:
            break
        tipo = data[pos + 2]
        tam = int.from_bytes(data[pos + 4 : pos + 6], "little")
        fim = pos + 6 + tam
        if fim + 2 > total:
            break

        if validar_crc:
            crc_lido = int.from_bytes(data[fim : fim + 2], "little")
            if crc16_ccitt_false(data[pos + 2 : fim]) != crc_lido:
                # Sync falso ou frame corrompido: avança 1 byte e ressincroniza
                crc_ruim += 1
                idx = pos + 1
                continue

        payload = data[pos + 6 : fim]
        if tipo == _TIPO_TEXTO:
            metas.append(payload.decode("ascii", errors="replace").strip())
        elif tipo == _TIPO_ADC and tam == _TAM_BLOCO_ADC:
            primeira = int.from_bytes(payload[0:4], "little")
            if prox_indice is None:
                indice_inicial = primeira
            elif primeira != prox_indice:
                lacunas += 1
            prox_indice = primeira + AMOSTRAS_POR_BLOCO

            arr = np.frombuffer(payload[8:_TAM_BLOCO_ADC], dtype=np.uint8)
            arr = arr.reshape(AMOSTRAS_POR_BLOCO, N_CANAIS, 3).astype(np.int32)
            # ADS131M04 transmite MSB primeiro (big-endian)
            ch = (arr[:, :, 0] << 16) | (arr[:, :, 1] << 8) | arr[:, :, 2]
            ch = np.where(ch >= 0x800000, ch - 0x1000000, ch)
            blocos.append(ch)

        idx = fim + 2

    sinal = (
        np.concatenate(blocos).astype(np.float32)
        if blocos
        else np.empty((0, N_CANAIS), dtype=np.float32)
    )
    saturadas = int(np.sum(np.abs(sinal) >= FULL_SCALE - 1))
    return EnsaioBin(
        caminho=caminho_bin,
        sinal=sinal,
        metas=metas,
        indice_inicial=indice_inicial,
        blocos_ok=len(blocos),
        blocos_crc_invalido=crc_ruim,
        lacunas=lacunas,
        amostras_saturadas=saturadas,
    )


def carregar_sessao(pasta: str, validar_crc: bool = True) -> list[EnsaioBin]:
    """Carrega todas as partes (.bin) de uma pasta em ordem."""
    arquivos = sorted(glob.glob(os.path.join(pasta, "*.bin")))
    return [ler_ensaio_bin(a, validar_crc=validar_crc) for a in arquivos]


def concatenar_partes(partes: list[EnsaioBin], canal: int) -> np.ndarray:
    """Une as partes de uma mesma sessão (são contíguas pelo índice de amostra)."""
    return np.concatenate([p.sinal[:, canal] for p in partes]) if partes else np.empty(0)


# ==============================================================================
# 2. DSP & FEATURES TINYML
# ==============================================================================
_HANN_CACHE: dict[int, np.ndarray] = {}


def _hann(n: int) -> np.ndarray:
    if n not in _HANN_CACHE:
        _HANN_CACHE[n] = np.hanning(n).astype(np.float64)
    return _HANN_CACHE[n]


def extrair_features_tinyml(janela: np.ndarray, fs: float = FS) -> np.ndarray:
    """
    Detrend -> Hann -> FFT real (normalizada) -> energia por banda em dB
    + RMS, fator de crista (picos) e fração de energia em alta frequência.

    A normalização por sum(hann) torna os valores independentes do tamanho
    da janela, facilitando reproduzir no firmware.
    """
    x = janela.astype(np.float64)
    s_zero = x - np.mean(x)
    w = _hann(len(s_zero))

    espectro = np.abs(rfft(s_zero * w)) / np.sum(w)
    pot = espectro**2
    freqs = rfftfreq(len(s_zero), 1.0 / fs)

    features = []
    energias = []
    for f_min, f_max in BANDAS_FREQUENCIA:
        m = (freqs >= f_min) & (freqs < f_max)
        e = float(np.sum(pot[m])) if np.any(m) else 0.0
        energias.append(e)
        features.append(10.0 * np.log10(e + 1e-12))

    rms = np.sqrt(np.mean(s_zero**2) + 1e-12)
    pico = np.max(np.abs(s_zero)) + 1e-12
    features.append(20.0 * np.log10(rms))
    # Fator de crista: captura picos/impulsos (transientes de vazamento)
    features.append(20.0 * np.log10(pico / rms))
    # Fração da energia acima de 1800 Hz (independente de ganho/offset)
    total = sum(energias) + 1e-12
    features.append(10.0 * np.log10((energias[3] + energias[4]) / total + 1e-12))

    return np.array(features, dtype=np.float32)


def janelar(sinal: np.ndarray, tamanho: int = TAMANHO_JANELA, passo: int | None = None):
    """Gera (indice_inicio, janela) sem sobreposição por padrão."""
    passo = passo or tamanho
    for ini in range(0, len(sinal) - tamanho + 1, passo):
        yield ini, sinal[ini : ini + tamanho]


def extrair_features_sinal(sinal: np.ndarray, passo: int | None = None) -> np.ndarray:
    feats = [extrair_features_tinyml(j) for _, j in janelar(sinal, passo=passo)]
    return np.array(feats, dtype=np.float32).reshape(-1, len(NOMES_FEATURES))


# ==============================================================================
# 3. DIVISÃO TEMPORAL
# ==============================================================================
def divisao_temporal(n: int, frac_teste: float = 0.25, gap: int = 5):
    """
    Treino = início da sessão, Teste = final da sessão, com um 'gap' de
    janelas descartadas entre eles para evitar vazamento de informação
    entre janelas vizinhas (autocorrelação).
    """
    n_teste = int(round(n * frac_teste))
    fim_treino = max(0, n - n_teste - gap)
    return np.arange(0, fim_treino), np.arange(n - n_teste, n)


def blocos_temporais(n: int, k: int = 5, gap: int = 5):
    """K-fold em blocos contíguos (sem embaralhar) para validação de séries temporais."""
    limites = np.linspace(0, n, k + 1).astype(int)
    for i in range(k):
        ini, fim = limites[i], limites[i + 1]
        teste = np.arange(ini, fim)
        treino = np.concatenate(
            [np.arange(0, max(0, ini - gap)), np.arange(min(n, fim + gap), n)]
        )
        yield treino, teste
