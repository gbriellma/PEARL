"""DSP compartilhado P.E.A.R.L. — só numpy (roda no Pi 4 sem scipy/pandas)."""
import numpy as np

FS = 8000


def detrend(s: np.ndarray) -> np.ndarray:
    return s - float(np.mean(s))


def janela_hann(n: int) -> np.ndarray:
    return np.hanning(n)


def espectro_db(sinal: np.ndarray, fs: int = FS, n_bins: int = 256):
    """Retorna (freqs, mag_db) dos primeiros n_bins (ignora DC)."""
    s = detrend(np.asarray(sinal, dtype=float))
    s = s * janela_hann(len(s))
    spec = np.abs(np.fft.rfft(s))
    spec = spec[1:n_bins + 1]  # pula DC — evita aprender offset do ADC
    freqs = np.fft.rfftfreq(len(s), 1 / fs)[1:n_bins + 1]
    mag_db = 20 * np.log10(spec + 1e-9)
    return freqs, mag_db


def envelope_rms(sinal: np.ndarray, win: int = 128):
    s = np.asarray(sinal, dtype=float)
    n = len(s) // win * win
    return np.sqrt(np.mean(s[:n].reshape(-1, win) ** 2, axis=1))


def stats(sinal: np.ndarray) -> dict:
    s = np.asarray(sinal, dtype=float)
    cruz = int(np.sum((s[:-1] - s.mean()) * (s[1:] - s.mean()) < 0))
    return {
        "media": round(float(np.mean(s)), 1),
        "std": round(float(np.std(s)), 1),
        "rms": round(float(np.sqrt(np.mean(s ** 2))), 1),
        "pico": int(np.max(s)),
        "min": int(np.min(s)),
        "zcr": cruz,
        "clip_pct": round(float(np.mean((s >= 4090) | (s <= 10))) * 100, 3),
    }
