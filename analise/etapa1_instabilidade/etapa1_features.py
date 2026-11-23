"""Etapa 1: caracteristicas por janela de 10 s ao longo de cada sessao.

Pergunta: de onde vem a instabilidade? (transiente inicial e diferenca entre sessoes)
Saida: resultados/<sessao_id>_janelas.csv
"""
import sys, csv, json, glob, os, numpy as np
from leitor_bin import ler_partes, LSB_V

FS = 7812.5; GANHO = 32; JAN_S = 10
BANDA = (250.0, 1260.0)          # banda candidata do Ensaio 2 (EXP-006)
FR_FAIXA = (55.0, 100.0)         # rotacao da bomba: 3300-6000 rpm (Ensaio 2: ~72-83 Hz)
N_HARM = 8

def rotacao(Pw, f):
    """Soma harmonica no espectro branqueado (divisao pela mediana movel)."""
    from scipy.ndimage import median_filter
    w = Pw / (median_filter(Pw, size=201, mode='nearest') + 1e-30)
    df = f[1] - f[0]
    cand = np.arange(*FR_FAIXA, 0.02)
    score = np.zeros_like(cand)
    for k in range(1, N_HARM + 1):
        fk = cand * k
        ok = np.abs(((fk + 30) % 60) - 30) > 1.5           # ignora harmonicos colados na rede
        bins = np.clip(np.round(fk / df).astype(int), 0, len(w) - 1)
        loc = np.maximum.reduce([w[np.clip(bins + d, 0, len(w) - 1)] for d in (-2, -1, 0, 1, 2)])
        score += np.where(ok, np.log(loc), 0.0)
    return float(cand[np.argmax(score)]), float(score.max())

def janelas(x):
    N = int(FS * JAN_S); f = np.fft.rfftfreq(N, 1 / FS); win = np.hanning(N)
    U = (win ** 2).sum() * FS
    lsb = LSB_V(GANHO)
    for w0 in range(0, len(x) - N + 1, N):
        seg = x[w0:w0 + N].astype(np.float64) * lsb
        seg -= seg.mean(axis=0)
        P = np.abs(np.fft.rfft(seg * win[:, None], axis=0)) ** 2 / U   # V^2/Hz (unilateral aprox.)
        P[1:-1] *= 2
        fr, fr_score = rotacao(P[:, 0], f)
        mb = (f >= BANDA[0]) & (f <= BANDA[1])
        perto = lambda base: np.abs(((f + base / 2) % base) - base / 2) <= 3.0
        piso = mb & ~perto(60.0) & ~perto(fr)
        lin = {'t_min': (w0 + N / 2) / FS / 60, 'fr_hz': fr, 'rpm': fr * 60, 'fr_score': fr_score}
        for c in range(4):
            lin[f'rms_ch{c}_mV'] = float(seg[:, c].std() * 1e3)
            lin[f'piso_ch{c}_dB'] = float(10 * np.log10(P[piso, c].mean()))
            lin[f'rede_ch{c}_dB'] = float(10 * np.log10(sum(P[np.abs(f - h) <= 0.3, c].sum() for h in (60, 120, 180)) * (f[1] - f[0]) + 1e-30))
            lin[f'centroide_ch{c}_hz'] = float((f[mb] * P[mb, c]).sum() / P[mb, c].sum())
        lin['razao_piso_ch2_ch1_dB'] = lin['piso_ch2_dB'] - lin['piso_ch1_dB']
        yield lin

if __name__ == '__main__':
    sid, padrao = sys.argv[1], sys.argv[2]
    partes = sorted(glob.glob(padrao))
    x, info, tx = ler_partes(partes)
    os.makedirs('resultados', exist_ok=True)
    linhas = list(janelas(x))
    with open(f'resultados/{sid}_janelas.csv', 'w', newline='') as fh:
        w = csv.DictWriter(fh, fieldnames=list(linhas[0])); w.writeheader(); w.writerows(linhas)
    info.update(sessao_id=sid, partes=[os.path.basename(p) for p in partes], janelas=len(linhas))
    json.dump(info, open(f'resultados/{sid}_info.json', 'w'), indent=1)
    print(json.dumps(info))
