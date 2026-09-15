import socket
import struct
import csv

IP_RASPBERRY = "192.168.101.110" # 0.0.0.0 faz o Rasp escutar em todas as suas interfaces de rede
PORTA = 5000
CLASSE_ATUAL = 0 # Altere para 1 quando for gravar a simulação de vazamento

# Inicializa o socket UDP
sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
sock.bind((IP_RASPBERRY, PORTA))

print(f"Servidor UDP do P.E.A.R.L. escutando na porta {PORTA}...")

with open('dataset_wireless.csv', mode='a', newline='') as arquivo:
    escritor = csv.writer(arquivo)
    
    while True:
        try:
            # Trava o loop até receber um pacote do ESP32
            dados_brutos, endereco = sock.recvfrom(4096)
            
            # Calcula a quantidade de amostras recebidas (cada leitura = 2 bytes / uint16)
            qtd_amostras = len(dados_brutos) // 2
            
            # Desempacota os bytes para uma lista de inteiros (Little Endian, Unsigned Short)
            formato = f'<{qtd_amostras}H'
            janela = list(struct.unpack(formato, dados_brutos))
            
            # Adiciona o rótulo e grava a linha no arquivo
            janela.append(CLASSE_ATUAL)
            escritor.writerow(janela)
            
            print(f"Pacote salvo. Origem: {endereco[0]} | Tamanho: {qtd_amostras} amostras.")
            
        except KeyboardInterrupt:
            print("\nServidor UDP encerrado.")
            break
