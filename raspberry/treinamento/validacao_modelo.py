"""
Validação de um checkpoint do modelo de vazamento (PEARL).

Verifica, para um checkpoint gerado por treinamento_base.py:
  1. Integridade dos dados (CRC, lacunas de amostras, saturação do ADC).
  2. Consistência DSP: metadata.json x pearl_dados.py (firmware precisa bater).
  3. Robustez temporal: K-fold em blocos contíguos (sem embaralhar).
  4. Separabilidade por canal do ADC (opcional, --todos-canais).
  5. Simulação de fluxo real (streaming): janela a janela + filtro de
     confirmação K-de-N -> falsos alarmes/hora e latência de detecção.
  6. Paridade C++: compila o ModeloVazamento.h com g++ e compara as
     previsões com o modelo Python (devem ser 100% idênticas).
  7. Footprint do modelo (nós, profundidade, estimativa de flash).

Uso:
    python raspberry/treinamento/validacao_modelo.py [--checkpoint latest] [--todos-canais]
"""

from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile

import joblib
import numpy as np
from sklearn.base import clone
from sklearn.metrics import balanced_accuracy_score

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pearl_dados as pdados  # noqa: E402

BASE_DIR = os.path.dirname(os.path.abspath(__file__))
PROJETO_DIR = os.path.abspath(os.path.join(BASE_DIR, "..", ".."))
DIR_CHECKPOINTS = os.path.join(BASE_DIR, "checkpoints")

OK, FALHA, AVISO = "[ OK ]", "[FALHA]", "[AVISO]"


def titulo(t: str):
    print("\n" + "=" * 78 + f"\n{t}\n" + "=" * 78)


# ------------------------------------------------------------------------------
def checar_dsp(meta: dict) -> list[str]:
    dsp = meta["dsp"]
    problemas = []
    if dsp["fs_hz"] != pdados.FS:
        problemas.append(f"fs diverge: {dsp['fs_hz']} x {pdados.FS}")
    if dsp["tamanho_janela"] != pdados.TAMANHO_JANELA:
        problemas.append(f"janela diverge: {dsp['tamanho_janela']} x {pdados.TAMANHO_JANELA}")
    if [tuple(b) for b in dsp["bandas_hz"]] != [tuple(b) for b in pdados.BANDAS_FREQUENCIA]:
        problemas.append("bandas de frequência divergem")
    if meta["features"] != pdados.NOMES_FEATURES:
        problemas.append("lista/ordem de features diverge")
    return problemas


def kfold_blocos(modelo, Xn, Xv, k=5):
    accs = []
    for (a1, b1), (a2, b2) in zip(pdados.blocos_temporais(len(Xn), k), pdados.blocos_temporais(len(Xv), k)):
        m = clone(modelo).fit(
            np.vstack([Xn[a1], Xv[a2]]), np.r_[np.zeros(len(a1), int), np.ones(len(a2), int)]
        )
        y = np.r_[np.zeros(len(b1), int), np.ones(len(b2), int)]
        accs.append(balanced_accuracy_score(y, m.predict(np.vstack([Xn[b1], Xv[b2]]))))
    return np.array(accs)


def filtro_k_de_n(prev: np.ndarray, k: int, n: int) -> np.ndarray:
    """Alarme só quando >= k das últimas n janelas indicam vazamento (como no firmware)."""
    soma = np.convolve(prev, np.ones(n, int), mode="full")[: len(prev)]
    return (soma >= k).astype(int)


def simular_streaming(modelo, Xn, Xv, frac_teste=0.25, k=3, n=5):
    """
    Treina no início de cada sessão e simula o fluxo real no final:
    trecho NORMAL seguido do trecho com VAZAMENTO (transição abrupta).
    """
    tr_n, te_n = pdados.divisao_temporal(len(Xn), frac_teste)
    tr_v, te_v = pdados.divisao_temporal(len(Xv), frac_teste)
    m = clone(modelo).fit(
        np.vstack([Xn[tr_n], Xv[tr_v]]), np.r_[np.zeros(len(tr_n), int), np.ones(len(tr_v), int)]
    )
    seq = np.vstack([Xn[te_n], Xv[te_v]])
    bruto = m.predict(seq)
    filtrado = filtro_k_de_n(bruto, k, n)
    dur_janela_s = pdados.TAMANHO_JANELA / pdados.FS
    nN = len(te_n)

    horas_normal = nN * dur_janela_s / 3600
    # Conta "eventos" de alarme (bordas de subida) no trecho normal
    eventos = lambda v: int(np.sum(np.diff(np.r_[0, v]) == 1))  # noqa: E731
    fa_bruto = eventos(bruto[:nN]) / horas_normal
    fa_filt = eventos(filtrado[:nN]) / horas_normal

    det = np.flatnonzero(filtrado[nN:])
    latencia = (det[0] + 1) * dur_janela_s if len(det) else float("inf")
    recall_filt = float(filtrado[nN:].mean())
    return {
        "k_de_n": f"{k}/{n}",
        "duracao_janela_s": round(dur_janela_s, 3),
        "falsos_alarmes_por_hora_bruto": round(fa_bruto, 2),
        "falsos_alarmes_por_hora_filtrado": round(fa_filt, 2),
        "latencia_deteccao_s": round(latencia, 2),
        "fracao_janelas_vazamento_alarmadas": round(recall_filt, 4),
    }


def paridade_cpp(caminho_h: str, modelo, X: np.ndarray) -> dict:
    """Compila o .h exportado e compara as previsões com o sklearn."""
    gpp = shutil.which("g++")
    if gpp is None:
        return {"status": "pulado", "motivo": "g++ não encontrado"}
    nf = X.shape[1]
    harness = f"""
#include <cstdio>
#include <cstdint>
#include "{os.path.abspath(caminho_h)}"
int main() {{
    Eloquent::ML::Port::RandomForest clf;
    float x[{nf}];
    while (true) {{
        for (int i = 0; i < {nf}; i++) if (scanf("%f", &x[i]) != 1) return 0;
        printf("%d\\n", clf.predict(x));
    }}
}}
"""
    with tempfile.TemporaryDirectory() as tmp:
        src, exe = os.path.join(tmp, "h.cpp"), os.path.join(tmp, "h")
        open(src, "w").write(harness)
        comp = subprocess.run([gpp, "-O2", "-Wall", src, "-o", exe], capture_output=True, text=True)
        if comp.returncode != 0:
            return {"status": "erro_compilacao", "stderr": comp.stderr[-2000:]}
        entrada = "\n".join(" ".join(f"{v:.9g}" for v in linha) for linha in X)
        run = subprocess.run([exe], input=entrada, capture_output=True, text=True)
        prev_c = np.array([int(v) for v in run.stdout.split()])
    prev_py = modelo.predict(X.astype(np.float32))
    iguais = int(np.sum(prev_c == prev_py))
    return {
        "status": "ok" if iguais == len(X) else "divergente",
        "amostras": len(X),
        "iguais": iguais,
        "warnings_compilacao": comp.stderr.count("warning"),
    }


def footprint(modelo) -> dict:
    nos = sum(e.tree_.node_count for e in modelo.estimators_)
    folhas = sum(e.tree_.n_leaves for e in modelo.estimators_)
    prof = max(e.tree_.max_depth for e in modelo.estimators_)
    return {
        "arvores": len(modelo.estimators_),
        "nos_totais": int(nos),
        "folhas": int(folhas),
        "profundidade_max": int(prof),
        # if/else em Cortex-M: ~10-14 bytes por nó de decisão (estimativa grosseira)
        "flash_estimada_bytes": int((nos - folhas) * 12 + folhas * 6),
        "comparacoes_por_inferencia_max": int(prof * len(modelo.estimators_)),
    }


# ------------------------------------------------------------------------------
def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--checkpoint", default="latest", help="Nome da pasta em checkpoints/ (padrão: latest)")
    ap.add_argument("--todos-canais", action="store_true", help="Avalia separabilidade nos 4 canais")
    ap.add_argument("--k", type=int, default=3, help="Filtro de confirmação: K janelas...")
    ap.add_argument("--n", type=int, default=5, help="...dentre as N últimas")
    args = ap.parse_args()

    ckpt = os.path.join(DIR_CHECKPOINTS, args.checkpoint)
    if not os.path.isdir(ckpt):
        sys.exit(f"Checkpoint não encontrado: {ckpt}")
    meta = json.load(open(os.path.join(ckpt, "metadata.json")))
    modelo = joblib.load(os.path.join(ckpt, "modelo.joblib"))
    canal = meta["dsp"]["canal_adc"]
    relatorio: dict = {"checkpoint": os.path.basename(os.path.realpath(ckpt))}
    print(f"Checkpoint: {relatorio['checkpoint']} (canal {canal})")

    # 1. Consistência DSP -------------------------------------------------------
    titulo("1. Consistência DSP (metadata x pearl_dados.py)")
    probs = checar_dsp(meta)
    print(OK if not probs else FALHA, "; ".join(probs) or "parâmetros idênticos")
    relatorio["dsp_consistente"] = not probs

    # 2. Integridade dos dados ---------------------------------------------------
    titulo("2. Integridade dos dados brutos")
    pn = os.path.join(PROJETO_DIR, meta["dataset"]["normal"]["pasta"])
    pv = os.path.join(PROJETO_DIR, meta["dataset"]["vazamento"]["pasta"])
    partes_n = pdados.carregar_sessao(pn)
    partes_v = pdados.carregar_sessao(pv)
    integ = []
    for p in partes_n + partes_v:
        sat_canal = int(np.sum(np.abs(p.sinal[:, canal]) >= pdados.FULL_SCALE - 1))
        dc = float(np.mean(p.sinal[:, canal]))
        margem = 100 * (1 - abs(dc) / pdados.FULL_SCALE)
        st = OK if (p.blocos_crc_invalido == 0 and p.lacunas == 0 and sat_canal == 0) else AVISO
        print(
            f"{st} {p.nome}: crc_inválidos={p.blocos_crc_invalido} lacunas={p.lacunas} "
            f"saturadas(canal)={sat_canal} offset_DC={dc:,.0f} (margem até saturar {margem:.0f}%)"
        )
        integ.append({"arquivo": p.nome, "crc": p.blocos_crc_invalido, "lacunas": p.lacunas,
                      "saturadas_canal": sat_canal, "margem_dc_pct": round(margem, 1)})
    relatorio["integridade"] = integ
    sessoes = {partes_n[0].meta("session"), partes_v[0].meta("session")}
    if len(sessoes) == 2:
        print(f"{AVISO} Cada classe vem de UMA única sessão ({sorted(sessoes)}): o modelo pode "
              "aprender diferenças entre sessões (montagem, temperatura, bomba) e não o vazamento.")

    # Features do canal do checkpoint
    Xn = pdados.extrair_features_sinal(pdados.concatenar_partes(partes_n, canal))
    Xv = pdados.extrair_features_sinal(pdados.concatenar_partes(partes_v, canal))

    # 3. K-fold em blocos ------------------------------------------------------
    titulo("3. Robustez temporal (5-fold em blocos contíguos)")
    accs = kfold_blocos(modelo, Xn, Xv)
    st = OK if accs.min() >= 0.9 else AVISO
    print(f"{st} acurácia balanceada por bloco: {np.round(accs * 100, 1)}  "
          f"média={accs.mean() * 100:.1f}%  pior={accs.min() * 100:.1f}%")
    relatorio["kfold_blocos"] = accs.round(4).tolist()

    # Separabilidade por feature (Cohen d)
    print("\n   Separação por feature (|d| > 0.8 = forte):")
    seps = {}
    for i, nome in enumerate(pdados.NOMES_FEATURES):
        a, b = Xn[:, i], Xv[:, i]
        d = (b.mean() - a.mean()) / np.sqrt((a.var() + b.var()) / 2 + 1e-12)
        seps[nome] = round(float(d), 2)
        print(f"     {nome:24s} normal={a.mean():8.2f}±{a.std():4.2f}  vaz={b.mean():8.2f}±{b.std():4.2f}  d={d:+.2f}")
    relatorio["cohen_d"] = seps

    # 4. Todos os canais (opcional) ---------------------------------------------
    if args.todos_canais:
        titulo("4. Separabilidade por canal do ADC")
        relatorio["canais"] = {}
        for ch in range(pdados.N_CANAIS):
            xn = pdados.extrair_features_sinal(pdados.concatenar_partes(partes_n, ch))
            xv = pdados.extrair_features_sinal(pdados.concatenar_partes(partes_v, ch))
            a = kfold_blocos(modelo, xn, xv)
            print(f"   canal {ch}: média={a.mean() * 100:.1f}%  pior bloco={a.min() * 100:.1f}%")
            relatorio["canais"][ch] = a.round(4).tolist()
        print(f"{AVISO} Se canais sem sensor de vazamento também separam bem as classes, "
              "isso indica diferença entre sessões (confusão), não detecção de vazamento.")

    # 5. Streaming ---------------------------------------------------------------
    titulo(f"5. Simulação de fluxo real (filtro {args.k}-de-{args.n})")
    sim = simular_streaming(modelo, Xn, Xv, k=args.k, n=args.n)
    for k_, v in sim.items():
        print(f"   {k_:38s} {v}")
    relatorio["streaming"] = sim

    # 6. Paridade C++ -----------------------------------------------------------
    titulo("6. Paridade C++ (ModeloVazamento.h x sklearn)")
    par = paridade_cpp(os.path.join(ckpt, "ModeloVazamento.h"), modelo, np.vstack([Xn, Xv]))
    st = OK if par.get("status") == "ok" else (AVISO if par.get("status") == "pulado" else FALHA)
    print(st, par)
    relatorio["paridade_cpp"] = par

    # 7. Footprint -----------------------------------------------------------------
    titulo("7. Footprint do modelo")
    fp = footprint(modelo)
    for k_, v in fp.items():
        print(f"   {k_:34s} {v}")
    relatorio["footprint"] = fp

    with open(os.path.join(ckpt, "validacao.json"), "w") as f:
        json.dump(relatorio, f, indent=2, ensure_ascii=False, default=str)
    print(f"\nRelatório salvo em {os.path.relpath(os.path.join(ckpt, 'validacao.json'), PROJETO_DIR)}")


if __name__ == "__main__":
    main()
