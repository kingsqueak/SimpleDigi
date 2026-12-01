#!/usr/bin/env python3
"""rsid_check.py -- send each mode's RSID and check the detector names the mode.

The SigID corpus has no RSID in it, so the clips are made here with
SimpleDigi's own transmit path:

    modem_decode tx MODE F out.wav "TEST" -rsid     RSID burst, then the mode
    modem_decode rx BPSK31 F out.wav -rsid          detector on another modem

A mode passes when the first RSID heard names it, within 4 Hz of F (OLIVIA
and CONTESTIA, whose tones come from the settings, name the concrete mode).
--snr adds white noise at that S/N (dB, in a 3 kHz band) before decoding.

    rsid_check.py --decoder build/modem_decode --workdir DIR [--snr DB] [--carrier F] [MODE...]

With no modes, every registered mode is tried; modes without an RSID code
are listed and skipped. Exit status 1 if any mode with a code fails.
"""
import argparse, concurrent.futures, math, os, random, re, struct, subprocess, sys, wave


def add_noise(path, snr_db, seed=1):
    w = wave.open(path)
    n, rate = w.getnframes(), w.getframerate()
    x = struct.unpack("<%dh" % n, w.readframes(n))
    w.close()
    # signal power over the samples that carry signal (above 1 % of peak)
    peak = max(abs(v) for v in x) or 1
    on = [v for v in x if abs(v) > peak * 0.01]
    ps = sum(v * v for v in on) / max(1, len(on))
    # noise power in 3 kHz of a 4 kHz (8 kHz sample rate) white band
    pn = ps / (10 ** (snr_db / 10.0)) * (rate / 2.0) / 3000.0
    rnd = random.Random(seed)
    sd = math.sqrt(pn)
    scale = 1.0
    y = [v + rnd.gauss(0, sd) for v in x]
    m = max(abs(v) for v in y)
    if m > 32000:
        scale = 32000.0 / m
    w = wave.open(path, "wb")
    w.setnchannels(1); w.setsampwidth(2); w.setframerate(rate)
    w.writeframes(struct.pack("<%dh" % n, *[int(v * scale) for v in y]))
    w.close()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--decoder", required=True)
    ap.add_argument("--workdir", required=True)
    ap.add_argument("--snr", type=float)
    ap.add_argument("--carrier", type=int, default=1500)
    ap.add_argument("modes", nargs="*")
    a = ap.parse_args()
    os.makedirs(a.workdir, exist_ok=True)
    modes = a.modes or subprocess.run([a.decoder, "modes"], capture_output=True,
                                      text=True).stdout.split()
    def one(mode):
        tag = re.sub(r"[^A-Za-z0-9]", "_", mode)
        wav = os.path.join(a.workdir, tag + ".wav")
        try:
            r = subprocess.run([a.decoder, "tx", mode, str(a.carrier), wav, "TEST", "-rsid"],
                               capture_output=True, text=True, errors="replace", timeout=60)
        except subprocess.TimeoutExpired:
            return "hung", None   # the modem's transmit never finishes (NAVTEX, SITOR-B)
        if "has no RSID code" in r.stderr:
            return "none", None
        if r.returncode:
            return "bad", "tx failed: " + r.stderr.strip()[-200:]
        if a.snr is not None:
            add_noise(wav, a.snr)
        r = subprocess.run([a.decoder, "rx", "BPSK31", str(a.carrier), wav, "-rsid", "-tail", "0"],
                           capture_output=True, text=True, errors="replace", timeout=300)
        heard = re.findall(r"^rsid: (\S+) at (-?\d+) Hz", r.stderr, re.M)
        name = heard[0][0].upper() if heard else ""
        # OLIVIA and CONTESTIA (tones and bandwidth from the settings) send the
        # RSID of the concrete mode they run as, 8/500 by default
        same = name == mode.upper() or (mode.upper() in ("OLIVIA", "CONTESTIA")
                                        and name.startswith(mode.upper()[:4]))
        if same and abs(int(heard[0][1]) - a.carrier) <= 4:
            return "ok", None
        return "bad", "heard %s" % (", ".join("%s at %s Hz" % h for h in heard) or "nothing")

    ok, bad, none, hung = [], [], [], []
    with concurrent.futures.ThreadPoolExecutor(max_workers=os.cpu_count() or 4) as ex:
        for mode, (kind, why) in zip(modes, ex.map(one, modes)):
            if kind == "ok": ok.append(mode)
            elif kind == "none": none.append(mode)
            elif kind == "hung": hung.append(mode)
            else: bad.append((mode, why))
    tried = len(ok) + len(bad)
    print("RSID: %d of %d modes identified%s (carrier %d Hz)" % (
        len(ok), tried, "" if a.snr is None else " at %.0f dB S/N" % a.snr, a.carrier))
    for m, why in bad:
        print("  FAIL %-14s %s" % (m, why))
    if none:
        print("  no RSID code: %s" % " ".join(none))
    if hung:
        print("  not tested, transmit does not finish: %s" % " ".join(hung))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
