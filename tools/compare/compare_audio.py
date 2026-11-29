#!/usr/bin/env python3
"""Compare kaw-headless audio (s16le stereo 32 kHz raw) with a MAME -wavwrite file.
Reports per-second loudness, the best alignment, and the correlation of the
amplitude envelopes and spectra (1.0 = identical shape).
usage: compare_audio.py ours.raw mame.wav"""
import sys, wave
import numpy as np

def load_ours(p):
    a = np.frombuffer(open(p, "rb").read(), dtype="<i2").astype(np.float64).reshape(-1, 2)
    return a.mean(axis=1), 32000

def load_mame(p):
    w = wave.open(p)
    a = np.frombuffer(w.readframes(w.getnframes()), dtype="<i2").astype(np.float64)
    a = a.reshape(-1, w.getnchannels()).mean(axis=1)
    return a, w.getframerate()

def resample(x, sr, to):
    t = np.arange(0, len(x) * to // sr) * (sr / to)
    return np.interp(t, np.arange(len(x)), x)

def envelope(x, sr, win=0.05):
    n = int(sr * win)
    m = len(x) // n
    return np.sqrt((x[:m * n].reshape(m, n) ** 2).mean(axis=1))

def main():
    ours, sr = load_ours(sys.argv[1])
    mame, msr = load_mame(sys.argv[2])
    mame = resample(mame, msr, sr)
    eo, em = envelope(ours, sr), envelope(mame, sr)
    n = min(len(eo), len(em))
    best = (-2, 0)
    for lag in range(-80, 81):        # +-4 s in 50 ms steps
        a = eo[max(0, lag):n + min(0, lag)]
        b = em[max(0, -lag):n - max(0, lag)]
        m = min(len(a), len(b))
        if m < 20 or a[:m].std() == 0 or b[:m].std() == 0:
            continue
        c = np.corrcoef(a[:m], b[:m])[0, 1]
        if c > best[0]:
            best = (c, lag)
    c, lag = best
    print("envelope correlation %.3f at lag %+.2f s (ours relative to MAME)" % (c, lag * 0.05))
    print("loudness: ours rms %.0f, MAME rms %.0f" % (ours.std(), mame.std()))
    # spectrum of the steady part (last 15 s)
    seg = sr * 15
    so = np.abs(np.fft.rfft(ours[-seg:])); sm = np.abs(np.fft.rfft(mame[-seg:]))
    bins = np.logspace(np.log10(50), np.log10(15000), 40)
    f = np.fft.rfftfreq(seg, 1 / sr)
    bo = [so[(f >= bins[i]) & (f < bins[i + 1])].mean() for i in range(len(bins) - 1)]
    bm = [sm[(f >= bins[i]) & (f < bins[i + 1])].mean() for i in range(len(bins) - 1)]
    cs = np.corrcoef(np.log(np.array(bo) + 1), np.log(np.array(bm) + 1))[0, 1]
    print("spectrum (log, 50 Hz-15 kHz) correlation %.3f" % cs)

main()
