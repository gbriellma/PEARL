# Etapa 2 — características, validação e TinyML (22/11/2026)

Dados: ensaio 3 (`dados/brutos/2026-11-22_ensaio3`): V1 = S0002 (vazamento), S = S0001E002 (sem),
V2 = S0002E002 (vazamento), dividida em V2a (< 2,85 min) e V2b (> 2,85 min) por causa de uma
mudança abrupta não explicada (etapa 1). Sensores: CH0 bomba, CH1 antes do furo, CH2 depois, CH3 retorno.
Ambiente: Python 3.10, numpy 2.2.6, scipy 1.15.3, scikit-learn 1.7.2, g++ 11.4.

## Ordem de execução
| Script | Faz | Saída |
|---|---|---|
| `teste_features.py` | tom 400 Hz, canais iguais/independentes, ganho ×2 | PASSOU |
| `extrair.py V1\|S\|V2` | características por janela de 1,049 s (4 de 8 quadros de 1024, Hann) | `resultados/feat_*.npz` |
| `analise_rotacao.py` | comparação pareada por rotação, consistência de sinal, sanidade | `resultados/analise_rotacao.json` |
| `validar.py` | 12 combinações modelo × características, validação por sessão/bloco | `resultados/validacao.json` |
| `diagnostico_espacial.py`, `ablacao.py` | onde o modelo erra; ablações | `resultados/ablacao.json` |
| `figura_rotacao.py` | razão CH3/CH2 × rotação | `figuras/razao_ch3_ch2_x_rotacao.{png,pdf,csv}` |
| `treinar_final.py` | modelo final + `tinyml/pearl_modelo_gerado.h` + vetores de teste | `resultados/modelo_final.json` |
| `tinyml/teste_host.cpp`, `tinyml/teste_fluxo.py S\|V1\|V2` | equivalência C++ × Python | `resultados/teste_fluxo_*.json` |

Janelas com a bomba desligada (log10 energia CH0 < −0,9) são excluídas, com o mesmo critério do firmware.

## Validação
Dobra k: **teste = um segmento de vazamento inteiro (V1, V2a ou V2b) + um terço temporal da sessão S**;
treino = o resto, com 30 s de folga em volta do bloco de S. Nenhuma janela da sessão de vazamento testada
entra no treino. Métrica: acurácia balanceada (média ± dp nas 3 dobras).

| Modelo | Características | Bal. acc. | Suavizado 5 s |
|---|---|---|---|
| limiar | nível CH1 (RMS) | 0,520 ± 0,039 | 0,524 |
| limiar | rotação (BPF) | 0,668 ± 0,228 | 0,661 |
| logística | nível 4 canais | 0,535 ± 0,143 | 0,553 |
| logística | forma espectral (28) | 0,666 ± 0,247 | 0,650 |
| logística | todas (37) | 0,643 ± 0,253 | 0,640 |
| RF | todas (37) | 0,696 ± 0,215 | 0,703 |
| limiar | razão CH3/CH2 | 0,897 ± 0,126 | 0,901 |
| RF | espaciais (4) | 0,888 ± 0,122 | 0,890 |
| **logística** | **espaciais (4)** | **0,895 ± 0,135** | **0,904** |
| logística | espaciais sem coerência (3) — **modelo final** | 0,895 ± 0,127 | — |

Sanidade: rótulos embaralhados → 0,501; identificar o *segmento* com janelas sorteadas → 0,993
(as sessões são muito distinguíveis; por isso só vale validação por sessão).

Ablações (mesmas dobras — servem como sensibilidade, NÃO para escolher modelo):
sem V2b no treino 0,837 ± 0,224 (recall da V1 cai para 0,30); C = 1 → 0,957; C = 0,01 → 0,833;
acrescentar a rotação como variável → 0,73 (o modelo passa a usar a rotação como atalho).

## Achados
1. **Nível de vibração e rotação não detectam vazamento** (≈ acaso fora da sessão de treino).
2. **Relações de energia entre canais vizinhos generalizam entre sessões de vazamento.** A razão
   CH3/CH2 (250–1260 Hz) é maior com vazamento nos três segmentos (d de Cohen +2,4 a +3,2) e na
   única comparação possível em rotação igual (V2b × S, 2 caixas de 50 rpm: d = +8,9).
3. **Confundidor principal: rotação.** Dentro de cada sessão a razão CH3/CH2 cresce com a rotação
   (Spearman +0,77 na S). Na S, o falso alarme vai de 26 % (4000–4300 rpm) a 95 % (> 4500 rpm)
   quando o treino só tem S abaixo de 4300 rpm. **Não existe dado sem vazamento perto de 5000 rpm,**
   que é a rotação das duas sessões com vazamento V1 e V2a.
4. **Partida da bomba:** ~50 % de alarme nos primeiros ~40 s. O firmware ignora 60 s após a bomba ligar.
5. Interpretação física (hipótese, não testada): o furo entre CH1 e CH2 muda a distribuição de energia
   ao longo do tubo (jato/turbulência local e/ou mudança de vazão a jusante).

## Modelo final e TinyML
Logística (C = 0,1, definido antes da validação) sobre `log10(E1/E0)`, `log10(E2/E1)`, `log10(E3/E2)`,
treinada com todas as janelas. Escolha de 3 em vez de 4 características: custo (sem espectro cruzado),
desempenho igual. `tinyml/pearl_tinyml.hpp` reproduz o Python: diferença máx. 7e-7, 100 % das decisões
iguais em 5299 janelas (fluxo contínuo das 3 sessões). Os alarmes de 0 % (S) e ~99 % (V1, V2) nesse
teste são **dentro da amostra de treino** — verificam a implementação, não o desempenho.
Integração: `tinyml/INTEGRACAO.md`. **Não compilado para RP2040 nem testado na placa.**

## Limitações
- Uma única sessão sem vazamento; 3 sessões no total, no mesmo dia e na mesma montagem.
- Evento de 2,85 min da V2 sem explicação; o modelo depende da V2b (sem ela, recall da V1 = 0,30).
- Sem dado sem vazamento na faixa de ~5000 rpm → risco alto de falso alarme se a demonstração rodar nessa rotação.
- Validação com 3 dobras; incerteza alta (dp 0,13).

## Próximo passo de maior valor
Gravar **sem vazamento na mesma rotação das gravações com vazamento (~5000 rpm, mesma alimentação)**,
10–15 min, e rodar `extrair.py` + `treinar_final.py` de novo (acrescentar a sessão em `config.SESSOES`).

## Teste de emenda (troca de classificação) — `teste_emenda/`
Trechos de 1–4 min sorteados (classes alternadas, 12 trechos ≈ 30 min) emendados em um fluxo e passados
amostra a amostra pelo Detector C++. Latência = tempo da emenda até a decisão final ficar correta.

| Modo | Modelo treinado com | Trechos testados | Acerto | Latência |
|---|---|---|---|---|
| final (sem. 1) | tudo | qualquer parte (dentro da amostra) | 98,8 % | 1,7–3,9 s |
| metade (sem. 1–3) | 1ª metade de cada sessão | 2ª metades | 97,9–98,8 % | 2,3–4,0 s |
| semV1 / semV2 (sem. 1–3) | sem a sessão de vazamento testada; S da 1ª metade | vazamento inédito + S da 2ª metade (~4220 rpm) | 98,0–98,7 % | 2,1–3,9 s |
| **semV1_Sinicio / semV2_Sinicio** | sem a sessão testada; **S do final** | vazamento inédito + **S do início (~4350 rpm)** | **61,7 / 61,6 %** | S quase sempre chamada de vazamento (acerto 0–67 % por trecho) |

Interpretação: a troca é rápida (~3 s = 5 janelas de suavização) quando o trecho sem vazamento está numa
rotação coberta pelo treino; com S em rotação um pouco maior (~+130 rpm) o detector dá alarme falso quase
sempre. Confirma o achado 3: falta dado sem vazamento na faixa de rotação de uso. Figura: `figuras/teste_emenda.png`.
O primeiro trecho de cada fluxo inclui os 60 s de aquecimento (+4 janelas para encher a suavização).
