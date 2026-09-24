"""Sintetico fiel v2 — imita ESP32 12-bit + coletor_udp.py v2.

Saida: raspberry/dataset_wireless_v2.csv
Formato por linha: timestamp_iso,seq_inicial,gap,perdas_acum,pct_clipping,<8000 amostras>,classe

Fidelidade ao possivel retorno real:
- ADC 12 bits 0-4095, baseline flutuante ~1800 (piezo sem ref fixa) + deriva lenta
- Classe 0 fluxo: hum 50Hz forte (rede) + ruido baixo
- Classe 1 vazamento: banda larga HF 900/2100Hz + cavitacao + spikes rail-to-rail ocasionais
- 1 janela com gap=1 simulando perda de pacote (seq salta), clip% calculado de verdade
- 8 pacotes de 1024 concatenados e recortados para 8000 (igual coletor_udp.py)
"""
import csv
import math
import os
import random
from datetime import datetime, timezone

SAIDA = os.path.join(os.path.dirname(__file__), "..", "datas", "dataset_wireless_v2.csv")
N_PACOTE = 1024
N_PACOTES = 8
N_JANELA = 8000
BASE = 1800
random.seed(7)

seq = 0
perdas = 0


def pacote_fluxo():
    fase = random.uniform(0, 6.28)
    return [max(0, min(4095, int(
        BASE + random.uniform(-40, 40)  # deriva lenta por pacote
        + 120 * math.sin(2 * math.pi * 50 * i / 8000 + fase)
        + random.gauss(0, 60)))) for i in range(N_PACOTE)]


def pacote_vaz():
    f1, f2 = random.uniform(0, 6.28), random.uniform(0, 6.28)
    out = []
    for i in range(N_PACOTE):
        v = (BASE + 80
             + 220 * math.sin(2 * math.pi * 900 * i / 8000 + f1)
             + 130 * math.sin(2 * math.pi * 2100 * i / 8000 + f2)
             + random.gauss(0, 140))
        r = random.random()
        if r < 0.004:
            v = 4095 if random.random() < 0.5 else 0  # spike rail-to-rail piezo sem clamp
        elif r < 0.02:
            v += random.choice([-1, 1]) * random.randint(200, 600)
        out.append(max(0, min(4095, int(v))))
    return out


def janela(classe, com_gap=False):
    global seq, perdas
    global_seq_ini = seq
    buf = []
    gap = 0
    for p in range(N_PACOTES):
        if com_gap and p == 4:
            seq += 2  # simula perda de 1 pacote: salta seq
            perdas += 1
            gap = 1
        else:
            seq += 1
        buf.extend(pacote_vaz() if classe == 1 else pacote_fluxo())
    # igual coletor: recorta 96 de cada borda -> 8000
    exc = len(buf) - N_JANELA
    rec = buf[exc // 2:exc // 2 + N_JANELA]
    clip = round(sum(1 for v in rec if v >= 4090 or v <= 10) / len(rec), 6)
    ts = datetime.now(timezone.utc).isoformat()
    return [ts, global_seq_ini, gap, perdas, clip] + rec + [classe]


with open(SAIDA, "w", newline="") as f:
    w = csv.writer(f)
    for i in range(12):
        w.writerow(janela(0))
    for i in range(12):
        w.writerow(janela(1, com_gap=(i == 5)))  # uma janela de vazamento com gap

print(f"OK: {SAIDA} 24 linhas x 8006 cols, seq_final={seq} perdas={perdas}")
