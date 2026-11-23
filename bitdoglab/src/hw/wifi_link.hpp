#pragma once
/**
 * @file wifi_link.hpp
 * @brief Enlace UDP pelo Wi-Fi do Pico W (CYW43 + lwIP, modo threadsafe_background:
 *        o radio e servido em interrupcao no core0; o core1 (aquisicao) nao e tocado).
 *
 * Os datagramas carregam EXATAMENTE os mesmos pacotes do protocol.hpp
 * (A5 5A ... CRC) que vao pela USB: o coletor do Raspberry Pi usa um unico
 * parser para as duas fontes. Cada datagrama tem um ou mais pacotes inteiros
 * (nunca um pacote partido), e cabe num quadro Ethernet (sem fragmentacao IP).
 *
 * Destino: udp_host configurado; vazio = gateway da rede (o Pi no modo
 * hotspot). Quem mandar um comando por UDP passa a ser o destino (assim o
 * coletor funciona em qualquer IP). Comandos: linhas de texto, iguais aos da USB.
 *
 * Nada aqui bloqueia o laco principal: conexao assincrona, reconexao automatica
 * e descarte contado se o radio nao aceitar o datagrama.
 */
#include <cstddef>
#include <cstdint>

namespace pearl::wifi
{

/// Maior datagrama UDP sem fragmentacao (MTU 1500 - 20 IP - 8 UDP).
constexpr std::size_t MAX_DATAGRAM = 1472;

enum class State : uint8_t { Off, Connecting, Up, Failed };

/// Liga o radio (bloqueia ~0,3 s: chamar no boot, antes do watchdog). Idempotente.
bool init();
/// (Re)conecta na rede e aponta o destino. port = porta do coletor e porta local.
void start(const char* ssid, const char* pass, const char* host, uint16_t port);
/// Desconecta (o radio continua iniciado).
void stop();
/// Processa o radio/lwIP e a maquina de estados. Chamar sempre no laco principal.
void service(uint32_t now_ms);

State state();
bool up(); ///< associado, com IP e destino conhecido
const char* state_text();
const char* ip_text();   ///< IP local ("-" sem IP)
const char* dest_text(); ///< "ip:porta" do coletor
int rssi();              ///< dBm (0 se indisponivel)

/// Envia um datagrama (n <= MAX_DATAGRAM). false = descartado (contado).
bool send(const uint8_t* p, std::size_t n);
uint32_t sent();
uint32_t drops();
void clear_drops();

/// Linhas de comando recebidas por UDP; true quando `out` tem uma linha.
bool read_line(char* out, std::size_t cap);

} // namespace pearl::wifi
