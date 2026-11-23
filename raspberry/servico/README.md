# Coletor P.E.A.R.L. no Raspberry Pi

A BitDogLab envia os dados por **UDP pelo Wi‑Fi (padrão)** ou pela **USB**. Os dois
caminhos usam o mesmo protocolo binário (`A5 5A … CRC`) e geram os mesmos `.bin`
do cartão SD, que o `treinamento/pearl_dados.py` lê sem mudanças.

```
BitDogLab (Pico W) --Wi-Fi PEARL_REDE--> Pi 192.168.4.1:5000  (padrão)
BitDogLab          --cabo USB----------> Pi /dev/ttyACM0      (alternativa)
```

## Instalação (uma vez, no Pi)

```bash
cd ~/PEARL/raspberry/servico
./instalar.sh --hotspot   # venv + serviço + rede Wi-Fi PEARL_REDE no wlan0
./gravar_firmware.sh      # grava bitdoglab/firmware.uf2 na placa ligada por USB
```

Sem `--hotspot` o Pi não cria a rede (use se a placa e o Pi estiverem num roteador;
nesse caso ajuste `wifi_ssid`/`wifi_pass` e `udp_host=<IP do Pi>` no `config.txt`).

## Uso

| O quê | Como |
|---|---|
| Logs ao vivo | `journalctl -u pearl-coletor -f` |
| Trocar para USB | `PEARL_FONTE=usb` em `/etc/default/pearl-coletor` e `sudo systemctl restart pearl-coletor` |
| Rótulo do ensaio | `PEARL_ROTULO=VAZAMENTO` no mesmo arquivo + restart |
| Dados | `raspberry/datas/bitdoglab/AAAAMMDD_HHMMSS_<FONTE>_E001_<ROTULO>_P01.bin` |
| Rodar à mão | `../../.venv/bin/python ../coletores/coletor_pearl.py --fonte usb` |

## Lado da placa (`/PEARL/config.txt` no cartão SD, ou comandos USB/UDP)

```
link=UDP            # UDP (padrão) ou USB
wifi_ssid=PEARL_REDE
wifi_pass=SENHA_GENERICA
udp_host=           # vazio = gateway da rede (o Pi no modo hotspot)
udp_port=5000
```

Comandos novos (USB ou UDP): `LINK [UDP|USB]`, `WIFI [ssid senha]`,
`UDPHOST <ip|GW> [porta]`, depois `SAVE` para gravar no cartão.
No OLED: `W>` no cabeçalho = enviando por Wi‑Fi; página *Estatísticas* mostra o IP.
