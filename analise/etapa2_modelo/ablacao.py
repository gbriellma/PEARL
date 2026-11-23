"""Ablacoes do modelo espacial: sem coerencia; sem V2b no treino; C de regularizacao."""
import json, numpy as np
from sklearn.linear_model import LogisticRegression
from sklearn.preprocessing import StandardScaler
from sklearn.pipeline import make_pipeline
from dados_janelas import carregar
X, y, seg, t, rpm, nomes = carregar(); idx = {n: i for i, n in enumerate(nomes)}
tS = t[seg == 'S']; cortes = np.quantile(tS, [0, 1/3, 2/3, 1.0]); cortes[-1] += 1e-6
blocoS = np.full(len(t), -1)
for b in range(3): blocoS[(seg == 'S') & (t >= cortes[b]) & (t < cortes[b+1])] = b
def avaliar(cols, C=0.1, excluir_treino=()):
    ci = [idx[c] for c in cols]; ba = []; det = []
    for k, V in enumerate(('V1', 'V2a', 'V2b')):
        te = (seg == V) | (blocoS == k)
        tr = ~te & ~((seg == 'S') & (t >= cortes[k]-.5) & (t < cortes[k+1]+.5))
        for e in excluir_treino: tr &= seg != e
        m = make_pipeline(StandardScaler(), LogisticRegression(C=C, max_iter=3000)).fit(X[tr][:, ci], y[tr])
        p = m.predict(X[te][:, ci]); yt = y[te]
        rec, esp = (p[yt == 1] == 1).mean(), (p[yt == 0] == 0).mean(); ba.append((rec + esp) / 2); det.append(f'{V}: rec {rec:.2f} esp {esp:.2f}')
    return np.mean(ba), np.std(ba), det
E = ['esp_ch1_ch0', 'esp_ch2_ch1', 'esp_ch3_ch2', 'coer_ch1_ch2']
casos = {'espacial (4)': (E, {}), 'sem coerencia (3)': (E[:3], {}), 'so esp_ch3_ch2 + esp_ch2_ch1': (['esp_ch2_ch1', 'esp_ch3_ch2'], {}),
         'espacial, sem V2b no treino': (E, dict(excluir_treino=('V2b',))), 'espacial C=1': (E, dict(C=1.0)), 'espacial C=0.01': (E, dict(C=0.01))}
out = {}
for n, (c, kw) in casos.items():
    m, s, d = avaliar(c, **kw); out[n] = dict(bal_acc=float(m), dp=float(s), dobras=d)
    print(f'{n:32s} {m:.3f}±{s:.3f}  ' + ' | '.join(d))
json.dump(out, open('resultados/ablacao.json', 'w'), indent=1)

print('\n--- rotacao como covariavel ---')
for n, c in {'espacial(3) + bpf_hz': E[:3] + ['bpf_hz'], 'espacial(4) + bpf_hz': E + ['bpf_hz']}.items():
    m, s, d = avaliar(c); out[n] = dict(bal_acc=float(m), dp=float(s), dobras=d)
    print(f'{n:32s} {m:.3f}±{s:.3f}  ' + ' | '.join(d))
# alarmes na S por faixa de rotacao (modelo espacial(3) treinado sem a S de teste)
print('\nS: taxa de alarme x rotacao (dobra V1: treino V2a+V2b+S blocos 1-2)')
ci = [idx[c] for c in E[:3]]
te = (blocoS == 0); tr = (seg != 'V1') & (blocoS != 0) & ~((seg == 'S') & (t < cortes[1] + .5))
mdl = make_pipeline(StandardScaler(), LogisticRegression(C=0.1, max_iter=3000)).fit(X[tr][:, ci], y[tr])
p = mdl.predict(X[te][:, ci]); r = rpm[te]
for a, b in [(4000, 4300), (4300, 4400), (4400, 4500), (4500, 5300)]:
    mm = (r >= a) & (r < b)
    if mm.any(): print(f'   {a}-{b} rpm: alarme {p[mm].mean():.2f} (n={mm.sum()})')
print('rpm treino S:', np.percentile(rpm[tr & (seg=="S")], [5, 95]).round(), ' rpm V1:', np.percentile(rpm[seg=="V1"], [5, 95]).round())
json.dump(out, open('resultados/ablacao.json', 'w'), indent=1)
