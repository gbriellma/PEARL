#!/usr/bin/env bash
# P.E.A.R.L. - grava o firmware na BitDogLab ligada por USB a esta maquina.
#   ./gravar_firmware.sh [firmware.uf2]
# Usa o "reset por 1200 baud" da USB do Pico (entra em BOOTSEL sozinho) e copia o
# .uf2 para o drive RPI-RP2. Se a placa estiver travada: segure BOOTSEL ao ligar.
set -euo pipefail
RAIZ="$(cd "$(dirname "$0")/../.." && pwd)"
UF2="${1:-$RAIZ/bitdoglab/firmware.uf2}"
[ -f "$UF2" ] || { echo "nao achei $UF2"; exit 1; }

drive() { lsblk -rno NAME,LABEL 2>/dev/null | awk '$2=="RPI-RP2"{print "/dev/"$1; exit}'; }

if [ -z "$(drive)" ]; then
    PORTA="${PEARL_SERIAL:-$(ls /dev/ttyACM* 2>/dev/null | head -1)}"
    [ -n "$PORTA" ] || { echo "BitDogLab nao encontrada (nem /dev/ttyACM*, nem drive RPI-RP2)"; exit 1; }
    echo "== reiniciando $PORTA em BOOTSEL (1200 baud)"
    sudo systemctl stop pearl-coletor 2>/dev/null || true
    python3 - "$PORTA" <<'PY'
import sys, termios, os
fd = os.open(sys.argv[1], os.O_RDWR | os.O_NOCTTY)
a = termios.tcgetattr(fd); a[4] = a[5] = termios.B1200; termios.tcsetattr(fd, termios.TCSANOW, a)
os.close(fd)
PY
    for _ in $(seq 1 40); do [ -n "$(drive)" ] && break; sleep 0.25; done
fi
DEV="$(drive)"; [ -n "$DEV" ] || { echo "drive RPI-RP2 nao apareceu"; exit 1; }
MNT="$(mktemp -d)"
sudo mount "$DEV" "$MNT"
echo "== copiando $(basename "$UF2") para $DEV"
sudo cp "$UF2" "$MNT/" && sync
sudo umount "$MNT" 2>/dev/null || true; rmdir "$MNT"
echo "== gravado; a placa reinicia sozinha"
sleep 3
sudo systemctl start pearl-coletor 2>/dev/null || true
