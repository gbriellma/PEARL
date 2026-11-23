import json, numpy as np
from sklearn.linear_model import LogisticRegression
from sklearn.preprocessing import StandardScaler
from sklearn.pipeline import make_pipeline
from dados_janelas import carregar
import features as fe
X, y, seg, t, rpm, nomes = carregar(); idx = {n: i for i, n in enumerate(nomes)}
cols = fe.GRUPOS['espacial']; ci = [idx[c] for c in cols]
r = json.load(open('resultados/validacao.json'))
for e in r:
    if e['modelo'] == 'logistica' and e['grupo'] == 'espacial':
        for d in e['dobras']: print('inicio 3 min', d['teste'], d['inicio_3min'])
def spear(a, b):
    ra = np.argsort(np.argsort(a)); rb = np.argsort(np.argsort(b)); return np.corrcoef(ra, rb)[0, 1]
print('\nmediana por segmento e correlacao com rotacao dentro do segmento:')
for c in cols:
    j = idx[c]
    print(f'  {c:14s} ' + '  '.join(f"{s}: {np.median(X[seg==s,j]):+.3f} (rho {spear(rpm[seg==s], X[seg==s,j]):+.2f})" for s in ('V1','V2a','V2b','S')))
# falsos alarmes na sessao S ao longo do tempo (modelo treinado SEM o trecho testado de S): dobra por minuto
print('\nS: taxa de alarme por faixa de tempo (modelo treinado com V1+V2 e S fora da faixa +-0.5 min):')
m = make_pipeline(StandardScaler(), LogisticRegression(C=0.1, max_iter=3000))
for a, b in [(0.45, 1), (1, 2), (2, 3), (3, 5), (5, 10), (10, 20), (20, 31)]:
    te = (seg == 'S') & (t >= a) & (t < b); tr = ~te & ~((seg == 'S') & (t >= a - .5) & (t < b + .5))
    m.fit(X[tr][:, ci], y[tr]); p = m.predict(X[te][:, ci])
    print(f'   {a:5.2f}-{b:<5} min: alarme {p.mean():.2f}  (rpm mediana {np.median(rpm[te]):.0f}, n={te.sum()})')
