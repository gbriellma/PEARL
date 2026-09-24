import pandas as pd
import numpy as np
from scipy.fft import rfft
from sklearn.ensemble import RandomForestClassifier
from sklearn.model_selection import train_test_split
from sklearn.metrics import accuracy_score
from micromlgen import port
import os

BASE_DIR = os.path.dirname(os.path.abspath(__file__))
# Ajuste de dir: CSV agora vive em raspberry/datas/ (organizacao em pastas).
# Nao altera logica de treino — adaptacao v2 (metadata/gap) fica para etapa propria.
ARQUIVO_CSV = os.path.join(BASE_DIR, "..", "datas", "dataset_wireless.csv")
SAIDA_MODELO = os.path.join(BASE_DIR, "ModeloVazamento.h")

print("1. Carregando os dados brutos...")
# Lê o CSV (8000 colunas de áudio + 1 coluna final de classe)
df = pd.read_csv(ARQUIVO_CSV, header=None)

# Separa as leituras (X) do rótulo (y)
X_bruto = df.iloc[:, :-1].values
y = df.iloc[:, -1].values

print("2. Aplicando processamento de sinais (FFT)...")
def extrair_features(sinal):
    # Calcula a FFT (Transformada Real de Fourier) do sinal bruto
    # np.abs extrai a magnitude (a altura dos picos de frequência)
    espectro = np.abs(rfft(sinal))
    
    # Para o ESP32 não travar, não precisamos das 4000 frequências.
    # Vamos usar apenas os primeiros 30 "bins" (faixas de baixa frequência)
    # ou os 30 picos mais altos. Aqui, pegamos os 30 primeiros para simplificar a prova de conceito.
    return espectro[:30]

# Aplica a função de extração para cada linha (janela de 1 segundo) do CSV
X_features = np.array([extrair_features(linha) for linha in X_bruto])

print(f"Dimensão original: {X_bruto.shape} -> Dimensão comprimida: {X_features.shape}")

print("3. Treinando o modelo Random Forest...")
# Divide os dados (80% para treino, 20% para teste)
X_train, X_test, y_train, y_test = train_test_split(X_features, y, test_size=0.2, random_state=42)

# Configura uma floresta pequena (10 árvores, profundidade máxima 5)
# Árvores menores geram arquivos C++ mais leves que cabem na RAM do ESP32
modelo = RandomForestClassifier(n_estimators=10, max_depth=5, random_state=42)
modelo.fit(X_train, y_train)

# Avalia a precisão do modelo
previsoes = modelo.predict(X_test)
acuracia = accuracy_score(y_test, previsoes)
print(f"Acurácia do modelo nos dados de teste: {acuracia * 100:.2f}%")

print("4. Exportando para a linguagem C++ (TinyML)...")
# O micromlgen converte o modelo Python em código-fonte C
codigo_c = port(modelo)

# Salva o arquivo de cabeçalho
with open(SAIDA_MODELO, "w") as arquivo:
    arquivo.write(codigo_c)

print(f"Processo concluído! '{SAIDA_MODELO}' pronto para ser incluído no ESP32.")
