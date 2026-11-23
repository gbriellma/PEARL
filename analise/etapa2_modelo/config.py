"""Parametros unicos do pipeline (usados pelo Python e exportados para o C++)."""
FS = 7812.5
GANHO = 32
NFFT = 1024                 # mesmo tamanho da FFT ja usada no firmware (live.cpp)
QUADROS_POR_JANELA = 8      # 8 x 1024 = 8192 amostras = 1,049 s por decisao
PASSO_QUADRO = 2            # usa quadros 0,2,4,6 (4 FFTs/canal/janela): cabe no RP2040 sem FPU
BANDAS_HZ = [15, 100, 250, 500, 1000, 2000, 3900]   # 6 bandas
BANDA_ESPACIAL = (250.0, 1260.0)                    # banda candidata do Ensaio 2
BANDA_BPF = (300.0, 520.0)                          # frequencia de passagem das pas (Ensaio 2: 358-416 Hz)
EPS = 1e-20
DADOS = '../../dados/brutos/2026-11-22_ensaio3'
SESSOES = {
    'V1': dict(id='2026-11-22_S0002', glob='S0002_E001_VAZAMENTO_P01_*.bin', classe=1),
    'S':  dict(id='2026-11-22_S0001E002', glob='S0001_E002_SEM_VAZAMENTO_P01_*.bin', classe=0),
    'V2': dict(id='2026-11-22_S0002E002', glob='S0002_E002_VAZAMENTO_P01_*.bin', classe=1),
}
LIMIAR_BOMBA_LIGADA = -0.9  # log10 da energia total do CH0 (V^2): desligada ~ -1,42 ; ligada >= -0,33
EVENTO_V2_MIN = 2.85        # mudanca abrupta nao explicada (etapa 1)
BOMBA_LIGA_S_MIN = 0.35     # na sessao S a bomba foi ligada ~20 s apos o inicio
