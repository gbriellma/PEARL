# Dados brutos do P.E.A.R.L. (BitDogLab + ADS131M04)

Os `.bin` ficam fora do git (ver `.gitignore`); o que é versionado é este README,
o `manifesto.csv` e os `SHA256SUMS*.txt`.

## Estrutura

```
dados/
├── manifesto.csv                    # 1 linha por SESSÃO: rótulo, ordem, QC, status, observações
└── brutos/
    ├── 2026-10-22_ensaio2/          # fora do conjunto de treino (decisão de 22/11); só hashes de referência
    │   └── SHA256SUMS_esperado.txt  # hashes de referência para conferir a cópia
    └── 2026-11-22_ensaio3/          # CONJUNTO DE TREINO: S0002_E001 e S0002_E002 (vazamento), S0001_E002 (sem) — fw 1.1.0
        └── SHA256SUMS.txt
```

## Regras

1. **Identificador único = `sessao_id` (data + sessão).** O firmware reinicia a numeração
   (S0001…) quando o cartão é zerado, então o número da sessão sozinho se repete entre dias.
2. **Nunca renomear nem editar um `.bin`.** Copiar do SD, conferir SHA-256, registrar no manifesto.
3. **Divisão treino/teste por sessão** (deixar uma sessão de fora), nunca por janelas
   sorteadas da mesma gravação.
4. Sessões com `status = DESCARTADA` ficam no manifesto só para rastreabilidade.

## Confundidores conhecidos (ler antes de treinar)

- Conjunto de treino (22/11): 2 sessões com vazamento e 1 sem, ordem V, S, V; n = 1 na classe sem vazamento.
- Ensaio 2: o trecho de cano foi trocado entre as condições.
- Transiente nos ~10 min iniciais (RMS cai ~50% na S0001_E002 sem mudar a condição).
- Firmware e dia diferentes entre ensaio 2 e ensaio 3.
