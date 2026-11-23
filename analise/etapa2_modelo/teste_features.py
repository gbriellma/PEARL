"""Sanidade das caracteristicas com sinais conhecidos."""
import numpy as np
from config import *
import features as fe
rng = np.random.default_rng(1)
N = NFFT * QUADROS_POR_JANELA; t = np.arange(N) / FS
volt2cnt = (GANHO * 2 ** 23) / 1.2
ok = True
# 1) tom de 400 Hz no CH0 -> bpf ~ 400 Hz; centroide do CH0 ~ 400 Hz
s0 = 5e-3 * np.sin(2 * np.pi * 400.3 * t)
X = np.stack([s0, 1e-4 * rng.standard_normal(N), 1e-4 * rng.standard_normal(N), 1e-4 * rng.standard_normal(N)], 1)
v = dict(zip(fe.NOMES, fe.janela(np.round(X * volt2cnt))))
print('bpf', v['bpf_hz'], 'centroide_ch0', v['centroide_ch0']); ok &= abs(v['bpf_hz'] - 400.3) < 1.5 and abs(v['centroide_ch0'] - 400) < 5
# 2) CH2 = CH1 (mesmo sinal) -> coerencia ~1 e esp_ch2_ch1 ~ 0 ; independentes -> coerencia pequena
w = 1e-3 * rng.standard_normal(N)
X = np.stack([w, w, w, 2 * w], 1); v = dict(zip(fe.NOMES, fe.janela(np.round(X * volt2cnt))))
print('coer igual', v['coer_ch1_ch2'], 'esp21', v['esp_ch2_ch1'], 'esp32', v['esp_ch3_ch2']); ok &= v['coer_ch1_ch2'] > 0.99 and abs(v['esp_ch2_ch1']) < 1e-6 and abs(v['esp_ch3_ch2'] - np.log10(4)) < 0.01
X = 1e-3 * rng.standard_normal((N, 4)); v = dict(zip(fe.NOMES, fe.janela(np.round(X * volt2cnt))))
print('coer indep', v['coer_ch1_ch2']); ok &= v['coer_ch1_ch2'] < 0.25
# 3) dobrar a amplitude muda so o nivel (+0.602), nao a forma
X = 1e-3 * rng.standard_normal((N, 4)); a = fe.janela(np.round(X * volt2cnt)); b = fe.janela(np.round(2 * X * volt2cnt))
dn = b[:4] - a[:4]; dr = np.abs(b[4:] - a[4:]).max()
print('delta nivel', dn, 'max delta resto', dr); ok &= np.allclose(dn, np.log10(4), atol=1e-3) and dr < 1e-3
print('PASSOU' if ok else 'FALHOU')
