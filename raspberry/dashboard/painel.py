"""Base do dashboard offline P.E.A.R.L. — sem dependencias externas.

Le: raspberry/datas/dataset_wireless.csv (8000+label) ou dataset_wireless_v2.csv
    (ts,seq,gap,perdas,clip + 8000 + classe) — detecta pelo nº de colunas.
Gera: raspberry/dashboard/painel.html autocontido (canvas JS inline, abre offline no Pi).

Uso: python3 raspberry/dashboard/painel.py [dataset.csv] [saida.html]
"""
import csv
import json
import os
import sys

import dsp

BASE = os.path.dirname(os.path.abspath(__file__))
DATAS = os.path.join(BASE, "..", "datas")
ENTRADA = sys.argv[1] if len(sys.argv) > 1 else os.path.join(DATAS, "dataset_wireless_v2.csv")
SAIDA = sys.argv[2] if len(sys.argv) > 2 else os.path.join(BASE, "painel.html")


def carrega_linhas(path, max_por_classe=3):
    ex = {}
    with open(path, newline="") as f:
        for row in csv.reader(f):
            if not row:
                continue
            vals = [v for v in row if v != ""]
            sinal, classe, meta = None, None, {}
            if len(vals) == 8001:
                # legado: 8000 + label (tudo numerico)
                try:
                    nums = [float(v) for v in vals]
                except ValueError:
                    continue
                sinal, classe = nums[:-1], int(nums[-1])
            elif len(vals) == 8006:
                # v2: timestamp_iso,seq,gap,perdas,clip + 8000 + classe
                try:
                    sinal = [float(v) for v in vals[5:-1]]
                    classe = int(float(vals[-1]))
                    meta = {"gap": vals[2], "clip": vals[4], "seq": vals[1]}
                except ValueError:
                    continue
            else:
                continue
            if classe not in ex:
                ex[classe] = []
            if len(ex[classe]) < max_por_classe:
                ex[classe].append((sinal, meta))
    return ex


def decimar(sinal, passo=8):
    return sinal[::passo]


def main():
    exemplos = carrega_linhas(ENTRADA)
    if not exemplos:
        print(f"Nenhuma linha valida em {ENTRADA}")
        sys.exit(1)

    blocos = {}
    for classe, lista in exemplos.items():
        sinal, meta = lista[0]
        freqs, mag = dsp.espectro_db(sinal)
        blocos[str(classe)] = {
            "onda": decimar(sinal),          # 1000 pts p/ canvas
            "freqs": freqs.tolist(),
            "espectro": mag.tolist(),
            "rms": dsp.envelope_rms(sinal).tolist(),
            "stats": dsp.stats(sinal),
            "meta": meta,
        }

    payload = json.dumps(blocos)
    html = """<!DOCTYPE html><html lang="pt-BR"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>P.E.A.R.L. — Painel base</title>
<style>body{font-family:system-ui,sans-serif;background:#0f1419;color:#e6edf3;margin:0;padding:16px}
h1{font-size:20px}h2{font-size:16px;color:#8fd0ff}.grid{display:grid;grid-template-columns:1fr 1fr;gap:12px}
.card{background:#161d24;border:1px solid #2a343d;border-radius:10px;padding:12px}
canvas{width:100%;height:180px;background:#0a0e12;border-radius:6px}
table{border-collapse:collapse;font-size:13px}td,th{border:1px solid #2a343d;padding:4px 8px;text-align:right}
.warn{color:#ffb454}</style></head><body>
<h1>P.E.A.R.L. — Painel base (offline, sem CDN)</h1>
<p>Fonte: __ENTRADA__ | Onda decimada 8x | FFT sem DC (Hann, dB) | RMS janela 128</p>
<div class="grid">
<div class="card"><h2>Onda — classe 0 (fluxo constante)</h2><canvas id="onda0"></canvas></div>
<div class="card"><h2>Onda — classe 1 (vazamento)</h2><canvas id="onda1"></canvas></div>
<div class="card"><h2>Espectro dB — comparativo</h2><canvas id="spec"></canvas></div>
<div class="card"><h2>Envelope RMS — comparativo</h2><canvas id="rms"></canvas></div>
<div class="card"><h2>Stats classe 0</h2><table id="t0"></table></div>
<div class="card"><h2>Stats classe 1</h2><table id="t1"></table></div>
</div>
<p class="warn">Clip alto recorrente (&gt;1%) = alerta de front-end: piezo sem clamp pode queimar o ADC.</p>
<script>const D=__PAYLOAD__;
function plot(id,series,opts){const c=document.getElementById(id),x=c.getContext('2d');
const W=c.width=c.clientWidth*2,H=c.height=360;const all=series.flatMap(s=>s.data);
let mn=Math.min(...all),mx=Math.max(...all);if(mx==mn)mx=mn+1;
x.clearRect(0,0,W,H);const cols=['#58c7ff','#ffb454','#7dffa8'];
series.forEach((s,i)=>{x.strokeStyle=cols[i%3];x.lineWidth=2;x.beginPath();
s.data.forEach((v,j)=>{const px=j/(s.data.length-1)*W,py=H-((v-mn)/(mx-mn))*(H-20)-10;
j?x.lineTo(px,py):x.moveTo(px,py)});x.stroke();});}
if(D['0'])plot('onda0',[{data:D['0'].onda}]);
if(D['1'])plot('onda1',[{data:D['1'].onda}]);
if(D['0']&&D['1']){plot('spec',[{data:D['0'].espectro},{data:D['1'].espectro}]);
plot('rms',[{data:D['0'].rms},{data:D['1'].rms}]);}
function tab(id,s){const t=document.getElementById(id);let h='';
for(const k in s)h+='<tr><td>'+k+'</td><td>'+s[k]+'</td></tr>';t.innerHTML=h;}
if(D['0'])tab('t0',D['0'].stats);if(D['1'])tab('t1',D['1'].stats);</script>
</body></html>"""
    html = html.replace("__PAYLOAD__", payload).replace("__ENTRADA__", os.path.basename(ENTRADA))
    with open(SAIDA, "w") as f:
        f.write(html)
    print(f"OK: {SAIDA} ({os.path.getsize(SAIDA)//1024} KB) a partir de {ENTRADA}")


if __name__ == "__main__":
    main()
