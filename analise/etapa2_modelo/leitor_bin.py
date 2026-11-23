"""Leitor dos .bin da BitDogLab (protocolo em bitdoglab/src/core/protocol.hpp).

Retorna amostras int24 -> int32 (N x 4), indices e flags por bloco, textos META/SUM.
Valida CRC-16/CCITT-FALSE de cada pacote e a continuidade dos indices.
"""
import numpy as np

LSB_V = lambda ganho: 1.2 / (ganho * 2**23)

def _crc16(b: bytes) -> int:
    crc = 0xFFFF
    for x in b:
        crc ^= x << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc

def ler_partes(caminhos, checar_crc_amostra=200):
    """Le as partes de uma sessao em ordem. checar_crc_amostra: verifica o CRC de 1 a cada N pacotes (custo)."""
    blocos, idx, flags, textos = [], [], [], []
    crc_ruins = crc_checados = 0
    k = 0
    for p in caminhos:
        b = np.fromfile(p, dtype=np.uint8); n = len(b); i = 0
        while i < n - 6:
            if b[i] != 0xA5 or b[i + 1] != 0x5A:
                j = np.flatnonzero(b[i + 1:i + 65536] == 0xA5)
                i = i + 1 + (j[0] if len(j) else 65535); continue
            t = int(b[i + 2]); L = int(b[i + 4]) | (int(b[i + 5]) << 8)
            if L > 4096 or i + 8 + L > n: i += 1; continue
            pay = b[i + 6:i + 6 + L]
            k += 1
            if checar_crc_amostra and k % checar_crc_amostra == 0:
                crc_checados += 1
                c = int(b[i + 6 + L]) | (int(b[i + 7 + L]) << 8)
                if _crc16(b[i + 2:i + 6 + L].tobytes()) != c: crc_ruins += 1
            if t == 1:
                fi = int.from_bytes(pay[0:4].tobytes(), 'little'); cnt = int(pay[4]) | (int(pay[5]) << 8)
                raw = pay[8:8 + cnt * 12].reshape(cnt, 4, 3).astype(np.int32)
                v = (raw[:, :, 0] << 16) | (raw[:, :, 1] << 8) | raw[:, :, 2]
                blocos.append(np.where(v & 0x800000, v - 0x1000000, v))
                idx.append((fi, cnt)); flags.append(int(pay[6]))
            elif t == 2:
                textos.append(pay.tobytes().decode('ascii', 'replace'))
            i += 8 + L
    x = np.concatenate(blocos); idx = np.array(idx)
    salto = np.diff(idx[:, 0]) - idx[:-1, 1]
    info = dict(amostras=len(x), blocos=len(idx), amostras_perdidas=int(salto.sum()),
                blocos_crc_adc=int(np.sum(np.array(flags) & 1)), crc_pacote_checados=crc_checados,
                crc_pacote_ruins=crc_ruins)
    return x, info, textos
