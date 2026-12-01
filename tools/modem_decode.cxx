// modem_decode -- fldigi's modems with no GUI toolkit.
//
//   modem_decode rx MODE CARRIER_HZ in.wav          decode a recording to stdout
//   modem_decode tx MODE CARRIER_HZ out.wav "text"  write a transmission
//   modem_decode rx MODE CARRIER_HZ -               decode raw 8 kHz s16le from stdin, live
//   modem_decode modes                              list the modes
//
// MODE is a name from the table below (the names the SigID corpus uses).
// Options after the mode args:
//   -tail S  after a recording ends, feed S seconds of silence (default 8 for MT63, 0 for the rest) so
//            modems with long interleavers (MT63 long, Olivia) print their last text
//   -v  show status and log lines    -nosql  squelch off    -noafc  AFC off
#include <config.h>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#include <vector>
#include <sndfile.h>
#include <samplerate.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

#include "psk.h"
#include "globals.h"
#include "mt63.h"
#include "dominoex.h"
#include "throb.h"
#include "navtex.h"
#include "scamp.h"
#include "rtty.h"
#include "trx.h"
#include "status.h"
#include "configuration.h"
#include "waterfall.h"
#include "threads.h"
#include "poc.h"

// One row per mode: corpus name, fldigi mode number, which modem class runs it.
enum family { F_PSK, F_MT63, F_DOMINOEX, F_THROB, F_NAVTEX, F_SCAMP, F_RTTY };
struct mode_row { const char *name; trx_mode mode; family fam; };
static const mode_row MODE_TABLE[] = {
	{ "BPSK31",  MODE_PSK31,   F_PSK },
	{ "BPSK63",  MODE_PSK63,   F_PSK },
	{ "QPSK31",  MODE_QPSK31,  F_PSK },
	{ "PSK125R", MODE_PSK125R, F_PSK },
	{ "MT63-500S",  MODE_MT63_500S,  F_MT63 },
	{ "MT63-500L",  MODE_MT63_500L,  F_MT63 },
	{ "MT63-1KS",   MODE_MT63_1000S, F_MT63 },
	{ "MT63-1KL",   MODE_MT63_1000L, F_MT63 },
	{ "MT63-2KS",   MODE_MT63_2000S, F_MT63 },
	{ "MT63-2KL",   MODE_MT63_2000L, F_MT63 },
	{ "DOMEXM", MODE_DOMINOEXMICRO, F_DOMINOEX },
	{ "DOMEX4", MODE_DOMINOEX4,  F_DOMINOEX },
	{ "DOMEX5", MODE_DOMINOEX5,  F_DOMINOEX },
	{ "DOMEX8", MODE_DOMINOEX8,  F_DOMINOEX },
	{ "DOMX11", MODE_DOMINOEX11, F_DOMINOEX },
	{ "DOMX16", MODE_DOMINOEX16, F_DOMINOEX },
	{ "DOMX22", MODE_DOMINOEX22, F_DOMINOEX },
	{ "DOMX44", MODE_DOMINOEX44, F_DOMINOEX },
	{ "DOMX88", MODE_DOMINOEX88, F_DOMINOEX },
	{ "THROB1", MODE_THROB1,  F_THROB },
	{ "THROB2", MODE_THROB2,  F_THROB },
	{ "THROB4", MODE_THROB4,  F_THROB },
	{ "THRBX1", MODE_THROBX1, F_THROB },
	{ "THRBX2", MODE_THROBX2, F_THROB },
	{ "THRBX4", MODE_THROBX4, F_THROB },
	{ "NAVTEX", MODE_NAVTEX, F_NAVTEX },
	{ "SITORB", MODE_SITORB, F_NAVTEX },
	{ "SCAMPFSK", MODE_SCAMPFSK, F_SCAMP },
	{ "SCAMPOOK", MODE_SCAMPOOK, F_SCAMP },
	{ "SCFSKFST", MODE_SCFSKFST, F_SCAMP },
	{ "SCFSKSLW", MODE_SCFSKSLW, F_SCAMP },
	{ "SCOOKSLW", MODE_SCOOKSLW, F_SCAMP },
	{ "SCFSKVSL", MODE_SCFSKVSL, F_SCAMP },
	{ "RTTY", MODE_RTTY, F_RTTY },
};

static const mode_row *find_mode(const char *s)
{
	for (const mode_row &r : MODE_TABLE) if (!strcmp(s, r.name)) return &r;
	fprintf(stderr, "unknown mode %s (modem_decode modes lists them)\n", s); exit(2);
}

// Same switch as fldigi's init_modem().
static modem *make_modem(const mode_row *r)
{
	switch (r->fam) {
	case F_PSK: return new psk(r->mode);
	case F_MT63: return new mt63(r->mode);
	case F_DOMINOEX: return new dominoex(r->mode);
	case F_THROB: return new throb(r->mode);
	case F_NAVTEX: return new navtex(r->mode);
	case F_SCAMP: return new scamp(r->mode);
	case F_RTTY: return new rtty(r->mode);
	}
	return 0;
}

// Recordings are 8 kHz. A modem that runs at another rate (DominoEX at 11025
// Hz, for one) gets the audio converted, as fldigi's sound card layer does.
static SRC_STATE *resampler = 0;
static double resample_ratio = 1.0;

static void feed(double *buf, int n)
{
	if (!resampler) {
		// same order as fldigi's receive loop: modem first, then the spectrum
		active_modem->rx_process(buf, n);
		wf->sig_data(buf, n);
		return;
	}
	static float in[512];
	static float out[4096];
	static double dbl[4096];
	for (int i = 0; i < n; i++) in[i] = buf[i];
	SRC_DATA d = {};
	d.data_in = in; d.input_frames = n;
	d.data_out = out; d.output_frames = 4096;
	d.src_ratio = resample_ratio;
	if (src_process(resampler, &d) != 0) { fprintf(stderr, "resampler error\n"); exit(1); }
	for (long i = 0; i < d.output_frames_gen; i++) dbl[i] = out[i];
	active_modem->rx_process(dbl, d.output_frames_gen);
	wf->sig_data(buf, n);
}

int main(int argc, char **argv)
{
#ifdef _WIN32
	// raw audio in and decoded text out must not have line ends translated
	_setmode(_fileno(stdin), _O_BINARY);
	_setmode(_fileno(stdout), _O_BINARY);
#endif
	if (argc == 2 && !strcmp(argv[1], "modes")) {
		for (const mode_row &r : MODE_TABLE) puts(r.name);
		return 0;
	}
	if (argc < 5) { fprintf(stderr, "usage: modem_decode rx|tx MODE CARRIER file [text] [-v] [-nosql] [-noafc]\n"); return 2; }
	bool tx = !strcmp(argv[1], "tx");
	const mode_row *row = find_mode(argv[2]);
	int carrier = atoi(argv[3]);
	const char *path = argv[4];

	progStatus.sqlonoff = true;  progStatus.sldrSquelchValue = 5.0;
	progStatus.afconoff = true;  progStatus.txlevel = -6.0;
	progStatus.VIEWER_psksquelch = 3.0;
	double tail = row->fam == F_MT63 ? 8.0 : 0.0;   // only the long interleavers need it
	for (int i = 5; i < argc; i++) {
		if (!strcmp(argv[i], "-tail") && i + 1 < argc) tail = atof(argv[++i]);
		else if (!strcmp(argv[i], "-v")) poc::verbose = true;
		else if (!strcmp(argv[i], "-nosql")) progStatus.sqlonoff = false;
		else if (!strcmp(argv[i], "-noafc")) progStatus.afconoff = false;
		else if (tx) poc::tx_text = argv[i];
	}

	// Run as "the UI thread": REQ() then calls hooks directly, no queue.
	CREATE_THREAD_ID();
	SET_THREAD_ID(FLMAIN_TID);

	wf = new waterfall;
	wf->Carrier(carrier);
	active_modem = make_modem(row);
	active_modem->init();
	active_modem->set_freq(carrier);
	int rate = active_modem->get_samplerate();
	if (!tx && rate != 8000) {
		int err = 0;
		resampler = src_new(progdefaults.sample_converter, 1, &err);
		if (!resampler) { fprintf(stderr, "cannot create resampler: %s\n", src_strerror(err)); return 1; }
		resample_ratio = rate / 8000.0;
	}

	if (tx) {
		trx_state = STATE_TX;
		active_modem->tx_init();
		while (active_modem->tx_process() >= 0) ;
		SF_INFO si = {}; si.samplerate = rate; si.channels = 1; si.format = SF_FORMAT_WAV | SF_FORMAT_PCM_16;
		SNDFILE *f = sf_open(path, SFM_WRITE, &si);
		if (!f) { fprintf(stderr, "cannot write %s\n", path); return 1; }
		sf_write_double(f, poc::tx_audio.data(), poc::tx_audio.size());
		sf_close(f);
		fprintf(stderr, "wrote %.1f s to %s\n", poc::tx_audio.size() / (double)rate, path);
		return 0;
	}

	double buf[512];
	if (!strcmp(path, "-")) {
		short s[512]; size_t shown = 0; size_t n;
		while ((n = fread(s, sizeof(short), 512, stdin)) > 0) {
			for (size_t i = 0; i < n; i++) buf[i] = s[i] / 32768.0;
			feed(buf, n);
			if (poc::rx_text.size() > shown) { fputs(poc::rx_text.c_str() + shown, stdout); fflush(stdout); shown = poc::rx_text.size(); }
		}
	} else {
		SF_INFO si = {};
		SNDFILE *f = sf_open(path, SFM_READ, &si);
		if (!f) { fprintf(stderr, "cannot read %s\n", path); return 1; }
		if (si.samplerate != 8000 || si.channels != 1) { fprintf(stderr, "need 8 kHz mono, got %d Hz %d ch\n", si.samplerate, si.channels); return 1; }
		sf_count_t n;
		while ((n = sf_read_double(f, buf, 512)) > 0) feed(buf, n);
		sf_close(f);
		memset(buf, 0, sizeof buf);
		for (long k = 0; k < (long)(tail * 8000 / 512); k++) feed(buf, 512);
		fputs(poc::rx_text.c_str(), stdout); fputc('\n', stdout);
	}
	fprintf(stderr, "final frequency %.1f Hz, metric %.0f\nUI hook calls:", (double)poc::last_freq, poc::last_metric);
	for (int i = 0; i < poc::N_HOOKS; i++) if (poc::calls[i]) fprintf(stderr, " %s=%d", poc::hook_names[i], poc::calls[i]);
	fputc('\n', stderr);
	// what the modem's multi-signal scanner (the "PSK browser") heard
	for (int i = 0; i < poc::MAX_VIEW; i++)
		if (poc::view_text[i].size() >= 8)
			fprintf(stderr, "scan %4d Hz: %s\n", poc::view_freq[i], poc::view_text[i].c_str());
	return 0;
}
