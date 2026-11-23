// Teste no PC: (1) vetores_teste.bin -> caracteristicas/prob; (2) fluxo continuo de uma sessao (.i32) -> decisoes.
// g++ -O2 -std=c++17 teste_host.cpp -o teste_host
#include <cstdio>
#include <vector>
#include <string>
#include "pearl_tinyml.hpp"
using namespace pearl::tinyml;
static Detector det;   // ~34 kB: estatico, como no firmware
int main(int argc, char** argv)
{
    if (argc >= 3 && std::string(argv[1]) == "vetores") {
        FILE* f = std::fopen(argv[2], "rb"); std::vector<int32_t> w(8192 * 4); Resultado r;
        while (std::fread(w.data(), 4, w.size(), f) == w.size()) {
            det.janela_isolada(w.data(), r);
            std::printf("%.9g %.9g %.9g %.9g %.9g\n", r.caract[0], r.caract[1], r.caract[2], r.nivel_ch0, r.prob);
        }
        return 0;
    }
    if (argc >= 3 && std::string(argv[1]) == "fluxo") {
        FILE* f = std::fopen(argv[2], "rb"); int32_t s[4]; Resultado r; det.reset();
        while (std::fread(s, 4, 4, f) == 4)
            if (det.push(s, r))
                std::printf("%.9g %.9g %.9g %.9g %.9g %d %d %d\n", r.caract[0], r.caract[1], r.caract[2], r.nivel_ch0, r.prob,
                            (int)r.bomba_ligada, (int)r.aquecendo, (int)r.vazamento);
        return 0;
    }
    std::fprintf(stderr, "uso: teste_host vetores <bin> | fluxo <i32>\n"); return 1;
}
