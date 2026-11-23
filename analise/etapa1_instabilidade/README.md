# Etapa 1 — de onde vem a instabilidade (22/11/2026)

Dados: `dados/brutos/2026-11-22_ensaio3` (V1 = S0002, S = S0001E002, V2 = S0002E002).
Janelas de 10 s, Hann; fs = 7812,5 Hz; ganho 32. numpy 2.2.6, scipy 1.15.3.

| Script | Faz | Saída |
|---|---|---|
| `teste_sintetico.py` | Rotação conhecida + harmônicos + rede + ruído → estimador acerta (erro ≤ 0,02 Hz) | stdout (PASSOU) |
| `etapa1_features.py <id> "<glob>"` | RMS, piso 250–1260 Hz sem rede/ordens, rede 60/120/180, centróide, rotação (soma harmônica) | `resultados/<id>_janelas.csv`, `_info.json` |
| `etapa1_resumo.py` | Evolução no tempo, correlação com rotação, sessão × classe | `resultados/etapa1_resumo.{txt,json}` |

## Achados (executado)
1. **A rotação da bomba muda muito entre sessões** (regime ≥10 min): V1 ≈ 4930 rpm, S ≈ 4250, V2 ≈ 4040 — e cai ao longo de cada sessão.
2. **Nível de vibração acompanha a rotação** dentro das sessões S e V2 (Spearman 0,7–0,97 no RMS).
3. **Em todas as características de nível, S fica entre V1 e V2**, na mesma ordem da rotação → hoje o nível mede a bomba, não o vazamento.
4. **V2 tem um evento abrupto em ~2,9 min**: rotação −14 % em 10 s, piso CH1/CH2 cai 10–12 dB em ~30 s, centróide CH2 de ~740 para ~430 Hz. Causa não registrada — a confirmar com o operador.
5. Na sessão S a bomba foi ligada ~20 s depois do início da gravação (piso −125 dB antes).

## Pendências
- Explicar o evento de 2,9 min da V2 antes de usar a sessão como "vazamento".
- Registrar, em cada gravação, o instante de ligar a bomba e a tensão/alimentação dela.
