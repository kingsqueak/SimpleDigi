"""corpus_bands.py -- the occupied bandwidth of each corpus mode, in Hz.

Copied unchanged from TCIdigi's scripts/sigid/gen_corpus.py (lines 55-102),
which also drives TCIdigi over TCI to record the corpus and is not needed
here. score_class.py uses it to find the candidate covering the true signal.
"""


# fldigi's get_bandwidth() for each mode, in Hz, from SIGID-MODES.md. fldigi
# has no XML-RPC call for it. Used to keep each signal inside the 8 kHz
# band and, by check_corpus.py, to catch a clip of the wrong mode.
def _same(names, bw):
    return dict((n, bw) for n in names)


BANDWIDTH = {
    "CW": 150, "NAVTEX": 170, "SITORB": 170, "RTTY": 170, "FSQ": 290, "IFKP": 387,
    "MT63-500S": 500, "MT63-500L": 500, "MT63-1KS": 1000, "MT63-1KL": 1000,
    "MT63-2KS": 2000, "MT63-2KL": 2000,
    "DOMEXM": 36, "DOMEX4": 141, "DOMEX5": 194, "DOMEX8": 281, "DOMX11": 194,
    "DOMX16": 281, "DOMX22": 388, "DOMX44": 1550, "DOMX88": 1550,
    "THORM": 36, "THOR4": 141, "THOR5": 194, "THOR8": 281, "THOR11": 194,
    "THOR16": 281, "THOR22": 388, "THOR25": 450, "THOR32": 563, "THOR44": 775,
    "THOR56": 993, "THOR25x4": 1800, "THOR50x1": 900, "THOR50x2": 1800, "THOR100": 1800,
    "FELDHELL": 245, "SLOWHELL": 31, "HELLX5": 1225, "HELLX9": 2205,
    "FSKH245": 123, "FSKH105": 55, "HELL80": 300,
    "MFSK4": 121, "MFSK8": 242, "MFSK11": 162, "MFSK16": 234, "MFSK22": 323,
    "MFSK31": 219, "MFSK32": 469, "MFSK64": 938, "MFSK128": 1875,
    "MFSK64L": 938, "MFSK128L": 1875,
    "THROB1": 64, "THROB2": 64, "THROB4": 128, "THRBX1": 78, "THRBX2": 78, "THRBX4": 156,
    "SCAMPFSK": 133, "SCAMPOOK": 63, "SCFSKFST": 333, "SCFSKSLW": 69,
    "SCOOKSLW": 28, "SCFSKVSL": 35,
    "BPSK31": 31, "BPSK63": 63, "BPSK63F": 63, "BPSK125": 125, "BPSK250": 250,
    "BPSK500": 500, "BPSK1000": 1000,
    "QPSK31": 31, "QPSK63": 63, "QPSK125": 125, "QPSK250": 250, "QPSK500": 500,
    "PSK125R": 125, "PSK250R": 250, "PSK500R": 500, "PSK1000R": 1000,
    "PSK125C12": 2050, "PSK250C6": 2000, "PSK500C2": 1200, "PSK500C4": 2600,
    "PSK800C2": 1920, "PSK1000C2": 2400,
    "PSK63RC4": 325, "PSK63RC5": 413, "PSK63RC10": 850, "PSK63RC20": 1725,
    "PSK63RC32": 2775, "PSK125RC4": 650, "PSK125RC5": 825, "PSK125RC10": 1700,
    "PSK125RC12": 2050, "PSK125RC16": 2750, "PSK250RC2": 600, "PSK250RC3": 950,
    "PSK250RC5": 1650, "PSK250RC6": 2000, "PSK250RC7": 2350, "PSK500RC2": 1200,
    "PSK500RC3": 1900, "PSK500RC4": 2600, "PSK800RC2": 1920, "PSK1000RC2": 2400,
    "8PSK1200F": 1231, "OFDM500F": 438, "OFDM750F": 625, "OFDM3500": 3250,
}
BANDWIDTH.update(_same(("8PSK125", "8PSK125FL", "8PSK125F"), 125))
BANDWIDTH.update(_same(("8PSK250", "8PSK250FL", "8PSK250F"), 250))
BANDWIDTH.update(_same(("8PSK500", "8PSK500F"), 500))
BANDWIDTH.update(_same(("8PSK1000", "8PSK1000F"), 1000))
# Olivia and Contestia: (tones - 1) x nominal / tones.
for _t in (4, 8, 16, 32, 64):
    for _nom, _tag in ((125, "125"), (250, "250"), (500, "500"), (1000, "1K"), (2000, "2K")):
        _bw = round((_t - 1) * _nom / _t)
        BANDWIDTH["OLIVIA-%d/%s" % (_t, _tag)] = _bw
        BANDWIDTH["Cont-%d/%s" % (_t, _tag)] = _bw
