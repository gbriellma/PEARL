"""Figura: (a-c) detector final nas 3 sessoes (C++, dentro da amostra); (d) emenda com sessao inedita;
(e) emenda com S do inicio (rotacao mais alta) - caso que falha."""
import os, sys, json, subprocess, numpy as np, matplotlib; matplotlib.use('Agg'); import matplotlib.pyplot as plt
BASE = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); sys.path.insert(0, BASE); os.chdir(BASE)
from config import *
TJ = NFFT * QUADROS_POR_JANELA / FS
fig, ax = plt.subplots(5, 1, figsize=(10, 12), dpi=130)
out = {}
for i, (nome, rot) in enumerate([('V1', 'V1 = S0002 (vazamento)'), ('S', 'S = S0001E002 (sem vazamento)'), ('V2', 'V2 = S0002E002 (vazamento)')]):
    tmp = os.path.expanduser(f'~/s_{nome}.i32'); np.load(os.path.expanduser(f'~/cache/{nome}.npy')).astype('<i4').tofile(tmp)
    r = np.loadtxt(subprocess.run([os.path.expanduser('~/teste_host'), 'fluxo', tmp], capture_output=True, text=True, check=True).stdout.splitlines()); os.remove(tmp)
    t = (np.arange(len(r)) + 1) * TJ / 60; lig, aq, vaz = r[:, 5] > 0, r[:, 6] > 0, r[:, 7] > 0; m = lig & ~aq
    out[nome] = dict(alarme_pct=float(vaz[m].mean() * 100), janelas=int(m.sum()))
    a = ax[i]; a.plot(t, r[:, 4], lw=.6, c='gray', label='probabilidade (janela)')
    a.fill_between(t, 0, 1, where=vaz, color='#d62728', alpha=.25, step='post', label='decisão final = VAZAMENTO')
    a.fill_between(t, 0, 1, where=aq | ~lig, color='#7f7f7f', alpha=.15, step='post', label='bomba desligada / aquecendo')
    a.set_title(f'({"abc"[i]}) {rot} — alarme em {out[nome]["alarme_pct"]:.1f}% das decisões válidas (DENTRO da amostra de treino)', fontsize=8)
    a.set_ylim(-.02, 1.02); a.set_ylabel('P(vazamento)'); a.set_xlabel('tempo (min)'); a.grid(alpha=.3)
ax[0].legend(fontsize=6, loc='center right')
for k, (arq, tit) in enumerate([('semV1_1', '(d) Emenda: V1 inédita + S da 2ª metade (~4220 rpm); modelo treinado sem V1 e com a S da 1ª metade'),
                                ('semV1_Sinicio_1', '(e) Emenda: V1 inédita + S do início (~4350 rpm); modelo treinado sem V1 e com a S do final — FALHA')]):
    d = np.load(f'teste_emenda/serie_{arq}.npz'); j = json.load(open(f'teste_emenda/resultado_{arq}.json'))
    a = ax[3 + k]; t = d['tw'] / 60
    a.fill_between(t, 0, 1, where=d['verdade'] > 0, color='#1f77b4', alpha=.12, step='pre', label='verdade: trecho COM vazamento')
    a.plot(t, d['prob'], lw=.6, c='gray'); a.step(t, d['vaz'].astype(float), where='post', c='#d62728', lw=1.2, label='decisão final')
    a.set_title(f'{tit}\nacerto {j["acerto_geral"]*100:.1f}% (fora do aquecimento)', fontsize=8)
    a.set_ylim(-.05, 1.05); a.set_ylabel('P / decisão'); a.set_xlabel('tempo (min)'); a.grid(alpha=.3); a.legend(fontsize=6, loc='center right')
fig.text(.01, .003, 'Detector C++ (tinyml/pearl_tinyml.hpp) amostra a amostra; janelas de 1,049 s; decisão = maioria de 5; 60 s de aquecimento. Script: teste_emenda/figura.py', fontsize=6)
fig.tight_layout(rect=(0, .01, 1, 1)); fig.savefig('figuras/teste_emenda.png'); json.dump(out, open('teste_emenda/sessoes_final.json', 'w'), indent=1)
print(out)
