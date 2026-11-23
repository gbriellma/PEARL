"""Teste de troca de classificacao: emenda trechos sorteados de sessoes com/sem vazamento num fluxo unico
e passa pelo Detector C++ (o mesmo codigo do firmware), amostra por amostra.

Modo 'final'  : modelo final (treinado com tudo)            -> trechos de qualquer parte (DENTRO da amostra).
Modo 'metade' : modelo treinado so com a 1a metade de cada sessao -> trechos so da 2a metade (fora do treino no tempo).
Modo 'semV1'/'semV2': modelo treinado SEM aquela sessao de vazamento (e so com a 1a metade da S);
                      trechos de vazamento so dela, trechos sem vazamento so da 2a metade da S (sessao inedita).
Uso: python3 teste_emenda/emenda.py <modo> <semente>
"""
import sys, os, json, shutil, subprocess, numpy as np
BASE = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); sys.path.insert(0, BASE); os.chdir(BASE)
from config import *
from sklearn.linear_model import LogisticRegression
from sklearn.preprocessing import StandardScaler
from dados_janelas import carregar
modo, semente = sys.argv[1], int(sys.argv[2]); rng = np.random.default_rng(semente)
CACHE = os.path.expanduser('~/cache'); N = NFFT * QUADROS_POR_JANELA; TJ = N / FS
CLASSE = {'V1': 1, 'S': 0, 'V2': 1}
METADE = {'V1': 16.0, 'S': 15.5, 'V2': 16.5}      # minuto que divide cada sessao (2a metade = teste)

def faixas(nome):
    """intervalos (min) permitidos para sortear trechos"""
    ini = {'V1': 2.0, 'S': 2.0, 'V2': EVENTO_V2_MIN + 0.5}[nome]
    fim = len(np.load(f'{CACHE}/{nome}.npy', mmap_mode='r')) / FS / 60 - 0.2
    if modo.endswith('_Sinicio') and nome == 'S': return ini, METADE['S'] - 0.5      # S do inicio (rotacao mais alta)
    if modo == 'metade' or (modo.startswith('sem') and nome == 'S'): ini = max(ini, METADE[nome] + 0.5)
    return ini, fim

# ---- modelo e binario ----
exe = os.path.expanduser('~/teste_host')
if modo != 'final':
    X, y, seg, t, rpm, nomes = carregar(); cols = ['esp_ch1_ch0', 'esp_ch2_ch1', 'esp_ch3_ch2']; ci = [nomes.index(c) for c in cols]
    lim = np.array([METADE['V2' if s.startswith('V2') else s] for s in seg])
    if modo == 'metade': tr = t < lim - 0.5
    else:
        fora = modo[3:5]                                  # 'V1' ou 'V2'
        trS = (t > METADE['S'] + 0.5) if modo.endswith('_Sinicio') else (t < METADE['S'] - 0.5)
        tr = ((seg == 'S') & trS) | ((seg != 'S') & ~np.char.startswith(seg.astype(str), fora))
    sc = StandardScaler().fit(X[tr][:, ci]); lr = LogisticRegression(C=0.1, max_iter=3000).fit(sc.transform(X[tr][:, ci]), y[tr])
    d = os.path.expanduser(f'~/build_{modo}'); os.makedirs(d, exist_ok=True)
    h = open('tinyml/pearl_modelo_gerado.h').read()
    f = lambda v: ', '.join(f'{a:.9g}f' for a in v)
    import re
    h = re.sub(r'MEDIA\[N_CARACT\] = \{[^}]*\}', f'MEDIA[N_CARACT] = {{{f(sc.mean_)}}}', h)
    h = re.sub(r'DESVIO\[N_CARACT\] = \{[^}]*\}', f'DESVIO[N_CARACT] = {{{f(sc.scale_)}}}', h)
    h = re.sub(r'PESO\[N_CARACT\] = \{[^}]*\}', f'PESO[N_CARACT] = {{{f(lr.coef_[0])}}}', h)
    h = re.sub(r'INTERCEPTO = [^;]*;', f'INTERCEPTO = {lr.intercept_[0]:.9g}f;', h)
    open(f'{d}/pearl_modelo_gerado.h', 'w').write(h)
    for a in ('pearl_tinyml.hpp', 'teste_host.cpp'): shutil.copy(f'tinyml/{a}', d)
    exe = f'{d}/teste_host'
    subprocess.run(['g++', '-O2', '-std=c++17', f'{d}/teste_host.cpp', '-o', exe], check=True)

# ---- sorteio dos trechos: classes alternadas, 12 trechos de 1 a 4 min ----
trechos, partes = [], []; classe = int(rng.integers(2)); pos = 0
for k in range(12):
    nome = 'S' if classe == 0 else (modo[3:5] if modo.startswith('sem') else str(rng.choice(['V1', 'V2'])))
    ini, fim = faixas(nome); dur = float(rng.uniform(1, 4)); t0 = float(rng.uniform(ini, fim - dur))
    a = int(t0 * 60 * FS); b = a + int(dur * 60 * FS)
    partes.append(np.load(f'{CACHE}/{nome}.npy', mmap_mode='r')[a:b])
    trechos.append(dict(sessao=nome, classe=classe, origem_min=[round(t0, 2), round(t0 + dur, 2)], ini_s=pos / FS, fim_s=(pos + b - a) / FS))
    pos += b - a; classe = 1 - classe
tmp = os.path.expanduser(f'~/emenda_{modo}_{semente}.i32')
np.concatenate(partes).astype('<i4').tofile(tmp)
out = subprocess.run([exe, 'fluxo', tmp], capture_output=True, text=True, check=True).stdout; os.remove(tmp)
r = np.loadtxt(out.splitlines()); tw = (np.arange(len(r)) + 1) * TJ     # instante em que cada decisao sai (fim da janela)
prob, aq, vaz = r[:, 4], r[:, 6].astype(bool), r[:, 7].astype(bool)
verdade = np.array([next(s['classe'] for s in trechos if s['ini_s'] <= tt - TJ / 2 < s['fim_s'] or s is trechos[-1]) for tt in tw])
res = []
for s in trechos:
    m = (tw > s['ini_s']) & (tw <= s['fim_s'] + TJ) & ~aq
    if not m.any(): s.update(latencia_s=None, acerto_pos10s=None); continue
    ok = vaz[m] == bool(s['classe']); tt = tw[m] - s['ini_s']
    # latencia: primeira decisao a partir da qual fica correta ate o fim do trecho
    lat = None
    for i in range(len(ok)):
        if ok[i:].all(): lat = float(tt[i]); break
    s.update(latencia_s=lat, acerto_pos10s=float(ok[tt > 10].mean()) if (tt > 10).any() else None, decisoes=int(m.sum()))
valid = ~aq
resumo = dict(modo=modo, semente=semente, acerto_geral=float((vaz[valid] == verdade[valid].astype(bool)).mean()),
              latencias_s=[s['latencia_s'] for s in trechos], trechos=trechos)
json.dump(resumo, open(f'teste_emenda/resultado_{modo}_{semente}.json', 'w'), indent=1)
np.savez(f'teste_emenda/serie_{modo}_{semente}.npz', tw=tw, prob=prob, vaz=vaz, aq=aq, verdade=verdade)
print(f"[{modo} seed {semente}] acerto geral (fora do aquecimento) {resumo['acerto_geral']*100:.1f}%")
for s in trechos:
    print(f"   {s['ini_s']/60:5.1f}-{s['fim_s']/60:5.1f} min  {s['sessao']:2s} classe {s['classe']}  origem {s['origem_min']}  "
          f"latencia {('%.1f s' % s['latencia_s']) if s['latencia_s'] is not None else 'NUNCA/aquec.':>12}  acerto(>10 s) {s['acerto_pos10s']}")
