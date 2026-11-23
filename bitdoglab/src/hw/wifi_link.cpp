#include "wifi_link.hpp"

#include <cstdio>
#include <cstring>

#include "pico/cyw43_arch.h"

#include "lwip/ip_addr.h"
#include "lwip/netif.h"
#include "lwip/pbuf.h"
#include "lwip/udp.h"

#include "config.hpp"

#ifndef PEARL_LWIPOPTS
#error "lwipopts.h errado: o build precisa usar bitdoglab/include/lwipopts.h"
#endif

namespace pearl::wifi
{

namespace
{
bool g_init = false;
State g_state = State::Off;
char g_ssid[33] = {};
char g_pass[64] = {};
char g_host[16] = {};
uint16_t g_port = 0;

udp_pcb* g_pcb = nullptr;
ip_addr_t g_dest{};
uint16_t g_dest_port = 0;
bool g_dest_ok = false;

uint32_t g_t_state = 0;  // inicio do estado atual (ms)
uint32_t g_t_retry = 0;  // proxima tentativa (ms) no estado Failed
uint32_t g_t_rssi = 0;
int g_rssi = 0;
int g_fail_code = 0;

uint32_t g_sent = 0;
uint32_t g_drops = 0;

char g_ip[16] = "-";
char g_dest_txt[24] = "-";

// Fila de linhas de comando recebidas (preenchida dentro do cyw43_arch_poll)
constexpr std::size_t CMD_SLOTS = 4;
constexpr std::size_t CMD_LEN = 96;
char g_cmd[CMD_SLOTS][CMD_LEN];
std::size_t g_cmd_head = 0, g_cmd_count = 0;

netif* sta() { return &cyw43_state.netif[CYW43_ITF_STA]; }

void set_dest_text()
{
    if (!g_dest_ok) {
        std::snprintf(g_dest_txt, sizeof(g_dest_txt), "-");
        return;
    }
    std::snprintf(g_dest_txt, sizeof(g_dest_txt), "%s:%u", ipaddr_ntoa(&g_dest), g_dest_port);
}

void resolve_dest()
{
    g_dest_port = g_port;
    if (g_host[0] && ipaddr_aton(g_host, &g_dest)) {
        g_dest_ok = true;
    } else {
        const ip4_addr_t* gw = netif_ip4_gw(sta());
        g_dest_ok = gw && !ip4_addr_isany(gw);
        if (g_dest_ok) ip_addr_copy_from_ip4(g_dest, *gw);
    }
    set_dest_text();
}

void on_recv(void*, udp_pcb*, pbuf* p, const ip_addr_t* addr, u16_t port)
{
    if (!p) return;
    // Quem fala com a placa passa a receber os dados (coletor em qualquer IP).
    if (addr) {
        ip_addr_copy(g_dest, *addr);
        g_dest_port = port;
        g_dest_ok = true;
        set_dest_text();
    }
    // Um datagrama pode ter varias linhas separadas por \n.
    char buf[CMD_LEN * 2];
    u16_t n = pbuf_copy_partial(p, buf, sizeof(buf) - 1, 0);
    pbuf_free(p);
    buf[n] = '\0';
    char* save = nullptr;
    for (char* l = strtok_r(buf, "\r\n", &save); l; l = strtok_r(nullptr, "\r\n", &save)) {
        if (!*l || g_cmd_count >= CMD_SLOTS) continue;
        std::size_t slot = (g_cmd_head + g_cmd_count) % CMD_SLOTS;
        std::snprintf(g_cmd[slot], CMD_LEN, "%s", l);
        ++g_cmd_count;
    }
}

void open_pcb()
{
    if (g_pcb) return;
    g_pcb = udp_new_ip_type(IPADDR_TYPE_V4);
    if (!g_pcb) return;
    if (udp_bind(g_pcb, IP_ANY_TYPE, g_port) != ERR_OK) {
        udp_remove(g_pcb);
        g_pcb = nullptr;
        return;
    }
    udp_recv(g_pcb, on_recv, nullptr);
}

void close_pcb()
{
    if (!g_pcb) return;
    udp_remove(g_pcb);
    g_pcb = nullptr;
}

void set_state(State s, uint32_t now)
{
    g_state = s;
    g_t_state = now;
}

void begin_connect(uint32_t now)
{
    g_dest_ok = false;
    set_dest_text();
    std::snprintf(g_ip, sizeof(g_ip), "-");
    const uint32_t auth = g_pass[0] ? CYW43_AUTH_WPA2_AES_PSK : CYW43_AUTH_OPEN;
    int r = cyw43_arch_wifi_connect_async(g_ssid, g_pass[0] ? g_pass : nullptr, auth);
    if (r) {
        g_fail_code = r;
        set_state(State::Failed, now);
        g_t_retry = now + cfg::WIFI_RETRY_MS;
        return;
    }
    set_state(State::Connecting, now);
}
} // namespace

bool init()
{
    if (g_init) return true;
#ifdef CYW43_COUNTRY_BRAZIL
    if (cyw43_arch_init_with_country(CYW43_COUNTRY_BRAZIL)) return false;
#else
    if (cyw43_arch_init()) return false;
#endif
    cyw43_arch_enable_sta_mode();
    g_init = true;
    return true;
}

void start(const char* ssid, const char* pass, const char* host, uint16_t port)
{
    if (!g_init && !init()) {
        g_state = State::Failed;
        return;
    }
    std::snprintf(g_ssid, sizeof(g_ssid), "%s", ssid ? ssid : "");
    std::snprintf(g_pass, sizeof(g_pass), "%s", pass ? pass : "");
    std::snprintf(g_host, sizeof(g_host), "%s", host ? host : "");
    if (g_pcb && port != g_port) close_pcb();
    g_port = port;
    cyw43_arch_lwip_begin();
    open_pcb();
    cyw43_arch_lwip_end();
    if (g_state != State::Off) cyw43_wifi_leave(&cyw43_state, CYW43_ITF_STA);
    begin_connect(to_ms_since_boot(get_absolute_time()));
}

void stop()
{
    if (!g_init) return;
    cyw43_arch_lwip_begin();
    close_pcb();
    cyw43_arch_lwip_end();
    if (g_state != State::Off) cyw43_wifi_leave(&cyw43_state, CYW43_ITF_STA);
    g_state = State::Off;
    g_dest_ok = false;
    set_dest_text();
    std::snprintf(g_ip, sizeof(g_ip), "-");
}

void service(uint32_t now)
{
    if (!g_init) return;
    cyw43_arch_poll(); // no modo threadsafe_background nao faz nada; no modo poll e obrigatorio
    if (g_state == State::Off) return;

    cyw43_arch_lwip_begin(); // o lwIP roda em interrupcao: trava enquanto mexe no destino
    const int st = cyw43_tcpip_link_status(&cyw43_state, CYW43_ITF_STA);
    switch (g_state) {
    case State::Connecting:
        if (st == CYW43_LINK_UP) {
            std::snprintf(g_ip, sizeof(g_ip), "%s", ip4addr_ntoa(netif_ip4_addr(sta())));
            resolve_dest();
            // Sem economia de energia: menor latencia e sem perdas em rajada.
#ifdef CYW43_NONE_PM
            cyw43_wifi_pm(&cyw43_state, CYW43_NONE_PM);
#else
            cyw43_wifi_pm(&cyw43_state, CYW43_PERFORMANCE_PM);
#endif
            set_state(State::Up, now);
            g_t_rssi = 0;
        } else if (st == CYW43_LINK_FAIL || st == CYW43_LINK_NONET || st == CYW43_LINK_BADAUTH ||
                   now - g_t_state > cfg::WIFI_CONNECT_TIMEOUT_MS) {
            g_fail_code = st;
            cyw43_wifi_leave(&cyw43_state, CYW43_ITF_STA);
            set_state(State::Failed, now);
            g_t_retry = now + cfg::WIFI_RETRY_MS;
        }
        break;
    case State::Up:
        if (st != CYW43_LINK_UP) {
            g_fail_code = st;
            g_dest_ok = false;
            set_dest_text();
            std::snprintf(g_ip, sizeof(g_ip), "-");
            cyw43_wifi_leave(&cyw43_state, CYW43_ITF_STA);
            set_state(State::Failed, now);
            g_t_retry = now + 1000; // caiu: tenta de novo logo
            break;
        }
        if (!g_dest_ok) resolve_dest(); // gateway pode chegar depois
        if (now - g_t_rssi >= 5000) {
            g_t_rssi = now;
            int32_t r = 0;
            if (!cyw43_wifi_get_rssi(&cyw43_state, &r)) g_rssi = static_cast<int>(r);
        }
        break;
    case State::Failed:
        if (static_cast<int32_t>(now - g_t_retry) >= 0) begin_connect(now);
        break;
    case State::Off: break;
    }
    cyw43_arch_lwip_end();
}

State state() { return g_state; }
bool up() { return g_state == State::Up && g_dest_ok && g_pcb; }

const char* state_text()
{
    static char t[24];
    switch (g_state) {
    case State::Off: return "desligado";
    case State::Connecting: return "conectando";
    case State::Up: return "conectado";
    case State::Failed:
        std::snprintf(t, sizeof(t), "falhou(%s)",
                      g_fail_code == CYW43_LINK_BADAUTH ? "senha"
                      : g_fail_code == CYW43_LINK_NONET ? "sem rede"
                                                        : "tempo");
        return t;
    }
    return "?";
}
const char* ip_text() { return g_ip; }
const char* dest_text() { return g_dest_txt; }
int rssi() { return g_state == State::Up ? g_rssi : 0; }

bool send(const uint8_t* p, std::size_t n)
{
    if (!up() || n > MAX_DATAGRAM) {
        if (g_state == State::Up) ++g_drops;
        return false;
    }
    cyw43_arch_lwip_begin();
    pbuf* b = pbuf_alloc(PBUF_TRANSPORT, static_cast<u16_t>(n), PBUF_RAM);
    err_t e = ERR_MEM;
    if (b) {
        std::memcpy(b->payload, p, n);
        e = udp_sendto(g_pcb, b, &g_dest, g_dest_port);
        pbuf_free(b);
    }
    cyw43_arch_lwip_end();
    if (e != ERR_OK) {
        ++g_drops;
        return false;
    }
    ++g_sent;
    return true;
}

uint32_t sent() { return g_sent; }
uint32_t drops() { return g_drops; }
void clear_drops() { g_drops = 0; }

bool read_line(char* out, std::size_t cap)
{
    if (!g_init || !cap) return false;
    cyw43_arch_lwip_begin(); // a fila e preenchida pelo callback do lwIP
    bool have = g_cmd_count > 0;
    if (have) {
        std::snprintf(out, cap, "%s", g_cmd[g_cmd_head]);
        g_cmd_head = (g_cmd_head + 1) % CMD_SLOTS;
        --g_cmd_count;
    }
    cyw43_arch_lwip_end();
    return have;
}

} // namespace pearl::wifi
