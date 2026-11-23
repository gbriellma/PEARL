"""Figura: razao CH3/CH2 (250-1260 Hz) x rotacao da bomba, por segmento, e fronteira do modelo."""
import json, numpy as np, matplotlib; matplotlib.use('Agg'); import matplotlib.pyplot as plt
from dados_janelas import carregar
X, y, seg, t, rpm, nomes = carregar(); j = nomes.index('esp_ch3_ch2')
cores = {'S': '#1f77b4', 'V1': '#d62728', 'V2a': '#ff7f0e', 'V2b': '#9467bd'}
rot = {'S': 'Sem vazamento (S0001E002)', 'V1': 'Vazamento (S0002)', 'V2a': 'Vazamento (S0002E002, < 2,85 min)', 'V2b': 'Vazamento (S0002E002, > 2,85 min)'}
fig, ax = plt.subplots(figsize=(8, 5), dpi=150)
for s in ('S', 'V1', 'V2a', 'V2b'):
    m = seg == s; ax.scatter(rpm[m], 10 * X[m, j], s=4, alpha=.35, c=cores[s], label=rot[s], rasterized=True)
ax.set_xlabel('Rotação da bomba (rpm, soma harmônica, janelas de 10 s interpoladas)')
ax.set_ylabel('Energia CH3 / CH2, 250–1260 Hz (dB)')
ax.set_title('Razão CH3/CH2 separa as sessões com vazamento, mas cresce com a rotação na sessão sem vazamento', fontsize=9)
ax.legend(fontsize=7, markerscale=3, loc='lower right'); ax.grid(alpha=.3)
fig.text(0.01, 0.005, 'Fonte: ensaio 3 (22/11/2026), BitDogLab + ADS131M04, fs = 7812,5 Hz, janelas de 1,049 s. Script: analise/etapa2_modelo/figura_rotacao.py', fontsize=6)
fig.tight_layout(rect=(0, 0.02, 1, 1)); fig.savefig('figuras/razao_ch3_ch2_x_rotacao.png'); fig.savefig('figuras/razao_ch3_ch2_x_rotacao.pdf')
import csv
with open('figuras/razao_ch3_ch2_x_rotacao.csv', 'w', newline='') as fh:
    w = csv.writer(fh); w.writerow(['segmento', 't_min', 'rpm', 'esp_ch3_ch2_dB'])
    for i in range(len(t)): w.writerow([seg[i], f'{t[i]:.4f}', f'{rpm[i]:.1f}', f'{10*X[i,j]:.4f}'])
print('ok')
