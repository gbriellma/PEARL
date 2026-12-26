import serial 
import csv 
import time
import os

BASE_DIR = os.path.dirname(os.path.abspath(__file__))


# Configurações (entrada usb futuramente vai ser wifi ou wireless)
PORTAL_SERIAL = '/dev/ttyUSB0'
BAUD_RATE = 921600
AMOSTRA_POR_JANELA = 8000
ARQUIVO_CSV = os.path.join(BASE_DIR, "..", "datas", "dataset_vazamento.csv")
os.makedirs(os.path.dirname(ARQUIVO_CSV), exist_ok=True)

# Rótulo atual da coleta
CLASSE_ATUAL = 0 # 0 = Normal, 1 = Vazamento

try:
    conexao = serial.Serial(PORTAL_SERIAL, BAUD_RATE, timeout=2)
    # Limpar o bifffer de iniciação
    conexao.reset_input_buffer()

    with open(ARQUIVO_CSV, mode='a', newline='') as arquivo:
        escritor = csv.writer(arquivo)

        while True:
            janela = []

            # Captura exatas 8000 amostras (1 segundo de áudio)
            while len(janela) < AMOSTRA_POR_JANELA:
                try: 
                    linha = conexao.readline().decode('utf-8').strip()
                    if linha.isdigit():
                        janela.append(int(linha))
                except UnicodeDecodeError:
                    pass # Ignora lixo de porta serial
            # Adiciona o rótulo da classse no final da lista
            janela.append(CLASSE_ATUAL)

            # Salva no CSV
            escritor.writerow(janela)
            print(f"Janela de 1 segundo gravada! Classe {CLASSE_ATUAL}")
except KeyboardInterrupt:
    print("\nColeta encerrada com sucesso.")
except Exception as e:
    print(f"Erro na porta serial: {e}")
            
