"""Fluxo continuo: sessao inteira pelo Detector C++ x caracteristicas do Python (mesmas janelas)."""
import sys, os, glob, json, subprocess, numpy as np
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
from config import *
from leitor_bin import ler_partes
nome = sys.argv[1]; exe = sys.argv[2]; tmp = os.path.expanduser(f'~/fluxo_{nome}.i32')
x, info, _ = ler_partes(sorted(glob.glob(os.path.join(DADOS, SESSOES[nome]['glob']))))
x.astype('<i4').tofile(tmp)
out = subprocess.run([exe, 'fluxo', tmp], capture_output=True, text=True, check=True).stdout
c = np.loadtxt(out.splitlines()); os.remove(tmp)
d = np.load(f'resultados/feat_{nome}.npz'); nomes = list(d['nomes']); M = d['M']; t = d['t_min']
m = json.load(open('resultados/modelo_final.json'))
ci = [nomes.index(k) for k in m['caracteristicas']]
z = m['intercepto'] + ((M[:, ci] - m['media']) / m['desvio']) @ np.array(m['pesos']); p = 1 / (1 + np.exp(-z))
n = min(len(c), len(p))
dif = np.abs(c[:n, :3] - M[:n, ci]).max(); dp = np.abs(c[:n, 4] - p[:n]).max()
print(f'{nome}: janelas C++ {len(c)} / Python {len(p)} | max dif caract {dif:.2e} prob {dp:.2e} | decisoes inst. iguais {np.mean((c[:n,4]>.5)==(p[:n]>.5))*100:.2f}%')
lig, aq, vaz = c[:, 5].astype(bool), c[:, 6].astype(bool), c[:, 7].astype(bool)
print(f'   bomba desligada {np.sum(~lig)} janelas | aquecendo {aq.sum()} | alarme final (vazamento) {vaz[lig & ~aq].mean()*100:.1f}% das janelas validas')
for a, b in [(0, 1), (1, 2), (2, 3), (3, 5), (5, 10), (10, 20), (20, 40)]:
    mm = (t[:n] >= a) & (t[:n] < b) & lig[:n] & ~aq[:n]
    if mm.any(): print(f'      {a:>2}-{b:<2} min: alarme {vaz[:n][mm].mean()*100:5.1f}%  (n={mm.sum()})')
json.dump(dict(sessao=nome, janelas=int(len(c)), max_dif_caract=float(dif), max_dif_prob=float(dp),
               alarme_pct=float(vaz[lig & ~aq].mean() * 100)), open(f'resultados/teste_fluxo_{nome}.json', 'w'))
