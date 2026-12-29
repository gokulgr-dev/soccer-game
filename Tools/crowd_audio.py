"""Builds the crowd sounds from the CC0 recordings in Content/Audio/Source (see LICENSES.txt there).

  python Tools/crowd_audio.py <ffmpeg> <out folder>        (needs numpy; Blender's python has it)
  then import them with Tools/ue_crowd_audio.py

What makes a crowd sound like a crowd and not like noise was measured on match recordings, nothing was taken from them:
quiet between events, dark (little above 4 kHz), wide, and never level for long.
  SW_CrowdCalm    loop, the murmur under everything
  SW_CrowdAttack  loop, the louder voices that come up when the ball gets near a goal
  SW_CrowdRoar    a goal: the roar, then it dies away
  SW_CrowdBoos    a foul or a hard tackle
"""
import os
import subprocess
import sys
import wave

import numpy as np

SR = 48000
SOURCE = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "Content", "Audio", "Source", "freesound")
rng = np.random.default_rng(7)
# Share of the power (dB) a stadium crowd has around these frequencies (Hz), per octave.
DARK = ([60, 180, 375, 750, 1500, 3000, 6000, 12000], [-22, -13, -10, -3, -7, -13, -22, -36])


def load(ffmpeg, name):
    raw = subprocess.run([ffmpeg, "-loglevel", "error", "-i", os.path.join(SOURCE, name), "-ac", "2", "-ar", str(SR), "-f", "f32le", "-"],
                         capture_output=True, check=True).stdout
    return np.frombuffer(raw, np.float32).reshape(-1, 2).astype(np.float64)


def db(x):
    return 10 * np.log10((x ** 2).mean() + 1e-12)


def level(x, target):
    return x * 10 ** ((target - db(x)) / 20)


def cut(x, start, end):
    return x[int(start * SR):int(end * SR)]


def tone(x, curve=DARK, most=14.0):
    """Turns each octave up or down until the sound has the balance of curve."""
    n = len(x)
    hz = np.fft.rfftfreq(n, 1 / SR)
    spec = np.fft.rfft(x, axis=0)
    power = (np.abs(spec) ** 2).mean(1)
    centres, want = np.array(curve[0], float), np.array(curve[1], float)
    have = np.array([10 * np.log10(power[(hz >= c / 1.414) & (hz < c * 1.414)].sum() + 1e-12) for c in centres])
    gain = want - have
    gain = np.clip(gain - gain[3], -most, most)
    curve_db = np.interp(np.log2(np.maximum(hz, 20)), np.log2(centres), gain)
    curve_db[hz < 45] = -60
    return np.fft.irfft(spec * (10 ** (curve_db / 20))[:, None], n, axis=0)


def far(x, seconds=1.4, wet=0.5, wrap=False):
    """The stands are around him, not at his ear: a different short tail left and right."""
    n = int(seconds * SR)
    t = np.arange(n) / SR
    tail = rng.standard_normal((n, 2)) * np.exp(-t * 6.9 / seconds)[:, None]
    tail = tail / np.sqrt((tail ** 2).sum(0))
    size = len(x) if wrap else len(x) + n
    echo = np.fft.irfft(np.fft.rfft(x, size, axis=0) * np.fft.rfft(tail, size, axis=0), size, axis=0)[:len(x)]
    return x * (1 - wet) + level(echo, db(x)) * wet


def texture(pieces, seconds, grain, layers):
    """An endless murmur: long pieces from different moments, faded into each other, several on top of each other. Its end runs into its start."""
    n, g = int(seconds * SR), int(grain * SR)
    hop = n // int(round(n / (g / 2)))
    fade = np.sin(np.pi * (np.arange(g) + 0.5) / g)[:, None]
    out = np.zeros((n, 2))
    for layer in range(layers):
        for at in range(0, n, hop):
            piece = pieces[rng.integers(len(pieces))]
            speed = 2 ** (rng.uniform(-1.2, 1.2) / 12)  # other voices, not the same ones again
            need = int(g * speed) + 2
            start = rng.integers(0, len(piece) - need)
            where = start + np.arange(g) * speed
            i = where.astype(int)
            f = (where - i)[:, None]
            bit = piece[i] * (1 - f) + piece[i + 1] * f
            bit = level(bit, -30)
            if rng.random() < 0.5:
                bit = bit[:, ::-1]
            out[(at + layer * hop // layers + np.arange(g)) % n] += bit * fade
    return out


def swells(x, depth_db, periods):
    """Comes and goes, slowly and unevenly. Whole periods, so the loop stays closed."""
    t = np.arange(len(x)) / len(x)
    s = sum(np.sin(2 * np.pi * (p * t + rng.random())) / np.sqrt(len(periods)) for p in periods)
    return x * (10 ** (depth_db * s / 20))[:, None]


def ends(x, fade_in, fade_out):
    a, b = int(fade_in * SR), int(fade_out * SR)
    x = x.copy()
    x[:a] *= np.linspace(0, 1, a)[:, None]
    x[-b:] *= (np.cos(np.linspace(0, np.pi, b)) * 0.5 + 0.5)[:, None]
    return x


def save(folder, name, x, target):
    x = level(x, target)
    peak = np.abs(x).max()
    if peak > 0.7:  # round the few highest tops, never clip
        x = np.where(np.abs(x) > 0.5, np.sign(x) * (0.5 + 0.4 * np.tanh((np.abs(x) - 0.5) / 0.4)), x)
    with wave.open(os.path.join(folder, name + ".wav"), "wb") as w:
        w.setnchannels(2), w.setsampwidth(2), w.setframerate(SR)
        w.writeframes((np.clip(x, -1, 1) * 32767).astype("<i2").tobytes())
    print("%s %.1f s, %.1f dB, peak %.2f" % (name, len(x) / SR, db(x), np.abs(x).max()))


def main(ffmpeg, folder):
    os.makedirs(folder, exist_ok=True)
    goal = load(ffmpeg, "fs_189821.mp3")   # a stadium before, at and after a goal; the roar starts at 23.1 s
    boos = load(ffmpeg, "fs_324893.mp3")   # four boos with silence between

    before, after = cut(goal, 0.5, 21.0), cut(goal, 34.0, 60.0)
    calm = texture([before, before, after], 64, 8.0, 3)
    save(folder, "SW_CrowdCalm", swells(far(tone(calm), wet=0.45, wrap=True), 2.6, [3, 7, 11, 19]), -27)

    attack = texture([after, cut(goal, 26.0, 40.0)], 40, 5.0, 4)
    save(folder, "SW_CrowdAttack", swells(far(tone(attack), wet=0.35, wrap=True), 1.8, [5, 9, 16]), -23)

    first = cut(goal, 23.1, 41.1)
    late = int(0.35 * SR)
    second = np.vstack([np.zeros((late, 2)), first[:-late, ::-1]])  # the far stand, a moment later
    roar = first + 0.7 * second
    save(folder, "SW_CrowdRoar", ends(far(tone(roar, most=9), wet=0.3), 0.03, 7.0), -19)

    a, b = cut(boos, 0.0, 5.2), cut(boos, 7.6, 12.8)
    wide = np.stack([a[:, 0] + 0.45 * b[:, 1], b[:, 0] + 0.45 * a[:, 1]], 1)
    save(folder, "SW_CrowdBoos", ends(far(tone(wide, most=9), wet=0.45), 0.25, 2.0), -24)


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
