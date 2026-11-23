"""Treina o modelo final (logistica, 3 razoes espaciais, C=0.1) com todas as janelas e gera o C++.

Saidas: resultados/modelo_final.json, tinyml/pearl_modelo_gerado.h, tinyml/vetores_teste.bin/.json
"""
import json, struct, datetime, numpy as np, sklearn
from sklearn.linear_model import LogisticRegression
from sklearn.preprocessing import StandardScaler
from config import *
from dados_janelas import carregar
import features as fe
COLS = ['esp_ch1_ch0', 'esp_ch2_ch1', 'esp_ch3_ch2']; C_REG = 0.1
X, y, seg, t, rpm, nomes = carregar(); ci = [nomes.index(c) for c in COLS]
sc = StandardScaler().fit(X[:, ci]); lr = LogisticRegression(C=C_REG, max_iter=3000).fit(sc.transform(X[:, ci]), y)
w = lr.coef_[0]; b = float(lr.intercept_[0])
cobertura = {str(s): [float(np.percentile(rpm[seg == s], 5)), float(np.percentile(rpm[seg == s], 95))] for s in np.unique(seg)}
modelo = dict(caracteristicas=COLS, media=sc.mean_.tolist(), desvio=sc.scale_.tolist(), pesos=w.tolist(), intercepto=b, C=C_REG,
              n_janelas={str(s): int((seg == s).sum()) for s in np.unique(seg)}, rpm_p5_p95=cobertura,
              limiar_prob=0.5, suavizacao_janelas=5, aquecimento_s=60, limiar_bomba_ligada=LIMIAR_BOMBA_LIGADA,
              sklearn=sklearn.__version__, data=datetime.date.today().isoformat())
json.dump(modelo, open('resultados/modelo_final.json', 'w'), indent=1)
print(json.dumps({k: modelo[k] for k in ('media', 'desvio', 'pesos', 'intercepto', 'n_janelas')}))
f = lambda v: f'{v:.9g}f'
h = f"""// GERADO por analise/etapa2_modelo/treinar_final.py em {modelo['data']} -- NAO EDITAR A MAO.
// Modelo: regressao logistica (C={C_REG}) sobre 3 razoes de energia 250-1260 Hz entre canais vizinhos.
// Treino: sessoes 2026-11-22 (V1=S0002, S=S0001E002, V2=S0002E002), janelas {modelo['n_janelas']}.
// Cobertura de rotacao no treino (p5-p95, rpm): {cobertura}
#pragma once
namespace pearl::tinyml::gerado {{
constexpr int NFFT = {NFFT};
constexpr int QUADROS_POR_JANELA = {QUADROS_POR_JANELA};
constexpr int PASSO_QUADRO = {PASSO_QUADRO};
constexpr float FS_HZ = {f(FS)};
constexpr float LSB_V = {f(1.2 / (GANHO * 2 ** 23))};   // ganho {GANHO}
constexpr int BIN_ESP_INI = {int(fe.IESP[0])}, BIN_ESP_FIM = {int(fe.IESP[-1])};   // {BANDA_ESPACIAL[0]}-{BANDA_ESPACIAL[1]} Hz (inclusivo)
constexpr int BIN_TOT_INI = {int(fe.ITOT[0])}, BIN_TOT_FIM = {int(fe.ITOT[-1])};   // {BANDAS_HZ[0]}-{BANDAS_HZ[-1]} Hz (inclusivo)
constexpr float EPS = {f(EPS)};
constexpr float LIMIAR_BOMBA_LIGADA = {f(LIMIAR_BOMBA_LIGADA)};   // log10(energia total CH0, V^2)
constexpr int N_CARACT = 3;
constexpr float MEDIA[N_CARACT] = {{{', '.join(f(v) for v in sc.mean_)}}};
constexpr float DESVIO[N_CARACT] = {{{', '.join(f(v) for v in sc.scale_)}}};
constexpr float PESO[N_CARACT] = {{{', '.join(f(v) for v in w)}}};
constexpr float INTERCEPTO = {f(b)};
constexpr float LIMIAR_PROB = 0.5f;
constexpr int SUAVIZACAO = 5;        // maioria das ultimas 5 decisoes (~5 s)
constexpr int AQUECIMENTO_JANELAS = 57;  // ~60 s apos a bomba ligar: falsos alarmes na partida
}}
"""
open('tinyml/pearl_modelo_gerado.h', 'w').write(h)
# vetores de teste: janelas brutas + caracteristicas e probabilidade esperadas (float64)
with open('tinyml/vetores_teste.bin', 'wb') as fh:
    esperado = []
    for nome in ('V1', 'S', 'V2'):
        d = np.load(f'resultados/feat_{nome}.npz')
        for k, raw in zip(d['amostra_idx'], d['amostra_brutos']):
            v = fe.janela(raw); xc = v[ci]; z = b + float(((xc - sc.mean_) / sc.scale_) @ w)
            esperado.append(dict(sessao=nome, janela=int(k), caract=xc.tolist(), nivel_ch0=float(v[0]), prob=float(1 / (1 + np.exp(-z)))))
            fh.write(raw.astype('<i4').tobytes())
json.dump(esperado, open('tinyml/vetores_teste.json', 'w'), indent=1)
print('vetores de teste:', len(esperado))
