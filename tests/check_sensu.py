"""Measurements of the built Sensu plug-in, hosted by SensuHost (synthetic signals only).

usage: python tests/check_sensu.py <SensuHost executable> <Sensu.vst3 | Sensu.component> <work dir>
       (SENSU_ARCH=x86_64 on an Apple Silicon Mac: the Intel half, through Rosetta)
exit code 0 = every check passes

Every signal is rendered through the real plug-in in SensuHost batches, then measured here:
  W  the sides: WIDTH, SPACE, SHUFFLE, LOW MONO against their formulas, the phase, the mono sum
  A  the attack: which sounds are left alone, how much hits get and when, LENGTH, FOCUS, sounds beside the centre (also
     with SPACE and LOW MONO on)
  D  the drive: level, harmonics, aliasing, the sides
  K  the plug-in as a whole: neutral = the input bit for bit, latency, blocks, 64-bit, reset, state, bypass, listening,
     mono, texts, damaged input, clicks, editor, speed
Levels are sine peaks in dBFS.
"""
import math
import os
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

import numpy as np
import soundfile as sf
from scipy.signal import butter, sosfiltfilt

HOST, PLUGIN, WORK = (os.path.abspath(a) for a in sys.argv[1:4])
os.makedirs(WORK, exist_ok=True)
START = ["arch", "-" + os.environ["SENSU_ARCH"], HOST] if os.environ.get("SENSU_ARCH") else [HOST]    # the other half of a universal Mac build
# JUCE's Audio Unit hosting has no 64-bit processing (the VST3 run covers it)
IS_AU = PLUGIN.rstrip("/\\").lower().endswith(".component")
fails = checks = 0


def check(what, ok, detail=""):
    global fails, checks
    checks += 1
    fails += 0 if ok else 1
    print(f"[{'OK  ' if ok else 'FAIL'}] {what}" + (f"  ({detail})" if detail else ""), flush=True)


def db(v):
    return 20.0 * math.log10(max(float(v), 1e-300))


# ------------------------------------------------------------------ parameters (normalised: the same in every format)
LOW_MONO = [0.0, 80.0, 100.0, 120.0, 160.0, 200.0, 300.0]
SPANS = dict(width=(-9, 9), space=(-9, 9), attack=(-12, 12), focus=(-100, 100), drive=(0, 100), output=(-12, 12))
NAMES = dict(width="Width", space="Space", shuffle="Shuffle", lowMono="Low Mono", attack="Attack", length="Length", focus="Focus",
             drive="Drive", output="Output", listen="Listen", bypass="Bypass")
DEFAULTS = dict(width=0, space=0, shuffle=600, lowMono=0, attack=0, length=30, focus=0, drive=0, output=0, listen=0, bypass=0)


def norm(key, v):
    if key in SPANS:
        lo, hi = SPANS[key]
        return (v - lo) / (hi - lo)
    if key == "shuffle":
        return math.log(v / 150.0) / math.log(10.0)
    if key == "length":
        return math.log(v / 10.0) / math.log(10.0)
    if key == "lowMono":
        return v / 6.0
    if key == "listen":
        return v / 2.0
    return 1.0 if v else 0.0


def par(**kw):
    """Every parameter, as normalised values: the defaults unless given."""
    v = dict(DEFAULTS)
    for k, x in kw.items():
        assert k in v, k
        v[k] = x
    return [f"{NAMES[k]}=@{norm(k, x):.9f}" for k, x in v.items()]


def change(t, key, v):
    return ["--change", f"{t}", f"{NAMES[key]}=@{norm(key, v):.9f}"]


# ------------------------------------------------------------------ the batch: several hosts at once
jobs, results, texts, loaded, secms = [], {}, {}, {}, {}


def render(tag, x, fs, p, extra=()):
    tag = f"{len(jobs):04d}_{tag}"
    x = np.asarray(x, dtype=np.float32)
    sf.write(os.path.join(WORK, tag + "_in.wav"), x, fs, subtype="FLOAT")
    jobs.append((tag, [os.path.join(WORK, tag + "_in.wav"), os.path.join(WORK, tag + "_out.wav"), *p, *map(str, extra)]))
    return len(jobs) - 1


def out(k):
    y, _ = sf.read(os.path.join(WORK, jobs[k][0] + "_out.wav"), dtype="float64", always_2d=True)
    return y


def inp(k):
    x, _ = sf.read(os.path.join(WORK, jobs[k][0] + "_in.wav"), dtype="float64", always_2d=True)
    return x


def lat(k):
    return int(results.get(k, {}).get("latency", 0))


def run_part(keys, name):
    path = os.path.join(WORK, f"jobs_{name}.txt")
    with open(path, "w", encoding="utf-8") as f:
        for k in keys:
            f.write("\t".join(jobs[k][1]) + "\n")
    r = subprocess.run([*START, PLUGIN, "--batch", path], capture_output=True, text=True, timeout=3600, encoding="utf-8", errors="replace")
    k = -1
    for line in r.stdout.splitlines():
        if line.startswith("format:") and name.endswith("_0"):
            print(line, flush=True)
        if line.startswith("JOB "):
            k = keys[int(line.split(":")[0][4:])]
        elif line.startswith("RESULT ") and k >= 0:
            results[k] = dict(kv.split("=", 1) for kv in line.split()[1:] if "=" in kv)
        elif line.startswith("TEXT ") and k >= 0:
            pname, given, got = line[5:].split("|", 2)
            texts[(k, pname, given)] = got
        elif line.startswith("LOADED ") and k >= 0:
            pname, text, value = line[7:].split("|")
            loaded.setdefault(k, {})[pname] = (text, float(value))
        elif line.startswith("SECMS ") and k >= 0:
            secms[k] = [float(v) for v in line[6:].split(",") if v]
        elif "NO SUCH PARAMETER" in line or "FAILED" in line or "mismatch" in line or "editor:" in line:
            print("host:", line, flush=True)
    return r


def run_batch(first, label, parts=4):
    keys = list(range(first, len(jobs)))
    split = [keys[p::parts] for p in range(parts) if keys[p::parts]]
    with ThreadPoolExecutor(len(split)) as pool:
        rs = list(pool.map(lambda a: run_part(a[1], f"{first}_{a[0]}"), enumerate(split)))
    done = sum(1 for k in keys if "latency" in results.get(k, {}))
    bad = [r for r in rs if r.returncode != 0]
    check(f"{label}: the host rendered all {len(keys)} jobs", not bad and done == len(keys),
          f"{done} done" + "".join(f" | exit {r.returncode} {r.stdout[-400:]} {r.stderr[-300:]}" for r in bad))
    return done == len(keys)


# ------------------------------------------------------------------ signals and measurements
def ms_to_lr(m, s):
    return np.stack([m + s, m - s], 1)


def mid(y):
    return 0.5 * (y[:, 0] + y[:, 1])


def side(y):
    return 0.5 * (y[:, 0] - y[:, 1])


def sine(fs, f, seconds, level_db=0.0):
    t = np.arange(int(round(fs * seconds))) / fs
    return 10.0 ** (level_db / 20.0) * np.sin(2 * np.pi * f * t)


def faded(x, fs, seconds=0.25):
    """A slow start and end: nothing in it is an onset."""
    n = int(fs * seconds)
    w = 0.5 - 0.5 * np.cos(np.pi * np.arange(n) / n)
    y = np.array(x, dtype=np.float64)
    y[:n] *= w if y.ndim == 1 else w[:, None]
    y[-n:] *= w[::-1] if y.ndim == 1 else w[::-1][:, None]
    return y


def boxes(f, fs):
    n = 0.31885 * fs / f
    a = max(1, int(math.floor(n)))
    return a, a + 1 if n - a >= 0.5 else a


def lowpass(f, fs, w):
    """Gain of the plug-in's low-pass for f at the frequencies w (Hz): four moving averages."""
    r = np.ones_like(w)
    for n in boxes(f, fs):
        a = np.pi * w / fs
        r = r * (np.sin(n * a) / (n * np.sin(a))) ** 2
    return r


def side_gain(w, fs, width=0.0, space=0.0, shuffle=600.0, lowMono=0):
    g = 10 ** (space / 20) - 1
    h = 1 + g * lowpass(shuffle, fs, w)
    if lowMono:
        f = LOW_MONO[lowMono]
        h = h - lowpass(f, fs, w) - g * lowpass(1 / math.sqrt(1 / shuffle ** 2 + 1 / f ** 2), fs, w)
    return 10 ** (width / 20) * h


def response(h, latency, fs, w):
    """Gain and phase (radians, the latency taken out) of an impulse response at the frequencies w."""
    t = np.arange(len(h)) - latency
    z = np.array([np.dot(h, np.exp(-2j * np.pi * f / fs * t)) for f in w])
    return np.abs(z), np.angle(z)


def hit(fs, kind, rng):
    """One drum-like sound."""
    if kind == "kick":
        t = np.arange(int(0.25 * fs)) / fs
        return 0.7 * np.sin(2 * np.pi * (50 * t + 90 * 0.03 * (1 - np.exp(-t / 0.03)))) * np.exp(-t / 0.08) * np.minimum(1, t / 0.0005)
    if kind == "snare":
        t = np.arange(int(0.2 * fs)) / fs
        return (0.3 * np.sin(2 * np.pi * 190 * t) + 0.25 * rng.standard_normal(len(t))) * np.exp(-t / 0.05) * np.minimum(1, t / 0.0003)
    t = np.arange(int(0.05 * fs)) / fs
    x = rng.standard_normal(len(t)) * np.exp(-t / 0.012)
    return 0.2 * np.diff(x, prepend=0.0)


def pattern(fs, seconds, kind, every=0.5, start=0.4, seed=5):
    rng = np.random.default_rng(seed)
    x = np.zeros(int(fs * seconds))
    at = []
    for t in np.arange(start, seconds - 0.4, every):
        h = hit(fs, kind, rng)
        i = int(round(t * fs))
        x[i:i + len(h)] += h
        at.append(i)
    return x, at


def pink(n, rng):
    f = np.fft.rfft(rng.standard_normal(n))
    f[1:] /= np.sqrt(np.arange(1, len(f)))
    f[0] = 0
    x = np.fft.irfft(f, n)
    return x / np.max(np.abs(x))


def voice(fs, seconds, f0=150.0):
    """Pulses through three formants, with vibrato and a slow swell."""
    t = np.arange(int(fs * seconds)) / fs
    ph = np.cumsum(f0 * (1 + 0.03 * np.sin(2 * np.pi * 5.5 * t))) / fs
    y = np.zeros_like(t)
    for k in range(1, int(0.4 * fs / f0 / 1.05)):
        f = k * f0
        a = sum(g / (1 + ((f - c) / b) ** 2) for c, b, g in ((600, 90, 1.0), (1200, 120, 0.5), (2700, 200, 0.25)))
        y += a * np.sin(2 * np.pi * k * ph)
    y *= 0.75 + 0.25 * np.sin(2 * np.pi * 0.7 * t)
    return 0.4 * y / np.max(np.abs(y))


def music(fs, seconds=3.0, seed=3):
    """Everything at once: hits in the centre and beside it, a voice, wide noise, a bass."""
    rng = np.random.default_rng(seed)
    n = int(fs * seconds)
    k, _ = pattern(fs, seconds, "kick")
    s, _ = pattern(fs, seconds, "snare", start=0.65)
    h, _ = pattern(fs, seconds, "hat", every=0.125, start=0.3)
    m = 0.5 * k + 0.5 * s + 0.5 * voice(fs, seconds) + 0.15 * np.sin(2 * np.pi * 55 * np.arange(n) / fs)
    d = 0.08 * pink(n, rng) + 0.4 * h
    return 0.7 * ms_to_lr(m, d)


FS = 48000
RATES = (44100, 48000, 88200, 96000, 176400, 192000)
EVERYTHING = dict(width=4, space=5, shuffle=700, lowMono=3, attack=9, length=40, focus=20, drive=45, output=-3)

# ======================================================================================= the renders
# W: a click in the side and, much later, one in the mid
WIDE = [dict(width=-9), dict(width=3.5), dict(width=9), dict(space=9), dict(space=-9), dict(space=6, shuffle=150), dict(space=6, shuffle=1500),
        dict(lowMono=1), dict(lowMono=4), dict(lowMono=6), dict(width=3, space=6, shuffle=300, lowMono=5), dict(width=-4, space=-5, shuffle=900, lowMono=2)]


def clicks(fs):
    s = np.zeros(int(0.5 * fs))
    m = np.zeros_like(s)
    s[int(0.12 * fs)] = 0.5
    m[int(0.36 * fs)] = 0.5
    return ms_to_lr(m, s)


wide = {(i, fs): render(f"wide{i}_{fs}", clicks(fs), fs, par(**kw)) for i, kw in enumerate(WIDE) for fs in ((FS,) if i not in (3, 10) else RATES)}
mono_sum = [render(f"monosum{i}", music(FS), FS, par(**kw)) for i, kw in enumerate(WIDE)]

# A: sounds that go on
rng0 = np.random.default_rng(11)
STEADY = {f"a tone at {f} Hz": sine(FS, f, 2.5, -8) for f in (40, 100, 440, 1000, 5000, 12000)}
STEADY["a sawtooth at 82 Hz"] = sum(sine(FS, 82.0 * k, 2.5) / k for k in range(1, 200)) * 0.25
STEADY["a voice with vibrato"] = voice(FS, 2.5)
STEADY["a low voice"] = voice(FS, 2.5, 78.0)
STEADY["a tone with a 6 Hz tremolo of 6 dB"] = sine(FS, 300, 2.5, -8) * (0.75 + 0.25 * np.sin(2 * np.pi * 6 * np.arange(int(2.5 * FS)) / FS))
steady = {name: render("steady", ms_to_lr(faded(x, FS), 0 * x), FS, par(attack=12, length=60)) for name, x in STEADY.items()}
noise = {c: render(f"noise_{c}", ms_to_lr(faded(0.3 * (pink(int(6 * FS), rng0) if c == "pink" else rng0.standard_normal(int(6 * FS)) / 4), FS), np.zeros(6 * FS)),
                   FS, par(attack=12)) for c in ("pink", "white")}
HITS = {kind: pattern(FS, 4.0, kind) for kind in ("kick", "snare", "hat")}
hits = {(kind, a, foc): render(f"hit_{kind}", ms_to_lr(HITS[kind][0], 0 * HITS[kind][0]), FS, par(attack=a, focus=foc))
        for kind in HITS for a in (12, 6, -12) for foc in ((0, -100, 100) if a == 12 else (0,))}
hit_rates = {fs: render(f"hitrate{fs}", ms_to_lr(pattern(fs, 2.0, "kick")[0], 0 * pattern(fs, 2.0, "kick")[0]), fs, par(attack=12)) for fs in RATES}
one_side = {kind: render(f"side_{kind}", np.stack([HITS[kind][0], 0 * HITS[kind][0]], 1), FS, par(attack=12)) for kind in HITS}
between = {(kind, d): render(f"between_{kind}{d}", np.stack([HITS[kind][0], 10 ** (-d / 20) * HITS[kind][0]], 1), FS, par(attack=12))
           for kind in HITS for d in (3, 6, 10)}
# hits beside the centre while SPACE and LOW MONO work on the sides: what ATTACK raises there is what these two have left
BESIDE = {"SPACE +9": dict(space=9), "SPACE -9": dict(space=-9), "LOW MONO 100": dict(lowMono=2), "LOW MONO 300": dict(lowMono=6),
          "SPACE +6, LOW MONO 100": dict(space=6, lowMono=2), "SPACE +9, SHUFFLE 150, LOW MONO 80": dict(space=9, shuffle=150, lowMono=1)}
BESIDE_RATES = {"SPACE +4, LOW MONO 100": dict(space=4, lowMono=2), "LOW MONO 80": dict(lowMono=1)}
KICKS = {fs: pattern(fs, 2.4, "kick") for fs in RATES}


def to_the_left(x, d=6.0):
    return np.stack([x, 10 ** (-d / 20) * x], 1)


beside = {(name, a, FS): render(f"beside{a}", to_the_left(KICKS[FS][0]), FS, par(attack=a, **kw)) for name, kw in BESIDE.items() for a in (0, 6, 12, -12)}
beside.update({(name, a, fs): render(f"beside{a}_{fs}", to_the_left(KICKS[fs][0]), fs, par(attack=a, **kw)) for name, kw in BESIDE_RATES.items() for a in (0, 12) for fs in RATES})
beside_snare = {(sp, a): render(f"beside_snare{sp}_{a}", to_the_left(HITS["snare"][0]), FS, par(attack=a, space=sp, shuffle=1500)) for sp in (9, -9) for a in (0, 12, -12)}
beside_double = None if IS_AU else render("beside_double", to_the_left(KICKS[FS][0]), FS, par(attack=12, **BESIDE["SPACE +6, LOW MONO 100"]), ["--double"])
# LENGTH: a click on a quiet 1 kHz tone, whose level then shows the gain
CARRIER = sine(FS, 1000, 1.5, -40)
CLICK = CARRIER.copy()
CLICK[int(0.7 * FS):int(0.7 * FS) + 24] += 0.7 * np.hanning(24)
length = {ms: render(f"length{ms}", ms_to_lr(CLICK, 0 * CLICK), FS, par(attack=12, length=ms)) for ms in (10, 30, 100)}

# D
LEVELS = (-30, -20, -12, -6, 0)
drive = {(d, lv): render(f"drive{d}_{lv}", ms_to_lr(sine(FS, 1000, 2.0, lv), sine(FS, 777, 2.0, -20)), FS, par(drive=d)) for d in (10, 50, 100) for lv in LEVELS}
drive_high = {fs: render(f"drivehigh{fs}", ms_to_lr(sine(fs, 7000, 2.0, -3), 0 * sine(fs, 7000, 2.0)), fs, par(drive=100)) for fs in RATES}

# K
neutral = {fs: render(f"neutral{fs}", music(fs, 1.5), fs, par()) for fs in RATES}
all_blocks = {b: render(f"blocks{b}", music(FS), FS, par(**EVERYTHING), b.split()) for b in
              ("--block 512", "--block 64", "--block 1", "--block 1024", "--block 700 --random")}
k_double = None if IS_AU else render("double", music(FS), FS, par(**EVERYTHING), ["--double"])
k_reset = render("reset", music(FS), FS, par(**EVERYTHING), ["--reset"])
SETTINGS = [dict(), dict(width=9), dict(space=9, shuffle=150), dict(lowMono=1), dict(attack=12), dict(drive=100), EVERYTHING]
k_latency = {(i, fs): render(f"latency{i}_{fs}", clicks(fs), fs, par(**kw)) for i, kw in enumerate(SETTINGS) for fs in RATES}
k_bypass = render("bypass", music(FS), FS, par(**dict(EVERYTHING, bypass=1)))
k_bypass_huge = render("bypass_huge", 300.0 * music(FS, 1.0), FS, par(**dict(EVERYTHING, bypass=1)))
k_output = {o: render(f"output{o}", music(FS, 1.0), FS, par(output=o)) for o in (-12, 4.5, 12)}
k_listen = {(q, rt): render(f"listen{q}{rt}", music(FS), FS, par(**dict(EVERYTHING, listen=q)), ["--realtime"] if rt else []) for q in (0, 1, 2) for rt in (0, 1)}
k_mono = render("mono", mid(music(FS))[:, None], FS, par(**EVERYTHING))
k_mono_listen = {q: render(f"mono_listen{q}", mid(music(FS))[:, None], FS, par(**dict(EVERYTHING, listen=q)), ["--realtime"]) for q in (1, 2)}
k_mono_as_stereo = render("mono_as_stereo", ms_to_lr(mid(music(FS)), 0 * mid(music(FS))), FS, par(**EVERYTHING))
STATE = os.path.join(WORK, "state.bin")
k_state = render("state", music(FS, 0.5), FS, par(**dict(EVERYTHING, listen=2, bypass=1)), ["--state", "--save-state", STATE])
# (a text without a number leaves the control where it is: 4 dB, 300 Hz and 120 Hz here)
TEXTS = {"Width": {"3": "+3.0 dB", "-4,5 dB": "-4.5 dB", "\u22122": "-2.0 dB", "99": "+9.0 dB", "0": "0.0 dB", "\uff0d\uff13": "-3.0 dB", "\uff13": "+3.0 dB",
                   "1/3": "+1.0 dB", "dB": "+4.0 dB"},
         "Shuffle": {"800": "800 Hz", "1.2k": "1200 Hz", "0.5 kHz": "500 Hz", "20": "150 Hz", "1.2": "1200 Hz", "1,200": "1200 Hz", "1,200 Hz": "1200 Hz",
                     "1 200": "1200 Hz", "1,2 kHz": "1200 Hz", "abc": "300 Hz"},
         "Low Mono": {"off": "Off", "105 Hz": "100 Hz", "150": "160 Hz", "900": "300 Hz", "0": "Off", "abc": "120 Hz"},
         "Attack": {"6": "+6.0 dB", "-20": "-12.0 dB"}, "Length": {"45": "45 ms", "0.05 s": "50 ms", "12.5 ms": "12.5 ms"},
         "Focus": {"low 30": "Low 30", "-30": "Low 30", "high 40": "High 40", "40": "High 40", "0": "0"}, "Drive": {"35": "35 %", "200": "100 %"},
         "Output": {"-1.5": "-1.5 dB"}, "Listen": {"Mono": "Mono", "Side": "Side"}}
k_text = render("text", music(FS, 0.2), FS, par(width=4, shuffle=300, lowMono=3), ["--choices", *[v for n, d in TEXTS.items() for t in d for v in ("--text", f"{n}={t}")]])
bad = music(FS, 4.0).astype(np.float32)
bad[20000:20003, 0] = np.nan
bad[30000, 1] = np.inf
bad[35000, 0] = -np.inf
bad[40000:40200] *= 1.0e6
k_bad = render("bad", bad, FS, par(**EVERYTHING))
k_clean = render("clean", music(FS, 4.0), FS, par(**EVERYTHING))
k_loud = render("loud", 40.0 * music(FS, 1.0), FS, par(attack=12, drive=100, width=9, space=9, output=12))
quiet = np.zeros((6 * FS, 2))
quiet[:FS] = music(FS, 1.0)
k_quiet = render("quiet", quiet, FS, par(**EVERYTHING), ["--timing"])
k_tail = render("tail", np.concatenate([music(FS, 1.0), np.zeros((2 * FS, 2))]), FS, par(**dict(EVERYTHING, drive=100, output=12)))
k_speed = {fs: render(f"speed{fs}", music(fs, 6.0), fs, par(**EVERYTHING), ["--timing"]) for fs in (48000, 192000)}
# clicks: every control thrown from end to end while steady tones play
TONES = ms_to_lr(faded(sine(FS, 220, 2.4, -14), FS), faded(sine(FS, 330, 2.4, -14), FS))
MOVES = dict(width=(-9, 9), space=(-9, 9), shuffle=(150, 1500), lowMono=(0, 6), attack=(-12, 12), length=(10, 100), focus=(-100, 100), drive=(0, 100),
             output=(-12, 12), listen=(0, 2), bypass=(0, 1))
k_moves = {k: render(f"move_{k}", TONES, FS, par(**dict(dict(space=9) if k in ("shuffle", "bypass") else dict(attack=12) if k in ("length", "focus") else dict(), **{k: a})),
                     ["--realtime", *change(0.7, k, b), *change(1.2, k, a), *change(1.2 + 0.008, k, b), *change(1.7, k, a)]) for k, (a, b) in MOVES.items()}
# the same while hits beside the centre play, which is when ATTACK works: thrown to and fro all the time
SOFT = np.zeros((int(3.6 * FS), 2))      # (hits with nothing above 2 kHz in them)
for j, q in enumerate(np.arange(0.4, 3.2, 0.25)):
    ts = np.arange(int(0.3 * FS)) / FS
    h = sum(a * np.sin(2 * np.pi * f * ts) * np.exp(-ts / d) * np.where(ts < r, 0.5 - 0.5 * np.cos(np.pi * ts / r), 1.0) for f, a, r, d in ((55, 0.35, 0.006, 0.09), (310, 0.21, 0.004, 0.05)))
    SOFT[int(q * FS):int(q * FS) + len(h)] += np.stack([h, (0.5 if j % 2 else 0.25) * h], 1)
AT_HITS = dict(attack=12, space=9, lowMono=2)
k_still = {n: render("still", SOFT, FS, par(**dict(AT_HITS, **kw))) for n, kw in
           {"all": {}, "SPACE -9": dict(space=-9), "SHUFFLE 150": dict(shuffle=150), "SHUFFLE 1500": dict(shuffle=1500), "LOW MONO off": dict(lowMono=0), "LOW MONO 300": dict(lowMono=6), "ATTACK -12": dict(attack=-12)}.items()}
k_moving = {(k, b): render(f"moving_{k}{b}", SOFT, FS, par(**AT_HITS), ["--realtime", "--block", b, *[c for i, q in enumerate(np.arange(0.3, 3.3, dt)) for c in change(q, k, MOVES[k][i % 2])]])
            for k in ("space", "shuffle", "lowMono", "attack") for b, dt in ((64, 0.0034), (512, 0.0235))}
k_editor = render("editor", music(FS, 2.0), FS, par(**EVERYTHING), ["--editor"])

print(f"{len(jobs)} renders", flush=True)
if not run_batch(0, "all"):
    sys.exit(1)
first = len(jobs)
k_loaded = render("loaded", music(FS, 0.5), FS, [], ["--load-state", STATE])
garbage = os.path.join(WORK, "garbage.bin")
with open(garbage, "wb") as f:
    f.write(np.random.default_rng(1).bytes(3000))
k_garbage = render("garbage", music(FS, 0.5), FS, [], ["--load-state", garbage])
run_batch(first, "states")
# how fast it is: measured again with no other host running, for every second of sound the quickest of three tries (what a shared machine
# does meanwhile only ever adds time; a real cost is there every time)
timed = [k_quiet, *k_speed.values()]
for n in range(3):
    before = {k: secms.get(k, []) if n else [1e9] * len(secms.get(k, [])) for k in timed}
    run_part(timed, f"timed_{n}")
    secms.update({k: [min(a, b) for a, b in zip(before[k], secms[k])] for k in timed})

# ======================================================================================= W the sides
w = np.concatenate([np.geomspace(20, 3000, 40), [5000.0, 10000.0, 18000.0]])
worst = {}
for (i, fs), k in wide.items():
    y, L = out(k), lat(k)
    s0, m0 = int(0.12 * fs), int(0.36 * fs)
    hs, hm = 2 * side(y), 2 * mid(y)
    seg = hs[s0:s0 + 2 * L + 1]
    want = side_gain(w, fs, **{**dict(shuffle=600.0), **WIDE[i]})
    gain, phase = response(seg, L, fs, w)
    deep = want < 10 ** (-40 / 20)                     # (in a stop band compare the leftovers, not their ratio)
    gerr = np.where(deep, np.abs(gain - want) * 100, np.abs(20 * np.log10(np.maximum(gain, 1e-9) / np.maximum(want, 1e-9))))
    perr = np.degrees(np.abs(phase))[want > 0.02]
    other = max(np.max(np.abs(hs[:s0])), np.max(np.abs(hs[s0 + 2 * L + 1:m0])))
    mid_ok = np.max(np.abs(hm - np.pad(2 * mid(inp(k)), (L, 0))[:len(hm)]))
    worst[(i, fs)] = (gerr.max(), perr.max(), other, mid_ok)
v = np.array(list(worst.values()))
check(f"W1 WIDTH, SPACE, SHUFFLE, LOW MONO: the side's gain is the formula's at every frequency ({len(v)} settings and rates)", v[:, 0].max() < 0.02, f"at most {v[:,0].max():.4f} dB off")
check("W2 ... with linear phase: nothing in the side comes earlier or later than the centre", v[:, 1].max() < 0.02, f"at most {v[:,1].max():.4f} degrees")
check("W3 ... and is over within two latencies", v[:, 2].max() < 1e-7, f"{v[:,2].max():.1e}")
check("W4 the mid goes through untouched", v[:, 3].max() < 1e-7, f"{v[:,3].max():.1e}")
v = []
for k in mono_sum:
    x, y, L = inp(k), out(k), lat(k)
    v.append(np.max(np.abs((y[L:, 0] + y[L:, 1]) - (x[:-L, 0] + x[:-L, 1]))))
check("W5 L + R of music is the same before and after, however wide", max(v) < 3e-7, f"largest difference {max(v):.1e} (32-bit rounding)")
h1 = side_gain(np.array([30.0, 100.0, 300.0, 600.0, 1200.0, 2000.0]), FS, space=6)
check("W6 SPACE +6 dB at 600 Hz: in the lows +6, half way there around SHUFFLE, nothing from 2 kHz on",
      abs(db(h1[0]) - 6) < 0.05 and 3.2 < db(h1[3]) < 3.8 and abs(db(h1[5])) < 0.05, ", ".join(f"{db(g):+.2f}" for g in h1))

# ======================================================================================= A the attack
v = {name: np.max(np.abs(out(k)[lat(k):] - inp(k)[:-lat(k)])[FS:]) for name, k in steady.items()}     # (their beginning, out of silence, is an onset)
check("A1 what goes on is not touched, bit for bit, at ATTACK +12: tones 40 Hz .. 12 kHz, a sawtooth, voices with vibrato, a tremolo", max(v.values()) == 0.0,
      ", ".join(f"{n}: {e:.1e}" for n, e in v.items() if e > 0) or "all identical")


def gain_db(k, a, b, band=None):
    """The mid's level between the samples a and b against the input's."""
    y, x, L = mid(out(k))[lat(k):], mid(inp(k))[:-lat(k)], lat(k)
    if band is not None:
        fs = FS
        sos = butter(2, band, "bandpass", fs=fs, output="sos")
        y, x = sosfiltfilt(sos, y), sosfiltfilt(sos, x)
    return 10 * np.log10(np.sum(y[a:b] ** 2) / np.sum(x[a:b] ** 2))


for c, k in noise.items():
    x, y = mid(inp(k))[:-lat(k)], mid(out(k))[lat(k):]
    n = len(x) // 480 * 480
    g = 10 * np.log10(np.sum(y[:n].reshape(-1, 480) ** 2, 1) / np.maximum(np.sum(x[:n].reshape(-1, 480) ** 2, 1), 1e-12))
    g = g[50:-50]
    check(f"A2 {c} noise, which has little peaks of its own, hardly moves at ATTACK +12", np.mean(g) < 0.35, f"mean {np.mean(g):+.2f} dB, largest of 10 ms {g.max():+.1f} dB")
v = {}
for (kind, a, foc), k in hits.items():
    at = HITS[kind][1]
    v[(kind, a, foc)] = np.mean([gain_db(k, i, i + int(0.02 * FS)) for i in at[1:]])
full = [v[(kind, 12, 0)] for kind in HITS]
check("A3 hits in the centre at ATTACK +12: their first 20 ms get most of it", min(full) > 6.0 and max(full) <= 12.0, ", ".join(f"{k} {g:+.1f} dB" for k, g in zip(HITS, full)))
check("A4 +6 gives half of that, -12 takes as much away", all(abs(v[(k, 6, 0)] - 0.5 * v[(k, 12, 0)]) < 0.8 for k in HITS) and all(-12.0 <= v[(k, -12, 0)] < -4.5 for k in HITS),
      ", ".join(f"{k} {v[(k, 6, 0)]:+.1f} / {v[(k, -12, 0)]:+.1f}" for k in HITS))
body = {foc: np.mean([gain_db(hits[("kick", 12, foc)], i, i + int(0.02 * FS), (30, 90)) for i in HITS["kick"][1][1:]]) for foc in (0, -100, 100)}
check("A5 FOCUS: LO leaves the hat alone, HI the kick's body (30 .. 90 Hz)", abs(v[("hat", 12, -100)]) < 0.1 and v[("hat", 12, 100)] > 10 and body[100] < 2.0 and body[-100] > 6 and body[0] > 6,
      f"hat: LO {v[('hat', 12, -100)]:+.1f}, HI {v[('hat', 12, 100)]:+.1f} dB; the kick's body: LO {body[-100]:+.1f}, middle {body[0]:+.1f}, HI {body[100]:+.1f} dB")
v = {}
for kind in HITS:       # when the hit has reached a tenth of its power, the gain has to be up already
    k = hits[(kind, 12, 0)]
    x, y = mid(inp(k))[:-lat(k)], mid(out(k))[lat(k):]
    g = []
    for i in HITS[kind][1][1:]:
        p = np.cumsum(x[i:i + int(0.02 * FS)] ** 2)
        j = i + int(np.searchsorted(p, 0.1 * p[-1])) + 1
        g.append(10 * np.log10(np.sum(y[i:j] ** 2) / np.sum(x[i:j] ** 2)))
    v[kind] = np.mean(g)
check("A6 the gain is there in time: up when a hit has given a tenth of its first 20 ms' power", min(v.values()) > 4.5, ", ".join(f"{k} {g:+.1f} dB" for k, g in v.items()))
v = {kind: np.max(np.abs(out(k)[lat(k):] - inp(k)[:-lat(k)])) for kind, k in one_side.items()}
check("A7 hits on one side only are left alone, bit for bit", max(v.values()) == 0.0, ", ".join(f"{k} {e:.1e}" for k, e in v.items()))
v = {}
for (kind, d), k in between.items():
    y, at = out(k)[lat(k):], HITS[kind][1]
    e = [sum(np.sum(y[i:i + int(0.05 * FS), c] ** 2) for i in at[1:]) for c in (0, 1)]
    x = inp(k)
    e0 = [sum(np.sum(x[i:i + int(0.05 * FS), c] ** 2) for i in at[1:]) for c in (0, 1)]
    v[(kind, d)] = (10 * np.log10(e[0] / e[1]) - d, 10 * np.log10((e[0] + e[1]) / (e0[0] + e0[1])))
check("A8 hits between the centre and a side (3, 6, 10 dB) are raised too and stay where they are", max(abs(a) for a, _ in v.values()) < 0.6 and min(g for _, g in v.values()) > 2.0,
      ", ".join(f"{k} {d} dB: {a:+.2f} dB off, {g:+.1f} dB up" for (k, d), (a, g) in v.items()))
v = {}
for ms, k in length.items():
    y = sosfiltfilt(butter(2, [850, 1180], "bandpass", fs=FS, output="sos"), mid(out(k))[lat(k):])
    x = sosfiltfilt(butter(2, [850, 1180], "bandpass", fs=FS, output="sos"), CARRIER)
    t = int(0.7 * FS) + np.array([int(0.03 * FS), int((0.03 + 0.001 * ms) * FS)])
    g = []
    for i in t:
        a, b = i - 96, i + 96
        g.append(10 * np.log10(np.sum(y[a:b] ** 2) / np.sum(x[a:b] ** 2)))
    v[ms] = g[1] / g[0] if g[0] > 0.2 else float("nan")
check("A9 LENGTH: after a hit the gain (in dB) falls to 1/e in the time set (middle band)", all(abs(v[ms] - math.exp(-1)) < 0.09 for ms in (30, 100)),
      ", ".join(f"{ms} ms: {r:.2f} of it left after that time" for ms, r in v.items()))
v = {}
for fs, k in hit_rates.items():
    x, y = mid(inp(k))[:-lat(k)], mid(out(k))[lat(k):]
    at = pattern(fs, 2.0, "kick")[1]
    v[fs] = np.mean([10 * np.log10(np.sum(y[i:i + int(0.02 * fs)] ** 2) / np.sum(x[i:i + int(0.02 * fs)] ** 2)) for i in at])
check("A10 the same at every sample rate", max(v.values()) - min(v.values()) < 0.25, ", ".join(f"{fs}: {g:+.2f} dB" for fs, g in v.items()))


def lows(x, fs, below, at, seconds):
    """Mean energy under `below` Hz in the first moments of the hits (the first hit left out)."""
    y = sosfiltfilt(butter(4, below, "lowpass", fs=fs, output="sos"), x)
    return np.mean([np.sum(y[i:i + int(seconds * fs)] ** 2) for i in at[1:]])


place = {}                              # the side against the mid under 80 Hz in the first 30 ms: where the kick's body lies
for (name, a, fs), k in beside.items():
    y, at = out(k)[lat(k):], KICKS[fs][1]
    place[(name, a, fs)] = 10 * np.log10(lows(side(y), fs, 80, at, 0.03) / lows(mid(y), fs, 80, at, 0.03))
off = {q: place[q] - place[(q[0], 0, q[2])] for q in place if q[1] != 0}
check(f"A11 a hit 6 dB to the left stays where SPACE and LOW MONO have put it, whatever ATTACK does to it ({len(off)} settings and rates)", max(map(abs, off.values())) < 0.5,
      ", ".join(f"{name}: " + " / ".join(f"{off[(name, a, FS)]:+.2f}" for a in (6, 12, -12)) for name in BESIDE)
      + " dB off at ATTACK +6 / +12 / -12; at the other rates at most " + f"{max(abs(e) for q, e in off.items() if q[0] in BESIDE_RATES):.2f}")
v = {}
for (sp, a), k in beside_snare.items():     # the same for a snare's body, with SPACE reaching up to 1500 Hz
    y = sosfiltfilt(butter(4, [200, 1000], "bandpass", fs=FS, output="sos"), out(k)[lat(k):], axis=0)
    v[(sp, a)] = 10 * np.log10(np.mean([np.sum(side(y)[i:i + int(0.03 * FS)] ** 2) for i in HITS["snare"][1][1:]]) / np.mean([np.sum(mid(y)[i:i + int(0.03 * FS)] ** 2) for i in HITS["snare"][1][1:]]))
off = {(sp, a): v[(sp, a)] - v[(sp, 0)] for sp, a in v if a != 0}
check("A12 ... and so does a snare between 200 and 1000 Hz, with SPACE up to 1500 Hz", max(map(abs, off.values())) < 0.5, ", ".join(f"SPACE {sp:+d} ATTACK {a:+d}: {e:+.2f} dB" for (sp, a), e in off.items()))
if beside_double is not None:
    v = np.max(np.abs(out(beside_double) - out(beside[("SPACE +6, LOW MONO 100", 12, FS)])))
    check("A13 ... in 64-bit processing as well", v < 2e-7 and results[beside_double]["double"] == "1", f"{v:.1e}")


# ======================================================================================= D the drive
def tone(y, fs, f, seconds=1.0):
    n = int(fs * seconds)
    return 2 * abs(np.dot(y[-n:], np.exp(-2j * np.pi * f * np.arange(n) / fs))) / n


v = {(d, lv): [db(tone(mid(out(k)), FS, 1000.0 * h)) for h in (1, 2, 3, 5)] for (d, lv), k in drive.items()}
check("D1 a centre at -12 dBFS keeps its level at any DRIVE", all(abs(v[(d, -12)][0] + 12) < 0.05 for d in (10, 50, 100)), ", ".join(f"{d} %: {v[(d, -12)][0] + 12:+.3f} dB" for d in (10, 50, 100)))
check("D2 harmonics grow with DRIVE", v[(10, -12)][2] - v[(10, -12)][0] < v[(50, -12)][2] - v[(50, -12)][0] < v[(100, -12)][2] - v[(100, -12)][0],
      "third at -12 dBFS: " + ", ".join(f"{d} %: {v[(d, -12)][2] - v[(d, -12)][0]:.0f} dB" for d in (10, 50, 100)))
check("D3 peaks are rounded: a centre at 0 dBFS comes down, a quiet one hardly moves", v[(100, 0)][0] < -6 and v[(50, 0)][0] < -1.5 and abs(v[(50, -30)][0] + 30) < 0.4,
      ", ".join(f"{d} %: {v[(d, 0)][0]:+.1f} dB at 0, {v[(d, -30)][0] + 30:+.2f} at -30" for d in (10, 50, 100)))
v = max(np.max(np.abs(side(out(k))[lat(k):] - side(inp(k))[:-lat(k)])) for k in drive.values())
check("D4 the sides are not driven", v < 1e-7, f"{v:.1e}")
v = max(abs(np.mean(mid(out(k))[-FS:])) for k in drive.values())
check("D5 no offset is left", v < 1e-6, f"{v:.1e}")
v = {}
for fs, k in drive_high.items():
    y = mid(out(k))[-fs:]
    spec = 20 * np.log10(np.maximum(np.abs(np.fft.rfft(y * np.hanning(fs))) * 4 / fs, 1e-12))
    keep = np.ones(len(spec), bool)
    for h in range(0, 60):
        if 7000 * h < fs / 2:
            keep[max(0, 7000 * h - 4):7000 * h + 5] = False
    keep[20000:] = False
    v[fs] = spec[keep].max() - spec[7000]
check("D6 no aliasing to be heard: 7 kHz at -3 dBFS, DRIVE 100 %", max(v.values()) < -85, ", ".join(f"{fs}: {a:.0f} dB" for fs, a in v.items()))

# ======================================================================================= K the whole
v = {fs: np.max(np.abs(out(k)[lat(k):] - inp(k)[:-lat(k)])) for fs, k in neutral.items()}
check("K1 every control at its middle: the output is the input, bit for bit, later by the latency", max(v.values()) == 0.0, ", ".join(f"{fs}: {lat(neutral[fs])} samples = {1000 * lat(neutral[fs]) / fs:.1f} ms" for fs in v))
ok = True
for (i, fs), k in k_latency.items():
    y, L = out(k), lat(k)
    ok &= L == lat(k_latency[(0, fs)]) and int(np.argmax(np.abs(mid(y)))) == int(0.36 * fs) + L
check("K2 the latency reported is the one there is, the same with every setting", ok)
ref = out(all_blocks["--block 512"])
v = {b: np.max(np.abs(out(k) - ref)) for b, k in all_blocks.items()}
check("K3 the block size changes nothing", max(v.values()) == 0.0, ", ".join(f"{b[2:]}: {e:.1e}" for b, e in v.items()))
if k_double is not None:
    v = np.max(np.abs(out(k_double) - ref))
    check("K4 64-bit processing gives the same", v < 2e-7 and results[k_double]["double"] == "1", f"{v:.1e}")
v = np.max(np.abs(out(k_reset) - ref))
check("K5 after a reset it starts again as if new", v == 0.0, f"{v:.1e}")
v = [np.max(np.abs(out(k)[lat(k):] - inp(k)[:-lat(k)])) / np.max(np.abs(inp(k))) for k in (k_bypass, k_bypass_huge)]
check("K6 Bypass: the input, bit for bit, later by the latency (even far over full scale)", max(v) == 0.0)
v = {o: np.max(np.abs(out(k)[lat(k):] - 10 ** (o / 20) * inp(k)[:-lat(k)])) for o, k in k_output.items()}
check("K7 OUTPUT is a plain gain", max(v.values()) < 5e-7, ", ".join(f"{o:+.1f} dB: {e:.1e}" for o, e in v.items()))
st = out(k_listen[(0, 1)])
e = [np.max(np.abs(out(k_listen[(1, 1)]) - mid(st)[:, None])), np.max(np.abs(out(k_listen[(2, 1)]) - side(st)[:, None]))]
check("K8 LISTEN while playing: MONO = the sum on both sides, SIDE = the difference on both sides", max(e) < 3e-7, f"{e[0]:.1e}, {e[1]:.1e}")
check("K9 ... an export gets the stereo sound even if they are still on", all(np.array_equal(out(k_listen[(q, 0)]), st) for q in (0, 1, 2)))
v = np.max(np.abs(out(k_mono)[:, 0] - out(k_mono_as_stereo)[:, 0]))
check("K10 a mono track: the centre's controls work as on a stereo track", v < 2e-7 and lat(k_mono) == lat(k_mono_as_stereo), f"{v:.1e}")
check("K10 ... and LISTEN, which has nothing to listen to there, does nothing", all(np.array_equal(out(k), out(k_mono)) for k in k_mono_listen.values()),
      ", ".join(f"{n}: peak {np.max(np.abs(out(k_mono_listen[q]))):.3f} against {np.max(np.abs(out(k_mono))):.3f}" for q, n in ((1, "MONO"), (2, "SIDE"))))
check("K11 a saved state opens with every setting the same, but listening to stereo", results[k_state]["statemism"] == "1" and loaded[k_loaded]["Listen"][0] == "Stereo"
      and all(abs(loaded[k_loaded][NAMES[p]][1] - norm(p, x)) < 2e-3 for p, x in dict(EVERYTHING, bypass=1).items()),
      ", ".join(f"{n} {t}" for n, (t, _) in loaded[k_loaded].items()))
check("K12 data that is no Sensu state changes nothing", all(abs(loaded[k_garbage][NAMES[p]][1] - norm(p, x)) < 1e-4 for p, x in DEFAULTS.items()))
wrong = [f"{n} '{t}' -> {texts.get((k_text, n, t))}" for n, d in TEXTS.items() for t, want in d.items() if texts.get((k_text, n, t)) != want]
check(f"K13 typed values are understood ({sum(len(d) for d in TEXTS.values())} texts)", not wrong, "; ".join(wrong))
r = results[k_text]
check("K14 every position's text reads back as that position; units are in the texts; no presets; the parameters' names",
      r["choicemism"] == "0" and int(r["choicesteps"]) >= 10 and r["labels"] == "0" and r["presets"] in "01"
      and set(r["names"].strip("|").split("|")) == {n.replace(" ", "_") for n in NAMES.values()}, f"{r['nparam']} parameters: {r['names']}")
y, clean = out(k_bad), out(k_clean)
check("K15 NaN, infinity and a burst of +120 dB in the input: no NaN comes out, and three seconds later the sound is as if they had not been there",
      int(results[k_bad]["nonfinite"]) == 0 and np.all(np.isfinite(y)) and np.max(np.abs(y[-int(0.4 * FS):] - clean[-int(0.4 * FS):])) < 1e-6,
      f"difference at the end {np.max(np.abs(y[-int(0.4 * FS):] - clean[-int(0.4 * FS):])):.1e}, clean level {np.max(np.abs(clean[-int(0.4 * FS):])):.2f}")
check("K16 +32 dBFS with everything at its end: finite", int(results[k_loud]["nonfinite"]) == 0 and np.all(np.isfinite(out(k_loud))), f"peak {db(np.max(np.abs(out(k_loud)))):+.0f} dBFS")
v = secms[k_quiet]
check("K17 silence costs no more than sound (no denormals)", max(v[2:]) < 1.5 * v[0] + 1.0, f"{v[0]:.1f} ms a second with sound, {max(v[2:]):.1f} in silence")
y = out(k_tail)
end = FS + lat(k_tail)
v = np.max(np.abs(y[end + int((float(results[k_tail]["tail"]) - 0.0) * FS) - lat(k_tail):]))
check("K18 the tail is over within the length that is reported", v < 1e-6, f"{results[k_tail]['tail']} s; left after it: {v:.1e}")
for fs, k in k_speed.items():
    ms = np.median(secms[k])
    check(f"K19 speed at {fs} Hz", ms < (60 if fs == 48000 else 250), f"{ms / 10:.1f} % of one core")


HIGH = butter(6, 1500, "highpass", fs=FS, output="sos")
v = {}
for key, k in k_moves.items():         # two tones of 220 and 330 Hz have nothing up there: what is found is the jump
    y = out(k)
    v[key] = db(np.max(np.abs(sosfiltfilt(HIGH, y, axis=0)[int(0.6 * FS):int(1.9 * FS)]))) - db(np.max(np.abs(y)))
check("K20 no clicks: every control thrown from end to end and back while tones play; above 1.5 kHz, against the tones", max(v.values()) < -70.0,
      ", ".join(f"{k} {r:.0f} dB" for k, r in v.items()))
HIGH = butter(6, 2000, "highpass", fs=FS, output="sos")
v = {key: db(np.max(np.abs(sosfiltfilt(HIGH, out(k), axis=0)))) - db(np.max(np.abs(out(k)))) for d in (k_still, k_moving) for key, k in d.items()}
still = max(v[k] for k in k_still)
check("K21 ... nor while hits beside the centre play and ATTACK raises them: above 2 kHz, against the hits", max(v[k] for k in k_moving) < -70.0,
      f"standing still at most {still:.0f} dB; thrown to and fro: " + ", ".join(f"{NAMES[k]} (blocks of {b}) {v[(k, b)]:.0f} dB" for k, b in k_moving))
print(f"\n{checks} checks, {fails} failed", flush=True)
sys.exit(1 if fails else 0)
