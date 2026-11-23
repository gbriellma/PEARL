"""Le cada sessao, calcula as caracteristicas por janela e salva resultados/feat_<nome>.npz."""
import sys, glob, os, csv, json, numpy as np
from config import *
from leitor_bin import ler_partes
import features as fe
nome = sys.argv[1]; s = SESSOES[nome]
partes = sorted(glob.glob(os.path.join(DADOS, s['glob'])))
x, info, _ = ler_partes(partes)
M, t = fe.sessao(x)
# rotacao precisa da etapa 1 (janelas de 10 s, soma harmonica), interpolada no tempo
r = list(csv.DictReader(open(f"../etapa1_instabilidade/resultados/{s['id']}_janelas.csv")))
rpm = np.interp(t, [float(a['t_min']) for a in r], [float(a['rpm']) for a in r])
rng = np.random.default_rng(7); N = NFFT * QUADROS_POR_JANELA
amostra = sorted(rng.choice(len(t), 5, replace=False))
brutos = np.stack([x[i * N:(i + 1) * N] for i in amostra]).astype(np.int32)
np.savez_compressed(f'resultados/feat_{nome}.npz', M=M, t_min=t, rpm=rpm, nomes=np.array(fe.NOMES),
                    amostra_idx=np.array(amostra), amostra_brutos=brutos)
info.update(nome=nome, janelas=len(t)); print(json.dumps(info))
