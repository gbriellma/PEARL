#!/usr/bin/env bash
# P.E.A.R.L. - instala o coletor no Raspberry Pi.
#   ./instalar.sh             -> venv + dependencias + servico (coletor UDP inicia no boot)
#   ./instalar.sh --hotspot   -> tambem cria a rede Wi-Fi PEARL_REDE (192.168.4.1) no wlan0
# Rode de dentro do repositorio, como o usuario normal (pede sudo quando precisa).
set -euo pipefail
RAIZ="$(cd "$(dirname "$0")/../.." && pwd)"
USUARIO="$(id -un)"
SSID="${PEARL_SSID:-PEARL_REDE}"
SENHA="${PEARL_SENHA:-SENHA_GENERICA}"

echo "== P.E.A.R.L. em $RAIZ (usuario $USUARIO)"

echo "== dependencias do sistema"
sudo apt-get update -qq
sudo apt-get install -y -qq python3-venv python3-pip >/dev/null

echo "== ambiente Python (.venv)"
[ -x "$RAIZ/.venv/bin/python" ] || python3 -m venv "$RAIZ/.venv"
"$RAIZ/.venv/bin/pip" install -q --upgrade pip
"$RAIZ/.venv/bin/pip" install -q pyserial
# pacotes do treinamento/painel (podem demorar no Pi; falha aqui nao impede o coletor)
"$RAIZ/.venv/bin/pip" install -q -r "$RAIZ/requirements.txt" || echo "AVISO: requirements.txt nao instalou por completo (coletor nao depende dele)"

echo "== acesso a USB (grupo dialout)"
sudo usermod -aG dialout "$USUARIO"

echo "== servico pearl-coletor"
[ -f /etc/default/pearl-coletor ] || sudo install -m 644 "$RAIZ/raspberry/servico/pearl-coletor.default" /etc/default/pearl-coletor
sed -e "s|@RAIZ@|$RAIZ|g" -e "s|@USUARIO@|$USUARIO|g" "$RAIZ/raspberry/servico/pearl-coletor.service" \
    | sudo tee /etc/systemd/system/pearl-coletor.service >/dev/null
mkdir -p "$RAIZ/raspberry/datas/bitdoglab"
sudo systemctl daemon-reload
sudo systemctl enable pearl-coletor >/dev/null
sudo systemctl restart pearl-coletor

if [ "${1:-}" = "--hotspot" ]; then
    echo "== hotspot $SSID em wlan0 (192.168.4.1/24, DHCP para a BitDogLab)"
    sudo nmcli radio wifi on
    sudo nmcli con delete "$SSID" >/dev/null 2>&1 || true
    sudo nmcli con add type wifi ifname wlan0 con-name "$SSID" autoconnect yes ssid "$SSID" \
        802-11-wireless.mode ap 802-11-wireless.band bg 802-11-wireless.channel 6 \
        ipv4.method shared ipv4.addresses 192.168.4.1/24 ipv6.method disabled \
        wifi-sec.key-mgmt wpa-psk wifi-sec.psk "$SENHA" wifi-sec.proto rsn wifi-sec.pairwise ccmp \
        connection.autoconnect-priority 100 >/dev/null
    sudo nmcli con up "$SSID" >/dev/null
fi

echo "== pronto"
systemctl --no-pager --lines=5 status pearl-coletor || true
echo "Logs: journalctl -u pearl-coletor -f   |   Dados: $RAIZ/raspberry/datas/bitdoglab"
