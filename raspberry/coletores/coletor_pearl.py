#!/usr/bin/env python3
"""P.E.A.R.L. — coletor da BitDogLab (ADS131M04, 4 canais x 24 bits).

Duas fontes, o MESMO protocolo binario do firmware (bitdoglab/src/core/protocol.hpp):

    --fonte udp  (padrao)  Wi-Fi do Pico W -> datagramas UDP na porta 5000
    --fonte usb            USB-CDC (/dev/ttyACM*), envia START e le o fluxo

Pacote: A5 5A | tipo | 0 | tam u16 LE | payload | CRC-16/CCITT-FALSE u16 LE
    tipo 1 DATA   : u32 indice | u16 n | u8 flags | u8 0 | n x 4 canais x int24 BE
    tipo 2 TEXT   : ASCII (respostas, STAT, NET ...)
    tipo 3 CONFIG : u32 clkin | u16 osr | u8 ganho[4] | mux | dcblock | pwr | 0 | u16 bloco

Saida: arquivos .bin no MESMO formato dos gravados no cartao SD (blocos DATA de
256 amostras + linhas META/END), lidos sem mudanca por treinamento/pearl_dados.py.
O UDP chega em partes de ate 112 amostras; o coletor remonta os blocos de 256
pelo indice. Partes perdidas viram lacuna (flag GAP no bloco seguinte).

Exemplos:
    python3 coletor_pearl.py                          # UDP, rotulo SEM_VAZAMENTO
    python3 coletor_pearl.py --rotulo VAZAMENTO
    python3 coletor_pearl.py --fonte usb --serial /dev/ttyACM0
    python3 coletor_pearl.py --cmd "OSR 512" --cmd "GAIN 32"   # comandos ao conectar
"""
from __future__ import annotations

import argparse
import binascii
import glob
import os
import select
import signal
import socket
import struct
import sys
import time
from datetime import datetime, timezone

BASE_DIR = os.path.dirname(os.path.abspath(__file__))
DIR_PADRAO = os.path.normpath(os.path.join(BASE_DIR, "..", "datas", "bitdoglab"))

SYNC = b"\xA5\x5A"
TIPO_DATA, TIPO_TEXT, TIPO_CONFIG = 1, 2, 3
FLAG_ADC_CRC, FLAG_SIM, FLAG_GAP = 0x01, 0x02, 0x04
BYTES_AMOSTRA = 12  # 4 canais x int24
BLOCO = 256  # amostras por bloco no arquivo (= firmware / pearl_dados.py)
MAX_PAYLOAD = 4096
USB_VID_RP2040 = "2e8a"

_parar = False


def _sinal_parar(*_):
    global _parar
    _parar = True


def crc16(dados: bytes) -> int:
    return binascii.crc_hqx(dados, 0xFFFF)


def montar_pacote(tipo: int, payload: bytes) -> bytes:
    cab = bytes([tipo, 0]) + struct.pack("<H", len(payload))
    return SYNC + cab + payload + struct.pack("<H", crc16(cab + payload))


def epoch_local() -> int:
    """Segundos desde 1970 na hora LOCAL (o comando TIME da placa espera isso)."""
    return int(datetime.now().replace(tzinfo=timezone.utc).timestamp())


def log(msg: str) -> None:
    print(f"{datetime.now():%H:%M:%S} {msg}", flush=True)


# ---------------------------------------------------------------------------
# Parser de fluxo (USB) e de datagramas (UDP)
# ---------------------------------------------------------------------------
class Parser:
    """Extrai pacotes validos (CRC ok) de um fluxo de bytes."""

    def __init__(self) -> None:
        self.buf = bytearray()
        self.crc_ruim = 0

    def alimentar(self, dados: bytes):
        self.buf += dados
        b = self.buf
        while True:
            pos = b.find(SYNC)
            if pos < 0:
                del b[: max(0, len(b) - 1)]
                return
            if pos:
                del b[:pos]
            if len(b) < 6:
                return
            tam = b[4] | (b[5] << 8)
            if tam > MAX_PAYLOAD:
                del b[:1]
                continue
            fim = 6 + tam + 2
            if len(b) < fim:
                return
            if crc16(bytes(b[2 : 6 + tam])) != (b[6 + tam] | (b[7 + tam] << 8)):
                self.crc_ruim += 1
                del b[:1]
                continue
            yield b[2], bytes(b[6 : 6 + tam])
            del b[:fim]


# ---------------------------------------------------------------------------
# Remontagem em blocos de 256 + gravacao em .bin
# ---------------------------------------------------------------------------
class Gravador:
    def __init__(self, pasta: str, fonte: str, rotulo: str, ensaio: int, pos: int, dividir_min: float) -> None:
        self.pasta, self.fonte, self.rotulo = pasta, fonte, rotulo
        self.ensaio, self.pos, self.dividir_s = ensaio, pos, dividir_min * 60
        os.makedirs(pasta, exist_ok=True)
        self.arq = None
        self.nome = ""
        self.t_abertura = 0.0
        self.parte = 0
        self.config: bytes | None = None
        self.meta_cfg = ""
        # remontagem
        self.ini: int | None = None  # indice da 1a amostra do bloco pendente
        self.pend = bytearray()
        self.flags_pend = 0
        self.prox: int | None = None  # proximo indice esperado
        # estatisticas
        self.amostras = 0
        self.blocos = 0
        self.lacunas = 0
        self.perdidas = 0
        self.sim = False

    # -- configuracao do ADC (pacote CONFIG) --
    def set_config(self, payload: bytes) -> bool:
        if len(payload) < 16:
            return False
        mudou = payload[:14] != (self.config or b"")[:14]
        self.config = payload
        clkin, osr = struct.unpack_from("<IH", payload, 0)
        g = payload[6:10]
        fs = clkin / (2 * osr) if osr else 0
        self.meta_cfg = (
            f"META clkin={clkin} osr={osr} fs={fs:.4f} gain={g[0]},{g[1]},{g[2]},{g[3]} "
            f"dcblock={payload[11]} mux={'SHORT' if payload[10] else 'NORMAL'} pwr={payload[12]} block={BLOCK_STR}"
        )
        if mudou and self.arq:  # mudou OSR/ganho no meio: arquivo novo
            self.fechar("config")
        return mudou

    def fs(self) -> float:
        if not self.config:
            return 0.0
        clkin, osr = struct.unpack_from("<IH", self.config, 0)
        return clkin / (2 * osr) if osr else 0.0

    # -- arquivos --
    def _abrir(self) -> None:
        self.parte += 1
        agora = datetime.now()
        self.nome = os.path.join(
            self.pasta,
            f"{agora:%Y%m%d_%H%M%S}_{self.fonte.upper()}_E{self.ensaio:03d}_{self.rotulo}_P{self.pos:02d}.bin",
        )
        self.arq = open(self.nome, "wb")
        self.t_abertura = time.monotonic()
        meta1 = (
            f"META v=1 fw=coletor_pearl fonte={self.fonte} part={self.parte} label={self.rotulo} "
            f"trial={self.ensaio} pos={self.pos} source={'SIM' if self.sim else 'ADC'} start={agora:%Y-%m-%dT%H:%M:%S}"
        )
        self.arq.write(montar_pacote(TIPO_TEXT, meta1.encode()))
        if self.meta_cfg:
            self.arq.write(montar_pacote(TIPO_TEXT, self.meta_cfg.encode()))
        if self.config:
            self.arq.write(montar_pacote(TIPO_CONFIG, self.config))
        log(f"gravando {self.nome}")

    def fechar(self, motivo: str = "fim") -> None:
        if not self.arq:
            return
        self._descartar_pendente()
        fim = f"END part={self.parte} motivo={motivo} blocos={self.blocos} lacunas={self.lacunas}"
        self.arq.write(montar_pacote(TIPO_TEXT, fim.encode()))
        self.arq.close()
        log(f"fechado {os.path.basename(self.nome)} ({motivo})")
        self.arq = None

    def _escrever_bloco(self, ini: int, flags: int, amostras: bytes) -> None:
        if self.arq is None:
            if not self.config:
                return  # espera o CONFIG (fs/ganho) antes de abrir o arquivo
            self._abrir()
        payload = struct.pack("<IHBB", ini & 0xFFFFFFFF, BLOCO, flags, 0) + amostras
        self.arq.write(montar_pacote(TIPO_DATA, payload))
        self.blocos += 1
        if self.dividir_s and time.monotonic() - self.t_abertura >= self.dividir_s:
            self.arq.flush()
            self.fechar("divisao")

    def _descartar_pendente(self) -> None:
        self.ini = None
        self.pend.clear()

    # -- dados --
    def data(self, payload: bytes) -> None:
        if len(payload) < 8:
            return
        ini, n, flags = struct.unpack_from("<IHB", payload, 0)
        amostras = payload[8 : 8 + n * BYTES_AMOSTRA]
        if len(amostras) != n * BYTES_AMOSTRA or n == 0:
            return
        sim = bool(flags & FLAG_SIM)
        if sim != self.sim and self.arq:
            self.fechar("fonte")
        self.sim = sim
        self.amostras += n

        if self.prox is not None and ini != self.prox:
            salto = (ini - self.prox) & 0xFFFFFFFF
            if salto < 0x80000000:  # avancou: amostras perdidas
                self.perdidas += salto
            self.lacunas += 1
            self._descartar_pendente()  # bloco incompleto nao entra no arquivo
            self.flags_pend |= FLAG_GAP
        elif flags & FLAG_GAP:
            self.flags_pend |= FLAG_GAP
        self.prox = (ini + n) & 0xFFFFFFFF

        if self.ini is None:
            self.ini = ini
        self.flags_pend |= flags & (FLAG_ADC_CRC | FLAG_SIM)
        self.pend += amostras
        bloco_bytes = BLOCO * BYTES_AMOSTRA
        while len(self.pend) >= bloco_bytes:
            self._escrever_bloco(self.ini, self.flags_pend, bytes(self.pend[:bloco_bytes]))
            del self.pend[:bloco_bytes]
            self.ini = (self.ini + BLOCO) & 0xFFFFFFFF
            self.flags_pend = flags & FLAG_SIM


BLOCK_STR = str(BLOCO)


# ---------------------------------------------------------------------------
# Fontes
# ---------------------------------------------------------------------------
class FonteUDP:
    def __init__(self, porta: int, comandos: list[str]) -> None:
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 1 << 20)
        self.sock.bind(("0.0.0.0", porta))
        self.placa: tuple[str, int] | None = None
        self.comandos = comandos
        log(f"UDP escutando em 0.0.0.0:{porta} (aguardando a BitDogLab...)")

    def ler(self, timeout: float):
        r, _, _ = select.select([self.sock], [], [], timeout)
        if not r:
            return []
        saida = []
        while True:
            try:
                dados, end = self.sock.recvfrom(4096)
            except BlockingIOError:
                break
            if end != self.placa:
                self.placa = end
                log(f"BitDogLab em {end[0]}:{end[1]}")
                self._ao_conectar()
            saida.append(dados)
            self.sock.setblocking(False)
        self.sock.setblocking(True)
        return saida

    def _ao_conectar(self) -> None:
        # TIME: hora local para nomes de arquivo no SD; START: garante o fluxo
        self.enviar(f"TIME {epoch_local()}")
        for c in self.comandos:
            self.enviar(c)
        self.enviar("START")

    def enviar(self, linha: str) -> None:
        if self.placa:
            self.sock.sendto((linha + "\n").encode(), self.placa)

    def descricao(self) -> str:
        return f"udp {self.placa[0]}" if self.placa else "udp (sem placa)"

    def fechar(self) -> None:
        self.sock.close()


class FonteUSB:
    def __init__(self, porta: str | None, comandos: list[str]) -> None:
        try:
            import serial  # pyserial
        except ImportError:
            sys.exit("pyserial nao instalado: pip install pyserial")
        self.serial_mod = serial
        self.porta_pedida = porta
        self.comandos = comandos
        self.ser = None

    @staticmethod
    def detectar() -> str | None:
        for dev in sorted(glob.glob("/sys/class/tty/ttyACM*")):
            vid_path = os.path.join(dev, "device", "..", "idVendor")
            try:
                with open(vid_path) as f:
                    if f.read().strip().lower() == USB_VID_RP2040:
                        return "/dev/" + os.path.basename(dev)
            except OSError:
                pass
        acm = sorted(glob.glob("/dev/ttyACM*"))
        return acm[0] if acm else None

    def _abrir(self) -> bool:
        porta = self.porta_pedida or self.detectar()
        if not porta:
            return False
        try:
            self.ser = self.serial_mod.Serial(porta, 115200, timeout=0)
        except Exception as e:  # noqa: BLE001
            log(f"USB {porta}: {e}")
            self.ser = None
            return False
        log(f"USB conectada em {porta}")
        time.sleep(0.2)
        self.ser.reset_input_buffer()
        self.enviar(f"TIME {epoch_local()}")
        for c in self.comandos:
            self.enviar(c)
        self.enviar("START")
        return True

    def ler(self, timeout: float):
        if self.ser is None:
            if not self._abrir():
                time.sleep(min(timeout, 1.0))
                return []
        try:
            r, _, _ = select.select([self.ser.fileno()], [], [], timeout)
            if not r:
                return []
            dados = self.ser.read(65536)
            if not dados:  # select acordou sem dados: porta caiu
                raise OSError("porta fechada")
            return [dados]
        except Exception as e:  # noqa: BLE001
            log(f"USB desconectada ({e}); tentando de novo...")
            try:
                self.ser.close()
            except Exception:  # noqa: BLE001
                pass
            self.ser = None
            return []

    def enviar(self, linha: str) -> None:
        if self.ser:
            try:
                self.ser.write((linha + "\n").encode())
            except Exception:  # noqa: BLE001
                pass

    def descricao(self) -> str:
        return f"usb {self.ser.port}" if self.ser else "usb (sem placa)"

    def fechar(self) -> None:
        if self.ser:
            self.enviar("STOP")
            self.ser.close()


# ---------------------------------------------------------------------------
def main() -> None:
    ap = argparse.ArgumentParser(description="Coletor P.E.A.R.L. da BitDogLab (UDP padrao, ou USB)")
    ap.add_argument("--fonte", choices=["udp", "usb"], default=os.environ.get("PEARL_FONTE", "udp"))
    ap.add_argument("--porta", type=int, default=int(os.environ.get("PEARL_PORTA", "5000")), help="porta UDP")
    ap.add_argument("--serial", default=os.environ.get("PEARL_SERIAL") or None, help="porta USB (auto se omitido)")
    ap.add_argument("--saida", default=os.environ.get("PEARL_SAIDA", DIR_PADRAO), help="pasta dos .bin")
    ap.add_argument("--rotulo", default=os.environ.get("PEARL_ROTULO", "SEM_VAZAMENTO"))
    ap.add_argument("--ensaio", type=int, default=int(os.environ.get("PEARL_ENSAIO", "1")))
    ap.add_argument("--posicao", type=int, default=int(os.environ.get("PEARL_POSICAO", "1")))
    ap.add_argument("--dividir-min", type=float, default=float(os.environ.get("PEARL_DIVIDIR_MIN", "10")),
                    help="novo arquivo a cada N minutos (0 = nao divide)")
    ap.add_argument("--cmd", action="append", default=[], help="comando enviado a placa ao conectar (repetivel)")
    ap.add_argument("--sem-gravar", action="store_true", help="so mostra estatisticas")
    a = ap.parse_args()

    rotulo = "".join(c if c.isalnum() or c in "_-" else "_" for c in a.rotulo) or "TESTE"
    comandos = a.cmd + [c for c in os.environ.get("PEARL_CMDS", "").split(";") if c.strip()]
    fonte = FonteUDP(a.porta, comandos) if a.fonte == "udp" else FonteUSB(a.serial, comandos)
    grav = Gravador(a.saida, a.fonte, rotulo, a.ensaio, a.posicao, 0 if a.sem_gravar else a.dividir_min)
    if a.sem_gravar:
        grav._abrir = lambda: None  # type: ignore[method-assign]
        grav._escrever_bloco = lambda *x: setattr(grav, "blocos", grav.blocos + 1)  # type: ignore[method-assign]
    parser = Parser()

    signal.signal(signal.SIGINT, _sinal_parar)
    signal.signal(signal.SIGTERM, _sinal_parar)

    t_stat = t_dado = t_config = time.monotonic()
    amostras_ult = 0
    ultimo_texto = ""
    while not _parar:
        for chunk in fonte.ler(0.5):
            # UDP: cada datagrama tem pacotes inteiros (parser novo, sem resto de outro datagrama)
            p = Parser() if a.fonte == "udp" else parser
            for tipo, payload in p.alimentar(chunk):
                if tipo == TIPO_DATA:
                    grav.data(payload)
                    t_dado = time.monotonic()
                elif tipo == TIPO_CONFIG:
                    t_config = time.monotonic()
                    if grav.set_config(payload):
                        log(f"config: {grav.meta_cfg[5:]}")
                elif tipo == TIPO_TEXT:
                    txt = payload.decode("ascii", "replace").strip()
                    if not txt.startswith(("STAT ", "NET ")):
                        log(f"placa: {txt}")
                    ultimo_texto = txt if txt.startswith("NET ") else ultimo_texto
            if p is not parser:
                parser.crc_ruim += p.crc_ruim

        agora = time.monotonic()
        # Placa viva (CONFIG chegando) mas sem dados: pede START (ex.: alguem mandou STOP)
        if a.fonte == "udp" and agora - t_dado > 5 and agora - t_config < 3:
            fonte.enviar("START")
            t_dado = agora
        if agora - t_stat >= 5:
            dt = agora - t_stat
            taxa = (grav.amostras - amostras_ult) / dt
            amostras_ult, t_stat = grav.amostras, agora
            fs = grav.fs()
            extra = f" | {ultimo_texto[4:]}" if ultimo_texto else ""
            log(
                f"{fonte.descricao()} | {taxa:7.1f} am/s (fs {fs:.1f}) | blocos {grav.blocos} | "
                f"lacunas {grav.lacunas} perdidas {grav.perdidas} | crc {parser.crc_ruim}{extra}"
            )

    grav.fechar("parado")
    fonte.fechar()
    log("coletor encerrado")


if __name__ == "__main__":
    main()
