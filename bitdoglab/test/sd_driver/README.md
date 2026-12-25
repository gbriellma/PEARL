# Teste do driver SD sem placa

O teste executa `src/hw/sd_card.cpp` com GPIO, relogio e respostas SPI simulados.
Verifica SDHC, SD antigo, CMD8 sem resposta, OCR invalido, queda de clock quando
um setor nao pode ser lido, CRC-7/CRC-16 de referencia, corrupcao de CRC com
repeticao de leitura, espera de gravacao, timeout e limites de setores. Tambem
simula DO ocupado antes de CMD0 e MISO preso em zero, conferindo o prazo de boot.

Com um compilador C++17 no PC, a partir da raiz do repositório:

```sh
cd bitdoglab
g++ -std=c++17 -Wall -Wextra -Itest/sd_driver/stubs -Iinclude -Isrc/hw -Ilib/fatfs/src test/sd_driver/sd_driver_test.cpp -o sd_driver_test
./sd_driver_test
```

Isso verifica o protocolo simulado; alimentacao, sinais e desempenho de gravacao
precisam ser conferidos com a placa e o cartao reais.
