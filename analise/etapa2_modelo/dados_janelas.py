"""Monta a tabela de janelas com segmento, classe, tempo e rotacao."""
import numpy as np
from config import *
def carregar():
    X, y, seg, t, rpm = [], [], [], [], []
    for nome in ('V1', 'S', 'V2'):
        d = np.load(f'resultados/feat_{nome}.npz')
        M, tm, r = d['M'], d['t_min'], d['rpm']
        nomes = list(d['nomes'])
        for i in range(len(tm)):
            if M[i, nomes.index('nivel_ch0')] < LIMIAR_BOMBA_LIGADA: continue   # bomba desligada (mesmo criterio do firmware)
            if nome == 'S' and tm[i] < BOMBA_LIGA_S_MIN + 0.1: continue      # partida da bomba na sessao S
            s = nome if nome != 'V2' else ('V2a' if tm[i] < EVENTO_V2_MIN else 'V2b')
            X.append(M[i]); y.append(SESSOES[nome]['classe']); seg.append(s); t.append(tm[i]); rpm.append(r[i])
    return np.array(X), np.array(y), np.array(seg), np.array(t), np.array(rpm), nomes
