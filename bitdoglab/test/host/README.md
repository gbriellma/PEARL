# Testes host (PC)

Compila o código portável de `src/core` e o FatFs no PC, sem hardware.

A partir do diretório `bitdoglab/`:

```sh
mkdir -p saida
cmake -S test/host -B build_host
cmake --build build_host
./build_host/host_test saida/
```

O diretório `saida/` (ou o caminho passado em `argv[1]`) **precisa existir**
antes da execução. O `host_test` grava nele os arquivos `.bin`/`.txt`
extraídos e não cria o diretório automaticamente. A saída esperada termina com
`TUDO OK (0 falha(s))`.

Sem CMake, o mesmo teste pode ser compilado diretamente:

```sh
g++ -std=c++17 -Wall -Wextra -Wno-missing-field-initializers \
    -fsanitize=address,undefined -D PEARL_HOST=1 \
    -Iinclude -Isrc/core -Isrc/hw -Isrc/app -Ilib/fatfs/src \
    test/host/host_test.cpp src/core/*.cpp \
    lib/fatfs/src/ff.c lib/fatfs/src/ffunicode.c -o /tmp/pearl_host_test
mkdir -p saida
/tmp/pearl_host_test saida/
```
