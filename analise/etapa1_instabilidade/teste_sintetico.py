"""Sanidade: rotacao conhecida (f_r) + harmonicos + rede 60/180 Hz + ruido branco, em contagens do ADC."""
import numpy as np
from etapa1_features import janelas, FS
rng = np.random.default_rng(20261122)
ok = True
for fr_true in (72.3, 83.2, 91.7):
    t = np.arange(int(FS * 30)) / FS
    s = sum(np.sin(2 * np.pi * k * fr_true * t + k) / k for k in range(1, 9))
    s += 2.0 * np.sin(2 * np.pi * 60 * t) + 1.0 * np.sin(2 * np.pi * 180 * t) + 0.5 * rng.standard_normal(len(t))
    x = np.round(np.stack([s * 2e5] * 4, axis=1)).astype(np.int32)
    est = [l['fr_hz'] for l in janelas(x)]
    err = max(abs(e - fr_true) for e in est)
    print(f"fr real {fr_true:.2f} Hz -> estimado {est} (erro max {err:.3f} Hz)")
    ok &= err < 0.2
print("PASSOU" if ok else "FALHOU")
