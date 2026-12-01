// psk_decode -- fldigi's PSK modem with no GUI toolkit.
//
//   psk_decode rx MODE CARRIER_HZ in.wav          decode a recording to stdout
//   psk_decode tx MODE CARRIER_HZ out.wav "text"  write a transmission
//   psk_decode rx MODE CARRIER_HZ -               decode raw 8 kHz s16le from stdin, live
//
// MODE is BPSK31, QPSK31, BPSK63 or PSK125R. Options after the mode args:
//   -v  show status and log lines    -nosql  squelch off    -noafc  AFC off
#include <config.h>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#include <vector>
#include <sndfile.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

#include "psk.h"
#include "trx.h"
#include "status.h"
#include "configuration.h"
#include "waterfall.h"
#include "threads.h"
#include "poc.h"

static trx_mode mode_from(const char *s)
{
	if (!strcmp(s, "BPSK31")) return MODE_PSK31;
	if (!strcmp(s, "BPSK63")) return MODE_PSK63;
	if (!strcmp(s, "QPSK31")) return MODE_QPSK31;
	if (!strcmp(s, "PSK125R")) return MODE_PSK125R;
	fprintf(stderr, "unknown mode %s\n", s); exit(2);
}

static void feed(double *buf, int n)
{
	// same order as fldigi's receive loop: modem first, then the spectrum
	active_modem->rx_process(buf, n);
	wf->sig_data(buf, n);
}

int main(int argc, char **argv)
{
#ifdef _WIN32
	// raw audio in and decoded text out must not have line ends translated
	_setmode(_fileno(stdin), _O_BINARY);
	_setmode(_fileno(stdout), _O_BINARY);
#endif
	if (argc < 5) { fprintf(stderr, "usage: psk_decode rx|tx MODE CARRIER file [text] [-v] [-nosql] [-noafc]\n"); return 2; }
	bool tx = !strcmp(argv[1], "tx");
	trx_mode mode = mode_from(argv[2]);
	int carrier = atoi(argv[3]);
	const char *path = argv[4];

	progStatus.sqlonoff = true;  progStatus.sldrSquelchValue = 5.0;
	progStatus.afconoff = true;  progStatus.txlevel = -6.0;
	progStatus.VIEWER_psksquelch = 3.0;
	for (int i = 5; i < argc; i++) {
		if (!strcmp(argv[i], "-v")) poc::verbose = true;
		else if (!strcmp(argv[i], "-nosql")) progStatus.sqlonoff = false;
		else if (!strcmp(argv[i], "-noafc")) progStatus.afconoff = false;
		else if (tx) poc::tx_text = argv[i];
	}

	// Run as "the UI thread": REQ() then calls hooks directly, no queue.
	CREATE_THREAD_ID();
	SET_THREAD_ID(FLMAIN_TID);

	wf = new waterfall;
	wf->Carrier(carrier);
	active_modem = new psk(mode);
	active_modem->init();
	active_modem->set_freq(carrier);

	if (tx) {
		trx_state = STATE_TX;
		active_modem->tx_init();
		while (active_modem->tx_process() >= 0) ;
		SF_INFO si = {}; si.samplerate = 8000; si.channels = 1; si.format = SF_FORMAT_WAV | SF_FORMAT_PCM_16;
		SNDFILE *f = sf_open(path, SFM_WRITE, &si);
		if (!f) { fprintf(stderr, "cannot write %s\n", path); return 1; }
		sf_write_double(f, poc::tx_audio.data(), poc::tx_audio.size());
		sf_close(f);
		fprintf(stderr, "wrote %.1f s to %s\n", poc::tx_audio.size() / 8000.0, path);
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
