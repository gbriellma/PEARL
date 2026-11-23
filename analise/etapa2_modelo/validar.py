"""Tarefa 3: modelos x grupos de caracteristicas, validacao com sessao de vazamento + bloco de S fora.

Dobra k: teste = segmento de vazamento k (V1, V2a ou V2b) + bloco temporal k da sessao S (tercos);
treino = os outros segmentos de vazamento + os outros blocos de S, menos 30 s de folga junto ao bloco de teste.
"""
import json, numpy as np
from sklearn.linear_model import LogisticRegression
from sklearn.ensemble import RandomForestClassifier
from sklearn.preprocessing import StandardScaler
from sklearn.pipeline import make_pipeline
from dados_janelas import carregar
import features as fe
X, y, seg, t, rpm, nomes = carregar()
idx = {n: i for i, n in enumerate(nomes)}
tS = t[seg == 'S']; cortes = np.quantile(tS, [0, 1 / 3, 2 / 3, 1.0]); cortes[-1] += 1e-6
blocoS = np.full(len(t), -1)
for b in range(3): blocoS[(seg == 'S') & (t >= cortes[b]) & (t < cortes[b + 1])] = b
FOLGA = 0.5  # min

class Limiar:
    """Limiar numa unica caracteristica, direcao e corte escolhidos no treino (max. balanced accuracy)."""
    def __init__(self, col): self.col = col
    def fit(self, X, y):
        v = X[:, 0]; best = (-1, 0, 1)
        for c in np.quantile(v, np.linspace(0.01, 0.99, 197)):
            for s in (1, -1):
                p = (s * (v - c) > 0).astype(int)
                ba = 0.5 * ((p[y == 1] == 1).mean() + (p[y == 0] == 0).mean())
                if ba > best[0]: best = (ba, c, s)
        _, self.c, self.s = best; return self
    def predict(self, X): return (self.s * (X[:, 0] - self.c) > 0).astype(int)

MODELOS = {
    'limiar': lambda: None,
    'logistica': lambda: make_pipeline(StandardScaler(), LogisticRegression(C=0.1, max_iter=3000)),
    'rf': lambda: RandomForestClassifier(100, max_depth=4, min_samples_leaf=20, random_state=0, n_jobs=2),
}
CASOS = [('limiar', ['nivel_ch1']), ('limiar', ['bpf_hz']), ('limiar', ['esp_ch3_ch2']),
         ('logistica', fe.GRUPOS['nivel']), ('logistica', fe.GRUPOS['bomba']), ('logistica', fe.GRUPOS['espacial']),
         ('logistica', fe.GRUPOS['forma']), ('logistica', fe.GRUPOS['forma+espacial']), ('logistica', fe.GRUPOS['tudo']),
         ('rf', fe.GRUPOS['espacial']), ('rf', fe.GRUPOS['forma+espacial']), ('rf', fe.GRUPOS['tudo'])]
NOME_GRUPO = {tuple(v): k for k, v in fe.GRUPOS.items()}

def metricas(yt, yp):
    rec = (yp[yt == 1] == 1).mean() if (yt == 1).any() else np.nan
    esp = (yp[yt == 0] == 0).mean() if (yt == 0).any() else np.nan
    return dict(recall=float(rec), especificidade=float(esp), bal_acc=float(np.nanmean([rec, esp])))

def suavizar(yp, k=5):
    """maioria das ultimas k decisoes (~5 s), como faria o firmware"""
    out = yp.copy()
    for i in range(len(yp)): out[i] = int(yp[max(0, i - k + 1):i + 1].mean() > 0.5)
    return out

res = []
for modelo, cols in CASOS:
    ci = [idx[c] for c in cols]; dobras = []
    for k, V in enumerate(('V1', 'V2a', 'V2b')):
        te = (seg == V) | (blocoS == k)
        perto = (seg == 'S') & (t >= cortes[k] - FOLGA) & (t < cortes[k + 1] + FOLGA)
        tr = ~te & ~perto
        m = Limiar(cols[0]) if modelo == 'limiar' else MODELOS[modelo]()
        m.fit(X[tr][:, ci], y[tr]); yp = m.predict(X[te][:, ci])
        # ordem temporal dentro de cada segmento para suavizar
        yt = y[te]; st = seg[te]; tt = t[te]; ys = np.empty_like(yp)
        for s in np.unique(st):
            mm = st == s; o = np.argsort(tt[mm]); tmp = np.empty(mm.sum(), int); tmp[o] = suavizar(yp[mm][o]); ys[mm] = tmp
        ini = tt < 3.0
        dobras.append(dict(teste=f'{V}+S_bloco{k}', **metricas(yt, yp),
                           suav=metricas(yt, ys), inicio_3min=metricas(yt[ini], yp[ini]) if ini.any() else None))
    ba = [d['bal_acc'] for d in dobras]; bas = [d['suav']['bal_acc'] for d in dobras]
    g = NOME_GRUPO.get(tuple(cols), cols[0])
    res.append(dict(modelo=modelo, grupo=g, n_caract=len(cols), dobras=dobras,
                    bal_acc_media=float(np.mean(ba)), bal_acc_dp=float(np.std(ba)), bal_acc_suav_media=float(np.mean(bas))))
    print(f"{modelo:9s} {g:24s} bal.acc {np.mean(ba):.3f}±{np.std(ba):.3f}  suav5 {np.mean(bas):.3f} | " +
          ' '.join(f"[{d['teste'][:3]} rec {d['recall']:.2f} esp {d['especificidade']:.2f}]" for d in dobras))
json.dump(res, open('resultados/validacao.json', 'w'), indent=1)
