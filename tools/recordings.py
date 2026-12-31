"""
Measures the University of Iowa horn and builds of this synth in the same way, note by note: all 96 recorded notes against the same
notes played by horn_render at their pitch, length and loudness, with the mics and the room off. Medians by range and loudness.

  python3 tools/recordings.py ../instrument-research held   [BUILD ...] [name=value ...]    while a note is held: how its pitch, level and highs
                                                              move, and the sound between and above its harmonics
  python3 tools/recordings.py ../instrument-research starts [BUILD ...] [name=value ...]    the first 600 ms: pitch, level, highs, noise
  python3 tools/recordings.py ../instrument-research floor                                  the recordings alone: how much is the recorder's hiss

BUILD is a horn_render (default build/horn_render). Give an older one as well to see what a change did. name=value sets a parameter.
Needs numpy, scipy, soundfile. About half a minute for each build.

Two things to know. The starts are lined up where each note passes 10 dB below its level, so a late one looks fine: tools/builds.py
response times them from the key. And closer numbers here have sounded worse once (docs/PLAN.md, blind test 3): listen as well.
"""
import csv, json, os, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor
import numpy as np
from scipy.signal import butter, hilbert, sosfiltfilt

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); SR = 44100
AUDIO = "audio/iowa_mis/horn_pre2012"; NOTES = "data/brass_measurements/horn_iowa_notes.csv"
DYNAMICS = {"pp": 0, "mf": 50, "ff": 100}
RANGES = ((35, 47), (48, 53), (54, 59), (60, 67), (68, 77))     # B1 and up: the synth has no B flat 1
db = lambda v: 20 * np.log10(np.abs(v) + 1e-12)
band = lambda x, a, b, order=4: sosfiltfilt(butter(order, [a, b], "band", fs=SR, output="sos"), x)
highs = lambda x: sosfiltfilt(butter(4, 1500, "high", fs=SR, output="sos"), x)


def level(x, seconds):
    n = max(int(seconds * SR), 1); return np.sqrt(np.convolve(x ** 2, np.ones(n) / n, "same") + 1e-20)


def split(x, count):
    """Where the notes of a file are: the gate that finds as many as there should be."""
    e = db(level(x, .02)); floor = np.percentile(e, 5)
    for gate in np.arange(floor + 6, e.max() - 10):
        on = np.r_[0, (e > gate).astype(int), 0]; m = []
        for a, b in zip(np.flatnonzero(np.diff(on) == 1), np.flatnonzero(np.diff(on) == -1)):
            if m and a - m[-1][1] < .12 * SR: m[-1][1] = b
            else: m.append([a, b])
        m = [q for q in m if q[1] - q[0] > .4 * SR]
        if len(m) == count: return m
    raise SystemExit("can't tell the notes of a recording apart")


def recorded(research):
    """Every recorded note: (dynamic, midi, Hz, samples, name)."""
    import soundfile as sf
    with open(os.path.join(research, NOTES)) as f: rows = list(csv.DictReader(f))
    out = []
    for name in dict.fromkeys(r["file"] for r in rows):
        x, rate = sf.read(os.path.join(research, AUDIO, name)); assert rate == SR
        want = [r for r in rows if r["file"] == name]; m = split(x, len(want))
        for k, (r, (a, b)) in enumerate(zip(want, m)):
            before = m[k - 1][1] if k else 0
            out.append((r["dynamic"], int(r["midi"]), float(r["f0_hz"]), x[max(a - int(.1 * SR), before + (a - before) // 2):b + int(.05 * SR)].copy(), r["note"]))
    return out


def render(build, events, params, length, rate=SR):
    """One performance through horn_render, in mono."""
    import soundfile as sf
    with tempfile.TemporaryDirectory() as d:
        j, w = os.path.join(d, "a.json"), os.path.join(d, "a.wav")
        with open(j, "w") as f: json.dump({"patch": "init", "params": params, "sampleRate": rate, "length": length, "events": events}, f)
        subprocess.run([build, j, "--out", w], check=True, capture_output=True); x, _ = sf.read(w, always_2d=True)
    return x.mean(1)


DRY = {"room.on": 0, "mic.on": 0}


def played(build, notes, params={}):
    def one(r):
        d, m, f0, x, name = r; seconds = len(x) / SR - .15
        p = {**DRY, "dynamics": DYNAMICS[d], "dynamics.vel": 0, "attack.vel": 0, "sk.pitch": float(np.clip(12 * np.log2(f0 / 440) + 69 - m, -1, 1)), **params}
        y = render(build, [{"t": .1, "on": m, "vel": 64}, {"t": .1 + seconds, "off": m}], p, seconds + 1); return (d, m, f0, y[:int((seconds + .2) * SR)], name)
    with ThreadPoolExecutor(os.cpu_count()) as p: return list(p.map(one, notes))


# --- while it is held -----------------------------------------------------------------------------------
HELD = "pitch,cents,1-4Hz|4-12Hz|12-40Hz|level,dB,1-4Hz|highs,dB,1-4Hz|between,.5-1k|1-2k|2-4k|4-8k|8-15k|all,2-4k|4-8k|8-15k".split("|")
BANDS = ((500, 1000), (1000, 2000), (2000, 4000), (4000, 8000), (8000, 15000))


def held(r):
    """rms of the pitch's movement by rate (cents), of the level's and the highs' (dB); the sound between the harmonics, and all of it, dB re the note."""
    x, f0 = r[3], r[2]; e = level(x, .012); n = len(x); mid = np.median(e[n // 3:2 * n // 3]); on = np.argmax(e > .3 * mid); off = n - 1 - np.argmax(e[::-1] > .5 * mid)
    a, b = on + int(.45 * SR), off - int(.08 * SR)
    if b - a < .5 * SR: a = on + int(.3 * SR)
    y = x[a:b]; n = len(y); c = np.fft.irfft(np.abs(np.fft.rfft(y, 2 * n)) ** 2)[:n]; lo, hi = int(SR / f0 / 1.04), int(SR / f0 * 1.04) + 2; f0 = SR / (lo + np.argmax(c[lo:hi]))
    H = [hilbert(band(x, (h - .35) * f0, (h + .35) * f0, 3))[a:b] for h in range(1, 9) if h * f0 < 4000]; w = np.array([np.mean(np.abs(z) ** 2) for z in H])
    f = sum(q * np.gradient(np.unwrap(np.angle(z))) * SR / 2 / np.pi / (i + 1) for i, (q, z) in enumerate(zip(w, H))) / w.sum(); cents = 1200 * np.log2(np.maximum(f, 1) / f.mean())
    t = np.arange(n); cents -= np.polyval(np.polyfit(t, cents, 1), t); moves = lambda v, lo, hi: np.std(band(v, lo, hi, 2)[SR // 10:-SR // 10])
    P = np.abs(np.fft.rfft(y * np.hanning(n), 4 * n)) ** 2; F = np.fft.rfftfreq(4 * n, 1 / SR); gap = np.abs((F / f0 + .5) % 1 - .5) > .3; within = lambda lo, hi: (F >= lo) & (F < hi)
    between = [10 * np.log10(np.median(P[within(*q) & gap]) / np.log(2) * within(*q).sum() / P.sum() + 1e-20) for q in BANDS]; every = [10 * np.log10(P[within(*q)].sum() / P.sum() + 1e-20) for q in BANDS[2:]]
    return [moves(cents, 1, 4), moves(cents, 4, 12), moves(cents, 12, 40), moves(db(level(y, .02)), 1, 4), moves(db(level(highs(x), .02))[a:b], 1, 4)] + between + every


# --- how it starts --------------------------------------------------------------------------------------
AT = (-20, 0, 10, 20, 30, 40, 60, 80, 120, 200, 300, 600)      # ms from where it passes 10 dB below its level


def starts(r):
    """Pitch (cents from the held note), level and highs (dB re the held note) at AT; then the noise between the harmonics at 1.5-4 kHz, dB re the note."""
    x, f0 = r[3], r[2]; n = len(x); w = max(.010, 2 / f0); e = level(x, w); h = level(highs(x), w); held = slice(n // 3, n // 2); mid = np.median(e[held]); on = int(np.argmax(e > .316 * mid))
    Z = [hilbert(band(x, (k - .4) * f0, (k + .4) * f0, 2)) for k in range(1, 9) if k * f0 < 5000]; W = np.array([np.abs(z) ** 2 for z in Z]); f = np.array([np.gradient(np.unwrap(np.angle(z))) * SR / 2 / np.pi / (i + 1) for i, z in enumerate(Z)])
    k = np.ones(max(int(.006 * SR), int(SR / f0))); f = np.convolve((W * f).sum(0), k, "same") / np.convolve(W.sum(0), k, "same"); cents = np.clip(1200 * np.log2(np.maximum(f, 1) / np.median(f[held])), -150, 150)
    i = [min(max(on + int(q * SR / 1000), 0), n - 1) for q in AT]; noise = []
    N = int(max(.022, 6 / f0) * SR)
    for q in AT:
        a = max(on + int(q * SR / 1000) - N // 2, 0); s = x[a:a + N]; P = np.abs(np.fft.rfft(np.pad(s, (0, N - len(s))) * np.hanning(N), 1 << 15)) ** 2 / (N * .375); F = np.fft.rfftfreq(1 << 15, 1 / SR); within = (F > 1500) & (F < 4000)
        noise.append(db(np.sqrt(P[within & (np.abs((F / f0 + .5) % 1 - .5) > .36)].mean() * within.sum() / (1 << 14)) / mid))
    return [cents[i], db(e[i] / mid), db(h[i] / np.median(h[held])), noise]


# --- the recorder ---------------------------------------------------------------------------------------
def floor(r):
    """dBFS: the note, and what lies between its harmonics."""
    x = r[3]; e = level(x, .02); m = db(np.median(e[len(x) // 3:2 * len(x) // 3])); return [m] + [m + v for v in held(r)[7:10]]


def groups(notes):
    for d in DYNAMICS:
        for lo, hi in RANGES:
            i = [k for k, r in enumerate(notes) if r[0] == d and lo <= r[1] <= hi]
            if i: yield "%s %d-%d" % (d, lo, hi), i


def main():
    a = sys.argv[1:]
    if len(a) < 2 or a[1] not in ("held", "starts", "floor"): raise SystemExit(__doc__)
    notes = [r for r in recorded(a[0]) if r[1] >= RANGES[0][0]]
    if a[1] == "floor":
        M = np.array([floor(r) for r in notes]); print("medians, dBFS: the note | between its harmonics at 2-4, 4-8 and 8-15 kHz. What stays put whatever is played is the recorder.")
        for g, i in groups(notes): print("%-9s" % g, " ".join("%7.1f" % v for v in np.median(M[i], 0)))
        return
    par = {k: float(v) for k, v in (q.split("=", 1) for q in a[2:] if "=" in q)}; builds = [q for q in a[2:] if "=" not in q] or [os.path.join(ROOT, "build", "horn_render")]
    sets = [("real", notes)] + [("build %d" % (k + 1) if len(builds) > 1 else "synth", played(b, notes, par)) for k, b in enumerate(builds)]
    M = [np.array([(held if a[1] == "held" else starts)(r) for r in s]) for _, s in sets]
    if a[1] == "held":
        print(" " * 18 + " | ".join(HELD))
        for g, i in groups(notes):
            for (name, _), m in zip(sets, M): print("%-9s %-7s" % (g, name), " ".join("%6.1f" % v for v in np.median(m[i], 0)))
        return
    for k, title in enumerate(("PITCH, cents from the held note (last: typical size over 10-80 ms, sign aside)", "LEVEL, dB re the held note", "HIGHS (over 1.5 kHz), dB re the held note's", "NOISE between the harmonics at 1.5-4 kHz, dB re the note (means nothing below C4: too few cycles)")):
        print(title); print(" " * 18 + " ".join("%5d" % q for q in AT), "ms")
        for g, i in groups(notes):
            for (name, _), m in zip(sets, M): print("%-9s %-7s" % (g, name), " ".join("%5.0f" % v for v in np.median(m[i, k], 0)), "| %.0f" % np.median(np.abs(m[i, 0, 2:8]).mean(1)) if k == 0 else "")


if __name__ == "__main__": main()
