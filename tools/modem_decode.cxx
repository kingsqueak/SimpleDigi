// modem_decode -- fldigi's modems with no GUI toolkit.
//
//   modem_decode rx MODE CARRIER_HZ in.wav          decode a recording to stdout
//   modem_decode tx MODE CARRIER_HZ out.wav "text"  write a transmission
//   modem_decode rx MODE CARRIER_HZ -               decode raw 8 kHz s16le from stdin, live
//   modem_decode --list                             list the modes (from the mode registry)
//   modem_decode modes                              list the mode names only
//
// MODE is a registered mode name (modems/<name>/register.cxx); case does not
// matter and '_' stands for '/', so the SigID corpus names (OLIVIA-8_500) work.
// Options after the mode args:
//   -tail S  after a recording ends, feed S seconds of silence (default: the mode's flush_s in the registry, 8 for MT63) so
//            modems with long interleavers (MT63 long, Olivia) print their last text
//   -v  show status and log lines    -nosql  squelch off    -noafc  AFC off
#include <config.h>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <cmath>
#include <string>
#include <vector>
#include <sndfile.h>
#include <samplerate.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

#include "modem.h"
#include "registry.h"
#include "globals.h"
#include "trx.h"
#include "status.h"
#include "configuration.h"
#include "waterfall.h"
#include "threads.h"
#include "poc.h"

using simpledigi::mode_entry;

static const mode_entry *find_mode(const char *s)
{
	if (const mode_entry *m = simpledigi::find_mode(s)) return m;
	fprintf(stderr, "unknown mode %s (modem_decode --list lists them)\n", s); exit(2);
}

static void list_modes()
{
	printf("%-14s %-10s %-14s %9s\n", "name", "ADIF mode", "ADIF submode", "bandwidth");
	for (const mode_entry *m : simpledigi::all_modes())
		printf("%-14s %-10s %-14s %6.0f Hz\n", m->name, m->adif_mode, m->adif_submode, m->bandwidth);
}

// Every registered mode builds, and its registry bandwidth is what the modem
// reports after init(). Run by ctest (registry test).
static int check_registry()
{
	CREATE_THREAD_ID();
	SET_THREAD_ID(FLMAIN_TID);
	wf = new waterfall;
	wf->Carrier(1500);
	int bad = 0, n = 0;
	for (const mode_entry *m : simpledigi::all_modes()) {
		modem *x = m->make(m->mode);
		active_modem = x;
		x->init();
		x->set_freq(1500);
		double bw = x->get_bandwidth();
		if (x->get_mode() != m->mode || strcmp(x->get_mode_name(), m->name) || fabs(bw - m->bandwidth) > 0.5) {
			printf("%-14s registry %.1f Hz, modem %.1f Hz, mode %s\n", m->name, m->bandwidth, bw, x->get_mode_name());
			bad++;
		}
		n++;
	}
	printf("%d modes, %d mismatched\n", n, bad);
	return bad ? 1 : 0;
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
	if (argc == 2 && (!strcmp(argv[1], "--list") || !strcmp(argv[1], "list"))) { list_modes(); return 0; }
	if (argc == 2 && !strcmp(argv[1], "--check-registry")) return check_registry();
	if (argc == 2 && !strcmp(argv[1], "modes")) {   // names only
		for (const mode_entry *m : simpledigi::all_modes()) puts(m->name);
		return 0;
	}
	if (argc < 5) { fprintf(stderr, "usage: modem_decode rx|tx MODE CARRIER file [text] [-v] [-nosql] [-noafc]\n"); return 2; }
	bool tx = !strcmp(argv[1], "tx");
	const mode_entry *row = find_mode(argv[2]);
	int carrier = atoi(argv[3]);
	const char *path = argv[4];

	progStatus.sqlonoff = true;  progStatus.sldrSquelchValue = 5.0;
	progStatus.afconoff = true;  progStatus.txlevel = -6.0;
	progStatus.VIEWER_psksquelch = 3.0;
	double tail = row->flush_s;   // only the long interleavers need it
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
	active_modem = row->make(row->mode);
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
