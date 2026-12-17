#!/usr/bin/env python3
"""Maya demo track (32 s, 140 BPM): dark kick + rolling bass -> hats + acid -> breakdown into light
pads -> drop in the light. Only used to drive the demo video (tests/make_demo.sh).
Usage: make_demo_audio.py out.wav"""
import sys, wave
import numpy as np

SR = 44100
LEN = 32.0
BEAT = 60.0 / 140.0
n = int(SR * LEN)
t = np.arange(n) / SR
mix = np.zeros((n, 2))
rng = np.random.default_rng(7)


def add(sig, start, pan=0.0, gain=1.0):
    i = int(start * SR)
    if i >= n:
        return
    sig = sig[: n - i] * gain
    mix[i:i + len(sig), 0] += sig * np.sqrt(0.5 * (1 - pan))
    mix[i:i + len(sig), 1] += sig * np.sqrt(0.5 * (1 + pan))


def onepole_lp(x, fc):
    a = np.exp(-2 * np.pi * fc / SR)
    y = np.zeros_like(x)
    acc = 0.0
    for i, v in enumerate(x):
        acc = (1 - a) * v + a * acc
        y[i] = acc
    return y


def kick():
    d = 0.45
    tt = np.arange(int(d * SR)) / SR
    f = 45 + 110 * np.exp(-tt / 0.035)
    ph = 2 * np.pi * np.cumsum(f) / SR
    env = np.exp(-tt / 0.16) * np.minimum(1, tt / 0.002)
    return np.sin(ph) * env * 1.0


def bass(freq, d=0.085):
    tt = np.arange(int(d * SR)) / SR
    saw = 2 * ((tt * freq) % 1.0) - 1
    env = np.exp(-tt / 0.05) * np.minimum(1, tt / 0.003)
    return onepole_lp(saw * env, 420) * 1.6


def hat(d=0.07, bright=1.0):
    k = int(d * SR)
    x = rng.standard_normal(k)
    x = x - onepole_lp(x, 6000)  # crude high-pass
    tt = np.arange(k) / SR
    return x * np.exp(-tt / (d * 0.35)) * 0.35 * bright


def acid(freq, cutoff, d=0.1):
    tt = np.arange(int(d * SR)) / SR
    sq = np.sign(np.sin(2 * np.pi * freq * tt))
    env = np.exp(-tt / 0.06)
    y = onepole_lp(onepole_lp(sq * env, cutoff), cutoff * 1.3)
    return y * 0.5


def pad(freqs, d, bright):
    tt = np.arange(int(d * SR)) / SR
    x = np.zeros_like(tt)
    for f in freqs:
        for det in (-0.004, 0.0, 0.005):
            x += 2 * ((tt * f * (1 + det) + rng.random()) % 1.0) - 1
    x /= len(freqs) * 3
    env = np.minimum(1, tt / 1.2) * np.minimum(1, (d - tt) / 0.6)
    return onepole_lp(x * env, 900 + 2500 * bright) * 0.9


def bell(freq, d=1.6):
    tt = np.arange(int(d * SR)) / SR
    x = np.sin(2 * np.pi * freq * tt) + 0.5 * np.sin(2 * np.pi * freq * 2.76 * tt) + 0.25 * np.sin(2 * np.pi * freq * 5.4 * tt)
    return x * np.exp(-tt / 0.5) * 0.18


beats = int(LEN / BEAT) + 1
A1 = 55.0
for b in range(beats):
    tb = b * BEAT
    sec = tb
    kick_on = sec < 16 or sec >= 24
    if kick_on:
        add(kick(), tb, 0, 0.95)
        for s in (1, 2, 3):  # rolling bass: the three 16ths after the kick
            add(bass(A1 * (1.5 if (b % 8 == 7 and s == 3) else 1.0)), tb + s * BEAT / 4, 0, 0.55)
    if 8 <= sec < 16 or sec >= 24:
        add(hat(0.12, 1.2), tb + BEAT / 2, 0.3)          # open hat off-beat
        for s in (1, 3):
            add(hat(0.03, 0.6), tb + s * BEAT / 4, -0.4)  # closed 16ths
    if 10 <= sec < 16:
        for s in range(4):
            cut = 300 + 1700 * (0.5 + 0.5 * np.sin(sec * 0.9 + s))
            add(acid(110 * (2 if s == 2 else 1), cut), tb + s * BEAT / 4, 0.2 * (s - 1.5), 0.5)

# Pads: minor and dark in the breakdown start, opening to major light.
chords = [[220.0, 261.6, 329.6], [174.6, 220.0, 261.6], [261.6, 329.6, 392.0], [196.0, 246.9, 293.7]]
for i, sec in enumerate(np.arange(16, 32, 2.0)):
    bright = min(1.0, (sec - 16) / 8)
    add(pad(chords[i % 4], 2.3, bright), sec, 0.0, 0.8)
for i, sec in enumerate(np.arange(24, 32, BEAT * 2)):
    add(bell([880, 1046.5, 1318.5, 1568][i % 4]), sec, 0.5 * np.sin(i), 1.0)
# Riser into the drop.
k = int(4 * SR)
tt = np.arange(k) / SR
noise = rng.standard_normal(k)
riser = (noise - onepole_lp(noise, 2500)) * (tt / 4) ** 2 * 0.25
add(riser, 20.0)

mix /= np.max(np.abs(mix)) / 0.7
pcm = (np.clip(mix, -1, 1) * 32767).astype(np.int16)
with wave.open(sys.argv[1], "wb") as w:
    w.setnchannels(2)
    w.setsampwidth(2)
    w.setframerate(SR)
    w.writeframes(pcm.tobytes())
print("wrote", sys.argv[1])
