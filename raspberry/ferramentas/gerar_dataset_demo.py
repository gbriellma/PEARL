"""Gera dataset_wireless.csv sintetico (formato legado: 8000 amostras + classe).
Faixa proposital 0-900 para imitar seu exemplo: 300 325 700 786 504 203 0 304...
- classe 0 = fluxo constante (laminar): base ~380 + ruido baixo + hum 50Hz pequeno
- classe 1 = vazamento: base ~450 + energia HF maior + transientes/spikes ocasionais
Uso: python3 raspberry/gerar_dataset_demo.py  (gera 12 linhas por classe por padrao)
"""
import random
import math
import csv
import os

SAIDA = os.path.join(os.path.dirname(__file__), "..", "datas", "dataset_wireless.csv")
N = 8000
LINHAS_POR_CLASSE = 12

random.seed(42)


def linha_fluxo():
    base = 380
    out = []
    fase = random.uniform(0, 6.28)
    for i in range(N):
        hum = 18 * math.sin(2 * math.pi * 50 * i / 8000 + fase)
        ruido = random.gauss(0, 28)
        v = base + hum + ruido
        out.append(max(0, min(1023, int(v))))
    return out


def linha_vazamento():
    base = 450
    out = []
    f1 = random.uniform(0, 6.28)
    f2 = random.uniform(0, 6.28)
    for i in range(N):
        # vazamento = banda larga HF + modulacao + spikes raros (cavitacao)
        hf = 60 * math.sin(2 * math.pi * 900 * i / 8000 + f1)
        hf2 = 35 * math.sin(2 * math.pi * 2100 * i / 8000 + f2)
        ruido = random.gauss(0, 55)
        v = base + hf + hf2 + ruido
        if random.random() < 0.002:  # transiente raro
            v += random.choice([-1, 1]) * random.randint(150, 350)
        out.append(max(0, min(1023, int(v))))
    return out


with open(SAIDA, "w", newline="") as f:
    w = csv.writer(f)
    for _ in range(LINHAS_POR_CLASSE):
        w.writerow(linha_fluxo() + [0])
    for _ in range(LINHAS_POR_CLASSE):
        w.writerow(linha_vazamento() + [1])

print(f"OK: {SAIDA} com {LINHAS_POR_CLASSE*2} linhas x {N}+label")
