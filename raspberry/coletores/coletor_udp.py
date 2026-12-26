"""P.E.A.R.L. — Coletor UDP v2 (protocolo A+C).

Protocolo v2 por pacote: [uint32 seq LE][1024x uint16 LE] = 2052 bytes.
- Bind em 0.0.0.0:5000 (recebe do AP 192.168.4.x independente do IP do Pi).
- Valida tamanho, detecta perda/reordenacao via seq, mede clipping (pico piezo).
- Agrega 8 pacotes consecutivos (8x1024=8192) -> recorta para 8000 amostras
  para manter compatibilidade com treinamento_base.py (8000 cols + label).
- Saida CSV v2: timestamp_iso,seq_inicial,gap,perda_estimada,pct_clipping,<8000 amostras>,classe
"""
import socket
import struct
import csv
import os
import time
from datetime import datetime, timezone

BASE_DIR = os.path.dirname(os.path.abspath(__file__))

IP_ESCUTA = "0.0.0.0"
PORTA = 5000
CLASSE_ATUAL = 0  # 0 = fluxo constante, 1 = vazamento

AMOSTRAS_POR_PACOTE = 1024
TAMANHO_ESPERADO = 4 + AMOSTRAS_POR_PACOTE * 2  # 2052 bytes
PACOTES_POR_JANELA = 8
AMOSTRAS_POR_JANELA = 8000  # compatível com treinamento_base.py

ARQUIVO_CSV = os.path.join(BASE_DIR, "..", "datas", "dataset_wireless_v2.csv")
FLUSH_A_CADA_JANELAS = 4

# Limiares de clipping do ADC 12 bits (0-4095). Contadores viram alerta de hardware.
ADC_MAX = 4095
LIMIAR_CLIP_SUP = 4090
LIMIAR_CLIP_INF = 10

sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
sock.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 256 * 1024)  # C: absorve rajadas
sock.bind((IP_ESCUTA, PORTA))
sock.settimeout(2.0)

print(f"Servidor UDP P.E.A.R.L. v2 escutando em {IP_ESCUTA}:{PORTA} (unicast+seq)...")

ultima_seq = None
buffer_janela: list[int] = []
seq_inicial_janela: int | None = None
pacotes_na_janela = 0
teve_gap = False
perdas_totais = 0
pacotes_totais = 0
janelas_salvas = 0
amostras_clipadas_total = 0
amostras_totais = 0


def pct_clipping(amostras: list[int]) -> float:
    clip = sum(1 for v in amostras if v >= LIMIAR_CLIP_SUP or v <= LIMIAR_CLIP_INF)
    return clip / len(amostras) if amostras else 0.0


os.makedirs(os.path.dirname(ARQUIVO_CSV), exist_ok=True)

with open(ARQUIVO_CSV, mode="a", newline="") as arquivo:
    escritor = csv.writer(arquivo)

    while True:
        try:
            dados_brutos, endereco = sock.recvfrom(4096)
        except socket.timeout:
            # Timeout apenas libera o loop para Ctrl+C fluido; mantém janela parcial.
            continue
        except KeyboardInterrupt:
            print("\nServidor UDP encerrado.")
            break

        # --- Validação C: tamanho exato ---
        if len(dados_brutos) != TAMANHO_ESPERADO:
            print(f"Pacote inválido de {endereco[0]}: {len(dados_brutos)}B (esperado {TAMANHO_ESPERADO}B). Descartado.")
            continue

        seq, = struct.unpack_from("<I", dados_brutos, 0)
        janela = list(struct.unpack_from(f"<{AMOSTRAS_POR_PACOTE}H", dados_brutos, 4))

        pacotes_totais += 1
        amostras_totais += len(janela)
        amostras_clipadas_total += sum(1 for v in janela if v >= LIMIAR_CLIP_SUP or v <= LIMIAR_CLIP_INF)

        # --- Validação A: sequência / perda ---
        if ultima_seq is not None:
            esperado = (ultima_seq + 1) & 0xFFFFFFFF
            if seq != esperado:
                faltaram = (seq - esperado) & 0xFFFFFFFF
                # ignora reordenação simples de 1 pacote duplicado/atrasado
                if seq != ultima_seq:
                    perdas_totais += faltaram if faltaram < 1000 else 1
                    teve_gap = True
                    print(f"GAP: esperado seq {esperado}, recebido {seq} (faltaram ~{faltaram}). Janela atual será marcada com gap=1.")
                    # Descarta janela parcial contaminada e recomeça do pacote atual
                    buffer_janela = []
                    pacotes_na_janela = 0
                    seq_inicial_janela = seq
        ultima_seq = seq

        if seq_inicial_janela is None:
            seq_inicial_janela = seq

        buffer_janela.extend(janela)
        pacotes_na_janela += 1

        if pacotes_na_janela >= PACOTES_POR_JANELA:
            # 8x1024=8192 -> recorta 96 de cada borda para 8000 (remove transiente de borda)
            excedente = len(buffer_janela) - AMOSTRAS_POR_JANELA
            ini = excedente // 2 if excedente > 0 else 0
            recorte = buffer_janela[ini:ini + AMOSTRAS_POR_JANELA]

            ts = datetime.now(timezone.utc).isoformat()
            gap = 1 if teve_gap else 0
            clip = round(pct_clipping(recorte), 6)
            linha = [ts, seq_inicial_janela, gap, perdas_totais, clip] + recorte + [CLASSE_ATUAL]
            escritor.writerow(linha)
            janelas_salvas += 1

            if janelas_salvas % FLUSH_A_CADA_JANELAS == 0:
                arquivo.flush()

            print(
                f"Janela salva #{janelas_salvas} | seq_ini={seq_inicial_janela} | gap={gap} | "
                f"clip={clip*100:.2f}% | perdas_acum={perdas_totais} | origem={endereco[0]}"
            )

            # Reseta para próxima janela
            buffer_janela = []
            pacotes_na_janela = 0
            seq_inicial_janela = None
            teve_gap = False
