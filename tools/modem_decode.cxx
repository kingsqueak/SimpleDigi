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
//   -image F  rx: write the last picture received (MFSK, THOR, FSQ, IFKP, WEFAX) to F: .png, .pgm (grey) or .ppm
//             tx: send the picture in F (binary PPM or PGM) before the text; -grey sends it grey
//   -rsid     rx: listen for RSIDs as well and print each one heard ("rsid: MODE at F Hz")
//             tx: send the mode's RSID before the text
//   -sigid    rx: run SigID (signal identification) on the audio too and print
//             each signal it marks ("sigid: MODE at F Hz, C%")
//   -v  show status and log lines    -nosql  squelch off    -noafc  AFC off
//   -nolift  rx with -iq: no level lift (host/level_lift.h): the quiet channel goes to the modem as it is
//   -maxtx S    stop with status 3 if a transmission runs past S seconds (default 300)
//   -maxtext N  stop with status 3 past N characters of received text (default 4 MB)
//   -lead S  feed S seconds of quiet input before the recording (default 0)
//   -sql N  squelch level (default 5; a fresh fldigi uses 30 for most modes)
//   -set NAME=VALUE  set one of the modem settings (host/settings_table.inc), e.g.
//            -set myCall=KC2RGW -set fsq_directed=1; may be repeated
//   -ocr     Hell: print the received columns read back as text (tools/hell_ocr.cxx)
//            instead of the (empty) text stream; -image F writes the raster as a picture
//   -scanclear rx: when the scanner clears a row (a different station took its channel over,
//            or its text timed out), print that row on its own "scan" line, as the browser
//            showed it, instead of running the channel's next text on after it
//   -times   rx: when the received text grows, print "time S N" on stderr: S seconds of
//            input fed so far (the lead included), N characters of text by then
//   -iq DIAL rx: the recording is wideband IQ (2 channels, I then Q, a rate that is a whole
//            multiple of 16 kHz from 48 kHz up), put through the engine's own decimator and
//            channel (engine/iq.h) as an IQ radio's stream is. DIAL is the channel's dial,
//            Hz from the stream's centre: a signal at RF offset x is heard at audio x - DIAL.
//   -iqshift HZ  with -iq: the 9 kHz window's centre, Hz from the stream's centre (default 0)
//   -iqband C:W  with -iq: the channel's passband, centre C and width W in its audio
//            (default 2000:4000, the whole channel; engine/iq.h IqChannel::set_band)
//   -iqnb DB  with -iq: the engine's noise blanker on the stream ahead of the decimator,
//            blanking clicks DB or more above the average power (engine/iq.h IqBlanker);
//            its share of samples blanked goes to stderr as "iqnb: ..."
//   -iqraw RATE  with -iq: the file is raw complex float32 (I, Q interleaved, little-endian,
//            no header; .cf32 as SDR programs write it) at RATE Hz
//            (tests/sweep.py measures decoding against noise with these)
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

#include "registry.h"
#include "globals.h"
#include "settings_store.h"
#include "audio_spectrum.h"
#include "listener.h"
#include "rsid.h"
#include "sigid.h"
#include "modem_base.h"
#include "txout.h"
#include "decode_sink.h"
#include "hell_ocr.h"
#include "pnm.h"
#include "iq.h"
#include "level_lift.h"

using simpledigi::mode_entry;

static const mode_entry *find_mode(const char *s)
{
	if (const mode_entry *m = simpledigi::find_mode(s)) return m;
	fprintf(stderr, "unknown mode %s (modem_decode --list lists them)\n", s); exit(2);
}

// ---- the modem ------------------------------------------------------------------
// A modem (docs/MODERNISING.md) is made with a context: its own settings and
// spectrum, the sink where its text, pictures and messages are kept (beside
// RSID's and SigID's results), the transmit text and where its transmitted
// audio is collected.
static simpledigi::Modem *M = 0;          // the modem this run is about
static simpledigi::SettingsStore settings;   // the modem settings, at their defaults but for -set
static simpledigi::RxControls rx_controls;
static simpledigi::AudioSpectrum spectrum;   // of the audio the modem hears (host/audio_spectrum.h)
static DecodeSink sink;
static DecodeTxText tx_text(sink);
// The transmitted audio, at the modem's rate; past max_tx_samples the program
// stops (a modem that never stops transmitting).
static std::vector<double> tx_audio;
static size_t max_tx_samples = 300 * 48000;   // set from the modem's rate and -maxtx
static simpledigi::TxOutput tx_output([](const double *s, size_t n) {
	if (tx_audio.size() + n > max_tx_samples) decode_limit_hit("transmitted audio", "-maxtx");
	tx_audio.insert(tx_audio.end(), s, s + n);
});
// What RSID and SigID listen beside: the modem, the sink, the transmit audio.
static simpledigi::ListenerContext listener;

static simpledigi::ModemContext context(bool with_settings = true)
{
	simpledigi::ModemContext c;
	c.settings = with_settings ? &settings : 0;
	c.rx = &rx_controls;
	c.spectrum = &spectrum;
	c.events = &sink;
	c.tx_text = &tx_text;
	c.tx_audio = &tx_output;
	return c;
}

static simpledigi::Modem *make_modem(const mode_entry *row)
{
	simpledigi::Modem *m = row->make(row->mode, context());
	sink.modem = listener.modem = m;
	return m;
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
	simpledigi::ModemBase *bare = dynamic_cast<simpledigi::ModemBase *>(m->make(m->mode, context(false)));
	if (!bare) { printf("%-14s is not a ModemBase\n", m->name); return 1; }
	simpledigi::ModemBase::SettingRef refs[256];
	int n = bare->settings_table(refs, 256), bad = 0;
	const simpledigi::SettingsSource &store = settings;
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
	int bad = 0, n = 0;
	for (const mode_entry *m : simpledigi::all_modes()) {
		simpledigi::Modem *x = make_modem(m);
		x->init();
		x->set_freq(1500);
		double bw = x->get_bandwidth();
		if (x->get_mode() != m->mode || fabs(bw - m->bandwidth) > 0.5) {
			printf("%-14s registry %.1f Hz, modem %.1f Hz, mode %d\n", m->name, m->bandwidth, bw, (int)x->get_mode());
			bad++;
		}
		bad += check_settings(m);
		n++;
	}
	printf("%d modes, %d mismatched\n", n, bad);
	return bad ? 1 : 0;
}

// ---- -set NAME=VALUE: any setting of the store (host/settings_table.inc) --------
// Booleans 0/1/true/false, numbers, strings.
static void set_setting(const char *arg)
{
	const char *eq = strchr(arg, '=');
	if (!eq) { fprintf(stderr, "-set %s: need NAME=VALUE\n", arg); exit(2); }
	std::string name(arg, eq - arg);
	if (!settings.find(name.c_str())) { fprintf(stderr, "-set: no setting %s\n", name.c_str()); exit(2); }
	if (!settings.set_text(name.c_str(), eq + 1)) { fprintf(stderr, "-set: %s is not a value %s takes (its type, limits or choices)\n", eq + 1, name.c_str()); exit(2); }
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
static bool write_image(const char *path, const DecodeSink::image_rx &im)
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
static cRsId *rsid = 0;              // RSID detector and generator, with -rsid (fldigi: trx.cxx)
static SigIdReceiver *sigid = 0;     // SigID, with -sigid

// fldigi's receive loop gives RSID and SigID the same audio as the modem, as floats
static void rsid_feed(const double *buf, int n)
{
	if (!(rsid && settings.get_bool("rsid")) && !(sigid && settings.get_bool("sigid"))) return;
	static float f[4096];
	for (int i = 0; i < n; i++) f[i] = buf[i];
	if (rsid && settings.get_bool("rsid")) rsid->receive(f, n);
	if (sigid && settings.get_bool("sigid")) sigid->receive(f, n, M->get_samplerate());
}
static double resample_ratio = 1.0;

// -times: how much input the modem has had (8 kHz samples), and the text by then
static bool show_times = false;
static long fed_samples = 0;
static size_t times_shown = 0;
// The engine's lift (host/level_lift.h): an IQ recording's channel raised
// to the level the modems were made for, as Host::block does with an IQ
// source; audio recordings go as they are. -nolift for without
static simpledigi::LevelLift lift;
static bool use_lift = true;
// With -iq: the noise across the window, which the squelches read (as the
// engine's Host::block gives it to its spectrum)
static iq::IqNoise *iq_noise = nullptr;
static void feed_inner(double *buf, int n);
// With -iqband narrower than the channel the lift takes its noise from the
// window, as the engine's does for a decoder on a channel of its own
// (Host::block): a narrow channel holds too little noise to measure.
static bool lift_window_noise = false;
static void feed(double *buf, int n)
{
	if (use_lift && lift_window_noise && iq_noise) lift.set_noise(iq_noise->audio_ms_per_hz() * iq::AUDIO_HZ);
	if (use_lift) lift.apply(buf, n);
	if (iq_noise) {
		const double g = use_lift ? pow(10.0, lift.gain_db() / 20.0) : 1.0;
		spectrum.set_noise(iq_noise->audio_ms_per_hz() * g * g);
	}
	feed_inner(buf, n);
	fed_samples += n;
	if (show_times && sink.rx_text.size() != times_shown) {
		times_shown = sink.rx_text.size();
		fprintf(stderr, "time %.3f %zu\n", fed_samples / 8000.0, times_shown);
	}
}

static void feed_inner(double *buf, int n)
{
	if (!resampler) {
		// same order as fldigi's receive loop: RSID, modem, then the spectrum
		rsid_feed(buf, n);
		M->rx_process(buf, n);
		spectrum.feed(buf, n);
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
	spectrum.feed(buf, n);
}

// Quiet input: noise at about -100 dBFS from a fixed seed, in 512-sample
// blocks; after each block, then(k) with the block number.
static void quiet(double seconds, const std::function<void(long)> &then = nullptr)
{
	static uint32_t seed = 12345;
	double buf[512];
	lift.hold(true);   // this noise is not the recording's: the gain stays as the recording left it
	for (long k = 0; k < (long)(seconds * 8000 / 512); k++) {
		for (int i = 0; i < 512; i++) {
			seed = seed * 1664525u + 1013904223u;
			buf[i] = ((seed >> 8) / 16777216.0 - 0.5) * 2e-5;
		}
		feed(buf, 512);
		if (then) then(k);
	}
	lift.hold(false);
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

	rx_controls.afc = true;
	rx_controls.squelch = true;
	rx_controls.squelch_level = 5.0;
	const char *cwid_call = 0, *video_text = 0;
	double pretone_s = 0;
	tx_output.level_db = -6.0;
	const char *image_path = 0;
	bool image_grey = false;
	bool use_rsid = false, use_sigid = false, use_ocr = false;
	std::vector<const char *> sets;
	double tail = row->flush_s;
	double lead = 0;
	double max_tx_s = 300;   // longest transmission written, seconds   // only the long interleavers need it
	bool iq_in = false;
	double iq_dial = 0, iq_shift = 0, iq_band_c = 2000, iq_band_w = 4000;
	int iq_raw_rate = 0;
	double iq_nb_db = NAN;   // -iqnb: the blanker's level; NaN: off
	for (int i = 5; i < argc; i++) {
		if (!strcmp(argv[i], "-tail") && i + 1 < argc) tail = atof(argv[++i]);
		else if (!strcmp(argv[i], "-lead") && i + 1 < argc) lead = atof(argv[++i]);
		else if (!strcmp(argv[i], "-maxtx") && i + 1 < argc) max_tx_s = atof(argv[++i]);
		else if (!strcmp(argv[i], "-maxtext") && i + 1 < argc) sink.max_text = (size_t)atof(argv[++i]);
		else if (!strcmp(argv[i], "-v")) sink.verbose = true;
		else if (!strcmp(argv[i], "-nosql")) rx_controls.squelch = false;
		else if (!strcmp(argv[i], "-nolift")) use_lift = false;
		else if (!strcmp(argv[i], "-sql") && i + 1 < argc) rx_controls.squelch_level = atof(argv[++i]);
		else if (!strcmp(argv[i], "-noafc")) rx_controls.afc = false;
		else if (!strcmp(argv[i], "-image") && i + 1 < argc) image_path = argv[++i];
		else if (!strcmp(argv[i], "-grey")) image_grey = true;
		else if (!strcmp(argv[i], "-rsid")) use_rsid = true;
		else if (!strcmp(argv[i], "-cwid") && i + 1 < argc) cwid_call = argv[++i];
		else if (!strcmp(argv[i], "-videoid") && i + 1 < argc) video_text = argv[++i];
		else if (!strcmp(argv[i], "-pretone") && i + 1 < argc) pretone_s = atof(argv[++i]);
		else if (!strcmp(argv[i], "-sigid")) use_sigid = true;
		else if (!strcmp(argv[i], "-ocr")) use_ocr = true;
		else if (!strcmp(argv[i], "-times")) show_times = true;
		else if (!strcmp(argv[i], "-scanclear")) sink.keep_cleared_rows = true;
		else if (!strcmp(argv[i], "-iq") && i + 1 < argc) { iq_in = true; iq_dial = atof(argv[++i]); }
		else if (!strcmp(argv[i], "-iqshift") && i + 1 < argc) iq_shift = atof(argv[++i]);
		else if (!strcmp(argv[i], "-iqband") && i + 1 < argc && sscanf(argv[i + 1], "%lf:%lf", &iq_band_c, &iq_band_w) == 2) i++;
		else if (!strcmp(argv[i], "-iqraw") && i + 1 < argc) iq_raw_rate = atoi(argv[++i]);
		else if (!strcmp(argv[i], "-iqnb") && i + 1 < argc) iq_nb_db = atof(argv[++i]);
		else if (!strcmp(argv[i], "-set") && i + 1 < argc) sets.push_back(argv[++i]);
		else if (tx) tx_text.text = argv[i];
	}

	if (!iq_in) use_lift = false;                 // as the engine: only an IQ source's channel is lifted
	for (const char *x : sets) set_setting(x);   // before the modem is made: it reads them then
	tx_output.soft_start_ms = settings.get_int("SoftStart");

	M = make_modem(row);
	M->init();
	M->set_freq(carrier);
	int rate = M->get_samplerate();
	tx_output.begin(rate);
	max_tx_samples = (size_t)(max_tx_s * rate);
	if (tail > 600 || lead > 600) { fprintf(stderr, "-tail and -lead: at most 600 s\n"); return 2; }
	listener.events = &sink;
	listener.tx_audio = &tx_output;
	if (use_sigid && !tx) {   // as fldigi's trx loop: start, then the audio block by block
		settings.set("sigid", true);
		sigid = new SigIdReceiver(settings, listener);
		sigid->start();
	}
	if (use_rsid) {
		rsid = new cRsId(settings, listener);
		settings.set("rsid", true);          // receive: listen for RSIDs
		settings.set("TransmitRSid", true);  // transmit: send one before the text,
		rsid->tx_modes.set();         // for every mode (fldigi's default skips CW, BPSK31, RTTY)
	}
	// fldigi's receive loop (trx.cxx) calls rx_init() each time it starts
	// receiving; some modems set state only there (Olivia's escape flag).
	if (!tx) M->rx_init();
	if (!tx && rate != 8000) {
		int err = 0;
		resampler = src_new(settings.get_int("sample_converter"), 1, &err);
		if (!resampler) { fprintf(stderr, "cannot create resampler: %s\n", src_strerror(err)); return 1; }
		resample_ratio = rate / 8000.0;
	}

	if (tx) {
		// The identifications are the host's (host/txout.h), whatever the modem:
		// a pretone and text drawn in the waterfall before the modem starts,
		// the call in Morse after it has ended.
		if (pretone_s > 0.2) tx_output.pretone(pretone_s, M->get_txfreq_woffset());
		if (video_text) {
			simpledigi::TxOutput::Video v;
			v.small_font = settings.get_bool("ID_SMALL");
			v.chars_per_row = settings.get_int("videowidth");
			v.limit_500 = settings.get_bool("vidlimit");
			v.limit_mode = settings.get_bool("vidmodelimit");
			v.mode_bandwidth = M->get_bandwidth();
			tx_output.video_text(video_text, M->get_txfreq_woffset(), v);
		}
		M->tx_init();
		if (use_rsid) {   // as fldigi's transmit loop (trx.cxx): RSID right after tx_init
			if (rsid->assigned(M->get_mode())) rsid->send(true);
			else fprintf(stderr, "%s has no RSID code: none sent\n", row->name);
		}
		if (image_path) {   // MFSK, THOR, FSQ, IFKP and WEFAX send pictures; other modes send none
			// The modem takes the picture in memory (send_picture()).
			std::vector<unsigned char> img; int iw = 0, ih = 0;
			bool sent = read_pnm(image_path, img, iw, ih) && M->send_picture(img.data(), iw, ih, image_grey);
			if (!sent) { fprintf(stderr, "%s: no picture sent (%s sends none, or the file is not a binary PPM/PGM)\n", image_path, row->name); return 1; }
		}
		while (M->tx_process() >= 0) ;   // ends, or the -maxtx limit stops it
		if (cwid_call) tx_output.cw_id(std::string(" DE ") + cwid_call, M->get_txfreq_woffset(), settings.get_int("CWIDwpm"));
		// written at 8 kHz, like the recordings, whatever rate the modem runs at
		std::vector<double> &a = tx_audio;
		std::vector<float> out8;
		if (rate != 8000) {
			std::vector<float> in(a.begin(), a.end());
			out8.resize((size_t)(in.size() * 8000.0 / rate) + 16);
			SRC_DATA d = {};
			d.data_in = in.data(); d.input_frames = in.size();
			d.data_out = out8.data(); d.output_frames = out8.size();
			d.src_ratio = 8000.0 / rate;
			int err = src_simple(&d, settings.get_int("sample_converter"), 1);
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
			if (sink.rx_text.size() > shown) { fputs(sink.rx_text.c_str() + shown, stdout); fflush(stdout); shown = sink.rx_text.size(); }
		}
	} else {
		SF_INFO si = {};
		if (iq_in && iq_raw_rate > 0) {
			si.samplerate = iq_raw_rate; si.channels = 2;
			si.format = SF_FORMAT_RAW | SF_FORMAT_FLOAT | SF_ENDIAN_LITTLE;
		}
		SNDFILE *f = sf_open(path, SFM_READ, &si);
		if (!f) { fprintf(stderr, "cannot read %s: %s\n", path, sf_strerror(0)); return 1; }
		sf_count_t n;
		if (iq_in) {
			// As the engine takes an IQ radio's stream (engine/tci.cxx on_iq, then
			// Host::iq_block): the decimator to the 16 kHz window, the decoder's
			// channel of it as 8 kHz audio, and that to the modem in 512-sample blocks.
			iq::IqDecimator dec;
			iq::IqBlanker nb;
			iq::IqChannel chan;
			static iq::IqNoise noise;
			iq_noise = &noise;
			if (si.channels != 2 || !dec.set_rate(si.samplerate)) {
				fprintf(stderr, "-iq: need 2 channels (I, Q) at a whole multiple of 16 kHz from 48 kHz, got %d Hz %d ch\n", si.samplerate, si.channels);
				return 1;
			}
			if (fabs(iq_shift) > iq::IqDecimator::max_shift(si.samplerate)) { fprintf(stderr, "-iqshift: at most %.0f Hz at this rate\n", iq::IqDecimator::max_shift(si.samplerate)); return 1; }
			dec.set_shift(iq_shift);
			const bool use_nb = !std::isnan(iq_nb_db);
			if (use_nb) { nb.set_rate(si.samplerate); nb.set_level(iq_nb_db); }
			chan.set_offset(iq_dial - iq_shift);
			chan.set_band(iq_band_c, iq_band_w);
			quiet(lead);
			const int frames = si.samplerate / 20;   // 50 ms, as the radio's blocks
			lift_window_noise = chan.band_width() < iq::AUDIO_HZ;
			std::vector<float> in((size_t)frames * 2), win, audio;
			std::vector<double> acc;
			while ((n = sf_readf_float(f, in.data(), frames)) > 0) {
				for (float &v : in) if (!std::isfinite(v)) v = 0.f;
				if (use_nb) nb.process(in.data(), (size_t)n);
				win.clear(); audio.clear();
				dec.process(in.data(), (size_t)n, win);
				noise.feed(win.data(), win.size() / 2);
				chan.process(win.data(), win.size() / 2, audio);
				acc.insert(acc.end(), audio.begin(), audio.end());
				size_t at = 0;
				for (; at + 512 <= acc.size(); at += 512) {
					feed(&acc[at], 512);
					// a narrow passband follows AFC as the engine's does (Dec::follow_band)
					if (lift_window_noise && M && fabs(M->get_freq() - chan.band_centre()) > 62.5) chan.set_band(M->get_freq(), chan.band_width());
				}
				acc.erase(acc.begin(), acc.begin() + (long)at);
			}
			if (!acc.empty()) feed(acc.data(), (int)acc.size());   // the last part block, as the host does
			if (use_nb) fprintf(stderr, "iqnb: %llu of %llu samples blanked (%.4f %%)\n", nb.blanked(), nb.seen(), nb.seen() ? 100.0 * (double)nb.blanked() / (double)nb.seen() : 0.0);
		} else {
			if (si.samplerate != 8000 || si.channels != 1) { fprintf(stderr, "need 8 kHz mono, got %d Hz %d ch\n", si.samplerate, si.channels); return 1; }
			quiet(lead);   // the receiver ran on a quiet band before the recording starts
			while ((n = sf_read_double(f, buf, 512)) > 0) feed(buf, n);
		}
		sf_close(f);
		size_t clip_end = sink.rx_text.size();   // text printed before the trailing input
		size_t clip_end_1s = clip_end;           // ... and 1 s into it (TCIdigi's baseline counts that)
		// The tail is very quiet noise (about -100 dBFS, fixed seed), not digital
		// zero: a real receiver never delivers exact zeros, and on exact zeros
		// Olivia's decoder divides 0 by 0 and prints different garbage each run.
		quiet(tail, [&](long k) { if (k == (long)(1.0 * 8000 / 512)) clip_end_1s = sink.rx_text.size(); });
		if (use_ocr) {
			std::string t = hell_ocr(sink.hell, M);
			fputs(t.c_str(), stdout); fputc('\n', stdout);
			fprintf(stderr, "hell: %zu columns of %d pixels read as %zu characters\n", sink.hell.columns.size(), sink.hell.len, t.size());
		} else {
			fputs(sink.rx_text.c_str(), stdout); fputc('\n', stdout);
		}
		if (image_path && !sink.hell.columns.empty()) {   // Hell: the raster as fldigi shows it
			DecodeSink::image_rx &im = sink.image;
			const hell_rx &h = sink.hell;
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
		sink.flush_styled();   // a line of FSQ's monitor not printed yet
		fprintf(stderr, "clip end: %zu of %zu characters (%zu 1 s later)\n", clip_end, sink.rx_text.size(),
			tail >= 1.0 ? clip_end_1s : sink.rx_text.size());
		if (image_path) {
			if (!sink.image.pictures) fprintf(stderr, "no picture received\n");
			else if (!write_image(image_path, sink.image)) { fprintf(stderr, "cannot write %s\n", image_path); return 1; }
			else fprintf(stderr, "picture %dx%d, %d rows received, written to %s\n", sink.image.width, sink.image.height, sink.image.rows, image_path);
		}
	}
	for (const DecodeSink::rsid_event &e : sink.rsid_heard) {
		const mode_entry *m = simpledigi::find_mode((trx_mode)e.mode);
		fprintf(stderr, "rsid: %s at %d Hz%s\n", m ? m->name : mode_info[e.mode].sname, e.freq, e.eot ? " (end of transmission)" : "");
	}
	for (const DecodeSink::proto_msg &m : sink.messages)   // FSQ, IFKP: their protocol's messages
		fprintf(stderr, "message %s: %s\n", m.kind.c_str(), m.text.c_str());
	for (const DecodeSink::sigid_mark &m : sink.sigid_marks)
		fprintf(stderr, "sigid: %s at %.0f Hz, %d%%\n", m.label.c_str(), m.freq, m.conf);
	fprintf(stderr, "final frequency %.1f Hz, metric %.0f\n", sink.last_freq, sink.last_metric);
	sink.print_counts(stderr);
	// what the modem's multi-signal scanner (the "PSK browser") heard: the rows
	// it cleared on the way (-scanclear), then those it still shows
	for (const DecodeSink::view_row &r : sink.view_cleared)
		if (r.text.size() >= 8)
			fprintf(stderr, "scan %4d Hz: %s\n", r.freq, r.text.c_str());
	for (int i = 0; i < DecodeSink::MAX_VIEW; i++)
		if (sink.view_text[i].size() >= 8)
			fprintf(stderr, "scan %4d Hz: %s\n", sink.view_freq[i], sink.view_text[i].c_str());
	return 0;
}
