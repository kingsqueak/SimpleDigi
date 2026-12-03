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
//   -image F  rx: write the last picture received (MFSK, THOR) to F: .png, .pgm (grey) or .ppm
//             tx: send the picture in F (binary PPM or PGM) before the text; -grey sends it grey
//   -rsid     rx: listen for RSIDs as well and print each one heard ("rsid: MODE at F Hz")
//             tx: send the mode's RSID before the text
//   -sigid    rx: run SigID (signal identification) on the audio too and print
//             each signal it marks ("sigid: MODE at F Hz, C%")
//   -v  show status and log lines    -nosql  squelch off    -noafc  AFC off
//   -maxtx S    stop with status 3 if a transmission runs past S seconds (default 300)
//   -maxtext N  stop with status 3 past N characters of received text (default 4 MB)
//   -lead S  feed S seconds of quiet input before the recording (default 0)
//   -sql N  squelch level (default 5; a fresh fldigi uses 30 for most modes)
//   -set NAME=VALUE  set one of fldigi's settings (configuration.h CONFIG_LIST), e.g.
//            -set myCall=KC2RGW -set fsq_directed=1; may be repeated
//   -ocr     Hell: print the received columns read back as text (tools/hell_ocr.cxx)
//            instead of the (empty) text stream; -image F writes the raster as a picture
#include <config.h>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <cmath>
#include <cstdint>
#include <algorithm>
#include <functional>
#include <strings.h>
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
#include "picture.h"
#include "rsid.h"
#include "sigid.h"
#include "poc.h"
#include "poc_c.h"
#include "bridge.h"
#include "modem_base.h"
#include "txout.h"

using simpledigi::mode_entry;

static const mode_entry *find_mode(const char *s)
{
	if (const mode_entry *m = simpledigi::find_mode(s)) return m;
	fprintf(stderr, "unknown mode %s (modem_decode --list lists them)\n", s); exit(2);
}

// ---- the modem, modernised or not ------------------------------------------------
// A modernised modem (docs/MODERNISING.md) is made with a context: here the
// bridge's (compat/bridge.h), which leads to the shim, so that its text and
// its transmit audio are collected where an unmodernised modem's are. An
// unmodernised one is fldigi's active_modem as before.
static simpledigi::Modem *M = 0;          // the modem this run is about
static simpledigi::RxControls rx_controls;
static simpledigi::TxOutput tx_output([](const double *s, size_t n) { TXscard->Write(const_cast<double *>(s), n); });

static simpledigi::ModemContext shim_context(bool with_settings = true)
{
	simpledigi::ModemContext c;
	c.settings = with_settings ? &simpledigi::global_settings() : 0;
	c.rx = &rx_controls;
	c.spectrum = &simpledigi::global_spectrum();
	c.events = &simpledigi::shim_events();
	c.tx_text = &simpledigi::shim_tx_text();
	c.tx_audio = &tx_output;
	return c;
}

static simpledigi::Modem *make_modem(const mode_entry *row)
{
	if (row->modern()) {
		active_modem = 0;
		simpledigi::main_tx = &tx_output;
		return simpledigi::main_modem = row->make_modern(row->mode, shim_context());
	}
	active_modem = row->make(row->mode);
	simpledigi::main_tx = 0;
	return simpledigi::main_modem = active_modem;
}

static void list_modes()
{
	printf("%-14s %-10s %-14s %9s\n", "name", "ADIF mode", "ADIF submode", "bandwidth");
	for (const mode_entry *m : simpledigi::all_modes())
		printf("%-14s %-10s %-14s %6.0f Hz\n", m->name, m->adif_mode, m->adif_submode, m->bandwidth);
}

// A modernised modem declares its settings (SD_SETTING). Each must be one the
// settings store has, of the same type, and the default the modem gives it
// (the value it has when made without a store) must be the store's default:
// otherwise the modem would quietly run on its own number.
static int check_settings(const mode_entry *m)
{
	using simpledigi::SettingDecl;
	simpledigi::ModemBase *bare = dynamic_cast<simpledigi::ModemBase *>(m->make_modern(m->mode, shim_context(false)));
	if (!bare) { printf("%-14s is not a ModemBase\n", m->name); return 1; }
	simpledigi::ModemBase::SettingRef refs[256];
	int n = bare->settings_table(refs, 256), bad = 0;
	const simpledigi::SettingsSource &store = simpledigi::global_settings();
	for (int i = 0; i < n; i++) {
		const SettingDecl &d = *refs[i].decl;
		bool found = false, same = false;
		switch (d.type) {
		case SettingDecl::BOOL: { bool v; found = store.get(d.name, v); same = found && v == *(const bool *)refs[i].value; break; }
		case SettingDecl::INT: { int v; found = store.get(d.name, v); same = found && v == *(const int *)refs[i].value; break; }
		case SettingDecl::DOUBLE: { double v; found = store.get(d.name, v); same = found && v == *(const double *)refs[i].value; break; }
		case SettingDecl::STRING: { std::string v; found = store.get(d.name, v); same = found && v == *(const std::string *)refs[i].value; break; }
		}
		if (!found) { printf("%-14s setting %s: the store has none of that name and type\n", m->name, d.name); bad++; }
		else if (!same) { printf("%-14s setting %s: the modem's default is not the store's\n", m->name, d.name); bad++; }
	}
	delete bare;
	return bad;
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
		simpledigi::Modem *x = make_modem(m);
		x->init();
		x->set_freq(1500);
		double bw = x->get_bandwidth();
		const char *name = m->modern() ? m->name : active_modem->get_mode_name();
		if (x->get_mode() != m->mode || strcmp(name, m->name) || fabs(bw - m->bandwidth) > 0.5) {
			printf("%-14s registry %.1f Hz, modem %.1f Hz, mode %s\n", m->name, m->bandwidth, bw, name);
			bad++;
		}
		if (m->modern()) bad += check_settings(m);
		n++;
	}
	printf("%d modes, %d mismatched\n", n, bad);
	return bad ? 1 : 0;
}

// ---- -set NAME=VALUE: any setting in fldigi's CONFIG_LIST (configuration.h) --------
// Numbers, booleans (0/1/true/false) and strings; other types are refused.
static bool set_value(int *p, const char *v) { *p = atoi(v); return true; }
static bool set_value(bool *p, const char *v) { *p = !strcmp(v, "1") || !strcasecmp(v, "true"); return true; }
static bool set_value(double *p, const char *v) { *p = atof(v); return true; }
static bool set_value(float *p, const char *v) { *p = atof(v); return true; }
static bool set_value(std::string *p, const char *v) { *p = v; return true; }
template <class T> static bool set_value(T *, const char *) { return false; }
static void set_setting(const char *arg)
{
	const char *eq = strchr(arg, '=');
	std::string name = eq ? std::string(arg, eq - arg) : arg;
	if (!eq) { fprintf(stderr, "-set %s: need NAME=VALUE\n", arg); exit(2); }
	bool found = false, ok = false;
#undef ELEM_
#define ELEM_(type_, var_, tag_, doc_, ...) \
	if (!found && name == #var_) { found = true; ok = set_value(&progdefaults.var_, eq + 1); }
	CONFIG_LIST
#undef ELEM_
	if (!found) { fprintf(stderr, "-set: no setting %s\n", name.c_str()); exit(2); }
	if (!ok) { fprintf(stderr, "-set: %s is not a number, boolean or string\n", name.c_str()); exit(2); }
}

// ---- writing a received picture ----------------------------------------------
static uint32_t crc32_of(const unsigned char *p, size_t n, uint32_t c = 0xffffffffu)
{
	for (size_t i = 0; i < n; i++) {
		c ^= p[i];
		for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1)));
	}
	return c;
}

static void put32(std::vector<unsigned char> &v, uint32_t x)
{
	v.push_back(x >> 24); v.push_back(x >> 16); v.push_back(x >> 8); v.push_back(x);
}

static void png_chunk(FILE *f, const char *type, const std::vector<unsigned char> &data)
{
	std::vector<unsigned char> b;
	put32(b, data.size());
	b.insert(b.end(), type, type + 4);
	b.insert(b.end(), data.begin(), data.end());
	put32(b, crc32_of(b.data() + 4, b.size() - 4) ^ 0xffffffffu);
	fwrite(b.data(), 1, b.size(), f);
}

// PNG, RGB, 8 bits, deflate "stored" blocks (no compression library needed).
static bool write_png(FILE *f, int w, int h, const unsigned char *rgb)
{
	static const unsigned char sig[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n' };
	fwrite(sig, 1, 8, f);
	std::vector<unsigned char> ihdr;
	put32(ihdr, w); put32(ihdr, h);
	ihdr.push_back(8); ihdr.push_back(2); ihdr.push_back(0); ihdr.push_back(0); ihdr.push_back(0);
	png_chunk(f, "IHDR", ihdr);
	std::vector<unsigned char> raw;   // filter byte 0, then the row
	for (int y = 0; y < h; y++) {
		raw.push_back(0);
		raw.insert(raw.end(), rgb + (size_t)y * w * 3, rgb + (size_t)(y + 1) * w * 3);
	}
	std::vector<unsigned char> z = { 0x78, 0x01 };
	uint32_t a = 1, b = 0;
	for (unsigned char c : raw) { a = (a + c) % 65521; b = (b + a) % 65521; }
	for (size_t i = 0; i < raw.size() || i == 0; i += 65535) {
		size_t n = std::min<size_t>(65535, raw.size() - i);
		z.push_back(i + n >= raw.size());
		z.push_back(n & 0xff); z.push_back(n >> 8);
		z.push_back(~n & 0xff); z.push_back((~n >> 8) & 0xff);
		z.insert(z.end(), raw.begin() + i, raw.begin() + i + n);
	}
	put32(z, (b << 16) | a);
	png_chunk(f, "IDAT", z);
	png_chunk(f, "IEND", {});
	return true;
}

// .png, .pgm (grey) or anything else as binary PPM.
static bool write_image(const char *path, const poc::image_rx &im)
{
	FILE *f = fopen(path, "wb");
	if (!f) return false;
	size_t n = (size_t)im.width * im.height, len = strlen(path);
	auto ends = [&](const char *x) { size_t k = strlen(x); return len >= k && !strcasecmp(path + len - k, x); };
	if (ends(".png")) write_png(f, im.width, im.height, im.rgb.data());
	else if (ends(".pgm")) {
		fprintf(f, "P5\n%d %d\n255\n", im.width, im.height);
		for (size_t i = 0; i < n; i++)
			fputc((im.rgb[i * 3] + im.rgb[i * 3 + 1] + im.rgb[i * 3 + 2]) / 3, f);
	} else {
		fprintf(f, "P6\n%d %d\n255\n", im.width, im.height);
		fwrite(im.rgb.data(), 1, n * 3, f);
	}
	return fclose(f) == 0;
}

// Recordings are 8 kHz. A modem that runs at another rate (DominoEX at 11025
// Hz, for one) gets the audio converted, as fldigi's sound card layer does.
static SRC_STATE *resampler = 0;
cRsId *ReedSolomon = 0;   // RSID detector and generator, with -rsid (fldigi: trx.cxx)

// fldigi's receive loop gives RSID and SigID the same audio as the modem, as floats
static void rsid_feed(const double *buf, int n)
{
	if (!(ReedSolomon && progdefaults.rsid) && !progdefaults.sigid) return;
	static float f[4096];
	for (int i = 0; i < n; i++) f[i] = buf[i];
	if (ReedSolomon && progdefaults.rsid) ReedSolomon->receive(f, n);
	if (progdefaults.sigid) sigid_receive(f, n, M->get_samplerate());
}
static double resample_ratio = 1.0;

static void feed(double *buf, int n)
{
	if (!resampler) {
		// same order as fldigi's receive loop: RSID, modem, then the spectrum
		rsid_feed(buf, n);
		M->rx_process(buf, n);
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
	// at most 512 samples a call, as fldigi's receive loop (SCBLOCKSIZE);
	// WEFAX ignores longer blocks
	for (long i = 0; i < d.output_frames_gen; i += 512) {
		int k = (int)std::min<long>(512, d.output_frames_gen - i);
		rsid_feed(dbl + i, k);
		M->rx_process(dbl + i, k);
	}
	wf->sig_data(buf, n);
}

// Quiet input: noise at about -100 dBFS from a fixed seed, in 512-sample
// blocks; after each block, then(k) with the block number.
static void quiet(double seconds, const std::function<void(long)> &then = nullptr)
{
	static uint32_t seed = 12345;
	double buf[512];
	for (long k = 0; k < (long)(seconds * 8000 / 512); k++) {
		for (int i = 0; i < 512; i++) {
			seed = seed * 1664525u + 1013904223u;
			buf[i] = ((seed >> 8) / 16777216.0 - 0.5) * 2e-5;
		}
		feed(buf, 512);
		if (then) then(k);
	}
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
	if (argc < 5) { fprintf(stderr, "usage: modem_decode rx|tx MODE CARRIER file [text] [-v] [-nosql] [-noafc]\n"
		"       tx: [-rsid] [-cwid CALL] [-videoid TEXT] [-pretone SECONDS]\n"); return 2; }
	bool tx = !strcmp(argv[1], "tx");
	const mode_entry *row = find_mode(argv[2]);
	int carrier = atoi(argv[3]);
	const char *path = argv[4];

	progStatus.sqlonoff = true;  progStatus.sldrSquelchValue = 5.0;
	progStatus.afconoff = true;  progStatus.txlevel = -6.0;
	const char *cwid_call = 0, *video_text = 0;
	double pretone_s = 0;
	tx_output.level_db = -6.0;
	progStatus.VIEWER_psksquelch = 3.0;
	const char *image_path = 0;
	bool image_grey = false;
	bool use_rsid = false, use_sigid = false, use_ocr = false;
	std::vector<const char *> sets;
	double tail = row->flush_s;
	double lead = 0;
	double max_tx_s = 300;   // longest transmission written, seconds   // only the long interleavers need it
	for (int i = 5; i < argc; i++) {
		if (!strcmp(argv[i], "-tail") && i + 1 < argc) tail = atof(argv[++i]);
		else if (!strcmp(argv[i], "-lead") && i + 1 < argc) lead = atof(argv[++i]);
		else if (!strcmp(argv[i], "-maxtx") && i + 1 < argc) max_tx_s = atof(argv[++i]);
		else if (!strcmp(argv[i], "-maxtext") && i + 1 < argc) poc::max_text = (size_t)atof(argv[++i]);
		else if (!strcmp(argv[i], "-v")) poc::verbose = true;
		else if (!strcmp(argv[i], "-nosql")) progStatus.sqlonoff = false;
		else if (!strcmp(argv[i], "-sql") && i + 1 < argc) progStatus.sldrSquelchValue = atof(argv[++i]);
		else if (!strcmp(argv[i], "-noafc")) progStatus.afconoff = false;
		else if (!strcmp(argv[i], "-image") && i + 1 < argc) image_path = argv[++i];
		else if (!strcmp(argv[i], "-grey")) image_grey = true;
		else if (!strcmp(argv[i], "-rsid")) use_rsid = true;
		else if (!strcmp(argv[i], "-cwid") && i + 1 < argc) cwid_call = argv[++i];
		else if (!strcmp(argv[i], "-videoid") && i + 1 < argc) video_text = argv[++i];
		else if (!strcmp(argv[i], "-pretone") && i + 1 < argc) pretone_s = atof(argv[++i]);
		else if (!strcmp(argv[i], "-sigid")) use_sigid = true;
		else if (!strcmp(argv[i], "-ocr")) use_ocr = true;
		else if (!strcmp(argv[i], "-set") && i + 1 < argc) sets.push_back(argv[++i]);
		else if (tx) poc::tx_text = argv[i];
	}

	fldigi_startup_defaults();
	for (const char *x : sets) set_setting(x);   // before the modem is made: it reads them then
	// a modernised modem's receive controls and transmit output, from the same options
	rx_controls.afc = progStatus.afconoff;
	rx_controls.squelch = progStatus.sqlonoff;
	rx_controls.squelch_level = progStatus.sldrSquelchValue;
	tx_output.soft_start_ms = progdefaults.SoftStart;

	// Run as "the UI thread": REQ() then calls hooks directly, no queue.
	CREATE_THREAD_ID();
	SET_THREAD_ID(FLMAIN_TID);

	wf = new waterfall;
	wf->Carrier(carrier);
	M = make_modem(row);
	M->init();
	M->set_freq(carrier);
	int rate = M->get_samplerate();
	tx_output.begin(rate);
	poc::max_tx_samples = (size_t)(max_tx_s * rate);
	if (tail > 600 || lead > 600) { fprintf(stderr, "-tail and -lead: at most 600 s\n"); return 2; }
	if (use_sigid && !tx) {   // as fldigi's trx loop: sigid_start(), then sigid_receive() per block
		progdefaults.sigid = true;
		sigid_start();
	}
	if (use_rsid) {
		ReedSolomon = new cRsId;
		progdefaults.rsid = true;          // receive: listen for RSIDs
		progdefaults.TransmitRSid = true;  // transmit: send one before the text,
		progdefaults.rsid_tx_modes.set();  // for every mode (fldigi's default skips CW, BPSK31, RTTY)
	}
	// fldigi's receive loop (trx.cxx) calls rx_init() each time it starts
	// receiving; some modems set state only there (Olivia's escape flag).
	if (!tx) M->rx_init();
	if (!tx && rate != 8000) {
		int err = 0;
		resampler = src_new(progdefaults.sample_converter, 1, &err);
		if (!resampler) { fprintf(stderr, "cannot create resampler: %s\n", src_strerror(err)); return 1; }
		resample_ratio = rate / 8000.0;
	}

	if (tx) {
		trx_state = STATE_TX;
		// The identifications are the host's (host/txout.h), whatever the modem:
		// a pretone and text drawn in the waterfall before the modem starts,
		// the call in Morse after it has ended.
		if (pretone_s > 0.2) tx_output.pretone(pretone_s, M->get_txfreq_woffset());
		if (video_text) {
			simpledigi::TxOutput::Video v;
			v.small_font = progdefaults.ID_SMALL;
			v.chars_per_row = progdefaults.videowidth;
			v.limit_500 = progdefaults.vidlimit;
			v.limit_mode = progdefaults.vidmodelimit;
			v.mode_bandwidth = M->get_bandwidth();
			tx_output.video_text(video_text, M->get_txfreq_woffset(), v);
		}
		M->tx_init();
		if (use_rsid) {   // as fldigi's transmit loop (trx.cxx): RSID right after tx_init
			if (ReedSolomon->assigned(M->get_mode())) ReedSolomon->send(true);
			else fprintf(stderr, "%s has no RSID code: none sent\n", row->name);
		}
		if (image_path) {   // MFSK and THOR send pictures; for other modes these do nothing
			// A modernised modem takes the picture itself; the others are
			// offered the file through the shim (compat/picture.cxx).
			std::vector<unsigned char> img; int iw = 0, ih = 0;
			bool sent = read_pnm(image_path, img, iw, ih) && M->send_picture(img.data(), iw, ih, image_grey);
			if (!sent && !send_picture(image_path, image_grey)) { fprintf(stderr, "%s: no picture sent (%s sends none, or the file is not a binary PPM/PGM)\n", image_path, row->name); return 1; }
		}
		while (M->tx_process() >= 0) ;   // ends, or the -maxtx limit stops it (shim)
		if (cwid_call) tx_output.cw_id(std::string(" DE ") + cwid_call, M->get_txfreq_woffset(), progdefaults.CWIDwpm);
		// written at 8 kHz, like the recordings, whatever rate the modem runs at
		std::vector<double> &a = poc::tx_audio;
		std::vector<float> out8;
		if (rate != 8000) {
			std::vector<float> in(a.begin(), a.end());
			out8.resize((size_t)(in.size() * 8000.0 / rate) + 16);
			SRC_DATA d = {};
			d.data_in = in.data(); d.input_frames = in.size();
			d.data_out = out8.data(); d.output_frames = out8.size();
			d.src_ratio = 8000.0 / rate;
			int err = src_simple(&d, progdefaults.sample_converter, 1);
			if (err) { fprintf(stderr, "resampler error: %s\n", src_strerror(err)); return 1; }
			out8.resize(d.output_frames_gen);
			a.assign(out8.begin(), out8.end());
		}
		SF_INFO si = {}; si.samplerate = 8000; si.channels = 1; si.format = SF_FORMAT_WAV | SF_FORMAT_PCM_16;
		SNDFILE *f = sf_open(path, SFM_WRITE, &si);
		if (!f) { fprintf(stderr, "cannot write %s\n", path); return 1; }
		sf_write_double(f, a.data(), a.size());
		sf_close(f);
		fprintf(stderr, "wrote %.1f s to %s\n", a.size() / 8000.0, path);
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
		quiet(lead);   // the receiver ran on a quiet band before the recording starts
		while ((n = sf_read_double(f, buf, 512)) > 0) feed(buf, n);
		sf_close(f);
		size_t clip_end = poc::rx_text.size();   // text printed before the trailing input
		size_t clip_end_1s = clip_end;           // ... and 1 s into it (TCIdigi's baseline counts that)
		// The tail is very quiet noise (about -100 dBFS, fixed seed), not digital
		// zero: a real receiver never delivers exact zeros, and on exact zeros
		// Olivia's decoder divides 0 by 0 and prints different garbage each run.
		quiet(tail, [&](long k) { if (k == (long)(1.0 * 8000 / 512)) clip_end_1s = poc::rx_text.size(); });
		if (use_ocr) {
			std::string t = hell_ocr(poc::hell, simpledigi::main_modem);
			fputs(t.c_str(), stdout); fputc('\n', stdout);
			fprintf(stderr, "hell: %zu columns of %d pixels read as %zu characters\n", poc::hell.columns.size(), poc::hell.len, t.size());
		} else {
			fputs(poc::rx_text.c_str(), stdout); fputc('\n', stdout);
		}
		if (image_path && !poc::hell.columns.empty()) {   // Hell: the raster as fldigi shows it
			poc::image_rx &im = poc::image;
			const poc::hell_rx &h = poc::hell;
			im.width = (int)h.columns.size(); im.height = 2 * h.len; im.rows = im.height; im.pictures = 1;
			im.rgb.assign((size_t)im.width * im.height * 3, 255);
			for (int x = 0; x < im.width; x++)
				for (int y = 0; y < im.height; y++) {   // previous column over this one; first pixel at the bottom
					int k = 2 * h.len - 1 - y;
					unsigned char v = k >= h.len ? h.columns[x][k - h.len] : (x > 0 ? h.columns[x - 1][k] : 255);
					unsigned char *px = &im.rgb[((size_t)y * im.width + x) * 3];
					px[0] = px[1] = px[2] = v;
				}
		}
		rx_styled_flush();   // a line of FSQ's monitor not printed yet
		fprintf(stderr, "clip end: %zu of %zu characters (%zu 1 s later)\n", clip_end, poc::rx_text.size(),
			tail >= 1.0 ? clip_end_1s : poc::rx_text.size());
		if (image_path) {
			if (!poc::image.pictures) fprintf(stderr, "no picture received\n");
			else if (!write_image(image_path, poc::image)) { fprintf(stderr, "cannot write %s\n", image_path); return 1; }
			else fprintf(stderr, "picture %dx%d, %d rows received, written to %s\n", poc::image.width, poc::image.height, poc::image.rows, image_path);
		}
	}
	for (const poc::rsid_event &e : poc::rsid_heard) {
		const mode_entry *m = simpledigi::find_mode((trx_mode)e.mode);
		fprintf(stderr, "rsid: %s at %d Hz%s\n", m ? m->name : mode_info[e.mode].sname, e.freq, e.eot ? " (end of transmission)" : "");
	}
	for (const poc::proto_msg &m : poc::proto_msgs)   // FSQ, IFKP: their protocol's messages
		fprintf(stderr, "message %s: %s\n", m.kind.c_str(), m.text.c_str());
	for (const poc::sigid_mark &m : poc::sigid_marks)
		fprintf(stderr, "sigid: %s at %.0f Hz, %d%%\n", m.label.c_str(), m.freq, m.conf);
	fprintf(stderr, "final frequency %.1f Hz, metric %.0f\nUI hook calls:", (double)poc::last_freq, poc::last_metric);
	for (int i = 0; i < poc::N_HOOKS; i++) if (poc::calls[i]) fprintf(stderr, " %s=%d", poc::hook_names[i], poc::calls[i]);
	for (int i = 0; i < poc::N_HOOKS_C; i++) if (poc::calls_c[i]) fprintf(stderr, " %s=%d", poc::hook_names_c[i], poc::calls_c[i]);
	fputc('\n', stderr);
	// what the modem's multi-signal scanner (the "PSK browser") heard
	for (int i = 0; i < poc::MAX_VIEW; i++)
		if (poc::view_text[i].size() >= 8)
			fprintf(stderr, "scan %4d Hz: %s\n", poc::view_freq[i], poc::view_text[i].c_str());
	return 0;
}
