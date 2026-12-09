#!/usr/bin/env python3
"""sweep.py -- how weak a signal each mode decodes: an S/N sweep through modem_decode.

For each mode a fixed text is sent with `modem_decode tx`, put into white
noise at signal-to-noise ratios 1 dB apart, and decoded with `modem_decode rx`,
many times over with fixed noise seeds. It reports:

    S/N 50 %, 90 %   the S/N (dB, noise in 2500 Hz) at which half, and nine
                     tenths, of the text's characters come out right, on
                     average over the trials; "±" is the spread of that figure
                     (bootstrap over the trials, one standard deviation)
    clean            the share of the text decoded with no noise at all
    false/min        characters printed per minute from noise alone, with the
                     squelch as the app sets it (on, level 5)
    first char       seconds from the start of the signal to the first three
                     correct characters in a row, median, at the 90 % point

S/N is the signal's power over the noise's power in 2500 Hz, as WSJT-X and
most amateur figures give it; the mix is then scaled so that its RMS is
--level dBFS (default -20), as a receiver's AGC would hold it. The signal
starts after 3 s of noise and is followed by 3 s more; modem_decode then
feeds its usual quiet flush.

Channel options (all off by default; any of them can be combined):

    --fading good|moderate|poor|flutter   two-path Watterson fading (CCIR/ITU)
    --offset HZ      the signal sent HZ off where the decoder is set (AFC)
    --drift HZ       ... and drifting HZ per minute
    --carrier HZ:DB  a steady carrier HZ from the signal, DB relative to it
    --qrm HZ:DB      another transmission of the same mode, HZ away, DB relative
    --impulses N:DB  N clicks a second (0.5 ms bursts), DB relative to the signal
    --impulse-us US  ... each click US microseconds long instead (white noise
                     over the whole stream; at least one sample)
    --level DB       the mix's RMS, dBFS (-40, -60, -80 for low-level tests)
    --int16          the mix rounded to 16 bits, as a sound card delivers it
    --iq RATE        wideband IQ at RATE Hz instead of 8 kHz audio: complex noise
                     over the whole stream, through the engine's own decimator and
                     channel (modem_decode -iq); --iq-dial, --iq-shift place them
    --iq-tone HZ:DB[:MS]  with --iq: a carrier HZ from the stream's centre, DB
                     relative to the signal; with MS, keyed on and off every MS
                     milliseconds with hard edges (a strong station, for the
                     filters' stopbands and the noise blanker)
    --iq-nb DB       with --iq: the engine's noise blanker on, at DB (-iqnb)
    --browser        score the signal browser's rows (the scanner's "scan" lines,
                     modem_decode -scanclear) instead of the decoder's text: the
                     row within 30 Hz of the signal (and of where it drifted)
                     that copies most; every other
                     row's characters count as false. No first-character time.

    sweep.py --decoder build/modem_decode [--modes A,B] [--trials 16]
             [--out results.json] [--table results.md] [--compare base.json]

--compare prints each mode's change against an earlier result and fails
(status 1) where an S/N figure moved by more than twice the combined spread
(and at least 0.5 dB). tests/sweep/ holds the baseline (tests/sweep/README.md).
"""
import argparse, concurrent.futures, datetime, difflib, json, math, os, platform
import struct, subprocess, sys, tempfile, threading, wave, zlib

try:
    import numpy as np
except ImportError:      # ctest: reported as skipped where numpy is not installed
    print("SKIPPED: sweep.py needs numpy (pip install numpy)")
    sys.exit(77)

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import check  # noqa: E402  (UPPER_ONLY, HELL: the corpus test's rules for scoring)

TEXT = ("CQ CQ de KC2RGW KC2RGW pse k. The quick brown fox jumps over the lazy dog "
        "0123456789. Name Chris, QTH FN30. 73")
QRM_TEXT = ("QRZ? de W1AW W1AW. Pack my box with five dozen liquor jugs 9876543210. "
            "Op Hiram, QTH FN31. 73 sk")
RATE = 8000
LEAD_S = 3.0
TRAIL_S = 3.0
NOISE_BW = 2500.0
# Not swept: pictures only (WEFAX), and the two names whose tones and width are settings.
NOT_SWEPT = {"WEFAX576", "WEFAX288", "OLIVIA", "CONTESTIA"}
UPPER = set(check.UPPER_ONLY) | {"JTTY"}
# (delay of the second path in ms, Doppler spread 2 sigma in Hz): ITU-R F.1487 / CCIR 520
FADING = {"good": (0.5, 0.1), "moderate": (1.0, 0.5), "poor": (2.0, 1.0), "flutter": (0.5, 10.0)}
COARSE = list(range(30, -31, -5))
COARSE_TRIALS = 4
BOOT = 200
MIN_RUN = 3          # characters in a row that count as the first copy


def mode_seed(mode):
    return zlib.crc32(mode.encode())


# ---- WAV files -----------------------------------------------------------------

def read_wav(path):
    with wave.open(path, "rb") as w:
        if w.getsampwidth() != 2 or w.getnchannels() != 1 or w.getframerate() != RATE:
            raise RuntimeError("%s: expected 8 kHz mono 16-bit" % path)
        return np.frombuffer(w.readframes(w.getnframes()), dtype="<i2").astype(np.float64) / 32768.0


def write_wav(path, x, rate, int16):
    ch = 1 if x.ndim == 1 else x.shape[1]
    frames = x.shape[0]
    if int16:
        data, fmt, bits = np.clip(np.round(x * 32767.0), -32768, 32767).astype("<i2"), 1, 16
    else:
        data, fmt, bits = x.astype("<f4"), 3, 32
    raw = data.tobytes()
    block = ch * bits // 8
    hdr = b"RIFF" + struct.pack("<I", 4 + 26 + 12 + 8 + len(raw)) + b"WAVE"
    hdr += b"fmt " + struct.pack("<IHHIIHHH", 18, fmt, ch, rate, rate * block, block, bits, 0)
    hdr += b"fact" + struct.pack("<II", 4, frames)
    hdr += b"data" + struct.pack("<I", len(raw))
    with open(path, "wb") as f:
        f.write(hdr)
        f.write(raw)


# ---- the channel ----------------------------------------------------------------

def analytic(x):
    """The analytic signal of a real one (FFT; positive frequencies only)."""
    n = len(x)
    X = np.fft.fft(x)
    h = np.zeros(n)
    h[0] = 1
    if n % 2 == 0:
        h[n // 2] = 1
        h[1:n // 2] = 2
    else:
        h[1:(n + 1) // 2] = 2
    return np.fft.ifft(X * h)


def fading_process(rng, n, spread_hz):
    """Complex Gaussian gain with a Gaussian Doppler spectrum, mean power 0.5."""
    sigma = spread_hz / 2.0
    f = np.fft.fftfreq(n, 1.0 / RATE)
    H = np.exp(-f * f / (2 * sigma * sigma)) if sigma > 0 else (f == 0).astype(float)
    W = (rng.standard_normal(n) + 1j * rng.standard_normal(n)) / math.sqrt(2)
    g = np.fft.ifft(W * H)
    return g * math.sqrt(0.5 * n * n / np.sum(H * H))


def delay(z, samples):
    """z delayed by a (fractional) number of samples, circularly (FFT)."""
    n = len(z)
    f = np.fft.fftfreq(n)
    return np.fft.ifft(np.fft.fft(z) * np.exp(-2j * math.pi * f * samples))


def to_iq(z8, rate, dial):
    """An analytic signal at 8 kHz, audio frequency a, to a complex stream at
    rate Hz with the signal at RF offset dial + a (FFT resampling)."""
    n = len(z8)
    k = rate // RATE
    Z = np.fft.fft(z8)
    up = np.zeros(n * k, dtype=complex)
    half = n // 2
    up[:half] = Z[:half]            # an analytic signal has nothing below 0 Hz
    z = np.fft.ifft(up) * k
    t = np.arange(n * k) / rate
    return z * np.exp(2j * math.pi * dial * t)


def good_size(n):
    """The smallest 2^a 3^b 5^c at least n: a length the FFT is quick at."""
    best = 1 << max(0, (n - 1).bit_length())
    p5 = 1
    while p5 < best:
        p35 = p5
        while p35 < best:
            m = p35
            while m < n:
                m *= 2
            best = min(best, m)
            p35 *= 3
        p5 *= 5
    return best


class Signals:
    """The clean transmissions, made once per mode, carrier and text."""

    def __init__(self, decoder, workdir, extra=()):
        self.decoder, self.workdir, self.extra = decoder, workdir, list(extra)
        self.cache, self.lock = {}, threading.Lock()
        self.key_locks = {}

    def get(self, mode, carrier, text):
        key = (mode, carrier, text)
        with self.lock:
            kl = self.key_locks.setdefault(key, threading.Lock())
        with kl:    # one thread makes it; the others wait for it
            if key in self.cache:
                return self.cache[key]
            fd, path = tempfile.mkstemp(suffix=".wav", dir=self.workdir)
            os.close(fd)
            try:
                r = subprocess.run([self.decoder, "tx", mode, str(carrier), path, text, "-maxtx", "1800"] + self.extra,
                                   capture_output=True, timeout=600)
                if r.returncode != 0:
                    raise RuntimeError("%s tx: %s" % (mode, r.stderr.decode("latin-1").strip()[-300:]))
                x = read_wav(path)
            finally:
                os.unlink(path)
            self.cache[key] = x
            return x


class Channel:
    """The recordings: the signal and any interference (made once per mode
    unless it fades), then each trial's noise and clicks."""

    def __init__(self, args, signals):
        self.a, self.signals = args, signals
        self.cache, self.lock = {}, threading.Lock()
        self.key_locks = {}

    def clean(self, mode, trial, noise_only):
        """(the signal and interference as the decoder's input before noise,
        the signal's power there, the signal's own power at 8 kHz real)"""
        a = self.a
        key = (mode, noise_only, trial if a.fading and not noise_only else None)
        with self.lock:
            kl = self.key_locks.setdefault(key, threading.Lock())
        with kl:
            if key in self.cache:
                return self.cache[key]
            sig = self.signals.get(mode, int(a.carrier_hz + a.offset), TEXT)
            lead, trail = int(LEAD_S * RATE), int(TRAIL_S * RATE)
            n = good_size(lead + len(sig) + trail)
            ps = float(np.mean(sig * sig))
            audio = np.zeros(n, dtype=complex)
            if not noise_only:
                z = analytic(np.concatenate([sig, np.zeros(good_size(len(sig)) - len(sig))]))
                t = np.arange(len(z)) / RATE
                if a.drift:
                    z = z * np.exp(1j * math.pi * (a.drift / 60.0) * t * t)
                if a.fading:
                    rng = np.random.default_rng([a.seed, mode_seed(mode), trial, 2])
                    dly, spread = FADING[a.fading]
                    z = (fading_process(rng, len(z), spread) * z
                         + fading_process(rng, len(z), spread) * delay(z, dly * 1e-3 * RATE))
                m = min(len(z), n - lead)
                audio[lead:lead + m] = z[:m]
                if a.carrier:
                    off, db = a.carrier
                    t = np.arange(n) / RATE
                    audio += math.sqrt(2 * ps * 10 ** (db / 10)) * np.exp(2j * math.pi * (a.carrier_hz + a.offset + off) * t)
                if a.qrm:
                    off, db = a.qrm
                    qrm = self.signals.get(mode, int(a.carrier_hz + a.offset + off), QRM_TEXT)
                    q = analytic(np.concatenate([qrm, np.zeros(good_size(len(qrm)) - len(qrm))]))
                    q *= math.sqrt(10 ** (db / 10) * ps / float(np.mean(qrm * qrm)))
                    m = min(len(q), n - lead)
                    audio[lead:lead + m] += q[:m]
            if a.iq:
                x, px = to_iq(audio, a.iq, a.iq_dial), 2 * ps
                if a.iq_tone and not noise_only:
                    hz, db, ms = a.iq_tone
                    t = np.arange(len(x)) / a.iq
                    tone = math.sqrt(px * 10 ** (db / 10)) * np.exp(2j * math.pi * hz * t)
                    if ms > 0:
                        tone *= (np.floor(t * 1000.0 / ms) % 2 == 0)
                    x = x + tone
            else:
                x, px = audio.real.copy(), ps
            if a.fading and not noise_only:
                return x, px, n     # each trial fades its own way: not kept
            self.cache[key] = (x, px, n)
            return self.cache[key]

    def build(self, mode, trial, snr, noise_only=False):
        """The noisy recording for one trial: (samples, rate, seconds of it fed)."""
        a = self.a
        x, px, n = self.clean(mode, trial, noise_only)
        rng = np.random.default_rng([a.seed, mode_seed(mode), trial, 1 if noise_only else 0])
        rate = a.iq or RATE
        if a.iq:
            # complex white noise: power density sigma^2 / rate
            var = px * rate / (NOISE_BW * 10 ** (snr / 10)) if snr is not None else 0.0
            noise = rng.standard_normal((len(x), 2)) @ np.array([1, 1j]) * math.sqrt(var / 2)
        else:
            # real white noise over 0 to 4000 Hz
            var = px * (RATE / 2) / (NOISE_BW * 10 ** (snr / 10)) if snr is not None else 0.0
            noise = rng.standard_normal(len(x)) * math.sqrt(var)
        x = x + noise
        if a.impulses:
            per_s, db = a.impulses
            amp = math.sqrt(px * 10 ** (db / 10))
            width = max(1, int(round(a.impulse_us * 1e-6 * rate)))
            for p in rng.integers(0, len(x) - width, rng.poisson(per_s * len(x) / rate)):
                burst = rng.standard_normal(width) * amp
                if a.iq:
                    burst = (burst + 1j * rng.standard_normal(width) * amp) / math.sqrt(2)
                x[p:p + width] += burst
        rms = math.sqrt(float(np.mean(np.abs(x) ** 2)))
        if rms > 0:
            x = x * (10 ** (a.level / 20) / rms)
        if a.iq:
            x = np.stack([x.real, x.imag], axis=1)
        return x, rate


# ---- decoding and scoring -------------------------------------------------------

def run_decoder(args, mode, path):
    cmd = [args.decoder, "rx", mode, str(args.carrier_hz), path, "-times"]
    if mode in check.HELL:
        cmd.append("-ocr")
    if args.iq:
        cmd += ["-iq", str(args.iq_dial), "-iqshift", str(args.iq_shift)]
        if args.iq_nb is not None:
            cmd += ["-iqnb", str(args.iq_nb)]
    if args.browser:
        cmd.append("-scanclear")
    cmd += args.extra
    r = subprocess.run(cmd, capture_output=True, timeout=900)
    if r.returncode != 0:
        raise RuntimeError("%s rx exit status %d: %s" % (mode, r.returncode, r.stderr.decode("latin-1").strip()[-300:]))
    times = []
    for line in r.stderr.decode("latin-1").splitlines():
        if line.startswith("time "):
            _, s, k = line.split()
            times.append((float(s), int(k)))
    if args.browser:
        rows = []
        for line in r.stderr.decode("latin-1").splitlines():
            if line.startswith("scan "):
                hz, _, text = line[5:].partition(" Hz: ")
                rows.append((int(hz), text))
        return rows, None
    return r.stdout.decode("latin-1"), times


def score_browser(mode, rows, signal_hz, within=30):
    """The signal browser: the row near the signal that copies most; the rest is false."""
    ref = TEXT.upper() if mode in UPPER else TEXT
    best, total = 0, 0
    for hz, text in rows:
        t = text.upper() if mode in UPPER else text
        total += len(t)
        if abs(hz - signal_hz) <= within:
            blocks = difflib.SequenceMatcher(None, t, ref, autojunk=False).get_matching_blocks()
            best = max(best, sum(b.size for b in blocks))
    return {"copy": best / len(ref), "false": max(0, total - best), "ttf": None}


def score(mode, out, times):
    """copy (share of the text right), false characters, seconds to first copy."""
    raw = out.rstrip("\n")
    ref = TEXT.upper() if mode in UPPER else TEXT
    cmp = raw.upper() if mode in UPPER else raw
    if mode == "RTTY":    # RTTY wraps lines: a space comes out as a line end
        flat = cmp.replace("\r", "").replace("\n", " ").strip()
    else:
        flat = cmp
    blocks = difflib.SequenceMatcher(None, flat, ref, autojunk=False).get_matching_blocks()
    good = sum(b.size for b in blocks)
    ttf = None
    if times:
        runs = [b for b in difflib.SequenceMatcher(None, cmp, ref, autojunk=False).get_matching_blocks()
                if b.size >= MIN_RUN]
        if runs:
            end = min(b.a for b in runs) + MIN_RUN   # characters of text the run needs
            for s, k in times:
                if k >= end:
                    ttf = round(s - LEAD_S, 3)
                    break
    return {"copy": good / len(ref), "false": max(0, len(flat) - good), "ttf": ttf}


class Runner:
    def __init__(self, args, signals, pool):
        self.a, self.signals, self.pool = args, signals, pool
        self.channel = Channel(args, signals)
        self.runs = 0
        self.lock = threading.Lock()

    def one(self, mode, trial, snr, noise_only=False):
        a = self.a
        x, rate = self.channel.build(mode, trial, snr, noise_only)
        fd, path = tempfile.mkstemp(suffix=".wav", dir=a.workdir)
        os.close(fd)
        try:
            write_wav(path, x, rate, a.int16)
            out, times = run_decoder(a, mode, path)
        finally:
            os.unlink(path)
        with self.lock:
            self.runs += 1
        if a.browser:   # (a drifting signal's row is where the signal got to)
            r = score_browser(mode, out, a.carrier_hz + a.offset, 30 + abs(a.drift) * len(x) / rate / 60)
        else:
            r = score(mode, out, times)
        r["seconds"] = len(x) / rate
        return r

    def batch(self, mode, jobs):
        """jobs: (trial, snr, noise_only) -> results in the same order"""
        futs = [self.pool.submit(self.one, mode, t, s, q) for t, s, q in jobs]
        return [f.result() for f in futs]


def threshold(snrs, copies, p):
    """The S/N at which the mean copy curve falls below p, scanning down from
    the top (linear between points). None: never reaches p. -inf: still at p
    at the lowest S/N tried."""
    if copies[-1] < p:
        return None
    for i in range(len(snrs) - 1, 0, -1):
        if copies[i - 1] < p:
            c0, c1 = copies[i - 1], copies[i]
            return snrs[i - 1] + (p - c0) / (c1 - c0) * (snrs[i] - snrs[i - 1])
    return -math.inf


def sweep_mode(runner, mode, trials):
    a = runner.a
    cache = {}

    def run(snr, ntr):
        need = [t for t in range(ntr) if (snr, t) not in cache]
        for t, r in zip(need, runner.batch(mode, [(t, snr, False) for t in need])):
            cache[(snr, t)] = r
        return float(np.mean([cache[(snr, t)]["copy"] for t in range(ntr)]))

    # coarse: 5 dB steps down from +30 until two points in a row copy nothing
    coarse, low = {}, 0
    for snr in COARSE:
        coarse[snr] = run(snr, COARSE_TRIALS)
        low = low + 1 if coarse[snr] < 0.02 else 0
        if low >= 2:
            break
    pts = sorted(coarse)
    hi = next((s for s in pts if coarse[s] >= 0.95), pts[-1])
    lo = max([s for s in pts if coarse[s] < 0.10 and s < hi], default=pts[0])
    hi = min(COARSE[0], hi + 2)
    fine = list(range(lo, hi + 1))
    for snr in fine:
        run(snr, trials)
    copies = np.array([[cache[(s, t)]["copy"] for t in range(trials)] for s in fine])   # [snr][trial]
    mean = copies.mean(axis=1)
    res = {"trials": trials, "snr": fine, "copy": [round(float(c), 4) for c in mean],
           "false": [round(float(np.mean([cache[(s, t)]["false"] for t in range(trials)])), 2) for s in fine]}
    brng = np.random.default_rng([a.seed, mode_seed(mode), 99])
    for p, key in ((0.5, "s50"), (0.9, "s90")):
        v = threshold(fine, mean, p)
        res[key] = None if v is None else (round(v, 2) if v != -math.inf else "<%d" % fine[0])
        boots = []
        for _ in range(BOOT):
            pick = brng.integers(0, trials, trials)
            b = threshold(fine, copies[:, pick].mean(axis=1), p)
            if b is not None and b != -math.inf:
                boots.append(b)
        res[key + "_sd"] = round(float(np.std(boots)), 2) if len(boots) > BOOT // 2 else None
    # time to the first copy at the first S/N at or above the 90 % point
    s90 = res["s90"]
    if isinstance(s90, float):
        at = next((s for s in fine if s >= s90), fine[-1])
        tt = [cache[(at, t)]["ttf"] for t in range(trials)]
        tt = [x for x in tt if x is not None]
        res["ttf90"] = round(float(np.median(tt)), 2) if tt else None
        res["ttf90_at"] = at
    else:
        res["ttf90"] = None
    # no noise; then noise alone, for false text
    nclean = min(trials, 4)
    clean = runner.batch(mode, [(t, None, False) for t in range(nclean)])
    res["clean"] = round(float(np.mean([r["copy"] for r in clean])), 4)
    tt = [r["ttf"] for r in clean if r["ttf"] is not None]
    res["ttf_clean"] = round(float(np.median(tt)), 2) if tt else None
    noise = runner.batch(mode, [(t, 0.0, True) for t in range(min(trials, 8))])
    res["false_per_min"] = round(float(np.mean([60.0 * r["false"] / r["seconds"] for r in noise])), 1)
    return res


# ---- reports --------------------------------------------------------------------

def fmt_snr(v, sd):
    if v is None:
        return "-", ""
    if isinstance(v, str):
        return v, ""
    return "%.1f" % v, "" if sd is None else "%.1f" % sd


def table(doc):
    lines = ["| Mode | S/N 50 % | ± | S/N 90 % | ± | Clean | False/min | First char (s) at 90 % | No noise |",
             "|---|---:|---:|---:|---:|---:|---:|---:|---:|"]
    for mode, r in doc["modes"].items():
        if "error" in r:
            lines.append("| %s | error: %s |||||||| " % (mode, r["error"][:80]))
            continue
        s50, d50 = fmt_snr(r["s50"], r["s50_sd"])
        s90, d90 = fmt_snr(r["s90"], r["s90_sd"])
        lines.append("| %s | %s | %s | %s | %s | %.0f %% | %.1f | %s | %s |" % (
            mode, s50, d50, s90, d90, 100 * r["clean"], r["false_per_min"],
            "-" if r.get("ttf90") is None else "%.1f" % r["ttf90"],
            "-" if r.get("ttf_clean") is None else "%.1f" % r["ttf_clean"]))
    return "\n".join(lines) + "\n"


def compare(old, new):
    """Lines describing the change, and the modes that moved beyond the spread."""
    out, moved = [], []
    out.append("%-12s %9s %9s %7s   %9s %9s %7s" % ("mode", "old 50%", "new 50%", "change", "old 90%", "new 90%", "change"))
    for mode, n in new["modes"].items():
        o = old["modes"].get(mode)
        if o is None or "error" in n or "error" in o:
            continue
        cells, bad = [], False
        for key in ("s50", "s90"):
            ov, nv = o.get(key), n.get(key)
            if isinstance(ov, float) and isinstance(nv, float):
                d = nv - ov
                spread = math.hypot(o.get(key + "_sd") or 0, n.get(key + "_sd") or 0)
                flag = abs(d) > max(0.5, 2 * spread)
                bad |= flag
                cells.append("%9.1f %9.1f %+6.1f%s" % (ov, nv, d, "*" if flag else " "))
            else:
                same = ov == nv
                bad |= not same
                cells.append("%9s %9s %7s" % (ov, nv, "" if same else "*"))
        if bad:
            moved.append(mode)
        out.append("%-12s %s   %s" % (mode, cells[0], cells[1]))
    return out, moved


def git_rev(path):
    try:
        rev = subprocess.run(["git", "-C", path, "rev-parse", "--short", "HEAD"], capture_output=True, text=True).stdout.strip()
        dirty = subprocess.run(["git", "-C", path, "status", "--porcelain", "--untracked-files=no"],
                               capture_output=True, text=True).stdout.strip()
        return rev + ("+changes" if dirty else "")
    except OSError:
        return "?"


def tone_arg(s):
    try:
        v = [float(p) for p in s.split(":")]
        if len(v) == 2:
            v.append(0.0)
        if len(v) != 3:
            raise ValueError
        return tuple(v)
    except ValueError:
        raise argparse.ArgumentTypeError("--iq-tone: HZ:DB or HZ:DB:MS")


def pair(s, what):
    try:
        a, b = s.split(":")
        return float(a), float(b)
    except ValueError:
        raise argparse.ArgumentTypeError("%s: need two numbers as A:B" % what)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--decoder", required=True)
    ap.add_argument("--modes", help="comma-separated (default: every mode with text)")
    ap.add_argument("--trials", type=int, default=16, help="trials at each S/N of the fine sweep (default 16)")
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 2) - 1))
    ap.add_argument("--carrier-hz", type=float, default=1500.0)
    ap.add_argument("--offset", type=float, default=0.0)
    ap.add_argument("--drift", type=float, default=0.0)
    ap.add_argument("--fading", choices=sorted(FADING))
    ap.add_argument("--carrier", type=lambda s: pair(s, "--carrier"))
    ap.add_argument("--qrm", type=lambda s: pair(s, "--qrm"))
    ap.add_argument("--impulses", type=lambda s: pair(s, "--impulses"))
    ap.add_argument("--impulse-us", type=float, default=500.0, help="each click's length (default 500)")
    ap.add_argument("--level", type=float, default=-20.0)
    ap.add_argument("--int16", action="store_true")
    ap.add_argument("--iq", type=int, default=0, help="IQ rate, a multiple of 16000 from 48000")
    ap.add_argument("--iq-dial", type=float, default=-2000.0, help="the channel's dial, Hz from the stream's centre")
    ap.add_argument("--iq-shift", type=float, default=0.0, help="the window's centre, Hz from the stream's centre")
    ap.add_argument("--iq-tone", type=tone_arg, help="HZ:DB[:MS] a carrier in the stream, keyed every MS ms")
    ap.add_argument("--iq-nb", type=float, help="the engine's noise blanker at DB (modem_decode -iqnb)")
    ap.add_argument("--browser", action="store_true", help="score the signal browser's rows, not the decoder's text")
    ap.add_argument("--args", default="", help="extra modem_decode rx options, e.g. '-sql 30'")
    ap.add_argument("--tx-args", default="", help="extra modem_decode tx options, e.g. '-set DOMINOEX_FEC=1'")
    ap.add_argument("--workdir", help="for the temporary recordings (default: the system's)")
    ap.add_argument("--out", help="write the results as JSON")
    ap.add_argument("--table", help="write the results as a Markdown table")
    ap.add_argument("--compare", help="an earlier --out file: show the change, fail past the spread")
    a = ap.parse_args()
    a.extra = a.args.split()
    if a.iq and (a.iq % 16000 or a.iq < 48000):
        ap.error("--iq: a multiple of 16000 from 48000")
    if (a.iq_tone or a.iq_nb is not None) and not a.iq:
        ap.error("--iq-tone and --iq-nb need --iq")
    if a.int16 and a.level > -3:
        ap.error("--int16 with --level above -3 dBFS clips")
    a.workdir = tempfile.mkdtemp(prefix="sweep-", dir=a.workdir)

    names = subprocess.run([a.decoder, "modes"], capture_output=True, text=True, check=True).stdout.split()
    modes = a.modes.split(",") if a.modes else [m for m in names if m not in NOT_SWEPT]
    for m in modes:
        if m not in names:
            ap.error("unknown mode %s" % m)

    channel = {k: getattr(a, k) for k in ("carrier_hz", "offset", "drift", "fading", "carrier", "qrm",
                                          "impulses", "level", "int16", "iq", "iq_dial", "iq_shift", "args")}
    if a.browser:
        channel["browser"] = True
    if a.impulses and a.impulse_us != 500.0:
        channel["impulse_us"] = a.impulse_us
    for k in ("iq_tone", "iq_nb"):
        if getattr(a, k) is not None:
            channel[k] = getattr(a, k)
    doc = {"about": "tests/sweep.py results: S/N in dB, noise in 2500 Hz (see tests/sweep/README.md)",
           "commit": git_rev(os.path.dirname(os.path.abspath(__file__))),
           "date": datetime.date.today().isoformat(),
           "machine": "%s %s" % (platform.system(), platform.machine()),
           "seed": a.seed, "trials": a.trials, "channel": channel, "text": TEXT, "modes": {}}
    start = datetime.datetime.now()
    signals = Signals(a.decoder, a.workdir, a.tx_args.split())
    with concurrent.futures.ThreadPoolExecutor(a.jobs) as pool:
        runner = Runner(a, signals, pool)
        # a few modes at a time: each waits on its own trials in the shared pool
        with concurrent.futures.ThreadPoolExecutor(min(len(modes), max(2, a.jobs // 2))) as outer:
            futs = {m: outer.submit(sweep_mode, runner, m, a.trials) for m in modes}
            for m in modes:
                try:
                    r = futs[m].result()
                except Exception as ex:   # one mode's failure is reported, not fatal
                    r = {"error": "%s: %s" % (type(ex).__name__, ex)}
                doc["modes"][m] = r
                if "error" in r:
                    print("%-12s ERROR %s" % (m, r["error"]), flush=True)
                else:
                    s50, d50 = fmt_snr(r["s50"], r["s50_sd"])
                    s90, d90 = fmt_snr(r["s90"], r["s90_sd"])
                    print("%-12s 50%% %6s ±%-4s 90%% %6s ±%-4s clean %3.0f%%  false %5.1f/min" % (
                        m, s50, d50, s90, d90, 100 * r["clean"], r["false_per_min"]), flush=True)
    os.rmdir(a.workdir)
    doc["runs"] = runner.runs
    doc["minutes"] = round((datetime.datetime.now() - start).total_seconds() / 60, 1)
    print("%d decodes in %.1f minutes" % (runner.runs, doc["minutes"]))
    if a.out:
        with open(a.out, "w", encoding="utf-8", newline="\n") as f:
            json.dump(doc, f, indent=1)
            f.write("\n")
    if a.table:
        with open(a.table, "w", encoding="utf-8", newline="\n") as f:
            f.write(table(doc))
    status = 1 if any("error" in r for r in doc["modes"].values()) else 0
    if a.compare:
        with open(a.compare, encoding="utf-8") as f:
            old = json.load(f)
        if old.get("channel") != channel:
            print("note: %s was measured with another channel: %s" % (a.compare, old.get("channel")))
        lines, moved = compare(old, doc)
        print("\n".join(lines))
        if moved:
            print("\n%d mode(s) moved beyond the spread (*): %s" % (len(moved), ", ".join(moved)))
            status = 1
        else:
            print("\nno mode moved beyond the spread")
    return status


if __name__ == "__main__":
    sys.exit(main())
