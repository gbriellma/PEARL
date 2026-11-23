"""Resumo da etapa 1: evolucao temporal, relacao com a rotacao e separacao sessao x classe."""
import csv, json, numpy as np
S = {'2026-11-22_S0002': 'V1', '2026-11-22_S0001E002': 'S', '2026-11-22_S0002E002': 'V2'}
d = {}
for sid, nome in S.items():
    r = list(csv.DictReader(open(f'resultados/{sid}_janelas.csv')))
    d[nome] = {k: np.array([float(x[k]) for x in r]) for k in r[0]}
FAIXAS = [(0, 2), (2, 5), (5, 10), (10, 20), (20, 33)]
feats = ['rpm'] + [f'rms_ch{c}_mV' for c in range(4)] + [f'piso_ch{c}_dB' for c in range(4)] + \
        [f'rede_ch{c}_dB' for c in range(4)] + [f'centroide_ch{c}_hz' for c in (1, 2)] + ['razao_piso_ch2_ch1_dB']
print("== Evolucao no tempo (mediana por faixa de minutos) ==")
for f in ['rpm', 'rms_ch1_mV', 'rms_ch3_mV', 'piso_ch1_dB', 'piso_ch2_dB', 'rede_ch1_dB', 'razao_piso_ch2_ch1_dB']:
    print(f"\n{f}")
    for n in ('V1', 'S', 'V2'):
        t = d[n]['t_min']
        print(f"  {n:2s}: " + "  ".join(f"{a:>2}-{b:<2}:{np.median(d[n][f][(t>=a)&(t<b)]):8.2f}" for a, b in FAIXAS))
print("\n== Correlacao (Spearman) com a rotacao, dentro de cada sessao ==")
def spear(a, b):
    ra = np.argsort(np.argsort(a)); rb = np.argsort(np.argsort(b)); return np.corrcoef(ra, rb)[0, 1]
for f in ['rms_ch0_mV', 'rms_ch1_mV', 'rms_ch2_mV', 'rms_ch3_mV', 'piso_ch1_dB', 'piso_ch2_dB']:
    print(f"  {f:14s} " + "  ".join(f"{n}: {spear(d[n]['rpm'], d[n][f]):+.2f}" for n in ('V1', 'S', 'V2')))
print("\n== Regime (t >= 10 min): diferenca entre sessoes em unidades de desvio-padrao intra-sessao ==")
print("   (d_mesma_classe = |V1-V2| ; d_classe = |S - media(V1,V2)| ; razao = d_classe/d_mesma_classe)")
out = {}
for f in feats:
    m = {}; sd = []
    for n in ('V1', 'S', 'V2'):
        v = d[n][f][d[n]['t_min'] >= 10]; m[n] = np.median(v); sd.append(np.std(v))
    s = np.mean(sd) + 1e-12
    dm = abs(m['V1'] - m['V2']) / s; dc = abs(m['S'] - (m['V1'] + m['V2']) / 2) / s
    entre = min(m['V1'], m['V2']) < m['S'] < max(m['V1'], m['V2'])
    out[f] = dict(V1=m['V1'], S=m['S'], V2=m['V2'], d_mesma=dm, d_classe=dc, S_entre_os_V=bool(entre))
    print(f"  {f:22s} V1={m['V1']:9.2f} S={m['S']:9.2f} V2={m['V2']:9.2f} | d_mesma={dm:6.1f} d_classe={dc:6.1f} razao={dc/max(dm,1e-9):5.2f} {'S ENTRE os V' if entre else ''}")
json.dump(out, open('resultados/etapa1_resumo.json', 'w'), indent=1, default=float)
