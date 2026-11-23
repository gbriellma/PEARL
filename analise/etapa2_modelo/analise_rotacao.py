"""Tarefa 2: diferenca entre classes com e sem pareamento por rotacao + testes de sanidade."""
import json, numpy as np
from sklearn.linear_model import LogisticRegression
from sklearn.preprocessing import StandardScaler
from sklearn.pipeline import make_pipeline
from sklearn.model_selection import cross_val_score, StratifiedKFold
from dados_janelas import carregar
import features as fe
X, y, seg, t, rpm, nomes = carregar()
out = {'n_janelas': {s: int((seg == s).sum()) for s in np.unique(seg)},
       'rpm_faixa': {s: [float(np.percentile(rpm[seg == s], 5)), float(np.percentile(rpm[seg == s], 95))] for s in np.unique(seg)}}
print('janelas', out['n_janelas']); print('rpm p5-p95', {k: [round(a) for a in v] for k, v in out['rpm_faixa'].items()})

def d_cohen(a, b):
    s = np.sqrt((a.var(ddof=1) + b.var(ddof=1)) / 2) + 1e-12; return (a.mean() - b.mean()) / s
# pareamento: S x cada segmento de vazamento, em caixas de 50 rpm com >=10 janelas de cada lado
pare = {}
for v in ('V1', 'V2a', 'V2b'):
    bins = np.arange(3900, 5500, 50); res = {n: [] for n in nomes}; wsum = 0; nb = 0
    for lo in bins:
        a = (seg == 'S') & (rpm >= lo) & (rpm < lo + 50); b = (seg == v) & (rpm >= lo) & (rpm < lo + 50)
        if a.sum() >= 10 and b.sum() >= 10:
            nb += 1; w = min(a.sum(), b.sum()); wsum += w
            for j, n in enumerate(nomes): res[n].append((d_cohen(X[b, j], X[a, j]), w))
    if nb == 0: pare[v] = None; print(f'{v}: sem sobreposicao de rotacao com S'); continue
    dpar = {n: float(sum(d * w for d, w in res[n]) / wsum) for n in nomes}
    dsem = {n: float(d_cohen(X[seg == v, j], X[seg == 'S', j])) for j, n in enumerate(nomes)}
    pare[v] = dict(caixas=nb, janelas_min=int(wsum), d_pareado=dpar, d_sem_pareamento=dsem)
    top = sorted(dpar, key=lambda n: -abs(dpar[n]))[:8]
    print(f'\n{v} x S pareado por rotacao ({nb} caixas de 50 rpm): top |d| pareado (d sem pareamento entre parenteses)')
    for n in top: print(f'   {n:16s} d={dpar[n]:+6.2f}  ({dsem[n]:+6.2f})')
out['pareamento'] = pare
# consistencia de sinal: mesma direcao em V1, V2a, V2b?
print('\nCaracteristicas com o MESMO sinal de d (vazamento - S) nos tres segmentos de vazamento, sem pareamento, |d|>0.8 em todos:')
cons = []
for j, n in enumerate(nomes):
    ds = [d_cohen(X[seg == v, j], X[seg == 'S', j]) for v in ('V1', 'V2a', 'V2b')]
    if (all(d > 0.8 for d in ds) or all(d < -0.8 for d in ds)): cons.append((n, ds))
for n, ds in cons: print(f'   {n:16s} ' + ' '.join(f'{d:+6.2f}' for d in ds))
out['consistentes'] = {n: [float(a) for a in ds] for n, ds in cons}
# sanidade: identificar o segmento (4 classes) e embaralhar rotulos
cv = StratifiedKFold(5, shuffle=True, random_state=0)
clf = make_pipeline(StandardScaler(), LogisticRegression(max_iter=2000))
acc_seg = cross_val_score(clf, X, seg, cv=cv, scoring='balanced_accuracy').mean()
rng = np.random.default_rng(0)
acc_rand = cross_val_score(clf, X, rng.permutation(y), cv=cv, scoring='balanced_accuracy').mean()
print(f'\nSanidade (janelas sorteadas, so para diagnostico): identificar o SEGMENTO bal.acc={acc_seg:.3f} | rotulos embaralhados bal.acc={acc_rand:.3f}')
out['sanidade'] = dict(identificar_segmento_bal_acc=float(acc_seg), rotulos_embaralhados_bal_acc=float(acc_rand))
json.dump(out, open('resultados/analise_rotacao.json', 'w'), indent=1)
