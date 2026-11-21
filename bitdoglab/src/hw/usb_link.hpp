#pragma once
/**
 * @file usb_link.hpp
 * @brief Saida binaria NAO bloqueante pela USB-CDC (pacotes do protocol.hpp)
 *        e leitura de linhas de comando. Se o PC nao estiver lendo, pacotes
 *        inteiros sao descartados (contados) - a gravacao no SD nunca espera
 *        pela USB.
 */
#include <cstddef>
#include <cstdint>

namespace pearl::usb
{

bool connected();
/// Enfileira um pacote inteiro; false (e conta descarte) se nao couber.
bool send(const uint8_t* p, std::size_t n);
/// Transfere o que couber para o FIFO da CDC. Chamar no laco principal.
void service();
uint32_t drops();
void clear_drops();
std::size_t pending();
/// Monta linhas recebidas; true quando `out` tem uma linha completa.
bool read_line(char* out, std::size_t cap);

} // namespace pearl::usb
