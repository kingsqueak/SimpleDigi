// Modes the psk modem runs, added to the mode registry (modems/base/registry.h).
// Names and log names from fldigi's mode_info table (globals.cxx); bandwidth
// is what the modem reports (get_bandwidth() after init()) at its default settings.
#include "registry.h"
#include "psk.h"

// psk is modernised (docs/MODERNISING.md): it is made with its context, and
// a host may run several at once.
static simpledigi::Modem *make(trx_mode m, const simpledigi::ModemContext &c) { return new psk(m, c); }

static const simpledigi::mode_entry modes[] = {
//	mode, name, long name, log name, ADIF mode, ADIF submode, video id, bandwidth Hz, 0 (no old factory), trailing silence s, factory
	{ MODE_PSK31,       "BPSK31",         "BPSK-31",     "PSK31",          "PSK",     "PSK31",          "P31",           31, 0, 0, make },
	{ MODE_PSK63,       "BPSK63",         "BPSK-63",     "PSK63",          "PSK",     "PSK63",          "P63",           62, 0, 0, make },
	{ MODE_PSK63F,      "BPSK63F",        "BPSK-63F",    "PSK63F",         "PSK",     "PSK63F",         "P63F",          62, 0, 0, make },
	{ MODE_PSK125,      "BPSK125",        "BPSK-125",    "PSK125",         "PSK",     "PSK125",         "P125",         125, 0, 0, make },
	{ MODE_PSK250,      "BPSK250",        "BPSK-250",    "PSK250",         "PSK",     "PSK250",         "P250",         250, 0, 0, make },
	{ MODE_PSK500,      "BPSK500",        "BPSK-500",    "PSK500",         "PSK",     "PSK500",         "P500",         500, 0, 0, make },
	{ MODE_PSK1000,     "BPSK1000",       "BPSK-1000",   "PSK1000",        "PSK",     "PSK1000",        "P1000",       1000, 0, 0, make },
	{ MODE_12X_PSK125,  "PSK125C12",      "12xPSK125",   "PSK125C12",      "PSK",     "",               "P125C12",     2050, 0, 0, make },
	{ MODE_6X_PSK250,   "PSK250C6",       "6xPSK250",    "PSK250C6",       "PSK",     "",               "P2506",       2000, 0, 0, make },
	{ MODE_2X_PSK500,   "PSK500C2",       "2xPSK500",    "PSK500C2",       "PSK",     "",               "2xP500",      1200, 0, 0, make },
	{ MODE_4X_PSK500,   "PSK500C4",       "4xPSK500",    "PSK500C4",       "PSK",     "",               "4xP500",      2600, 0, 0, make },
	{ MODE_2X_PSK800,   "PSK800C2",       "2xPSK800",    "PSK800C2",       "PSK",     "",               "P800RC2",     1920, 0, 0, make },
	{ MODE_2X_PSK1000,  "PSK1000C2",      "2xPSK1000",   "PSK1000C2",      "PSK",     "",               "P1KC2",       2400, 0, 0, make },
	{ MODE_QPSK31,      "QPSK31",         "QPSK-31",     "QPSK31",         "PSK",     "QPSK31",         "Q31",           31, 0, 0, make },
	{ MODE_QPSK63,      "QPSK63",         "QPSK-63",     "QPSK63",         "PSK",     "QPSK63",         "Q63",           62, 0, 0, make },
	{ MODE_QPSK125,     "QPSK125",        "QPSK-125",    "QPSK125",        "PSK",     "QPSK125",        "Q125",         125, 0, 0, make },
	{ MODE_QPSK250,     "QPSK250",        "QPSK-250",    "QPSK250",        "PSK",     "QPSK250",        "Q250",         250, 0, 0, make },
	{ MODE_QPSK500,     "QPSK500",        "QPSK-500",    "QPSK500",        "PSK",     "QPSK500",        "Q500",         500, 0, 0, make },
	{ MODE_8PSK125,     "8PSK125",        "8PSK-125",    "8PSK125",        "PSK",     "",               "8PSK125",      125, 0, 0, make },
	{ MODE_8PSK125FL,   "8PSK125FL",      "8PSK-125FL",  "8PSK125FL",      "PSK",     "",               "8PSK125FL",      125, 0, 0, make },
	{ MODE_8PSK125F,    "8PSK125F",       "8PSK-125F",   "8PSK125F",       "PSK",     "",               "8PSK125F",      125, 0, 0, make },
	{ MODE_8PSK250,     "8PSK250",        "8PSK-250",    "8PSK250",        "PSK",     "",               "8PSK250",      250, 0, 0, make },
	{ MODE_8PSK250FL,   "8PSK250FL",      "8PSK-250FL",  "8PSK250F",       "PSK",     "",               "8PSK250FL",      250, 0, 0, make },
	{ MODE_8PSK250F,    "8PSK250F",       "8PSK-250F",   "8PSK250F",       "PSK",     "",               "8PSK250F",      250, 0, 0, make },
	{ MODE_8PSK500,     "8PSK500",        "8PSK-500",    "8PSK500",        "PSK",     "",               "8PSK500",      500, 0, 0, make },
	{ MODE_8PSK500F,    "8PSK500F",       "8PSK-500F",   "8PSK500F",       "PSK",     "",               "8PSK500F",      500, 0, 0, make },
	{ MODE_8PSK1000,    "8PSK1000",       "8PSK-1000",   "8PSK1000",       "PSK",     "",               "8PSK1000",     1000, 0, 0, make },
	{ MODE_8PSK1000F,   "8PSK1000F",      "8PSK-1000F",  "8PSK1000F",      "PSK",     "",               "8PSK1000F",     1000, 0, 0, make },
	{ MODE_8PSK1200F,   "8PSK1200F",      "8PSK-1200F",  "8PSK1200F",      "PSK",     "",               "8PSK1200F",     1230, 0, 0, make },
	{ MODE_PSK125R,     "PSK125R",        "PSK-125R",    "PSK125R",        "PSK",     "",               "P125R",        125, 0, 0, make },
	{ MODE_PSK250R,     "PSK250R",        "PSK-250R",    "PSK250R",        "PSK",     "",               "P250R",        250, 0, 0, make },
	{ MODE_PSK500R,     "PSK500R",        "PSK-500R",    "PSK500R",        "PSK",     "",               "P500R",        500, 0, 0, make },
	{ MODE_PSK1000R,    "PSK1000R",       "PSK-1000R",   "PSK1000R",       "PSK",     "",               "PSK1000R",     1000, 0, 0, make },
	{ MODE_4X_PSK63R,   "PSK63RC4",       "4xPSK63R",    "PSK63RC4",       "PSK",     "",               "P63R4",      322.4, 0, 0, make },
	{ MODE_5X_PSK63R,   "PSK63RC5",       "5xPSK63R",    "PSK63RC5",       "PSK",     "",               "P63R5",      409.2, 0, 0, make },
	{ MODE_10X_PSK63R,  "PSK63RC10",      "10xPSK63R",   "PSK63RC10",      "PSK",     "",               "P63R10",     843.2, 0, 0, make },
	{ MODE_20X_PSK63R,  "PSK63RC20",      "20xPSK63R",   "PSK63RC20",      "PSK",     "",               "P63R20",    1711.2, 0, 0, make },
	{ MODE_32X_PSK63R,  "PSK63RC32",      "32xPSK63R",   "PSK63RC32",      "PSK",     "",               "P63R32",    2752.8, 0, 0, make },
	{ MODE_4X_PSK125R,  "PSK125RC4",      "4xPSK125R",   "PSK125RC4",      "PSK",     "",               "P125R4",       650, 0, 0, make },
	{ MODE_5X_PSK125R,  "PSK125RC5",      "5xPSK125R",   "PSK125RC5",      "PSK",     "",               "P125R5",       825, 0, 0, make },
	{ MODE_10X_PSK125R, "PSK125RC10",     "10xPSK125R",  "PSK125RC10",     "PSK",     "",               "P125R10",     1700, 0, 0, make },
	{ MODE_12X_PSK125R, "PSK125RC12",     "12xPSK125R",  "PSK125RC12",     "PSK",     "",               "P125R12",     2050, 0, 0, make },
	{ MODE_16X_PSK125R, "PSK125RC16",     "16xPSK125R",  "PSK125RC16",     "PSK",     "",               "P125R16",     2750, 0, 0, make },
	{ MODE_2X_PSK250R,  "PSK250RC2",      "2xPSK250R",   "PSK250RC2",      "PSK",     "",               "P250R2",       600, 0, 0, make },
	{ MODE_3X_PSK250R,  "PSK250RC3",      "3xPSK250R",   "PSK250RC3",      "PSK",     "",               "P250R3",       950, 0, 0, make },
	{ MODE_5X_PSK250R,  "PSK250RC5",      "5xPSK250R",   "PSK250RC5",      "PSK",     "",               "P250R5",      1650, 0, 0, make },
	{ MODE_6X_PSK250R,  "PSK250RC6",      "6xPSK250R",   "PSK250RC6",      "PSK",     "",               "P250R6",      2000, 0, 0, make },
	{ MODE_7X_PSK250R,  "PSK250RC7",      "7xPSK250R",   "PSK250RC7",      "PSK",     "",               "P250R7",      2350, 0, 0, make },
	{ MODE_2X_PSK500R,  "PSK500RC2",      "2xPSK500R",   "PSK500RC2",      "PSK",     "",               "P500R2",      1200, 0, 0, make },
	{ MODE_3X_PSK500R,  "PSK500RC3",      "3xPSK500R",   "PSK500RC3",      "PSK",     "",               "P500R3",      1900, 0, 0, make },
	{ MODE_4X_PSK500R,  "PSK500RC4",      "4xPSK500R",   "PSK500RC4",      "PSK",     "",               "P500R4",      2600, 0, 0, make },
	{ MODE_2X_PSK800R,  "PSK800RC2",      "2xPSK800R",   "PSK800RC2",      "PSK",     "",               "P800RC2",     1920, 0, 0, make },
	{ MODE_2X_PSK1000R, "PSK1000RC2",     "2xPSK1000R",  "PSK1000RC2",     "PSK",     "",               "P1KRC2",      2400, 0, 0, make },
};
SIMPLEDIGI_REGISTER_MODES(modes);
