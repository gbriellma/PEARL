# Treinamento e Validação do Modelo TinyML (PEARL)

Pipeline que lê os ensaios binários da BitDogLab (ADS131M04), extrai features
espectrais e treina um classificador **Normal × Vazamento** exportável para C++.

## Arquivos

| Arquivo | Função |
|---|---|
| `pearl_dados.py` | Parser `.bin` (CRC, continuidade, int24 big-endian) + DSP/features. **Fonte única** usada por treino e validação. |
| `treinamento_base.py` | Treina com divisão temporal e gera um checkpoint versionado. |
| `validacao_modelo.py` | Valida um checkpoint (integridade, robustez temporal, streaming, paridade C++, footprint). |
| `checkpoints/<data>_canal<N>/` | `ModeloVazamento.h`, `metadata.json`, `validacao.json` (+ `modelo.joblib`, não versionado). |

## Uso

```bash
python raspberry/treinamento/treinamento_base.py --canal 0      # treina -> checkpoints/<novo>
python raspberry/treinamento/validacao_modelo.py --todos-canais # valida checkpoints/latest
```

Os dados brutos devem estar em `Ensaio 1/Sem_Vazamento` e `Ensaio 1/Vazamento`
(não versionados por tamanho).

## Formato do frame `.bin`

```
A5 5A | tipo(1) | reservado(1) | tam(2, LE) | payload(tam) | CRC16(2, LE)
CRC = CRC-16/CCITT-FALSE sobre tipo..payload
tipo 1 (ADC): [índice u32 LE][n u16 LE][flags u8][reservado u8][n amostras × 4 canais × int24 BIG-ENDIAN]
tipo 2: texto META / END / SUM
tipo 3: cabeçalho de sessão (CONFIG)
```

## Vetor de features (ordem fixa, entrada do `predict`)

Janela de 8192 amostras (~1,05 s @ 7812,5 Hz) → remove média → Hann →
`|rfft| / sum(hann)` → potência.

| # | Feature | Cálculo |
|---|---|---|
| 0–4 | `banda_*_dB` | `10·log10(Σ pot na banda)` — 20–200, 200–800, 800–1800, 1800–3000, 3000–3800 Hz |
| 5 | `rms_dB` | `20·log10(RMS no tempo)` |
| 6 | `crest_factor_dB` | `20·log10(pico / RMS)` — sensível a picos/impulsos |
| 7 | `frac_alta_freq_dB` | `10·log10((E₃+E₄) / ΣE)` |

> Qualquer mudança aqui exige re-treino **e** atualização idêntica no firmware.

## Histórico

- **v0 (inválido)**: parser lia int24 como little-endian → sinal virava ruído
  branco → acurácia 50 % (acaso). Arquivo mantido em `checkpoints/_legado_invalido/`.
- **v1**: parser corrigido + CRC + divisão temporal → 99,2 % (holdout temporal),
  99,7 % (5-fold em blocos), paridade C++ 100 %.

## Limitações conhecidas

- Apenas 1 sessão por classe → risco de o modelo aprender a sessão e não o vazamento.
- Features ainda não implementadas no firmware.
- Saturação pontual do ADC (ganho 32, margem de offset DC ~24 %).
