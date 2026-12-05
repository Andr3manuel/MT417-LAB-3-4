#!/usr/bin/env python3
"""
MT417 - Laboratorio 3-4 (Scripts de analisis Parte II: Problemas 7d, 8e, 9d, 11e, 13e)
Analiza grabaciones .wav exportadas desde el ESP32-S3 y calcula:
  - noise : PSD por metodo de Welch + ponderacion A (20 Hz - 20 kHz) [Prob. 7d]
  - tf    : Estimador H(f) = S_xy(f) / S_xx(f) desde WAV estereo [x, y] [Prob. 8e, 9d]
  - thd   : Distorsion armonica total (THD) y SNR para tono de 1 kHz [Prob. 11e]
  - --self-test : Verifica las tres rutinas con senales sinteticas controladas.
"""

import argparse
import math
import sys
import wave
from pathlib import Path
import numpy as np
from scipy import signal


def read_wav_float(path: Path):
    with wave.open(str(path), "rb") as w:
        fs = w.getframerate()
        ch = w.getnchannels()
        sw = w.getsampwidth()
        raw = w.readframes(w.getnframes())
    if sw != 2:
        raise ValueError(f"Se esperaba PCM 16-bit, recibido {sw * 8}-bit")
    data = np.frombuffer(raw, dtype=np.int16).astype(np.float64) / 32768.0
    if ch > 1:
        data = data.reshape(-1, ch)
    return data, fs


def a_weighting_db(f_hz: np.ndarray) -> np.ndarray:
    """Curva de ponderacion A segun IEC 61672-1 (en dB)."""
    f = np.maximum(f_hz, 1.0)
    f2 = f ** 2
    num = (12194.0 ** 2) * (f2 ** 2)
    den = (
        (f2 + 20.6 ** 2)
        * np.sqrt((f2 + 107.7 ** 2) * (f2 + 737.9 ** 2))
        * (f2 + 12194.0 ** 2)
    )
    ra = num / (den + 1e-30)
    return 20.0 * np.log10(ra + 1e-30) + 2.0


def analyze_noise_floor(x: np.ndarray, fs: int):
    """Estima PSD de Welch e integra ruido ponderado A entre 20 Hz y min(20 kHz, fs/2)."""
    if x.ndim > 1:
        x = x[:, 0]
    x = x - np.mean(x)
    f, pxx = signal.welch(x, fs=fs, window="hann", nperseg=min(4096, len(x)))
    mask = (f >= 20.0) & (f <= min(20000.0, fs * 0.5))
    df = f[1] - f[0]
    w_lin = 10.0 ** (a_weighting_db(f[mask]) / 10.0)
    p_unweighted = float(np.sum(pxx[mask]) * df)
    p_a_weighted = float(np.sum(pxx[mask] * w_lin) * df)
    rms_dbfs = 10.0 * math.log10(p_unweighted + 1e-20)
    rms_a_dbfs = 10.0 * math.log10(p_a_weighted + 1e-20)
    return {"rms_dbfs": rms_dbfs, "rms_a_dbfs": rms_a_dbfs, "f": f[mask], "pxx": pxx[mask]}


def estimate_transfer_function(stereo_xy: np.ndarray, fs: int):
    """Calcula H(f) = S_xy(f) / S_xx(f) desde WAV estereo (L=x, R=y)."""
    if stereo_xy.ndim != 2 or stereo_xy.shape[1] < 2:
        raise ValueError("Se requiere WAV estereo con canal L=entrada x[n] y canal R=salida y[n]")
    x = stereo_xy[:, 0]
    y = stereo_xy[:, 1]
    nperseg = min(2048, len(x))
    f, sxx = signal.welch(x, fs=fs, window="hann", nperseg=nperseg)
    _, sxy = signal.csd(x, y, fs=fs, window="hann", nperseg=nperseg)
    H = sxy / (sxx + 1e-18)
    mag_db = 20.0 * np.log10(np.abs(H) + 1e-15)
    phase_deg = np.degrees(np.angle(H))
    return f, mag_db, phase_deg


def measure_thd(x: np.ndarray, fs: int, f0_hz: float = 1000.0, n_harmonics: int = 5):
    """Mide THD (%) y SNR (dB) alrededor de una fundamental f0_hz."""
    if x.ndim > 1:
        x = x[:, 0]
    x = x - np.mean(x)
    n = len(x)
    win = np.hanning(n)
    spec = np.fft.rfft(x * win)
    mag2 = np.abs(spec) ** 2
    freqs = np.fft.rfftfreq(n, d=1.0 / fs)

    def band_power(fc_hz: float, bw_bins: int = 3) -> float:
        idx = int(np.argmin(np.abs(freqs - fc_hz)))
        lo = max(0, idx - bw_bins)
        hi = min(len(mag2), idx + bw_bins + 1)
        return float(np.sum(mag2[lo:hi]))

    p_fund = band_power(f0_hz, bw_bins=4)
    p_harm = 0.0
    for k in range(2, n_harmonics + 1):
        if k * f0_hz < fs * 0.49:
            p_harm += band_power(k * f0_hz, bw_bins=3)
    thd_ratio = math.sqrt(p_harm / (p_fund + 1e-20))
    thd_pct = 100.0 * thd_ratio
    thd_db = 20.0 * math.log10(thd_ratio + 1e-15)
    p_total = float(np.sum(mag2))
    p_noise = max(p_total - p_fund - p_harm, 1e-20)
    snr_db = 10.0 * math.log10((p_fund + 1e-20) / p_noise)
    return {"thd_pct": thd_pct, "thd_db": thd_db, "snr_db": snr_db}


def run_self_test() -> int:
    fs = 16000
    rng = np.random.default_rng(42)

    # 1) Noise floor + A-weighting test
    noise = rng.normal(0.0, 1e-3, size=fs * 4)
    nf = analyze_noise_floor(noise, fs)
    assert -64.0 < nf["rms_dbfs"] < -56.0, f"Unexpected noise RMS: {nf['rms_dbfs']}"
    assert nf["rms_a_dbfs"] < nf["rms_dbfs"] + 1.0

    # 2) H(f) transfer function recovery on a known 1st-order LPF
    x = rng.normal(0.0, 0.25, size=fs * 4)
    b, a = signal.butter(2, 4000.0 / (fs / 2.0), btype="low")
    y = signal.lfilter(b, a, x)
    f, mag_db, _ = estimate_transfer_function(np.column_stack([x, y]), fs)
    idx_1k = int(np.argmin(np.abs(f - 1000.0)))
    idx_4k = int(np.argmin(np.abs(f - 4000.0)))
    assert abs(mag_db[idx_1k] - 0.0) < 0.2, f"1 kHz gain error: {mag_db[idx_1k]:.3f} dB"
    assert abs(mag_db[idx_4k] - (-3.01)) < 0.25, f"4 kHz cutoff error: {mag_db[idx_4k]:.3f} dB"

    # 3) THD test on pure 1 kHz sine vs 1% 2nd harmonic
    t = np.arange(fs * 2) / fs
    pure = 0.8 * np.sin(2.0 * np.pi * 1000.0 * t)
    res_pure = measure_thd(pure, fs, 1000.0)
    assert res_pure["thd_pct"] < 0.05, f"Pure THD too high: {res_pure['thd_pct']}"

    dist = pure + 0.008 * np.sin(2.0 * np.pi * 2000.0 * t)
    res_dist = measure_thd(dist, fs, 1000.0)
    assert abs(res_dist["thd_pct"] - 1.0) < 0.08, f"Distorted THD mismatch: {res_dist['thd_pct']}"

    print("PASS: analyze_parte2.py self-test verified")
    print(f"  Welch noise: RMS={nf['rms_dbfs']:.2f} dBFS | A-weighted={nf['rms_a_dbfs']:.2f} dBFS(A)")
    print(f"  H(f) Butter2: @1kHz={mag_db[idx_1k]:+.2f} dB | @4kHz={mag_db[idx_4k]:+.2f} dB")
    print(f"  THD pure={res_pure['thd_pct']:.4f}% | THD 1%-injected={res_dist['thd_pct']:.3f}%")
    return 0


def main():
    parser = argparse.ArgumentParser(description="Analisis cuantitativo Parte II (MT417)")
    parser.add_argument("--self-test", action="store_true")
    sub = parser.add_subparsers(dest="cmd")

    p_n = sub.add_parser("noise", help="PSD Welch y ruido ponderado A (Prob. 7d)")
    p_n.add_argument("wav", type=Path)

    p_tf = sub.add_parser("tf", help="Estimar H(f) desde WAV estereo [x,y] (Prob. 8e/9d)")
    p_tf.add_argument("wav", type=Path)

    p_thd = sub.add_parser("thd", help="Medir THD de tono 1 kHz (Prob. 11e)")
    p_thd.add_argument("wav", type=Path)
    p_thd.add_argument("--f0", type=float, default=1000.0)

    args = parser.parse_args()
    if args.self_test:
        sys.exit(run_self_test())

    if args.cmd == "noise":
        x, fs = read_wav_float(args.wav)
        r = analyze_noise_floor(x, fs)
        print(f"fs={fs} Hz | Ruido RMS={r['rms_dbfs']:.2f} dBFS | Ponderado A={r['rms_a_dbfs']:.2f} dBFS(A)")
    elif args.cmd == "tf":
        xy, fs = read_wav_float(args.wav)
        f, mag_db, _ = estimate_transfer_function(xy, fs)
        for fq in (100, 200, 500, 1000, 2000, 4000, 6000, 8000):
            if fq < fs * 0.49:
                idx = int(np.argmin(np.abs(f - fq)))
                print(f"  f={fq:5d} Hz -> |H(f)| = {mag_db[idx]:+6.2f} dB")
    elif args.cmd == "thd":
        x, fs = read_wav_float(args.wav)
        r = measure_thd(x, fs, args.f0)
        print(f"f0={args.f0:.1f} Hz | THD={r['thd_pct']:.3f}% ({r['thd_db']:.2f} dB) | SNR={r['snr_db']:.2f} dB")
    else:
        parser.print_help()


if __name__ == "__main__":
    main()
