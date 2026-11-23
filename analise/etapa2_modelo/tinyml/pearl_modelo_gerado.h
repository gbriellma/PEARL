// GERADO por analise/etapa2_modelo/treinar_final.py em 2026-11-22 -- NAO EDITAR A MAO.
// Modelo: regressao logistica (C=0.1) sobre 3 razoes de energia 250-1260 Hz entre canais vizinhos.
// Treino: sessoes 2026-11-22 (V1=S0002, S=S0001E002, V2=S0002E002), janelas {'S': 1715, 'V1': 1839, 'V2a': 159, 'V2b': 1556}.
// Cobertura de rotacao no treino (p5-p95, rpm): {'S': [4011.1361802241113, 4386.95534208017], 'V1': [4851.853886208243, 5048.094454272275], 'V2a': [4890.427236096249, 5121.298441728285], 'V2b': [3989.6833382401073, 4182.322782720137]}
#pragma once
namespace pearl::tinyml::gerado {
constexpr int NFFT = 1024;
constexpr int QUADROS_POR_JANELA = 8;
constexpr int PASSO_QUADRO = 2;
constexpr float FS_HZ = 7812.5f;
constexpr float LSB_V = 4.47034836e-09f;   // ganho 32
constexpr int BIN_ESP_INI = 33, BIN_ESP_FIM = 165;   // 250.0-1260.0 Hz (inclusivo)
constexpr int BIN_TOT_INI = 2, BIN_TOT_FIM = 511;   // 15-3900 Hz (inclusivo)
constexpr float EPS = 1e-20f;
constexpr float LIMIAR_BOMBA_LIGADA = -0.9f;   // log10(energia total CH0, V^2)
constexpr int N_CARACT = 3;
constexpr float MEDIA[N_CARACT] = {-1.09521083f, -0.69332731f, 0.930850989f};
constexpr float DESVIO[N_CARACT] = {0.200207563f, 0.166387147f, 0.340390327f};
constexpr float PESO[N_CARACT] = {1.34853265f, 1.18667744f, 5.31727091f};
constexpr float INTERCEPTO = 1.79175739f;
constexpr float LIMIAR_PROB = 0.5f;
constexpr int SUAVIZACAO = 5;        // maioria das ultimas 5 decisoes (~5 s)
constexpr int AQUECIMENTO_JANELAS = 57;  // ~60 s apos a bomba ligar: falsos alarmes na partida
}
