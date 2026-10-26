"""
Treinamento do classificador TinyML de vazamento (PEARL).

Saída: um checkpoint versionado em
    raspberry/treinamento/checkpoints/<AAAAMMDD_HHMMSS>_canal<N>/
        ModeloVazamento.h   -> modelo C++ para o firmware (micromlgen)
        modelo.joblib       -> modelo sklearn (para validação / Raspberry)
        metadata.json       -> parâmetros de DSP, features, métricas, dataset
e atualiza o link simbólico `checkpoints/latest` para o checkpoint mais recente.

Uso:
    python raspberry/treinamento/treinamento_base.py [--canal 0] [--sem-crc]
"""

from __future__ import annotations

import argparse
import json
import os
import platform
import sys
from datetime import datetime

import joblib
import numpy as np
import sklearn
from sklearn.ensemble import RandomForestClassifier
from sklearn.metrics import (
    balanced_accuracy_score,
    classification_report,
    confusion_matrix,
)

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pearl_dados as pdados  # noqa: E402

# --- Caminhos ---
BASE_DIR = os.path.dirname(os.path.abspath(__file__))
PROJETO_DIR = os.path.abspath(os.path.join(BASE_DIR, "..", ".."))
DIR_SEM_VAZAMENTO = os.path.join(PROJETO_DIR, "Ensaio 1", "Sem_Vazamento")
DIR_VAZAMENTO = os.path.join(PROJETO_DIR, "Ensaio 1", "Vazamento")
DIR_CHECKPOINTS = os.path.join(BASE_DIR, "checkpoints")

# --- Hiperparâmetros (limitados para caber no microcontrolador) ---
RF_PARAMS = dict(n_estimators=12, max_depth=5, min_samples_leaf=5, random_state=42)
FRAC_TESTE = 0.25
GAP_JANELAS = 5


def carregar_classe(pasta: str, canal: int, validar_crc: bool):
    partes = pdados.carregar_sessao(pasta, validar_crc=validar_crc)
    for p in partes:
        print(
            f"   {p.nome}: blocos={p.blocos_ok} crc_inválido={p.blocos_crc_invalido} "
            f"lacunas={p.lacunas} saturadas={p.amostras_saturadas}"
        )
    sinal = pdados.concatenar_partes(partes, canal)
    X = pdados.extrair_features_sinal(sinal)
    info = {
        "pasta": os.path.relpath(pasta, PROJETO_DIR),
        "arquivos": [p.nome for p in partes],
        "sessao": partes[0].meta("session") if partes else None,
        "label": partes[0].meta("label") if partes else None,
        "janelas": int(len(X)),
        "crc_invalidos": int(sum(p.blocos_crc_invalido for p in partes)),
        "lacunas": int(sum(p.lacunas for p in partes)),
        "amostras_saturadas_canal_todos": int(sum(p.amostras_saturadas for p in partes)),
    }
    return X, info


def salvar_checkpoint(modelo, metadata: dict, canal: int) -> str:
    from micromlgen import port

    nome = f"{datetime.now():%Y%m%d_%H%M%S}_canal{canal}"
    destino = os.path.join(DIR_CHECKPOINTS, nome)
    os.makedirs(destino, exist_ok=True)

    codigo_c = port(modelo, classmap={0: "Normal", 1: "Vazamento"})
    codigo_c = codigo_c.replace("#pragma once\n", "", 1)
    cabecalho = (
        "#pragma once\n"
        "// Gerado automaticamente por treinamento_base.py - NÃO EDITAR\n"
        f"// Checkpoint: {nome}\n"
        f"// Entrada: float x[{len(pdados.NOMES_FEATURES)}] = "
        + ", ".join(pdados.NOMES_FEATURES)
        + "\n"
        f"// DSP: fs={pdados.FS} Hz, janela={pdados.TAMANHO_JANELA} amostras, "
        f"canal ADC={canal}, Hann, FFT normalizada por sum(hann)\n"
        "#include <stdint.h>\n"
    )
    with open(os.path.join(destino, "ModeloVazamento.h"), "w") as f:
        f.write(cabecalho + codigo_c + "\n")

    joblib.dump(modelo, os.path.join(destino, "modelo.joblib"))
    with open(os.path.join(destino, "metadata.json"), "w") as f:
        json.dump(metadata, f, indent=2, ensure_ascii=False)

    # Atualiza o link 'latest'
    latest = os.path.join(DIR_CHECKPOINTS, "latest")
    if os.path.islink(latest) or os.path.exists(latest):
        os.remove(latest)
    os.symlink(nome, latest)
    return destino


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--canal", type=int, default=0, choices=range(4), help="Canal do ADS131M04 (0-3)")
    ap.add_argument("--sem-crc", action="store_true", help="Não validar CRC dos frames (mais rápido)")
    args = ap.parse_args()

    print(f"1. Lendo ensaios binários (canal {args.canal})...")
    X_norm, info_norm = carregar_classe(DIR_SEM_VAZAMENTO, args.canal, not args.sem_crc)
    X_vaz, info_vaz = carregar_classe(DIR_VAZAMENTO, args.canal, not args.sem_crc)
    print(f"   -> Janelas Normal: {len(X_norm)} | Vazamento: {len(X_vaz)}")

    print("\n2. Divisão temporal por sessão (início=treino, fim=teste, com gap)...")
    tr_n, te_n = pdados.divisao_temporal(len(X_norm), FRAC_TESTE, GAP_JANELAS)
    tr_v, te_v = pdados.divisao_temporal(len(X_vaz), FRAC_TESTE, GAP_JANELAS)
    X_train = np.vstack([X_norm[tr_n], X_vaz[tr_v]])
    y_train = np.r_[np.zeros(len(tr_n), int), np.ones(len(tr_v), int)]
    X_test = np.vstack([X_norm[te_n], X_vaz[te_v]])
    y_test = np.r_[np.zeros(len(te_n), int), np.ones(len(te_v), int)]

    print("\n3. Treinando Random Forest TinyML...")
    modelo = RandomForestClassifier(**RF_PARAMS).fit(X_train, y_train)

    print("\n4. Avaliação (holdout temporal):")
    prev = modelo.predict(X_test)
    bal = balanced_accuracy_score(y_test, prev)
    cm = confusion_matrix(y_test, prev)
    print(f"   Acurácia balanceada: {bal * 100:.2f}%")
    print("   Matriz de confusão [linhas=real, colunas=previsto]:")
    print(cm)
    rel = classification_report(y_test, prev, target_names=["Normal", "Vazamento"], output_dict=True)
    print(classification_report(y_test, prev, target_names=["Normal", "Vazamento"]))

    importancias = dict(zip(pdados.NOMES_FEATURES, modelo.feature_importances_.round(4).tolist()))
    print("   Importância das features:")
    for k, v in sorted(importancias.items(), key=lambda kv: -kv[1]):
        print(f"     {k:24s} {v:.3f}")

    # Modelo final: re-treina com TODOS os dados para exportação
    modelo_final = RandomForestClassifier(**RF_PARAMS).fit(
        np.vstack([X_norm, X_vaz]), np.r_[np.zeros(len(X_norm), int), np.ones(len(X_vaz), int)]
    )

    metadata = {
        "criado_em": datetime.now().isoformat(timespec="seconds"),
        "dsp": {
            "fs_hz": pdados.FS,
            "tamanho_janela": pdados.TAMANHO_JANELA,
            "passo_janela": pdados.TAMANHO_JANELA,
            "canal_adc": args.canal,
            "janela_espectral": "hann",
            "normalizacao_fft": "abs(rfft)/sum(hann)",
            "bandas_hz": pdados.BANDAS_FREQUENCIA,
        },
        "features": pdados.NOMES_FEATURES,
        "classes": {"0": "Normal", "1": "Vazamento"},
        "modelo": {"tipo": "RandomForestClassifier", **RF_PARAMS},
        "dataset": {"normal": info_norm, "vazamento": info_vaz},
        "validacao_holdout_temporal": {
            "frac_teste": FRAC_TESTE,
            "gap_janelas": GAP_JANELAS,
            "acuracia_balanceada": round(float(bal), 4),
            "matriz_confusao": cm.tolist(),
            "relatorio": rel,
        },
        "importancia_features": importancias,
        "observacao": "modelo exportado re-treinado com 100% dos dados após avaliação",
        "ambiente": {
            "python": platform.python_version(),
            "sklearn": sklearn.__version__,
            "numpy": np.__version__,
        },
    }

    try:
        destino = salvar_checkpoint(modelo_final, metadata, args.canal)
        print(f"\nCheckpoint salvo em: {os.path.relpath(destino, PROJETO_DIR)}")
        print(f"   (link: {os.path.relpath(os.path.join(DIR_CHECKPOINTS, 'latest'), PROJETO_DIR)})")
    except ImportError:
        print("\n[AVISO] micromlgen não instalado: checkpoint não exportado.")


if __name__ == "__main__":
    main()
