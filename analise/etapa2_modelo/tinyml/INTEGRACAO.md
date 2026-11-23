# Integração do detector na BitDogLab (firmware `bitdoglab/`)

**Estado:** biblioteca implementada e verificada no PC contra o Python (diferença máx. < 1e-6,
100 % das decisões iguais em 5299 janelas de 3 sessões). **Não compilada para o RP2040 e não
testada na placa** — o ambiente desta análise não tem o Pico SDK.

## Arquivos
- `pearl_tinyml.hpp` — extrator + modelo + suavização + aquecimento (sem alocação dinâmica).
- `pearl_modelo_gerado.h` — pesos gerados por `treinar_final.py`. Para retreinar, rode o script; não edite à mão.

Copie os dois para `bitdoglab/src/core/`.

## Ligação (core0, em `Controller::process_block`)
```cpp
#include "pearl_tinyml.hpp"
static pearl::tinyml::Detector g_det;        // ~34 kB em .bss
static pearl::tinyml::Resultado g_det_res;

// dentro de process_block(const Block& b), antes da gravação:
if (b.flags & proto::FLAG_GAP) g_det.descontinuidade();
for (uint16_t i = 0; i < b.n; ++i) {
    int32_t s[4] = {sample_at(b, i, 0), sample_at(b, i, 1), sample_at(b, i, 2), sample_at(b, i, 3)};
    if (g_det.push(s, g_det_res)) {
        // nova decisão a cada ~1,05 s: atualizar OLED/LED/USB
        // g_det_res.bomba_ligada, .aquecendo, .prob, .vazamento
    }
}
```

## Pré-condições (iguais às do treino)
- Fonte ADC (não SIM), **ganho 32 nos 4 canais, OSR 512 (fs = 7812,5 Hz), dcblock desligado**, 4 canais ligados.
- Mesma posição dos piezos: CH0 junto à bomba, CH1 antes do trecho com furo, CH2 depois, CH3 no retorno.
- O detector só decide com a bomba ligada e depois de ~60 s de aquecimento.

## Custo estimado (a medir na placa)
Por janela de 1,049 s: 8 FFTs complexas de 1024 (dois canais reais por FFT, 4 dos 8 quadros).
Estimativa com float por software do RP2040 (~50 ciclos por operação): ~25 ms por FFT →
~200–250 ms por janela (~20–25 % do core0). Cada chamada de `push` faz no máximo 1 FFT; o anel
de aquisição (32 blocos ≈ 1 s) absorve a pausa. **Medir** com `time_us_64()` em volta de `push`
e conferir `perdidas_anel_cheio = 0` em uma gravação com o detector ligado.
