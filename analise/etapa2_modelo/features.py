"""Caracteristicas por janela de decisao (8192 amostras; usa 4 quadros de 1024 alternados, Hann).

Projetadas para rodar na BitDogLab: so FFT de 1024 (ja existe no firmware), somas e logs.
A implementacao C++ (tinyml/pearl_features.hpp) segue ESTA funcao linha a linha.
"""
import numpy as np
from config import *

F = np.fft.rfftfreq(NFFT, 1 / FS)
JAN = np.hanning(NFFT + 1)[:-1]          # Hann periodica (igual no C++)
def _idx(a, b): return np.flatnonzero((F >= a) & (F < b))
IB = [_idx(BANDAS_HZ[i], BANDAS_HZ[i + 1]) for i in range(len(BANDAS_HZ) - 1)]
ITOT = _idx(BANDAS_HZ[0], BANDAS_HZ[-1])
IESP = _idx(*BANDA_ESPACIAL)
IBPF = _idx(*BANDA_BPF)

NOMES = ([f'nivel_ch{c}' for c in range(4)] +
         [f'rel_ch{c}_b{b}' for c in range(4) for b in range(len(IB))] +
         [f'centroide_ch{c}' for c in range(4)] +
         ['esp_ch1_ch0', 'esp_ch2_ch1', 'esp_ch3_ch2', 'coer_ch1_ch2', 'bpf_hz'])

GRUPOS = {
    'nivel': [n for n in NOMES if n.startswith('nivel')],
    'bomba': ['bpf_hz'],
    'forma': [n for n in NOMES if n.startswith(('rel_', 'centroide'))],
    'espacial': ['esp_ch1_ch0', 'esp_ch2_ch1', 'esp_ch3_ch2', 'coer_ch1_ch2'],
}
GRUPOS['forma+espacial'] = GRUPOS['forma'] + GRUPOS['espacial']
GRUPOS['tudo_menos_nivel_bomba'] = GRUPOS['forma+espacial']
GRUPOS['tudo'] = NOMES

def janela(seg_counts):
    """seg_counts: (8192, 4) em contagens int. Retorna vetor de caracteristicas (float64)."""
    x = seg_counts.astype(np.float64) * (1.2 / (GANHO * 2 ** 23))      # volts
    P = np.zeros((len(F), 4)); C12 = np.zeros(len(F), complex)
    nq = 0
    for q in range(0, QUADROS_POR_JANELA, PASSO_QUADRO):
        nq += 1
        fr = x[q * NFFT:(q + 1) * NFFT]
        fr = fr - fr.mean(axis=0)                                      # DC por quadro
        X = np.fft.rfft(fr * JAN[:, None], axis=0)
        P += np.abs(X) ** 2
        C12 += X[:, 1] * np.conj(X[:, 2])
    P /= nq; C12 /= nq
    v = []
    tot = P[ITOT].sum(axis=0) + EPS
    v += list(np.log10(tot))                                           # nivel (log potencia total)
    for c in range(4):
        v += [np.log10(P[ib, c].sum() / tot[c] + EPS) for ib in IB]   # potencia relativa por banda
    v += list((F[ITOT, None] * P[ITOT]).sum(axis=0) / tot)             # centroide (Hz)
    e = P[IESP].sum(axis=0) + EPS
    v += [np.log10(e[1] / e[0]), np.log10(e[2] / e[1]), np.log10(e[3] / e[2])]
    coer = np.abs(C12[IESP]) ** 2 / (P[IESP, 1] * P[IESP, 2] + EPS)
    v.append(coer.mean())
    k = IBPF[np.argmax(P[IBPF, 0])]                                    # pico da BPF no CH0
    a, b, g = np.log(P[k - 1, 0] + EPS), np.log(P[k, 0] + EPS), np.log(P[k + 1, 0] + EPS)
    den = a - 2 * b + g
    d = 0.5 * (a - g) / den if den != 0 else 0.0
    v.append((k + d) * FS / NFFT)
    return np.array(v)

def sessao(x):
    N = NFFT * QUADROS_POR_JANELA
    n = len(x) // N
    M = np.array([janela(x[i * N:(i + 1) * N]) for i in range(n)])
    t_min = (np.arange(n) + 0.5) * N / FS / 60
    return M, t_min
