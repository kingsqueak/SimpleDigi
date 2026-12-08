// modern_alone.cxx -- the proof that a modernised modem stands by itself
// (docs/MODERNISING.md). This program is linked with the modernised modems,
// their base class and the DSP library, and with nothing else: no shim, no
// fldigi modem base class, no settings, no waterfall. If a modernised modem
// reached for one of fldigi's globals, it would not link.
//
// It then does what those globals made impossible: two modems of one kind in
// one process, each with its own context. A BPSK31 signal at 1000 Hz and a
// BPSK63 signal at 1800 Hz are made by two modems, added together, and
// decoded by two more, both fed the same audio. Then the same for RTTY, with
// settings that differ: 45 baud and 170 Hz shift at 1000 Hz, 75 baud and
// 850 Hz shift at 2200 Hz, each modem reading its own settings. Then two
// SCAMPFSK signals, one sent with resync and repeated frames. Then a THROB2
// and a THRBX2 signal, one decoder printing in lower case. Then a DOMX16
// signal with secondary text and a DOMEX8 signal sent with FEC. Then an
// MT63-500S and an MT63-1KL signal, one decoder with long integration.
// Then a NAVTEX and a SITOR-B signal, the SITOR-B pair with ITA2 figures, and
// a NAVTEX transmission aborted part way; each NAVTEX decoder sends the
// transmission as one bulletin (navtex.bulletin) with the header's fields.
// Then an OLIVIA-8/250 signal sent without start tones and a 16-tone, 1 kHz
// signal from the variable mode (OLIVIA) set by its settings; a receiver
// that stood on another carrier first gives the same text as one that did not.
// Then a Cont-8/250 and a Cont-16/1K signal, one decoder printing in lower
// case. Then an MFSK16 signal with a colour picture and an MFSK32 signal with
// a grey picture at double speed, sent without a soft start; each decoder
// receives its own picture. Then a THOR8 signal with a colour picture, sent
// without a soft start, and a THOR44 signal with an avatar. Then two CW
// signals at 18 and 28 words a minute, one sent with prosigns of its own,
// decoded by three decoders, each with its own Morse table and speed.
// Then a FELDHELL signal and an FSKH245 signal sent in another font after
// idle dots, received by three decoders with different column heights, one
// in reverse video; each decoder's columns are its own open-ended picture,
// read back as text (tools/hell_ocr.cxx) with the font its settings name.
// Then two FSQ and two IFKP signals (texts, pictures, heard stations). Then a
// WEFAX IOC 576 fax and an IOC 288 fax sent with another shift, by two
// transmitters made side by side, at once on two centres; each decoder
// receives its own fax, line by line, and a transmission aborted part way
// stops.
#include <config.h>
#include <cctype>
#include <cstdio>
#include <string>
#include <vector>
#include <cstring>
#include <map>
#include <memory>
#include "psk.h"
#include "rtty.h"
#include "scamp.h"
#include "throb.h"
#include "dominoex.h"
#include "mt63.h"
#include "navtex.h"
#include "olivia.h"
#include "contestia.h"
#include "mfsk.h"
#include "thor.h"
#include "cw.h"
#include "feld.h"
#include "fsq.h"
#include "ifkp.h"
#include "wefax.h"
#include "gfft.h"
#include "audio_spectrum.h"
#include "hell_ocr.h"
#include "settings_store.h"
#include "listener.h"
#include "rsid.h"
#include "sigid.h"

namespace {

struct Sink : simpledigi::EventSink {
	std::string rx, sec, echo;
	// The protocol messages (message()): kind, text, and the fields.
	struct Message {
		std::string kind, text;
		std::map<std::string, std::string> fields;
	};
	std::vector<Message> messages;
	double wpm = 0;   // the last receive speed reported (CW)
	void cw_speed(double w) override { wpm = w; }
	// Pictures received: the last one's size, the rows that came, its pixels.
	int pictures = 0, pic_w = 0, pic_h = 0, pic_rows = 0, pic_ended = 0;
	std::vector<unsigned char> pic;
	void image_start(int w, int h) override { pictures++; pic_w = w; pic_h = h; pic_rows = 0; pic.assign((size_t)w * h * 3, 0); }
	void image_row(int row, int w, const unsigned char *rgb) override
	{
		if (w != pic_w || row < 0 || row >= pic_h) return;
		memcpy(&pic[(size_t)row * w * 3], rgb, (size_t)w * 3);
		pic_rows++;
	}
	void image_end(int, int) override { pic_ended++; hell_open = false; }
	// Hell: received columns, rows of an open-ended grey picture.
	int hell_starts = 0;
	bool hell_open = false, in_hell = false;
	hell_rx hell;
	// WEFAX: fax lines, rows of an open-ended grey picture; the longest fax is kept.
	bool in_fax = false;
	int fax_starts = 0, fax_w = 0;
	std::vector<std::vector<unsigned char>> fax, fax_longest;
	void image_start_kind(int kind, int w, int h) override
	{
		in_fax = kind == IMAGE_FAX;
		if (in_fax) { fax_starts++; fax_w = w; fax.clear(); return; }
		in_hell = kind == IMAGE_HELL;
		if (!in_hell) { image_start(w, h); return; }
		hell_starts++;
		hell_open = true;
		hell.len = w;
		hell.columns.clear();
	}
	void image_row_grey(int row, int w, const unsigned char *grey) override
	{
		if (in_fax) {
			if (w == fax_w && row == (int)fax.size()) fax.emplace_back(grey, grey + w);
			if (fax.size() > fax_longest.size()) fax_longest = fax;
			return;
		}
		if (!in_hell) { EventSink::image_row_grey(row, w, grey); return; }
		if (w == hell.len && row == (int)hell.columns.size()) hell.columns.emplace_back(grey, grey + w);
	}
	bool image_active() override { return !in_hell || hell_open; }
	void text(int channel, unsigned int c, int) override
	{
		if (channel == TEXT_RX) rx += (c >= 32 && c < 127) ? (char)c : '.';
		if (channel == TEXT_SECONDARY && c) sec += (c >= 32 && c < 127) ? (char)c : '.';
		if (channel == TEXT_ECHO) echo += c < 256 ? (char)c : '?';
	}
	void message(const char *kind, const char *text, const char *const *fields, int nfields) override
	{
		Message m;
		m.kind = kind;
		m.text = text;
		for (int i = 0; i < nfields; i++) m.fields[fields[2 * i]] = fields[2 * i + 1];
		messages.push_back(m);
	}
};
// A host with no spectrum to offer: every band is empty.
struct NoSpectrum : simpledigi::Spectrum {
	int span_hz() const override { return 4000; }
	double power(int) const override { return 0; }
	double power_density(double, double) const override { return 0; }
	double peak(double centre, int, const int (*)[2]) const override { return centre; }
	bool usb() const override { return true; }
	double dial_hz() const override { return 0; }
};
struct Text : simpledigi::TxText {
	std::string s;
	size_t at = 0;
	bool ended = false;
	int idle = 0;     // "nothing waiting" this many times before the text
	int next() override
	{
		if (idle > 0) { idle--; return NODATA; }
		if (at < s.size()) return (unsigned char)s[at++];
		if (ended) return NODATA;
		ended = true;
		return ETX;
	}
};
// A host's settings: a few named values, the rest left to the modem's defaults.
struct Settings : simpledigi::SettingsSource {
	std::vector<std::pair<const char *, int>> ints;
	std::vector<std::pair<const char *, bool>> bools;
	std::vector<std::pair<const char *, std::string>> strings;
	std::vector<std::pair<const char *, double>> doubles;
	bool get(const char *name, bool &v) const override
	{
		for (const auto &p : bools) if (!strcmp(p.first, name)) { v = p.second; return true; }
		return false;
	}
	bool get(const char *name, int &v) const override
	{
		for (const auto &p : ints) if (!strcmp(p.first, name)) { v = p.second; return true; }
		return false;
	}
	bool get(const char *name, double &v) const override
	{
		for (const auto &p : doubles) if (!strcmp(p.first, name)) { v = p.second; return true; }
		return false;
	}
	bool get(const char *name, std::string &v) const override
	{
		for (const auto &p : strings) if (!strcmp(p.first, name)) { v = p.second; return true; }
		return false;
	}
};
struct Audio : simpledigi::TxAudio {
	std::vector<double> out;
	int soft_starts = 0;
	void write(const double *s, int n) override { out.insert(out.end(), s, s + n); }
	void soft_start(int) override { soft_starts++; }
};

template <class M>
std::vector<double> transmit(trx_mode mode, double hz, const std::string &text, const Settings *settings = 0, int idle = 0,
	Audio *audio_to = 0, std::string *echo = 0)
{
	NoSpectrum spectrum;
	simpledigi::RxControls rxc;
	Sink sink;
	Text src;
	Audio own_audio;
	Audio &audio = audio_to ? *audio_to : own_audio;
	src.s = text;
	src.idle = idle;
	simpledigi::ModemContext c;
	c.settings = settings;
	c.rx = &rxc; c.spectrum = &spectrum; c.events = &sink; c.tx_text = &src; c.tx_audio = &audio;
	M m(mode, c);
	m.init();
	m.set_freq(hz);
	m.tx_init();
	for (long k = 0; k < 2000000 && m.tx_process() >= 0; k++) ;
	if (echo) *echo = sink.echo;
	return audio.out;
}

// Two RTTY modems with different settings, one stream of audio.
bool two_rtty()
{
	const std::string text1 = "CQ CQ DE FIRST SIGNAL ALPHA BRAVO 12345";
	const std::string text2 = "SECOND SIGNAL ZULU YANKEE XRAY 67890";
	Settings fast;   // 75 baud, 850 Hz shift
	fast.ints = { { "rtty_baud", 4 }, { "rtty_shift", 9 } };
	std::vector<double> a = transmit<rtty>(MODE_RTTY, 1000, text1), b = transmit<rtty>(MODE_RTTY, 2200, text2, &fast);
	if (a.empty() || b.empty()) { fprintf(stderr, "an RTTY modem transmitted nothing\n"); return false; }
	std::vector<double> mix((std::max(a.size(), b.size()) + 8000 + 511) / 512 * 512, 0.0);
	for (size_t i = 0; i < a.size(); i++) mix[i] += 0.5 * a[i];
	for (size_t i = 0; i < b.size(); i++) mix[i] += 0.5 * b[i];

	NoSpectrum spectrum;
	// RTTY's S/N comes from the spectrum; an empty one reads as a very weak
	// signal (fldigi puts the noise at 100 times the signal when it reads
	// none), which a squelch would hold shut. So the squelch is off for the
	// two that have that spectrum, and on for the one that has none.
	simpledigi::RxControls rxc, rx3;
	rxc.squelch = false;
	Sink sink1, sink2, sink3;
	simpledigi::ModemContext c1, c2, c3;
	c1.rx = c2.rx = &rxc;
	c3.rx = &rx3;
	c1.spectrum = c2.spectrum = &spectrum;   // c3: no spectrum service at all
	c1.events = &sink1;
	c2.events = &sink2;
	c3.events = &sink3;
	c2.settings = &fast;
	rtty m1(MODE_RTTY, c1), m2(MODE_RTTY, c2), m3(MODE_RTTY, c3);
	m1.init(); m1.set_freq(1000); m1.rx_init();
	m2.init(); m2.set_freq(2200); m2.rx_init();
	m3.init(); m3.set_freq(1000); m3.rx_init();
	for (size_t i = 0; i < mix.size(); i += 512) {
		m1.rx_process(&mix[i], 512);
		m2.rx_process(&mix[i], 512);
		m3.rx_process(&mix[i], 512);
	}
	printf("RTTY decoder 1, 45/170 at 1000 Hz: [%s]\n", sink1.rx.c_str());
	printf("RTTY decoder 2, 75/850 at 2200 Hz: [%s]\n", sink2.rx.c_str());
	printf("RTTY decoder 3, no spectrum, at 1000 Hz: [%s]\n", sink3.rx.c_str());
	bool ok = sink1.rx.find(text1) != std::string::npos && sink2.rx.find(text2) != std::string::npos
		&& sink3.rx.find(text1) != std::string::npos
		&& sink1.rx.find("ZULU") == std::string::npos && sink2.rx.find("ALPHA") == std::string::npos;
	if (!ok) fprintf(stderr, "the RTTY decoders did not each decode their own signal\n");
	return ok;
}

// Two SCAMPFSK modems, one stream of audio. SCAMP's settings are for
// transmit only (resync and repeated frames), so the two transmitters differ
// and the decoders do not; a third decoder has no spectrum service.
bool two_scamp()
{
	const std::string text1 = "CQ CQ DE FIRST SIGNAL ALPHA 12345";
	const std::string text2 = "SECOND SIGNAL ZULU 67890";
	Settings slow;   // two resync frames before each character, each frame twice
	slow.ints = { { "ScampResync", 2 }, { "ScampRepeat", 2 } };
	std::vector<double> a = transmit<scamp>(MODE_SCAMPFSK, 1000, text1), b = transmit<scamp>(MODE_SCAMPFSK, 2000, text2, &slow);
	if (a.empty() || b.empty()) { fprintf(stderr, "a SCAMP modem transmitted nothing\n"); return false; }
	std::vector<double> plain = transmit<scamp>(MODE_SCAMPFSK, 2000, text2);
	if (b.size() <= plain.size()) { fprintf(stderr, "ScampResync and ScampRepeat did not lengthen the transmission\n"); return false; }
	std::vector<double> mix((std::max(a.size(), b.size()) + 8000 + 511) / 512 * 512, 0.0);
	for (size_t i = 0; i < a.size(); i++) mix[i] += 0.5 * a[i];
	for (size_t i = 0; i < b.size(); i++) mix[i] += 0.5 * b[i];

	NoSpectrum spectrum;
	simpledigi::RxControls rxc;
	Sink sink1, sink2, sink3;
	simpledigi::ModemContext c1, c2, c3;
	c1.rx = c2.rx = c3.rx = &rxc;
	c1.spectrum = c2.spectrum = &spectrum;   // c3: no spectrum service at all
	c1.events = &sink1;
	c2.events = &sink2;
	c3.events = &sink3;
	scamp m1(MODE_SCAMPFSK, c1), m2(MODE_SCAMPFSK, c2), m3(MODE_SCAMPFSK, c3);
	m1.init(); m1.set_freq(1000); m1.rx_init();
	m2.init(); m2.set_freq(2000); m2.rx_init();
	m3.init(); m3.set_freq(1000); m3.rx_init();
	for (size_t i = 0; i < mix.size(); i += 512) {
		m1.rx_process(&mix[i], 512);
		m2.rx_process(&mix[i], 512);
		m3.rx_process(&mix[i], 512);
	}
	printf("SCAMPFSK decoder 1 at 1000 Hz: [%s]\n", sink1.rx.c_str());
	printf("SCAMPFSK decoder 2 at 2000 Hz (resync 2, repeat 2): [%s]\n", sink2.rx.c_str());
	printf("SCAMPFSK decoder 3, no spectrum, at 1000 Hz: [%s]\n", sink3.rx.c_str());
	bool ok = sink1.rx.find(text1) != std::string::npos && sink2.rx.find(text2) != std::string::npos
		&& sink3.rx.find(text1) != std::string::npos
		&& sink1.rx.find("ZULU") == std::string::npos && sink2.rx.find("ALPHA") == std::string::npos;
	if (!ok) fprintf(stderr, "the SCAMP decoders did not each decode their own signal\n");
	return ok;
}

// A THROB2 and a THRBX2 modem, one stream of audio: two modes of the one
// modem, each decoder keeping its own symbol state. The second decoder reads
// rx_lowercase, the first does not; a third has no spectrum service.
bool two_throb()
{
	const std::string text1 = "CQ DE FIRST ALPHA 12345";
	const std::string text2 = "SECOND ZULU 67890";
	std::vector<double> a = transmit<throb>(MODE_THROB2, 1000, text1), b = transmit<throb>(MODE_THROBX2, 2000, text2);
	if (a.empty() || b.empty()) { fprintf(stderr, "a Throb modem transmitted nothing\n"); return false; }
	std::vector<double> mix((std::max(a.size(), b.size()) + 8000 + 511) / 512 * 512, 0.0);
	for (size_t i = 0; i < a.size(); i++) mix[i] += 0.5 * a[i];
	for (size_t i = 0; i < b.size(); i++) mix[i] += 0.5 * b[i];

	NoSpectrum spectrum;
	simpledigi::RxControls rxc;
	Settings lower;
	lower.bools = { { "rx_lowercase", true } };
	Sink sink1, sink2, sink3;
	simpledigi::ModemContext c1, c2, c3;
	c1.rx = c2.rx = c3.rx = &rxc;
	c1.spectrum = c2.spectrum = &spectrum;   // c3: no spectrum service at all
	c2.settings = &lower;
	c1.events = &sink1;
	c2.events = &sink2;
	c3.events = &sink3;
	throb m1(MODE_THROB2, c1), m2(MODE_THROBX2, c2), m3(MODE_THROB2, c3);
	m1.init(); m1.set_freq(1000); m1.rx_init();
	m2.init(); m2.set_freq(2000); m2.rx_init();
	m3.init(); m3.set_freq(1000); m3.rx_init();
	for (size_t i = 0; i < mix.size(); i += 512) {
		m1.rx_process(&mix[i], 512);
		m2.rx_process(&mix[i], 512);
		m3.rx_process(&mix[i], 512);
	}
	printf("THROB2 decoder 1 at 1000 Hz: [%s]\n", sink1.rx.c_str());
	printf("THRBX2 decoder 2 at 2000 Hz (rx_lowercase): [%s]\n", sink2.rx.c_str());
	printf("THROB2 decoder 3, no spectrum, at 1000 Hz: [%s]\n", sink3.rx.c_str());
	std::string want2 = text2;
	for (char &ch : want2) ch = (char)tolower((unsigned char)ch);
	bool ok = sink1.rx.find(text1) != std::string::npos && sink2.rx.find(want2) != std::string::npos
		&& sink3.rx.find(text1) != std::string::npos
		&& sink1.rx.find("ZULU") == std::string::npos && sink2.rx.find("alpha") == std::string::npos;
	if (!ok) fprintf(stderr, "the Throb decoders did not each decode their own signal\n");
	return ok;
}

// A DOMX16 and a DOMEX8 modem, one stream of audio (both modes run at 8 kHz).
// The DOMX16 transmitter sends its secondary text while it waits for the
// text; the DOMEX8 one sends with MultiPSK's FEC, and only its decoder reads
// DOMINOEX_FEC. A third decoder has no spectrum service.
bool two_dominoex()
{
	const std::string text1 = "CQ DE FIRST alpha 12345";
	const std::string text2 = "SECOND ZULU 67890 ";   // FEC: capitals; the last character is lost in the flush
	Settings sec, fec;
	sec.strings = { { "secText", "SIDE CHANNEL " } };
	fec.bools = { { "DOMINOEX_FEC", true } };
	std::vector<double> a = transmit<dominoex>(MODE_DOMINOEX16, 1000, text1, &sec, 30),
		b = transmit<dominoex>(MODE_DOMINOEX8, 2000, text2, &fec);
	if (a.empty() || b.empty()) { fprintf(stderr, "a DominoEX modem transmitted nothing\n"); return false; }
	std::vector<double> mix((std::max(a.size(), b.size()) + 8000 + 511) / 512 * 512, 0.0);
	for (size_t i = 0; i < a.size(); i++) mix[i] += 0.5 * a[i];
	for (size_t i = 0; i < b.size(); i++) mix[i] += 0.5 * b[i];

	NoSpectrum spectrum;
	simpledigi::RxControls rxc;
	Sink sink1, sink2, sink3;
	simpledigi::ModemContext c1, c2, c3;
	c1.rx = c2.rx = c3.rx = &rxc;
	c1.spectrum = c2.spectrum = &spectrum;   // c3: no spectrum service at all
	c2.settings = &fec;
	c1.events = &sink1;
	c2.events = &sink2;
	c3.events = &sink3;
	dominoex m1(MODE_DOMINOEX16, c1), m2(MODE_DOMINOEX8, c2), m3(MODE_DOMINOEX16, c3);
	m1.init(); m1.set_freq(1000); m1.rx_init();
	m2.init(); m2.set_freq(2000); m2.rx_init();
	m3.init(); m3.set_freq(1000); m3.rx_init();
	for (size_t i = 0; i < mix.size(); i += 512) {
		m1.rx_process(&mix[i], 512);
		m2.rx_process(&mix[i], 512);
		m3.rx_process(&mix[i], 512);
	}
	printf("DOMX16 decoder 1 at 1000 Hz: [%s], secondary [%s]\n", sink1.rx.c_str(), sink1.sec.c_str());
	printf("DOMEX8 decoder 2 at 2000 Hz (FEC): [%s]\n", sink2.rx.c_str());
	printf("DOMX16 decoder 3, no spectrum, at 1000 Hz: [%s]\n", sink3.rx.c_str());
	bool ok = sink1.rx.find(text1) != std::string::npos && sink1.sec.find("SIDE CHANNEL SIDE") != std::string::npos
		&& sink2.rx.find("SECOND ZULU 67890") != std::string::npos && sink3.rx.find(text1) != std::string::npos
		&& sink1.rx.find("ZULU") == std::string::npos && sink2.rx.find("ALPHA") == std::string::npos;
	if (!ok) fprintf(stderr, "the DominoEX decoders did not each decode their own signal\n");
	return ok;
}

// Quiet noise (about -100 dBFS) from a fixed seed: Olivia's decoder divides
// 0 by 0 on digital silence (compat/HOOKS.md).
void add_quiet(std::vector<double> &v)
{
	unsigned long x = 12345;
	for (double &d : v) { x = x * 1103515245 + 12345; d += 1e-5 * ((double)((x >> 8) & 0xffff) / 32768.0 - 1.0); }
}

// Two Olivia modems, one stream of audio. The OLIVIA-8/250 transmitter sends
// no start and stop tones (shorter by their 2 x 1 s than one that does); the
// other signal is the variable mode, OLIVIA, made 16 tones and 1 kHz by its
// settings, with a Latin-1 letter (8-bit), sent 180 Hz above where its
// decoders listen: inside the tune margin (8 tone spacings, 250 Hz). A third
// decoder has no spectrum. A fourth, like the second, first stands at 600 Hz
// and receives a block there before it is moved to 2000 Hz: it must print
// what the second prints. (Jalocha's receiver narrows the margin to fit below
// a low carrier, there to 125 Hz; fldigi kept it narrowed after a move.)
bool two_olivia()
{
	const std::string text1 = "CQ DE FIRST alpha 12345";
	const std::string text2 = "SECOND zulu 67890 caf\xe9 end";
	Settings notones, var;
	notones.bools = { { "olivia_start_tones", false } };
	var.ints = { { "oliviatones", 3 }, { "oliviabw", 3 } };
	var.bools = { { "olivia_reset_fec", true } };
	std::vector<double> a = transmit<olivia>(MODE_OLIVIA_8_250, 800, text1, &notones),
		a_tones = transmit<olivia>(MODE_OLIVIA_8_250, 800, text1),
		b = transmit<olivia>(MODE_OLIVIA, 2180, text2, &var);   // 180 Hz above the decoders
	if (a.empty() || b.empty()) { fprintf(stderr, "an Olivia modem transmitted nothing\n"); return false; }
	bool ok = a_tones.size() >= a.size() + 8000;
	if (!ok) fprintf(stderr, "olivia_start_tones made no difference (%zu and %zu samples)\n", a.size(), a_tones.size());
	std::vector<double> mix((std::max(a.size(), b.size()) + 12 * 8000 + 511) / 512 * 512, 0.0);
	for (size_t i = 0; i < a.size(); i++) mix[i] += 0.5 * a[i];
	for (size_t i = 0; i < b.size(); i++) mix[i] += 0.5 * b[i];
	add_quiet(mix);

	NoSpectrum spectrum;
	simpledigi::RxControls rxc;
	Sink sink1, sink2, sink3, sink4;
	simpledigi::ModemContext c1, c2, c3, c4;
	c1.rx = c2.rx = c3.rx = c4.rx = &rxc;
	c1.spectrum = c2.spectrum = c4.spectrum = &spectrum;   // c3: no spectrum service at all
	c2.settings = c4.settings = &var;
	c1.events = &sink1;
	c2.events = &sink2;
	c3.events = &sink3;
	c4.events = &sink4;
	olivia m1(MODE_OLIVIA_8_250, c1), m2(MODE_OLIVIA, c2), m3(MODE_OLIVIA_8_250, c3), m4(MODE_OLIVIA, c4);
	m1.init(); m1.set_freq(800); m1.rx_init();
	m2.init(); m2.set_freq(2000); m2.rx_init();
	m3.init(); m3.set_freq(800); m3.rx_init();
	m4.init(); m4.set_freq(600); m4.rx_init();
	std::vector<double> quiet(512, 0.0);
	add_quiet(quiet);
	m4.rx_process(&quiet[0], 512);
	m4.set_freq(2000); m4.rx_init();
	for (size_t i = 0; i < mix.size(); i += 512) {
		m1.rx_process(&mix[i], 512);
		m2.rx_process(&mix[i], 512);
		m3.rx_process(&mix[i], 512);
		m4.rx_process(&mix[i], 512);
	}
	printf("OLIVIA-8/250 decoder 1 at 800 Hz: [%s]\n", sink1.rx.c_str());
	printf("OLIVIA (16/1K by its settings) decoder 2 at 2000 Hz, signal at 2180 Hz: [%s]\n", sink2.rx.c_str());
	printf("OLIVIA-8/250 decoder 3, no spectrum, at 800 Hz: [%s]\n", sink3.rx.c_str());
	printf("OLIVIA decoder 4, first at 600 Hz, at 2000 Hz: [%s]\n", sink4.rx.c_str());
	if (!(sink1.rx.find(text1) != std::string::npos && sink2.rx.find("SECOND zulu 67890 caf. end") != std::string::npos
		&& sink3.rx.find(text1) != std::string::npos
		&& sink1.rx.find("zulu") == std::string::npos && sink2.rx.find("alpha") == std::string::npos)) {
		fprintf(stderr, "the Olivia decoders did not each decode their own signal\n");
		ok = false;
	}
	if (sink4.rx != sink2.rx) {
		fprintf(stderr, "an Olivia receiver that stood at 600 Hz first printed something else\n");
		ok = false;
	}
	return ok;
}

// Two Contestia modems, one stream of audio: a Cont-8/250 signal sent without
// start tones and a Cont-16/1K signal 180 Hz above its decoder (inside the
// tune margin). The second decoder reads rx_lowercase; a third has no
// spectrum. Contestia's alphabet has no lower case: it sends capitals.
bool two_contestia()
{
	const std::string text1 = "CQ DE FIRST ALPHA 12345";
	const std::string text2 = "SECOND ZULU 67890";
	Settings notones, lower;
	notones.bools = { { "contestia_start_tones", false } };
	lower.bools = { { "rx_lowercase", true } };
	std::string echo;
	std::vector<double> a = transmit<contestia>(MODE_CONTESTIA_8_250, 800, text1, &notones),
		a_tones = transmit<contestia>(MODE_CONTESTIA_8_250, 800, text1),
		b = transmit<contestia>(MODE_CONTESTIA_16_1000, 2180, "second zulu 67890", 0, 0, 0, &echo);
	if (a.empty() || b.empty()) { fprintf(stderr, "a Contestia modem transmitted nothing\n"); return false; }
	bool ok = a_tones.size() >= a.size() + 8000;
	if (!ok) fprintf(stderr, "contestia_start_tones made no difference (%zu and %zu samples)\n", a.size(), a_tones.size());
	if (echo.find(text2) == std::string::npos) { fprintf(stderr, "the Contestia echo is not in capitals: [%s]\n", echo.c_str()); ok = false; }
	std::vector<double> mix((std::max(a.size(), b.size()) + 12 * 8000 + 511) / 512 * 512, 0.0);
	for (size_t i = 0; i < a.size(); i++) mix[i] += 0.5 * a[i];
	for (size_t i = 0; i < b.size(); i++) mix[i] += 0.5 * b[i];
	add_quiet(mix);

	NoSpectrum spectrum;
	simpledigi::RxControls rxc;
	Sink sink1, sink2, sink3;
	simpledigi::ModemContext c1, c2, c3;
	c1.rx = c2.rx = c3.rx = &rxc;
	c1.spectrum = c2.spectrum = &spectrum;   // c3: no spectrum service at all
	c2.settings = &lower;
	c1.events = &sink1;
	c2.events = &sink2;
	c3.events = &sink3;
	contestia m1(MODE_CONTESTIA_8_250, c1), m2(MODE_CONTESTIA_16_1000, c2), m3(MODE_CONTESTIA_8_250, c3);
	m1.init(); m1.set_freq(800); m1.rx_init();
	m2.init(); m2.set_freq(2000); m2.rx_init();
	m3.init(); m3.set_freq(800); m3.rx_init();
	for (size_t i = 0; i < mix.size(); i += 512) {
		m1.rx_process(&mix[i], 512);
		m2.rx_process(&mix[i], 512);
		m3.rx_process(&mix[i], 512);
	}
	printf("Cont-8/250 decoder 1 at 800 Hz: [%s]\n", sink1.rx.c_str());
	printf("Cont-16/1K decoder 2 at 2000 Hz (lower case), signal at 2180 Hz: [%s]\n", sink2.rx.c_str());
	printf("Cont-8/250 decoder 3, no spectrum, at 800 Hz: [%s]\n", sink3.rx.c_str());
	if (!(sink1.rx.find(text1) != std::string::npos && sink2.rx.find("second zulu 67890") != std::string::npos
		&& sink3.rx.find(text1) != std::string::npos
		&& sink1.rx.find("ZULU") == std::string::npos && sink2.rx.find("alpha") == std::string::npos)) {
		fprintf(stderr, "the Contestia decoders did not each decode their own signal\n");
		ok = false;
	}
	return ok;
}

// An MT63-500S and an MT63-1KL modem, one stream of audio. The 500S
// transmitter sends no start tones, so its signal is shorter by their 4 s;
// the 1KL decoder reads long integration. A third decoder has no spectrum
// service. MT63's interleaver holds the last characters until it has had
// some seconds of silence after the signal.
bool two_mt63()
{
	const std::string text1 = "CQ DE FIRST alpha 12345";
	const std::string text2 = "SECOND zulu 67890";
	Settings notones, integ;
	notones.bools = { { "mt63_usetones", false } };
	integ.bools = { { "mt63_rx_integration", true } };
	std::vector<double> a = transmit<mt63>(MODE_MT63_500S, 800, text1, &notones),
		a_tones = transmit<mt63>(MODE_MT63_500S, 800, text1),
		b = transmit<mt63>(MODE_MT63_1000L, 2000, text2);
	if (a.empty() || b.empty()) { fprintf(stderr, "an MT63 modem transmitted nothing\n"); return false; }
	bool ok = a_tones.size() >= a.size() + 3 * 8000;
	if (!ok) fprintf(stderr, "mt63_usetones made no difference (%zu and %zu samples)\n", a.size(), a_tones.size());
	std::vector<double> mix((std::max(a.size(), b.size()) + 10 * 8000 + 511) / 512 * 512, 0.0);
	for (size_t i = 0; i < a.size(); i++) mix[i] += 0.5 * a[i];
	for (size_t i = 0; i < b.size(); i++) mix[i] += 0.5 * b[i];

	NoSpectrum spectrum;
	simpledigi::RxControls rxc;
	Sink sink1, sink2, sink3;
	simpledigi::ModemContext c1, c2, c3;
	c1.rx = c2.rx = c3.rx = &rxc;
	c1.spectrum = c2.spectrum = &spectrum;   // c3: no spectrum service at all
	c2.settings = &integ;
	c1.events = &sink1;
	c2.events = &sink2;
	c3.events = &sink3;
	mt63 m1(MODE_MT63_500S, c1), m2(MODE_MT63_1000L, c2), m3(MODE_MT63_500S, c3);
	m1.init(); m1.set_freq(800); m1.rx_init();
	m2.init(); m2.set_freq(2000); m2.rx_init();
	m3.init(); m3.set_freq(800); m3.rx_init();
	for (size_t i = 0; i < mix.size(); i += 512) {
		m1.rx_process(&mix[i], 512);
		m2.rx_process(&mix[i], 512);
		m3.rx_process(&mix[i], 512);
	}
	printf("MT63-500S decoder 1 at 800 Hz: [%s]\n", sink1.rx.c_str());
	printf("MT63-1KL decoder 2 at 2000 Hz (long integration): [%s]\n", sink2.rx.c_str());
	printf("MT63-500S decoder 3, no spectrum, at 800 Hz: [%s]\n", sink3.rx.c_str());
	if (!(sink1.rx.find(text1) != std::string::npos && sink2.rx.find(text2) != std::string::npos
		&& sink3.rx.find(text1) != std::string::npos
		&& sink1.rx.find("zulu") == std::string::npos && sink2.rx.find("alpha") == std::string::npos)) {
		fprintf(stderr, "the MT63 decoders did not each decode their own signal\n");
		ok = false;
	}
	return ok;
}

// A NAVTEX and a SITOR-B modem, one stream of audio at 11025 Hz. The
// SITOR-B pair uses ITA2 figures, which have '=' and '+' (US TTY's have
// neither); a third decoder, NAVTEX, has no spectrum service. NAVTEX sends a
// whole transmission in one tx_process() call: an abort part way must end it.
struct AbortingAudio : Audio {
	size_t limit = 0;
	bool aborted() const override { return out.size() >= limit; }
};
bool two_navtex()
{
	const std::string text1 = "CQ DE FIRST ALPHA 12345";
	const std::string text2 = "SECOND ZULU 6+7=13";
	Settings ita2;
	ita2.bools = { { "ITA2", true } };
	std::string echo1;
	std::vector<double> a = transmit<navtex>(MODE_NAVTEX, 800, text1, 0, 0, 0, &echo1),
		b = transmit<navtex>(MODE_SITORB, 2000, text2, &ita2);
	if (a.empty() || b.empty()) { fprintf(stderr, "a NAVTEX modem transmitted nothing\n"); return false; }
	bool ok = true;
	// The text is echoed as sent; fldigi echoed the ETX that ended it as well.
	if (echo1 != text1) { fprintf(stderr, "NAVTEX echoed [%s], not the text\n", echo1.c_str()); ok = false; }
	AbortingAudio aborting;
	aborting.limit = 11025;   // one second
	transmit<navtex>(MODE_NAVTEX, 800, text1, 0, 0, &aborting);
	if (aborting.out.size() > aborting.limit + 1024) {
		fprintf(stderr, "NAVTEX went on after an abort: %zu samples, the whole is %zu\n", aborting.out.size(), a.size());
		ok = false;
	}
	std::vector<double> mix((std::max(a.size(), b.size()) + 11025 + 511) / 512 * 512, 0.0);
	for (size_t i = 0; i < a.size(); i++) mix[i] += 0.5 * a[i];
	for (size_t i = 0; i < b.size(); i++) mix[i] += 0.5 * b[i];

	NoSpectrum spectrum;
	simpledigi::RxControls rxc;
	Sink sink1, sink2, sink3;
	simpledigi::ModemContext c1, c2, c3;
	c1.rx = c2.rx = c3.rx = &rxc;
	c1.spectrum = c2.spectrum = &spectrum;   // c3: no spectrum service at all
	c2.settings = &ita2;
	c1.events = &sink1;
	c2.events = &sink2;
	c3.events = &sink3;
	navtex m1(MODE_NAVTEX, c1), m2(MODE_SITORB, c2), m3(MODE_NAVTEX, c3);
	m1.init(); m1.set_freq(800); m1.rx_init();
	m2.init(); m2.set_freq(2000); m2.rx_init();
	m3.init(); m3.set_freq(800); m3.rx_init();
	for (size_t i = 0; i < mix.size(); i += 512) {
		m1.rx_process(&mix[i], 512);
		m2.rx_process(&mix[i], 512);
		m3.rx_process(&mix[i], 512);
	}
	printf("NAVTEX decoder 1 at 800 Hz: [%s]\n", sink1.rx.c_str());
	printf("SITOR-B decoder 2 at 2000 Hz (ITA2): [%s]\n", sink2.rx.c_str());
	printf("NAVTEX decoder 3, no spectrum, at 800 Hz: [%s]\n", sink3.rx.c_str());
	if (!(sink1.rx.find(text1) != std::string::npos && sink2.rx.find("ZULU 6+7=1") != std::string::npos
		&& sink3.rx.find(text1) != std::string::npos
		&& sink1.rx.find("ZULU") == std::string::npos && sink2.rx.find("ALPHA") == std::string::npos)) {
		fprintf(stderr, "the NAVTEX decoders did not each decode their own signal\n");
		ok = false;
	}
	// The NAVTEX transmission is one bulletin, "ZCZC ZI01" ... "NNNN": the
	// first modem's first message (origin Z, subject I, number 01), whole.
	// SITOR-B has no header and no trailer, so no bulletin.
	const std::map<std::string, std::string> want = {
		{ "id", "ZI01" }, { "origin", "Z" }, { "subject", "I" }, { "subjectText", "Not used" },
		{ "number", "01" }, { "lostHeader", "0" }, { "lostTrailer", "0" }, { "timedOut", "0" } };
	for (Sink *s : { &sink1, &sink3 }) {
		const Sink::Message *m = s->messages.size() == 1 ? &s->messages[0] : 0;
		if (m) printf("NAVTEX bulletin: %s [%s] id=%s subjectText=%s\n", m->kind.c_str(), m->text.c_str(),
			m->fields.count("id") ? m->fields.at("id").c_str() : "-",
			m->fields.count("subjectText") ? m->fields.at("subjectText").c_str() : "-");
		if (!m || m->kind != "navtex.bulletin" || m->text != text1 || m->fields != want) {
			fprintf(stderr, "a NAVTEX decoder sent %zu messages, not the one bulletin with its fields\n", s->messages.size());
			ok = false;
		}
	}
	if (!sink2.messages.empty()) {
		fprintf(stderr, "the SITOR-B decoder sent %zu messages, not none\n", sink2.messages.size());
		ok = false;
	}
	return ok;
}

// A test card: colour bars over a ramp, w x h, RGB.
std::vector<unsigned char> test_card(int w, int h)
{
	static const unsigned char bars[8][3] = { { 255, 255, 255 }, { 255, 255, 0 }, { 0, 255, 255 }, { 0, 255, 0 },
		{ 255, 0, 255 }, { 255, 0, 0 }, { 0, 0, 255 }, { 0, 0, 0 } };
	std::vector<unsigned char> v;
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++)
			for (int c = 0; c < 3; c++)
				v.push_back(y < h / 2 ? bars[x * 8 / w][c] : (unsigned char)(x * 255 / (w - 1)));
	return v;
}
// The mean difference per byte between two pictures of one size.
double picture_difference(const std::vector<unsigned char> &a, const std::vector<unsigned char> &b)
{
	if (a.size() != b.size() || a.empty()) return 1e9;
	double d = 0;
	for (size_t i = 0; i < a.size(); i++) d += std::abs((int)a[i] - (int)b[i]);
	return d / a.size();
}

// MFSK can send pictures faster; THOR's speed is fixed.
template <class M> void picture_speed(M &, int) {}
void picture_speed(mfsk &m, int spp) { m.set_picture_speed(spp); }

// Sends a picture, then text, as a host does: send_picture() after tx_init().
template <class M>
std::vector<double> transmit_picture(trx_mode mode, double hz, const std::string &text, const std::vector<unsigned char> &img,
	int w, int h, bool grey, int spp, const Settings *settings, Audio &audio)
{
	NoSpectrum spectrum;
	simpledigi::RxControls rxc;
	Sink sink;
	Text src;
	src.s = text;
	simpledigi::ModemContext c;
	c.settings = settings;
	c.rx = &rxc; c.spectrum = &spectrum; c.events = &sink; c.tx_text = &src; c.tx_audio = &audio;
	M m(mode, c);
	m.init();
	m.set_freq(hz);
	if (spp) picture_speed(m, spp);
	m.tx_init();
	if (!m.send_picture(img.data(), w, h, grey)) return {};
	for (long k = 0; k < 2000000 && m.tx_process() >= 0; k++) ;
	return audio.out;
}

// Two MFSK modems, one stream of audio. The MFSK16 transmitter sends a colour
// test card, the MFSK32 one a grey card at double speed (4 samples a pixel),
// without a soft start (softMFSK off). The decoders, MFSK16 at 800 Hz and
// MFSK32 at 2000 Hz, each receive their own picture and text; a third
// (MFSK16, no spectrum, AFC time constant 8) prints what the first prints.
bool two_mfsk()
{
	const std::string text1 = "first alpha 12345";
	const std::string text2 = "second zulu 67890 caf\xe9";
	const int W = 24, H = 12;
	std::vector<unsigned char> card = test_card(W, H), grey(card.size());
	for (size_t i = 0; i < card.size(); i += 3)
		grey[i] = grey[i + 1] = grey[i + 2] = (31 * card[i] + 61 * card[i + 1] + 8 * card[i + 2]) / 100;
	Settings nosoft, avg;
	nosoft.bools = { { "softMFSK", false } };
	avg.ints = { { "mfsk_avg", 8 } };
	Audio audio_a, audio_b;
	std::vector<double> a = transmit_picture<mfsk>(MODE_MFSK16, 800, text1, card, W, H, false, 0, 0, audio_a),
		b = transmit_picture<mfsk>(MODE_MFSK32, 2000, text2, card, W, H, true, 4, &nosoft, audio_b);
	if (a.empty() || b.empty()) { fprintf(stderr, "an MFSK modem transmitted nothing\n"); return false; }
	bool ok = true;
	if (audio_a.soft_starts != 1 || audio_b.soft_starts != 0) {
		fprintf(stderr, "MFSK soft starts: %d and %d, wanted 1 and 0 (softMFSK off)\n", audio_a.soft_starts, audio_b.soft_starts);
		ok = false;
	}
	std::vector<double> mix((std::max(a.size(), b.size()) + 4 * 8000 + 511) / 512 * 512, 0.0);
	for (size_t i = 0; i < a.size(); i++) mix[i] += 0.5 * a[i];
	for (size_t i = 0; i < b.size(); i++) mix[i] += 0.5 * b[i];
	add_quiet(mix);

	NoSpectrum spectrum;
	simpledigi::RxControls rxc;
	Sink sink1, sink2, sink3;
	simpledigi::ModemContext c1, c2, c3;
	c1.rx = c2.rx = c3.rx = &rxc;
	c1.spectrum = c2.spectrum = &spectrum;   // c3: no spectrum service at all
	c3.settings = &avg;
	c1.events = &sink1;
	c2.events = &sink2;
	c3.events = &sink3;
	mfsk m1(MODE_MFSK16, c1), m2(MODE_MFSK32, c2), m3(MODE_MFSK16, c3);
	m1.init(); m1.set_freq(800); m1.rx_init();
	m2.init(); m2.set_freq(2000); m2.rx_init();
	m3.init(); m3.set_freq(800); m3.rx_init();
	for (size_t i = 0; i < mix.size(); i += 512) {
		m1.rx_process(&mix[i], 512);
		m2.rx_process(&mix[i], 512);
		m3.rx_process(&mix[i], 512);
	}
	double d1 = picture_difference(sink1.pic, card), d2 = picture_difference(sink2.pic, grey);
	printf("MFSK16 decoder 1 at 800 Hz: [%s], picture %dx%d, %d rows, difference %.1f\n", sink1.rx.c_str(), sink1.pic_w, sink1.pic_h, sink1.pic_rows, d1);
	printf("MFSK32 decoder 2 at 2000 Hz: [%s], picture %dx%d, %d rows, difference %.1f\n", sink2.rx.c_str(), sink2.pic_w, sink2.pic_h, sink2.pic_rows, d2);
	printf("MFSK16 decoder 3, no spectrum, mfsk_avg 8, at 800 Hz: [%s]\n", sink3.rx.c_str());
	// The picture goes before the first character of the text, and no
	// character is lost to it (fldigi dropped the one it had taken from the
	// text when the picture began; S4g: compat/HOOKS.md, MFSK).
	if (!(sink1.rx.find(text1) != std::string::npos && sink2.rx.find("second zulu 67890 caf.") != std::string::npos
		&& sink3.rx.find(text1) != std::string::npos
		&& sink1.rx.find("zulu") == std::string::npos && sink2.rx.find("alpha") == std::string::npos)) {
		fprintf(stderr, "the MFSK decoders did not each decode their own signal\n");
		ok = false;
	}
	if (sink1.pictures != 1 || sink2.pictures != 1 || sink1.pic_ended != 1 || sink2.pic_ended != 1
		|| sink1.pic_rows != H || sink2.pic_rows != H || d1 > 40 || d2 > 40) {
		fprintf(stderr, "the MFSK decoders did not each receive their own picture\n");
		ok = false;
	}
	return ok;
}

// Two THOR modems, one stream of audio. The THOR8 transmitter sends a colour
// test card of THOR's smallest size (59 x 74), then text, without a soft start
// (softTHOR off); the THOR44 one sends an avatar (the same size, its own
// header). An avatar sent without the soft start is not received: the stop
// tone before it is what gives the receiver time to read its header (as in
// fldigi). The decoders, THOR8 at 800 Hz and THOR44 at 2000 Hz, each receive
// their own picture and text; a third (THOR8, no spectrum, its own settings
// object) prints what the first prints. (It ran with slowcpu off, five paths,
// until S4h took that setting out.) (A picture lands in place only in some THOR
// modes, THOR8 and THOR44 among them: compat/HOOKS.md, THOR.)
bool two_thor()
{
	const std::string text1 = "first alpha 12345";
	const std::string text2 = "second zulu 67890 caf\xe9";
	const int W = 59, H = 74;
	std::vector<unsigned char> card = test_card(W, H);
	Settings nosoft, own;
	nosoft.bools = { { "softTHOR", false } };
	Audio audio_a, audio_b;
	std::vector<double> a = transmit_picture<thor>(MODE_THOR8, 800, text1, card, W, H, false, 0, &nosoft, audio_a), b;
	{
		NoSpectrum spectrum;
		simpledigi::RxControls rxc;
		Sink sink;
		Text src;
		src.s = text2;
		simpledigi::ModemContext c;
		c.rx = &rxc; c.spectrum = &spectrum; c.events = &sink; c.tx_text = &src; c.tx_audio = &audio_b;
		thor m(MODE_THOR44, c);
		m.init();
		m.set_freq(2000);
		m.tx_init();
		m.send_avatar(card.data());
		for (long k = 0; k < 2000000 && m.tx_process() >= 0; k++) ;
		b = audio_b.out;
	}
	if (a.empty() || b.empty()) { fprintf(stderr, "a THOR modem transmitted nothing\n"); return false; }
	bool ok = true;
	if (audio_a.soft_starts != 0 || audio_b.soft_starts != 1) {
		fprintf(stderr, "THOR soft starts: %d and %d, wanted 0 (softTHOR off) and 1\n", audio_a.soft_starts, audio_b.soft_starts);
		ok = false;
	}
	std::vector<double> mix((std::max(a.size(), b.size()) + 4 * 8000 + 511) / 512 * 512, 0.0);
	for (size_t i = 0; i < a.size(); i++) mix[i] += 0.5 * a[i];
	for (size_t i = 0; i < b.size(); i++) mix[i] += 0.5 * b[i];
	add_quiet(mix);

	NoSpectrum spectrum;
	simpledigi::RxControls rxc;
	Sink sink1, sink2, sink3;
	simpledigi::ModemContext c1, c2, c3;
	c1.rx = c2.rx = c3.rx = &rxc;
	c1.spectrum = c2.spectrum = &spectrum;   // c3: no spectrum service at all
	c3.settings = &own;
	c1.events = &sink1;
	c2.events = &sink2;
	c3.events = &sink3;
	thor m1(MODE_THOR8, c1), m2(MODE_THOR44, c2), m3(MODE_THOR8, c3);
	m1.init(); m1.set_freq(800); m1.rx_init();
	m2.init(); m2.set_freq(2000); m2.rx_init();
	m3.init(); m3.set_freq(800); m3.rx_init();
	for (size_t i = 0; i < mix.size(); i += 512) {
		m1.rx_process(&mix[i], 512);
		m2.rx_process(&mix[i], 512);
		m3.rx_process(&mix[i], 512);
	}
	double d1 = picture_difference(sink1.pic, card), d2 = picture_difference(sink2.pic, card);
	printf("THOR8 decoder 1 at 800 Hz: [%s], picture %dx%d, %d rows, difference %.1f\n", sink1.rx.c_str(), sink1.pic_w, sink1.pic_h, sink1.pic_rows, d1);
	printf("THOR44 decoder 2 at 2000 Hz: [%s], avatar %dx%d, %d rows, difference %.1f\n", sink2.rx.c_str(), sink2.pic_w, sink2.pic_h, sink2.pic_rows, d2);
	printf("THOR8 decoder 3, no spectrum, at 800 Hz: [%s]\n", sink3.rx.c_str());
	if (!(sink1.rx.find(text1) != std::string::npos && sink2.rx.find("second zulu 67890 caf.") != std::string::npos
		&& sink3.rx.find(text1) != std::string::npos
		&& sink1.rx.find("zulu") == std::string::npos && sink2.rx.find("alpha") == std::string::npos)) {
		fprintf(stderr, "the THOR decoders did not each decode their own signal\n");
		ok = false;
	}
	if (sink1.pictures != 1 || sink2.pictures != 1 || sink1.pic_ended != 1 || sink2.pic_ended != 1
		|| sink1.pic_rows != H || sink2.pic_rows != H || d1 > 40 || d2 > 40) {
		fprintf(stderr, "the THOR decoders did not each receive their own picture\n");
		ok = false;
	}
	return ok;
}

// Two CW modems on one stream of audio. The first sends at the default 18
// words a minute at 700 Hz; the second at 28 at 1500 Hz, with its own
// prosign characters ('#' is SK there, '%' by default). Three decoders hear
// both: one with the defaults at 700 Hz, two at 1500 Hz set to 28 words a
// minute that show prosigns as their characters, one with the default
// prosigns and one with the second's. fldigi's Morse table was one for the
// program, so the last decoder made would have set SK's character for all;
// here the two print it differently. Each reports the speed it measures
// (cw_speed).
bool two_cw()
{
	const std::string text1 = "CQ DE FIRST ALPHA 12345 ";
	const std::string text2 = "CQ DE SECOND ZULU 67890 # ";
	Settings fast, fast_own;
	fast.doubles = { { "CWspeed", 28 } };
	fast.bools = { { "CW_prosign_display", true } };
	fast_own.doubles = { { "CWspeed", 28 } };
	fast_own.strings = { { "CW_prosigns", "=~<>#+&{}" } };
	fast_own.bools = { { "CW_prosign_display", true } };
	std::string echo2;
	std::vector<double> a = transmit<cw>(MODE_CW, 700, text1), b = transmit<cw>(MODE_CW, 1500, text2, &fast_own, 0, 0, &echo2);
	if (a.empty() || b.empty()) { fprintf(stderr, "a CW modem transmitted nothing\n"); return false; }
	std::vector<double> mix((std::max(a.size(), b.size()) + 16000 + 511) / 512 * 512, 0.0);
	for (size_t i = 0; i < a.size(); i++) mix[i] += 0.5 * a[i];
	for (size_t i = 0; i < b.size(); i++) mix[i] += 0.5 * b[i];

	simpledigi::RxControls rxc;
	Sink sink1, sink2, sink3;
	simpledigi::ModemContext c1, c2, c3;
	c1.rx = c2.rx = c3.rx = &rxc;
	c2.settings = &fast;
	c3.settings = &fast_own;
	c1.events = &sink1; c2.events = &sink2; c3.events = &sink3;
	cw m1(MODE_CW, c1), m2(MODE_CW, c2), m3(MODE_CW, c3);
	m1.init(); m1.set_freq(700); m1.rx_init();
	m2.init(); m2.set_freq(1500); m2.rx_init();
	m3.init(); m3.set_freq(1500); m3.rx_init();
	for (size_t i = 0; i < mix.size(); i += 512) {
		m1.rx_process(&mix[i], 512);
		m2.rx_process(&mix[i], 512);
		m3.rx_process(&mix[i], 512);
	}
	printf("CW decoder 1 at 700 Hz: [%s] %.0f wpm\n", sink1.rx.c_str(), sink1.wpm);
	printf("CW decoder 2 at 1500 Hz: [%s] %.0f wpm\n", sink2.rx.c_str(), sink2.wpm);
	printf("CW decoder 3 at 1500 Hz (its prosigns): [%s] %.0f wpm\n", sink3.rx.c_str(), sink3.wpm);
	printf("CW transmitter 2's echo: [%s]\n", echo2.c_str());
	// the first letter goes while a decoder finds the level: look from the second word
	bool ok = sink1.rx.find("DE FIRST ALPHA 12345") != std::string::npos && sink1.rx.find("ZULU") == std::string::npos
		&& sink2.rx.find("DE SECOND ZULU 67890 %") != std::string::npos && sink2.rx.find("ALPHA") == std::string::npos
		&& sink3.rx.find("DE SECOND ZULU 67890 #") != std::string::npos
		&& echo2.find("67890 <SK>") != std::string::npos
		&& sink1.wpm > 15 && sink1.wpm < 21 && sink2.wpm > 24 && sink2.wpm < 32;
	if (!ok) fprintf(stderr, "the CW decoders did not each decode their own signal with their own table\n");
	return ok;
}

// Two Hell modems, one stream of audio. A FELDHELL transmitter at 800 Hz
// in the default font, an FSKH245 one at 2000 Hz in font 0 (7x7) with idle
// dots before its text. Decoders: FELDHELL at 800 Hz (20-pixel columns),
// FSKH245 at 2000 Hz (14-pixel columns, font 0), and FELDHELL at 800 Hz in
// reverse video (HellBlackboard), whose pixels are the first decoder's
// inverted. Each sends one picture of its own column height, every column in
// order, and the first two read back as their own text.
bool two_hell()
{
	const std::string text1 = "FIRST ALPHA 12345";
	const std::string text2 = "SECOND ZULU 67890";
	Settings font0, rx14, black;
	font0.ints = { { "feldfontnbr", 0 } };
	font0.bools = { { "HellXmtIdle", true } };
	rx14.ints = { { "feldfontnbr", 0 }, { "HellRcvHeight", 14 } };
	black.bools = { { "HellBlackboard", true } };
	std::vector<double> a = transmit<feld>(MODE_FELDHELL, 800, text1), b = transmit<feld>(MODE_FSKH245, 2000, text2, &font0, 3);
	if (a.empty() || b.empty()) { fprintf(stderr, "a Hell modem transmitted nothing\n"); return false; }
	std::vector<double> mix((std::max(a.size(), b.size()) + 8000 + 511) / 512 * 512, 0.0);
	for (size_t i = 0; i < a.size(); i++) mix[i] += 0.5 * a[i];
	for (size_t i = 0; i < b.size(); i++) mix[i] += 0.5 * b[i];

	simpledigi::RxControls rxc;
	rxc.squelch = false;
	Sink sink1, sink2, sink3;
	simpledigi::ModemContext c1, c2, c3;
	c1.rx = c2.rx = c3.rx = &rxc;
	c2.settings = &rx14;
	c3.settings = &black;
	c1.events = &sink1; c2.events = &sink2; c3.events = &sink3;
	feld m1(MODE_FELDHELL, c1), m2(MODE_FSKH245, c2), m3(MODE_FELDHELL, c3);
	m1.init(); m1.set_freq(800); m1.rx_init();
	m2.init(); m2.set_freq(2000); m2.rx_init();
	m3.init(); m3.set_freq(800); m3.rx_init();
	for (size_t i = 0; i < mix.size(); i += 512) {
		m1.rx_process(&mix[i], 512);
		m2.rx_process(&mix[i], 512);
		m3.rx_process(&mix[i], 512);
	}
	auto upper = [](std::string t) { for (char &c : t) c = (char)toupper((unsigned char)c); return t; };
	std::string t1 = upper(hell_ocr(sink1.hell, &m1)), t2 = upper(hell_ocr(sink2.hell, &m2));
	printf("FELDHELL decoder 1 at 800 Hz: %d picture, %zu columns of %d: [%s]\n", sink1.hell_starts, sink1.hell.columns.size(), sink1.hell.len, t1.c_str());
	printf("FSKH245 decoder 2 at 2000 Hz: %d picture, %zu columns of %d: [%s]\n", sink2.hell_starts, sink2.hell.columns.size(), sink2.hell.len, t2.c_str());
	bool inverted = sink3.hell.columns.size() == sink1.hell.columns.size() && sink3.hell.len == sink1.hell.len;
	for (size_t n = 0; inverted && n < sink1.hell.columns.size(); n++)
		for (int i = 0; i < sink1.hell.len; i++)
			if (sink3.hell.columns[n][i] != 255 - sink1.hell.columns[n][i]) { inverted = false; break; }
	printf("FELDHELL decoder 3 (reverse video): %d picture, %zu columns, %s\n", sink3.hell_starts, sink3.hell.columns.size(),
		inverted ? "the first decoder's pixels inverted" : "NOT the first decoder's pixels inverted");
	bool ok = true;
	if (sink1.hell_starts != 1 || sink2.hell_starts != 1 || sink3.hell_starts != 1 || sink1.hell.len != 20 || sink2.hell.len != 14) {
		fprintf(stderr, "the Hell decoders did not each send one picture of their own column height\n");
		ok = false;
	}
	if (t1.find(text1) == std::string::npos || t1.find("ZULU") != std::string::npos
		|| t2.find("...") == std::string::npos || t2.find(text2) == std::string::npos || t2.find("ALPHA") != std::string::npos) {
		fprintf(stderr, "the Hell decoders did not each read back their own signal\n");
		ok = false;
	}
	if (!inverted) {
		fprintf(stderr, "the reverse video decoder did not invert the pixels\n");
		ok = false;
	}
	return ok;
}

// Two FSQ modems. FSQ transmits at 1500 Hz whatever the carrier, so the
// signals follow one another in the audio: K1ABC at 4.5 baud asks KC2RGW for
// its heard list ('$'), K9ZZ at 6 baud asks K2XYZ the same, then K1ABC sends
// a picture to all. The two transmitters exist before either sends (fldigi's
// symbol length was one static, set by the last FSQ made): the first must
// send exactly what a 4.5 baud transmitter alone sends. Decoder 1 (KC2RGW)
// runs from the start; decoder 2 (K2XYZ) is made at the second frame, as a
// client adds one, so it never hears K1ABC's question. Each must answer with
// a heard list of its own (fldigi kept one list for the program).
bool two_fsq()
{
	Settings txa, txb, rxa, rxb;
	txa.strings = { { "myCall", "K1ABC" } };
	txa.bools = { { "fsq_directed", true } };
	txb.strings = { { "myCall", "K9ZZ" } };
	txb.bools = { { "fsq_directed", true } };
	txb.doubles = { { "fsqbaud", 6.0 } };
	rxa.strings = { { "myCall", "KC2RGW" } };
	rxa.bools = { { "fsq_directed", true }, { "fsq_lowercase", true } };
	rxb.strings = { { "myCall", "K2XYZ" } };
	rxb.bools = { { "fsq_directed", true }, { "fsq_lowercase", true } };

	NoSpectrum spectrum;
	simpledigi::RxControls rxc;
	Sink tsink1, tsink2, tsink3;
	Text src1, src2, src3;
	Audio audio1, audio2, audio3;
	src1.s = "kc2rgw$";
	src2.s = "k2xyz$";
	src3.s = "allcall% S";
	simpledigi::ModemContext t1c, t2c, t3c;
	t1c.settings = t3c.settings = &txa;
	t2c.settings = &txb;
	t1c.rx = t2c.rx = t3c.rx = &rxc;
	t1c.spectrum = t2c.spectrum = t3c.spectrum = &spectrum;
	t1c.events = &tsink1; t2c.events = &tsink2; t3c.events = &tsink3;
	t1c.tx_text = &src1; t2c.tx_text = &src2; t3c.tx_text = &src3;
	t1c.tx_audio = &audio1; t2c.tx_audio = &audio2; t3c.tx_audio = &audio3;
	fsq t1(MODE_FSQ, t1c), t2(MODE_FSQ, t2c);
	t1.init(); t1.set_freq(1500);
	t2.init(); t2.set_freq(1500);
	t1.tx_init();
	for (long k = 0; k < 2000000 && t1.tx_process() >= 0; k++) ;
	t2.tx_init();
	for (long k = 0; k < 2000000 && t2.tx_process() >= 0; k++) ;
	// the picture: a 160x120 colour test card
	std::vector<unsigned char> card((size_t)160 * 120 * 3);
	for (int y = 0; y < 120; y++)
		for (int x = 0; x < 160; x++) {
			unsigned char *px = &card[((size_t)y * 160 + x) * 3];
			px[0] = x * 255 / 160; px[1] = y * 255 / 120; px[2] = (x + y) * 3 % 256;
		}
	fsq t3(MODE_FSQ, t3c);
	t3.init(); t3.set_freq(1500);
	t3.tx_init();
	if (!t3.send_picture(card.data(), 160, 120, false)) { fprintf(stderr, "FSQ refused the picture\n"); return false; }
	for (long k = 0; k < 20000000 && t3.tx_process() >= 0; k++) ;
	if (audio1.out.empty() || audio2.out.empty() || audio3.out.empty()) { fprintf(stderr, "an FSQ modem transmitted nothing\n"); return false; }
	bool ok = true;
	std::vector<double> alone = transmit<fsq>(MODE_FSQ, 1500, src1.s, &txa);
	printf("FSQ transmitter 1 (4.5 baud, made beside a 6 baud one): %zu samples; alone: %zu; transmitter 2 (6 baud): %zu\n",
		audio1.out.size(), alone.size(), audio2.out.size());
	if (audio1.out != alone) {
		fprintf(stderr, "the FSQ transmitter did not send what it sends alone\n");
		ok = false;
	}
	// text and picture go out at 1500 Hz wherever the receive carrier is
	{
		Audio a, b;
		std::vector<double> at1500 = transmit_picture<fsq>(MODE_FSQ, 1500, src3.s, card, 160, 120, false, 0, &txa, a);
		std::vector<double> at1000 = transmit_picture<fsq>(MODE_FSQ, 1000, src3.s, card, 160, 120, false, 0, &txa, b);
		if (at1500.empty() || at1500 != at1000) {
			fprintf(stderr, "FSQ sends something else when tuned away from 1500 Hz\n");
			ok = false;
		}
	}
	std::vector<double> mix;
	size_t second = 0;   // where decoder 2 starts: the second frame, on a block
	for (Audio *a : { &audio1, &audio2, &audio3 }) {
		for (double v : a->out) mix.push_back(0.5 * v);
		mix.resize((mix.size() + 12000 + 511) / 512 * 512, 0.0);   // a second of silence after each
		if (a == &audio1) second = mix.size();
	}

	Sink sink1, sink2;
	simpledigi::ModemContext c1, c2;
	c1.settings = &rxa; c2.settings = &rxb;
	c1.rx = c2.rx = &rxc;
	c1.spectrum = c2.spectrum = &spectrum;
	c1.events = &sink1; c2.events = &sink2;
	fsq m1(MODE_FSQ, c1);
	m1.init(); m1.set_freq(1500); m1.rx_init();
	std::unique_ptr<fsq> m2;
	for (size_t i = 0; i < mix.size(); i += 512) {
		if (i == second) { m2.reset(new fsq(MODE_FSQ, c2)); m2->init(); m2->set_freq(1500); m2->rx_init(); }
		m1.rx_process(&mix[i], 512);
		if (m2) m2->rx_process(&mix[i], 512);
	}
	auto heard = [](const Sink &s) {
		std::string h;
		for (const Sink::Message &m : s.messages) if (m.kind == "heard") h += m.fields.at("call") + " ";
		return h;
	};
	auto reply = [](const Sink &s) {
		for (const Sink::Message &m : s.messages) if (m.kind == "fsq.reply") return m.fields.at("to") + ": " + m.text;
		return std::string();
	};
	std::string h1 = heard(sink1), h2 = heard(sink2), r1 = reply(sink1), r2 = reply(sink2);
	auto oneline = [](std::string s) { for (char &c : s) if (c == '\n') c = '/'; return s; };
	printf("FSQ decoder 1 (KC2RGW): heard [%s], reply [%s], %d picture %dx%d, %d rows, %d ended\n",
		h1.c_str(), oneline(r1).c_str(), sink1.pictures, sink1.pic_w, sink1.pic_h, sink1.pic_rows, sink1.pic_ended);
	printf("FSQ decoder 2 (K2XYZ, from the second frame): heard [%s], reply [%s], %d picture\n", h2.c_str(), oneline(r2).c_str(), sink2.pictures);
	// the senders' calls go out in lower case (fsq_lowercase, on since S4h)
	if (h1 != "k1abc k9zz k1abc " || h2 != "k9zz k1abc ") {
		fprintf(stderr, "the FSQ decoders did not hear the stations they should\n");
		ok = false;
	}
	if (r1.find("k1abc: k1abc Heard:\nk1abc, ") != 0 || r1.find("k9zz") != std::string::npos
		|| r2.find("k9zz: k9zz Heard:\nk9zz, ") != 0 || r2.find("k1abc") != std::string::npos) {
		fprintf(stderr, "the FSQ decoders did not each answer with their own heard list\n");
		ok = false;
	}
	// The received picture starts late by a fixed amount (inherited from
	// fldigi, which has phase and slant controls for it: compat/HOOKS.md,
	// FSQ). Compared in the order the bytes are sent (each row as its blue,
	// green and red line), at the best shift of up to three rows.
	auto stream = [](const std::vector<unsigned char> &p) {
		std::vector<int> v;
		for (int y = 0; y < 120; y++)
			for (int c = 2; c >= 0; c--)
				for (int x = 0; x < 160; x++) v.push_back(p[((size_t)y * 160 + x) * 3 + c]);
		return v;
	};
	double best = 1e9;
	int best_shift = 0;
	if (sink1.pic.size() == card.size()) {
		std::vector<int> sent = stream(card), got = stream(sink1.pic);
		for (int sh = 0; sh <= 3 * 480; sh++) {
			double d = 0;
			size_t n = sent.size() - sh;
			for (size_t i = 0; i < n; i++) d += abs(got[i + sh] - sent[i]);
			if (d / n < best) { best = d / n; best_shift = sh; }
		}
	}
	printf("FSQ picture: the bytes as sent, %d later, differ by %.1f on average\n", best_shift, best);
	if (sink1.pictures != 1 || sink1.pic_w != 160 || sink1.pic_h != 120 || sink1.pic_rows != 120 || sink1.pic_ended != 1
		|| sink2.pictures != 1 || best > 8) {
		fprintf(stderr, "the FSQ picture did not arrive whole\n");
		ok = false;
	}
	return ok;
}

// Two IFKP modems. With the frequency lock off, K1ABC at 800 Hz and K9ZZ at
// 2400 Hz, twice as fast, send text at the same time (fldigi's call search
// kept the characters of every IFKP in one buffer, and its heard list was one
// for the program); then the two send a picture at the same time, K1ABC's in
// colour and K9ZZ's in grey, both handed over before either sends (fldigi's
// colour or grey choice was a file static, so the last picture staged chose
// it for both): K1ABC's must be exactly what it sends alone; then K9ZZ sends
// its avatar. Two decoders hear the mixed audio; each must find its own text,
// its own station's call, and its own pictures, whole and ended.
template <class F>
static std::vector<double> ifkp_send(const Settings *settings, double hz, const std::string &text, F stage)
{
	NoSpectrum spectrum;
	simpledigi::RxControls rxc;
	Sink sink;
	Text src;
	Audio audio;
	src.s = text;
	simpledigi::ModemContext c;
	c.settings = settings; c.rx = &rxc; c.spectrum = &spectrum; c.events = &sink; c.tx_text = &src; c.tx_audio = &audio;
	ifkp m(MODE_IFKP, c);
	m.init(); m.set_freq(hz); m.tx_init();
	stage(m);
	for (long k = 0; k < 20000000 && m.tx_process() >= 0; k++) ;
	return audio.out;
}

bool two_ifkp()
{
	Settings txa, txb, rxa, rxb;
	txa.bools = { { "ifkp_freqlock", false } };
	txb.bools = { { "ifkp_freqlock", false } };
	txb.ints = { { "ifkp_baud", 2 } };
	rxa.bools = { { "ifkp_freqlock", false } };
	rxb.bools = { { "ifkp_freqlock", false } };
	rxb.ints = { { "ifkp_baud", 2 } };
	const std::string text1 = "  cq cq de k1abc k1abc first signal alpha bravo  ";
	const std::string text2 = "  cq cq de k9zz k9zz second signal zulu yankee xray whiskey  ";

	std::vector<unsigned char> card((size_t)160 * 120 * 3), grey((size_t)160 * 120 * 3), face((size_t)59 * 74 * 3);
	for (int y = 0; y < 120; y++)
		for (int x = 0; x < 160; x++) {
			unsigned char *px = &card[((size_t)y * 160 + x) * 3];
			px[0] = x * 255 / 160; px[1] = y * 255 / 120; px[2] = (x + y) * 3 % 256;
			unsigned char *g = &grey[((size_t)y * 160 + x) * 3];
			g[0] = g[1] = g[2] = (x * 7 + y * 3) % 256;
		}
	for (int y = 0; y < 74; y++)
		for (int x = 0; x < 59; x++) {
			unsigned char *px = &face[((size_t)y * 59 + x) * 3];
			px[0] = 255 - x * 4; px[1] = y * 3; px[2] = (x * y) % 256;
		}

	auto none = [](ifkp &) {};
	std::vector<double> text_a = ifkp_send(&txa, 800, text1, none), text_b = ifkp_send(&txb, 2400, text2, none);

	// the two picture transmitters, made and given their pictures before either sends
	NoSpectrum spectrum;
	simpledigi::RxControls rxc;
	Sink tsink1, tsink2;
	Text src1, src2;
	Audio audio1, audio2;
	src1.s = src2.s = "  ";
	simpledigi::ModemContext t1c, t2c;
	t1c.settings = &txa; t2c.settings = &txb;
	t1c.rx = t2c.rx = &rxc;
	t1c.spectrum = t2c.spectrum = &spectrum;
	t1c.events = &tsink1; t2c.events = &tsink2;
	t1c.tx_text = &src1; t2c.tx_text = &src2;
	t1c.tx_audio = &audio1; t2c.tx_audio = &audio2;
	ifkp t1(MODE_IFKP, t1c), t2(MODE_IFKP, t2c);
	t1.init(); t1.set_freq(800); t1.tx_init();
	t2.init(); t2.set_freq(2400); t2.tx_init();
	if (!t1.send_picture(card.data(), 160, 120, false) || !t2.send_picture(grey.data(), 160, 120, true)) {
		fprintf(stderr, "IFKP refused a picture\n");
		return false;
	}
	for (long k = 0; k < 20000000 && t1.tx_process() >= 0; k++) ;
	for (long k = 0; k < 20000000 && t2.tx_process() >= 0; k++) ;
	std::vector<double> avatar = ifkp_send(&txb, 2400, "  ", [&](ifkp &m) { m.send_picture(face.data(), 59, 74, false); });
	std::vector<double> alone = ifkp_send(&txa, 800, "  ", [&](ifkp &m) { m.send_picture(card.data(), 160, 120, false); });
	if (text_a.empty() || text_b.empty() || audio1.out.empty() || audio2.out.empty() || avatar.empty()) {
		fprintf(stderr, "an IFKP modem transmitted nothing\n");
		return false;
	}
	bool ok = true;
	printf("IFKP colour picture transmitter (made beside one sending grey): %zu samples, %s alone\n",
		audio1.out.size(), audio1.out == alone ? "the same as" : "NOT the same as");
	if (audio1.out != alone) {
		fprintf(stderr, "the IFKP transmitter did not send what it sends alone\n");
		ok = false;
	}
	// text, pictures, avatar, each pair at the same time, half scale, a second of silence after
	std::vector<double> mix;
	auto add = [&mix](const std::vector<double> &a, const std::vector<double> &b) {
		size_t at = mix.size();
		mix.resize(at + (std::max(a.size(), b.size()) + 16000 + 511) / 512 * 512, 0.0);
		for (size_t i = 0; i < a.size(); i++) mix[at + i] += 0.5 * a[i];
		for (size_t i = 0; i < b.size(); i++) mix[at + i] += 0.5 * b[i];
	};
	add(text_a, text_b);
	add(audio1.out, audio2.out);
	add({}, avatar);

	Sink sink1, sink2;
	simpledigi::ModemContext c1, c2;
	c1.settings = &rxa; c2.settings = &rxb;
	c1.rx = c2.rx = &rxc;
	c1.spectrum = c2.spectrum = &spectrum;
	c1.events = &sink1; c2.events = &sink2;
	ifkp m1(MODE_IFKP, c1), m2(MODE_IFKP, c2);
	m1.init(); m1.set_freq(800); m1.rx_init();
	m2.init(); m2.set_freq(2400); m2.rx_init();
	std::vector<unsigned char> pic2;   // decoder 2's first picture (the sink keeps the last)
	for (size_t i = 0; i < mix.size(); i += 512) {
		m1.rx_process(&mix[i], 512);
		m2.rx_process(&mix[i], 512);
		if (sink2.pictures == 1 && sink2.pic_ended == 1 && pic2.empty()) pic2 = sink2.pic;
	}
	auto heard = [](const Sink &s) {
		std::string h;
		for (const Sink::Message &m : s.messages) if (m.kind == "heard") h += m.fields.at("call") + " ";
		return h;
	};
	std::string h1 = heard(sink1), h2 = heard(sink2);
	printf("IFKP decoder 1 at 800 Hz: [%s], heard [%s], %d picture %dx%d, %d rows, %d ended\n",
		sink1.rx.c_str(), h1.c_str(), sink1.pictures, sink1.pic_w, sink1.pic_h, sink1.pic_rows, sink1.pic_ended);
	printf("IFKP decoder 2 at 2400 Hz (2x): [%s], heard [%s], %d pictures, the last %dx%d, %d rows, %d ended\n",
		sink2.rx.c_str(), h2.c_str(), sink2.pictures, sink2.pic_w, sink2.pic_h, sink2.pic_rows, sink2.pic_ended);
	if (sink1.rx.find(text1.substr(2, text1.size() - 4)) == std::string::npos || sink2.rx.find(text2.substr(2, text2.size() - 4)) == std::string::npos
		|| sink1.rx.find("zulu") != std::string::npos || sink2.rx.find("alpha") != std::string::npos) {
		fprintf(stderr, "the IFKP decoders did not each decode their own signal\n");
		ok = false;
	}
	if (h1 != "k1abc " || h2 != "k9zz ") {
		fprintf(stderr, "the IFKP decoders did not each hear their own station\n");
		ok = false;
	}
	// Compared in the order the bytes are sent (colour: each row as its red,
	// green and blue line; grey: one line a row), at the best shift of up to
	// three lines.
	auto diff = [](const std::vector<unsigned char> &sent, const std::vector<unsigned char> &got, int w, int h, int planes, int &best_shift) {
		auto stream = [w, h, planes](const std::vector<unsigned char> &p) {
			std::vector<int> v;
			for (int y = 0; y < h; y++)
				for (int c = 0; c < planes; c++)
					for (int x = 0; x < w; x++) v.push_back(p[((size_t)y * w + x) * 3 + c]);
			return v;
		};
		double best = 1e9;
		best_shift = 0;
		if (got.size() != sent.size()) return best;
		std::vector<int> s = stream(sent), g = stream(got);
		for (int sh = 0; sh <= 3 * w; sh++) {
			double d = 0;
			size_t n = s.size() - sh;
			for (size_t i = 0; i < n; i++) d += abs(g[i + sh] - s[i]);
			if (d / n < best) { best = d / n; best_shift = sh; }
		}
		return best;
	};
	int sh1 = 0, sh2 = 0, sh3 = 0;
	double d1 = diff(card, sink1.pic, 160, 120, 3, sh1), d2 = diff(grey, pic2, 160, 120, 1, sh2), d3 = diff(face, sink2.pic, 59, 74, 3, sh3);
	printf("IFKP pictures, the bytes as sent: colour %d later, %.1f apart on average; grey %d later, %.1f; avatar %d later, %.1f\n",
		sh1, d1, sh2, d2, sh3, d3);
	if (sink1.pictures != 1 || sink1.pic_w != 160 || sink1.pic_h != 120 || sink1.pic_rows != 120 || sink1.pic_ended != 1 || d1 > 8
		|| sink2.pictures != 2 || sink2.pic_w != 59 || sink2.pic_h != 74 || sink2.pic_rows != 74 || sink2.pic_ended != 2 || d2 > 8 || d3 > 8) {
		fprintf(stderr, "the IFKP pictures did not each arrive whole\n");
		ok = false;
	}
	return ok;
}

// Two WEFAX modems. A sends an IOC 576 fax centred on 1100 Hz; B an IOC 288
// fax centred on 2600 Hz with the DWD's 850 Hz shift (fldigi kept one shift
// for every fax modem in the program, set by the last one made, and one copy
// of the picture being sent). Both transmitters are made and given their
// pictures before either sends; A's must be exactly what it sends alone.
// Two decoders, one of each, hear the mixed audio, B starting where A's
// APT stop does, with a spectrum to find the APT tones in (as a host has):
// each must receive its own
// fax, at its own width, line for line like the picture sent (the red byte of
// each pixel, stretched to the fax width), and only one. Then a transmission
// aborted after a second must stop: WEFAX sends a whole fax in one call.
static void fax_card(std::vector<unsigned char> &p, int w, int h, bool bands)
{
	p.assign((size_t)w * h * 3, 0);
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++) {
			unsigned char *px = &p[((size_t)y * w + x) * 3];
			px[0] = bands ? ((y / 10) % 2) * 150 + x * 100 / w : ((x / 25) % 2) * 120 + y;
			px[1] = x * 255 / w; px[2] = y * 2;
		}
}

// WEFAX finds the APT tones (300 and 450 Hz) and its signal by their power:
// a spectrum of the audio, the shim's arithmetic (8192-point FFT, Blackman
// window, power at each hertz) at the modem's rate, fed by the host.
struct FftSpectrum : simpledigi::Spectrum {
	enum { N = 8192, SPAN = 4000 };
	double rate;
	std::vector<double> circ, win, pwr;
	g_fft<double> fft{N};
	std::vector<std::complex<double>> buf;
	explicit FftSpectrum(double r) : rate(r), circ(N, 0.0), win(N), pwr(SPAN + 1, 0.0), buf(N)
	{
		for (int i = 0; i < N; i++) { double x = 2.0 * M_PI * i / (N - 1); win[i] = 0.42 - 0.5 * cos(x) + 0.08 * cos(2 * x); }
	}
	void feed(const double *s, int n)
	{
		circ.erase(circ.begin(), circ.begin() + n);
		circ.insert(circ.end(), s, s + n);
		for (int i = 0; i < N; i++) buf[i] = 0;
		double *p = reinterpret_cast<double *>(buf.data());
		for (int i = 0; i < N; i++) p[i] = win[i] * circ[i] * 2.0 / N;
		fft.RealFFT(buf.data());
		for (int i = 1; i < SPAN; i++) pwr[i] = std::norm(buf[(int)round(N / rate * i)]);
	}
	int span_hz() const override { return SPAN; }
	double power(int hz) const override { return hz > 0 && hz < SPAN ? pwr[hz] : 0; }
	double power_density(double f0, double bw) const override
	{
		int lo = (int)(f0 - bw / 2), hi = (int)(f0 + bw / 2);
		if (lo < 0 || hi > SPAN) return 0.0;
		double t = 0;
		for (int i = lo; i <= hi; i++) t += pwr[i];
		return t / (bw + 1);
	}
	double peak(double centre, int nb, const int (*bw)[2]) const override
	{
		const int carrier = (int)centre;
		std::vector<int> fmax(nb, carrier);
		std::vector<double> pnbw(nb, 0.0);
		for (int i = 0; i < nb; i++) {
			int lo = std::max(0, carrier + bw[i][0]), hi = std::min((int)SPAN, carrier + bw[i][1]);
			double mx = 0;
			for (int n = lo; n < hi; n++) { if (pwr[n] > mx) { mx = pwr[n]; fmax[i] = n; } pnbw[i] += pwr[n]; }
			if (pnbw[i] == 0) return carrier;
		}
		double total = 0;
		int fmid = 0;
		for (int i = 0; i < nb; i++) total += pnbw[i];
		for (int i = 0; i < nb; i++) fmid += fmax[i] * pnbw[i] / total;
		return fmid;
	}
	bool usb() const override { return true; }
	double dial_hz() const override { return 0; }
};

static std::vector<double> wefax_send(trx_mode mode, const Settings *settings, const std::vector<unsigned char> &pic, int w, int h,
	Audio *audio_to = 0)
{
	NoSpectrum spectrum;
	simpledigi::RxControls rxc;
	Sink sink;
	Audio own_audio;
	Audio &audio = audio_to ? *audio_to : own_audio;
	simpledigi::ModemContext c;
	c.settings = settings; c.rx = &rxc; c.spectrum = &spectrum; c.events = &sink; c.tx_audio = &audio;
	wefax m(mode, c);
	m.init(); m.set_freq(1500); m.tx_init();
	if (!m.send_picture(pic.data(), w, h, false)) return {};
	for (long k = 0; k < 100 && m.tx_process() >= 0; k++) ;
	return audio.out;
}

// The mean difference between the picture sent (its red byte, stretched to
// the fax width) and the fax received, at the best line the picture starts on.
static double fax_diff(const std::vector<unsigned char> &sent, int w, int h, const std::vector<std::vector<unsigned char>> &got, int gw, int &from)
{
	double best = 1e9;
	from = -1;
	for (int off = 0; off + h <= (int)got.size(); off++) {
		long tot = 0, cnt = 0;
		for (int y = 0; y < h; y += 3)
			for (int x = 0; x < gw; x += 9) {
				int sx = std::min(w - 1, x * w / gw);
				tot += abs((int)sent[((size_t)y * w + sx) * 3] - (int)got[y + off][x]); cnt++;
			}
		if (cnt && (double)tot / cnt < best) { best = (double)tot / cnt; from = off; }
	}
	return best;
}

bool two_wefax()
{
	Settings sa, sb;
	sa.ints = { { "WEFAX_Center", 1100 } };
	sb.ints = { { "WEFAX_Center", 2600 }, { "WEFAX_Shift", 850 } };
	std::vector<unsigned char> card_a, card_b;
	fax_card(card_a, 400, 120, false);
	fax_card(card_b, 300, 100, true);

	NoSpectrum spectrum;
	simpledigi::RxControls rxc;
	rxc.afc = false;
	Sink tsink1, tsink2;
	Audio audio1, audio2;
	simpledigi::ModemContext t1c, t2c;
	t1c.settings = &sa; t2c.settings = &sb;
	t1c.rx = t2c.rx = &rxc;
	t1c.spectrum = t2c.spectrum = &spectrum;
	t1c.events = &tsink1; t2c.events = &tsink2;
	t1c.tx_audio = &audio1; t2c.tx_audio = &audio2;
	wefax t1(MODE_WEFAX_576, t1c), t2(MODE_WEFAX_288, t2c);
	t1.init(); t1.set_freq(1500); t1.tx_init();
	t2.init(); t2.set_freq(1500); t2.tx_init();
	if (!t1.send_picture(card_a.data(), 400, 120, false) || !t2.send_picture(card_b.data(), 300, 100, true)) {
		fprintf(stderr, "WEFAX refused a picture\n");
		return false;
	}
	for (long k = 0; k < 100 && t1.tx_process() >= 0; k++) ;
	for (long k = 0; k < 100 && t2.tx_process() >= 0; k++) ;
	std::vector<double> alone = wefax_send(MODE_WEFAX_576, &sa, card_a, 400, 120);
	if (audio1.out.empty() || audio2.out.empty()) {
		fprintf(stderr, "a WEFAX modem transmitted nothing\n");
		return false;
	}
	bool ok = true;
	printf("WEFAX IOC 576 transmitter (made beside an IOC 288 one with another shift): %zu samples, %s alone\n",
		audio1.out.size(), audio1.out == alone ? "the same as" : "NOT the same as");
	if (audio1.out != alone) {
		fprintf(stderr, "the WEFAX transmitter did not send what it sends alone\n");
		ok = false;
	}
	AbortingAudio aborting;
	aborting.limit = 11025;   // one second
	wefax_send(MODE_WEFAX_576, &sa, card_a, 400, 120, &aborting);
	if (aborting.out.size() > aborting.limit + 1024) {
		fprintf(stderr, "WEFAX went on after an abort: %zu samples, the whole is %zu\n", aborting.out.size(), alone.size());
		ok = false;
	}

	// B starts as A's APT stop does. fldigi sends the APT tones at fixed
	// audio frequencies, whatever the centre (start 300 Hz at IOC 576, 675 Hz
	// at IOC 288; stop 450 Hz for both), so a stop heard while a fax is coming
	// in ends it: two faxes cannot overlap there, and do not on the air.
	const size_t b_at = audio1.out.size() - 15 * 11025;   // A's stop tone (5 s) and black (10 s)
	std::vector<double> mix((std::max(audio1.out.size(), b_at + audio2.out.size()) + 11025 + 511) / 512 * 512, 0.0);
	for (size_t i = 0; i < audio1.out.size(); i++) mix[i] += 0.5 * audio1.out[i];
	for (size_t i = 0; i < audio2.out.size(); i++) mix[b_at + i] += 0.5 * audio2.out[i];

	FftSpectrum heard(11025);
	simpledigi::RxControls afc;   // AFC on, as fldigi's default
	Sink sink1, sink2;
	simpledigi::ModemContext c1, c2;
	c1.settings = &sa; c2.settings = &sb;
	c1.rx = c2.rx = &afc;
	c1.spectrum = c2.spectrum = &heard;
	c1.events = &sink1; c2.events = &sink2;
	wefax m1(MODE_WEFAX_576, c1), m2(MODE_WEFAX_288, c2);
	m1.init(); m1.set_freq(1100); m1.rx_init();
	m2.init(); m2.set_freq(2600); m2.rx_init();
	for (size_t i = 0; i < mix.size(); i += 512) {
		heard.feed(&mix[i], 512);
		m1.rx_process(&mix[i], 512);
		m2.rx_process(&mix[i], 512);
	}
	auto faxes = [](const Sink &s) {
		int n = 0;
		for (const Sink::Message &m : s.messages) if (m.kind == "wefax.image") n++;
		return n;
	};
	int from1 = -1, from2 = -1;
	double d1 = fax_diff(card_a, 400, 120, sink1.fax_longest, 1809, from1), d2 = fax_diff(card_b, 300, 100, sink2.fax_longest, 904, from2);
	printf("WEFAX decoder 1 (IOC 576, 1100 Hz): %d fax ended, %zu lines of %d pixels, the picture from line %d, %.1f apart on average\n",
		faxes(sink1), sink1.fax_longest.size(), sink1.fax_w, from1, d1);
	printf("WEFAX decoder 2 (IOC 288, 2600 Hz, 850 Hz shift): %d fax ended, %zu lines of %d pixels, the picture from line %d, %.1f apart on average\n",
		faxes(sink2), sink2.fax_longest.size(), sink2.fax_w, from2, d2);
	if (faxes(sink1) != 1 || faxes(sink2) != 1 || sink1.fax_w != 1809 || sink2.fax_w != 904 || d1 > 20 || d2 > 20) {
		fprintf(stderr, "the WEFAX decoders did not each receive their own fax\n");
		ok = false;
	}
	return ok;
}


// RSID and SigID listen beside a decoder, each with its own context
// (host/listener.h): the modem whose carrier, mode and rate they read, where
// they report, and (RSID) where its tones go; and each host's own settings.
// Two transmitters send an RSID (made by an RSID reading its own modem's
// carrier) before MFSK16 at 1000 Hz and MFSK32 at 2000 Hz. Two decoders on
// the mix each have an RSID and a SigID beside them. RSID searches 200 Hz
// around its own modem's carrier, so each hears its own signal's RSID only.
// Each SigID keeps its own marks (fldigi had one list for the program, so a
// second would have taken the first one's mark as already made) and leaves
// unmarked the signal its own modem is decoding. (It names the two MFSK
// signals together a wide Olivia: a mix, not a fault of this test.)
struct IdSink : Sink {
	struct Heard { int mode, freq; bool eot, sw; };
	std::vector<Heard> rsids;
	struct Mark { int mode; std::string label; double freq; int conf; };
	std::vector<Mark> marks;
	void rsid(int mode, int freq, bool eot, bool sw) override { rsids.push_back({ mode, freq, eot, sw }); }
	void sigid(int mode, const char *label, double freq, int conf) override { marks.push_back({ mode, label, freq, conf }); }
	std::vector<std::string> changed;   // settings a listener changed itself
	void setting_changed(const char *name) override { changed.push_back(name); }
};

static std::vector<double> send_with_rsid(trx_mode mode, double hz, const std::string &text, bool reverse = false)
{
	NoSpectrum spectrum;
	simpledigi::RxControls rxc;
	Sink sink;
	Text src;
	Audio audio;
	src.s = text;
	simpledigi::ModemContext c;
	c.rx = &rxc; c.spectrum = &spectrum; c.events = &sink; c.tx_text = &src; c.tx_audio = &audio;
	mfsk m(mode, c);
	m.init();
	m.set_freq(hz);
	m.set_reverse(reverse);   // the RSID's tones too (it reads the modem's reverse)
	m.tx_init();
	simpledigi::SettingsStore store;
	simpledigi::ListenerContext lc;
	lc.modem = &m;
	lc.tx_audio = &audio;
	cRsId rsid(store, lc);
	rsid.send(true);   // as a host does: after tx_init, before the modem's audio
	for (long k = 0; k < 2000000 && m.tx_process() >= 0; k++) ;
	return audio.out;
}

bool two_listeners()
{
	const std::string t1 = "listener one: alpha bravo charlie delta echo foxtrot golf hotel india juliet kilo lima mike 11111 ";
	const std::string t2 = "listener two: zulu yankee xray whiskey victor uniform tango sierra romeo quebec papa oscar november 22222 ";
	std::vector<double> a = send_with_rsid(MODE_MFSK16, 1000, t1 + t1), b = send_with_rsid(MODE_MFSK32, 2000, t2 + t2 + t2 + t2);
	if (a.empty() || b.empty()) { fprintf(stderr, "a transmitter with RSID sent nothing\n"); return false; }
	std::vector<double> mix((std::max(a.size(), b.size()) + 2 * 8000 + 511) / 512 * 512, 0.0);
	for (size_t i = 0; i < a.size(); i++) mix[i] += 0.5 * a[i];
	for (size_t i = 0; i < b.size(); i++) mix[i] += 0.5 * b[i];
	add_quiet(mix);

	NoSpectrum spectrum;
	simpledigi::RxControls rxc;
	IdSink s1, s2;
	simpledigi::ModemContext c1, c2;
	c1.rx = c2.rx = &rxc;
	c1.spectrum = c2.spectrum = &spectrum;
	c1.events = &s1;
	c2.events = &s2;
	mfsk m1(MODE_MFSK16, c1), m2(MODE_MFSK32, c2);
	m1.init(); m1.set_freq(1000); m1.rx_init();
	m2.init(); m2.set_freq(2000); m2.rx_init();
	simpledigi::SettingsStore store1, store2;   // each host its own settings
	simpledigi::ListenerContext l1, l2;
	l1.modem = &m1; l1.events = &s1;
	l2.modem = &m2; l2.events = &s2;
	cRsId r1(store1, l1), r2(store2, l2);
	SigIdReceiver g1(store1, l1), g2(store2, l2);
	g1.start();
	g2.start();
	float f[512];
	for (size_t i = 0; i + 512 <= mix.size(); i += 512) {
		for (int k = 0; k < 512; k++) f[k] = (float)mix[i + k];
		r1.receive(f, 512); g1.receive(f, 512, 8000); m1.rx_process(&mix[i], 512);
		r2.receive(f, 512); g2.receive(f, 512, 8000); m2.rx_process(&mix[i], 512);
	}
	bool ok = true;
	const IdSink *sinks[2] = { &s1, &s2 };
	const trx_mode own[2] = { MODE_MFSK16, MODE_MFSK32 };
	const int own_hz[2] = { 1000, 2000 };
	for (int d = 0; d < 2; d++) {
		const IdSink &s = *sinks[d];
		bool heard_own = false, heard_other = false, switch_asked = false;
		for (const IdSink::Heard &h : s.rsids) {
			printf("listener %d: RSID %d at %d Hz%s%s\n", d + 1, h.mode, h.freq, h.eot ? " (end)" : "", h.sw ? ", switch" : "");
			if (h.mode == own[d] && std::abs(h.freq - own_hz[d]) < 10) { heard_own = true; switch_asked |= h.sw; }
			else heard_other = true;
		}
		for (const IdSink::Mark &m : s.marks) {
			printf("listener %d: SigID %s at %.0f Hz, %d%%\n", d + 1, m.label.c_str(), m.freq, m.conf);
			if (m.mode == own[d] && fabs(m.freq - own_hz[d]) < 50) {
				fprintf(stderr, "listener %d's SigID marked the signal its own modem decodes\n", d + 1);
				ok = false;
			}
		}
		if (s.marks.empty()) {
			fprintf(stderr, "listener %d's SigID marked nothing\n", d + 1);
			ok = false;
		}
		if (!heard_own || !switch_asked || heard_other) {
			fprintf(stderr, "listener %d's RSID did not hear its own signal's RSID, and only that\n", d + 1);
			ok = false;
		}
	}
	printf("MFSK16 decoder 1 at 1000 Hz: [%.40s...]\nMFSK32 decoder 2 at 2000 Hz: [%.40s...]\n", s1.rx.c_str(), s2.rx.c_str());
	if (s1.rx.find("alpha bravo") == std::string::npos || s2.rx.find("zulu yankee") == std::string::npos) {
		fprintf(stderr, "the MFSK decoders beside the listeners did not decode their signals\n");
		ok = false;
	}
	return ok;
}

// RSID with reverse (or on LSB, where the modem's reverse is swapped again):
// the spectrum is searched mirrored. The narrow search's window was mirrored
// wrongly (fldigi), empty unless it reached above about 2.7 kHz, so a
// reversed RSID at 1000 Hz was never heard. Sent and received reversed at
// 1000 Hz with the narrow search: heard at 1000 Hz, and the decoder decodes.
// With rsid_auto_disable on, RSID turns itself off when it hears one, and
// tells its sink (the engine sends a settings event).
bool reversed_rsid()
{
	const std::string t = "reversed: alpha bravo charlie delta echo foxtrot golf hotel 33333 ";
	std::vector<double> a = send_with_rsid(MODE_MFSK16, 1000, t + t, true);
	if (a.empty()) { fprintf(stderr, "the reversed transmitter sent nothing\n"); return false; }
	a.resize((a.size() + 2 * 8000 + 511) / 512 * 512, 0.0);
	add_quiet(a);
	NoSpectrum spectrum;
	simpledigi::RxControls rxc;
	IdSink s;
	simpledigi::ModemContext c;
	c.rx = &rxc; c.spectrum = &spectrum; c.events = &s;
	mfsk m(MODE_MFSK16, c);
	m.init(); m.set_freq(1000); m.set_reverse(true); m.rx_init();
	simpledigi::SettingsStore store;
	store.set("rsid", true);
	store.set("rsid_auto_disable", true);
	simpledigi::ListenerContext l;
	l.modem = &m; l.events = &s;
	cRsId r(store, l);
	float f[512];
	for (size_t i = 0; i + 512 <= a.size(); i += 512) {
		for (int k = 0; k < 512; k++) f[k] = (float)a[i + k];
		if (store.get_bool("rsid")) r.receive(f, 512);   // as the host: only while modem.rsid is on
		m.rx_process(&a[i], 512);
	}
	bool ok = true, heard = false;
	for (const IdSink::Heard &h : s.rsids) {
		printf("reversed: RSID %d at %d Hz%s\n", h.mode, h.freq, h.sw ? ", switch" : "");
		if (h.mode == MODE_MFSK16 && std::abs(h.freq - 1000) < 10) heard = true;
	}
	if (!heard) { fprintf(stderr, "the reversed RSID at 1000 Hz was not heard with the narrow search\n"); ok = false; }
	if (store.get_bool("rsid") || s.changed.size() != 1 || s.changed[0] != "rsid") {
		fprintf(stderr, "rsid_auto_disable: rsid is %s, %d settings reported changed\n", store.get_bool("rsid") ? "on" : "off", (int)s.changed.size());
		ok = false;
	}
	printf("reversed MFSK16 at 1000 Hz: [%.40s...]\n", s.rx.c_str());
	if (s.rx.find("alpha bravo") == std::string::npos) { fprintf(stderr, "the reversed MFSK16 was not decoded\n"); ok = false; }
	return ok;
}

} // namespace

// The host's own spectrum (host/audio_spectrum.h), linked here with no shim:
// it reads no global. A sine shows where it is, at the level the engine's
// spectrum frames assume (a full-scale sine reads 0.42^2); feeding the audio
// in odd pieces gives the same numbers as whole blocks; two PSK decoders
// share one, and one started at 700 Hz finds its signal at 1000 Hz with the
// signal search (searchUp(), which reads the spectrum).
static bool host_spectrum(const std::vector<double> &mix)
{
	bool ok = true;
	simpledigi::AudioSpectrum whole, pieces;
	std::vector<double> sine(8000 * 2);
	for (size_t i = 0; i < sine.size(); i++) sine[i] = 0.5 * sin(2.0 * M_PI * 1000.0 * i / 8000.0);
	whole.feed(sine.data(), (int)sine.size());
	for (size_t i = 0, k = 1; i < sine.size(); i += k, k = k % 700 + 37)
		pieces.feed(&sine[i], (int)std::min(k, sine.size() - i));
	int at = 0;
	for (int hz = 1; hz < whole.span_hz(); hz++) {
		if (whole.power(hz) != pieces.power(hz)) { fprintf(stderr, "spectrum: pieces differ at %d Hz\n", hz); ok = false; break; }
		if (whole.power(hz) > whole.power(at)) at = hz;
	}
	const double expect = (0.5 * 0.42) * (0.5 * 0.42);
	const int band[1][2] = { { -50, 50 } };
	printf("spectrum: a 1000 Hz sine at half scale peaks at %d Hz, %.4f (expected %.4f); peak() from 1030 Hz: %.0f\n",
		at, whole.power(at), expect, whole.peak(1030, 1, band));
	if (at != 1000 || fabs(whole.power(at) - expect) > 0.002) ok = false;
	if (whole.peak(1030, 1, band) != 1000) ok = false;
	if (!(whole.power_density(1000, 20) > 100 * whole.power_density(2000, 20))) { fprintf(stderr, "spectrum: power_density does not find the sine\n"); ok = false; }
	if (whole.power(0) != 0 || whole.power(whole.span_hz()) != 0) { fprintf(stderr, "spectrum: power outside the span\n"); ok = false; }
	if (!whole.usb() || whole.dial_hz() != 0) ok = false;
	whole.set_usb(false); whole.set_dial(14070000);
	if (whole.usb() || whole.dial_hz() != 14070000) ok = false;
	whole.clear();
	if (whole.power(1000) != 0) { fprintf(stderr, "spectrum: clear() left power\n"); ok = false; }

	// The noise it measures (host/noise_floor.h; code review 2026-12-07,
	// IQ#5): white noise of a known level with a strong carrier in it reads
	// at its level, as power_density() reads it; band_snr() reads about 0
	// where there is only noise and a clear signal where the carrier is; with
	// no noise at all (a clean recording) the carrier is still heard.
	{
		simpledigi::AudioSpectrum ns;
		uint32_t seed = 99;
		std::vector<double> b(512);
		const double rms = 0.01;   // the noise; uniform: mean square (2a)^2 / 12
		const double a = rms * sqrt(3.0);
		double nd = 0, pd = 0, snr_n = 0, snr_c = 0, sg = 0;
		int nn = 0;
		double r0, s0;
		const bool told = !ns.band_snr(2500, 100, 1, r0, s0);   // nothing known before the first block
		for (int blk = 0; blk < 300; blk++) {
			for (int i = 0; i < 512; i++) {
				seed = seed * 1664525u + 1013904223u;
				b[i] = ((seed >> 8) / 16777216.0 * 2 - 1) * a + 0.05 * sin(2.0 * M_PI * 1500.0 * (blk * 512 + i) / 8000.0);
			}
			ns.feed(b.data(), 512);
			double r, s;
			if (blk < 70) continue;
			nd += ns.noise_density(); pd += ns.power_density(2500, 1000); nn++;
			if (ns.band_snr(2500, 100, 1, r, s)) { snr_n += r; sg += s; }
			if (ns.band_snr(1500, 50, 1, r, s)) snr_c += r;
		}
		const double want = rms * rms / 4000;
		printf("noise: %.2f dB from its level, %.2f dB from power_density; band S/N %.3f (sigma %.3f) on noise, %.0f on the carrier\n",
			10 * log10(ns.noise_ms_per_hz() / want), 10 * log10(nd / pd), snr_n / nn, sg / nn, snr_c / nn);
		if (!told || fabs(10 * log10(ns.noise_ms_per_hz() / want)) > 0.5 || fabs(10 * log10(nd / pd)) > 0.3
		    || fabs(snr_n / nn) > sg / nn || !(snr_c / nn > 50)) { fprintf(stderr, "spectrum: the noise measurement failed\n"); ok = false; }
		simpledigi::AudioSpectrum quiet;
		for (int blk = 0; blk < 20; blk++) {
			for (int i = 0; i < 512; i++) b[i] = 0.05 * sin(2.0 * M_PI * 1500.0 * (blk * 512 + i) / 8000.0);
			quiet.feed(b.data(), 512);
		}
		double r = 0, s = 0;
		if (!quiet.band_snr(1500, 50, 1, r, s) || !(r > 1e6)) { fprintf(stderr, "spectrum: a carrier with no noise is not heard\n"); ok = false; }
	}

	// Two PSK decoders on the mixed signals of main(), sharing one spectrum
	// that the host feeds after the decoders, as the engine does.
	simpledigi::AudioSpectrum spectrum;
	simpledigi::RxControls rxc;
	Sink s1, s2;
	simpledigi::ModemContext c1, c2;
	c1.rx = c2.rx = &rxc;
	c1.spectrum = c2.spectrum = &spectrum;
	c1.events = &s1; c2.events = &s2;
	psk m1(MODE_PSK31, c1), m2(MODE_PSK63, c2);
	m1.init(); m1.set_freq(700); m1.rx_init();
	m2.init(); m2.set_freq(1800); m2.rx_init();
	for (size_t i = 0; i < mix.size(); i += 512) {
		if (i == 24 * 512) m1.searchUp();   // after 1.5 s: the spectrum has seen the signals
		m1.rx_process(&mix[i], 512);
		m2.rx_process(&mix[i], 512);
		spectrum.feed(&mix[i], 512);
	}
	printf("shared spectrum, BPSK31 searched up from 700 Hz, now at %d Hz: [%s]\n", m1.get_freq(), s1.rx.c_str());
	printf("shared spectrum, BPSK63 at 1800 Hz: [%s]\n", s2.rx.c_str());
	if (abs(m1.get_freq() - 1000) > 2 || s1.rx.find("delta echo 11111") == std::string::npos
	    || s2.rx.find("zulu yankee") == std::string::npos) ok = false;
	if (!ok) fprintf(stderr, "the host's AudioSpectrum failed\n");
	return ok;
}

// ---- transmit state that must not outlive a transmission (code review
// 2026-12-07, stage 2). Each modem object here is made on the heap: they are
// large (modem_base.h), and stacks on some systems are small.

// One modem object, as the host keeps it, sending more than one transmission.
template <class M>
struct Keeper {
	NoSpectrum spectrum;
	simpledigi::RxControls rxc;
	Sink sink;
	Text src;
	Audio audio;
	simpledigi::ModemContext c;
	std::unique_ptr<M> m;
	Keeper(trx_mode mode, double hz, const Settings *settings = 0)
	{
		c.settings = settings; c.rx = &rxc; c.spectrum = &spectrum; c.events = &sink; c.tx_text = &src; c.tx_audio = &audio;
		m.reset(new M(mode, c));
		m->init();
		m->set_freq(hz);
	}
	// A new transmission of text: tx_init(), as Host::tx_step does first.
	void begin(const std::string &text) { src.s = text; src.at = 0; src.ended = false; audio.out.clear(); m->tx_init(); }
	size_t run() { for (long k = 0; k < 20000000 && m->tx_process() >= 0; k++) ; return audio.out.size(); }
	// The transmission is aborted: the host calls tx_process() no more, and
	// receives again (Host::tx_finish).
	void abort() { m->set_stopflag(false); m->rx_init(); }
};

// A picture is handed over, the transmission is aborted after `steps` calls
// of tx_process() (in its preamble, or its text), and the next transmission,
// of text only, by the same modem, must be no longer than the same text sent
// by a new one: the picture of the aborted one is not sent with it.
template <class M>
bool no_stale_picture(const char *name, trx_mode mode, int w, int h, int steps)
{
	std::vector<unsigned char> card = test_card(w, h);
	Keeper<M> k(mode, 1000);
	k.begin("first text, aborted");
	if (!k.m->send_picture(card.data(), w, h, false)) { fprintf(stderr, "%s did not take a %dx%d picture\n", name, w, h); return false; }
	for (int i = 0; i < steps; i++) k.m->tx_process();
	k.abort();
	k.begin("hi");
	const size_t got = k.run();
	Keeper<M> fresh(mode, 1000);
	fresh.begin("hi");
	const size_t want = fresh.run();
	const size_t slack = (size_t)k.m->get_samplerate();   // a second
	printf("%s: text after an aborted picture %zu samples, text alone %zu\n", name, got, want);
	if (want == 0 || got > want + slack) { fprintf(stderr, "%s sent the aborted transmission's picture with the next one\n", name); return false; }
	return true;
}

bool tx_state()
{
	bool ok = true;
	ok &= no_stale_picture<mfsk>("MFSK16", MODE_MFSK16, 59, 74, 1);
	ok &= no_stale_picture<thor>("THOR16", MODE_THOR16, 59, 74, 1);
	ok &= no_stale_picture<fsq>("FSQ", MODE_FSQ, 160, 120, 1);
	ok &= no_stale_picture<ifkp>("IFKP", MODE_IFKP, 160, 120, 0);

	// IFKP: a stop that comes before the picture has begun ends the
	// transmission; fldigi cleared the stop and sent the whole picture.
	{
		std::vector<unsigned char> card = test_card(160, 120);
		Keeper<ifkp> k(MODE_IFKP, 1000);
		k.begin("text");
		k.m->send_picture(card.data(), 160, 120, false);
		k.m->set_stopflag(true);
		const size_t got = k.run();
		printf("IFKP: stopped before its picture: %zu samples (%.1f s)\n", got, (double)got / k.m->get_samplerate());
		if (got > (size_t)k.m->get_samplerate() * 3) { fprintf(stderr, "IFKP sent its picture after a stop\n"); ok = false; }
	}

	// MFSK: byte 0x05 in the text does not start a picture (fldigi's macro
	// trigger); it is dropped.
	{
		Keeper<mfsk> a(MODE_MFSK16, 1000), b(MODE_MFSK16, 1000);
		a.begin("ab\x05" "cd");
		b.begin("abcd");
		const size_t with = a.run(), without = b.run();
		printf("MFSK16: text with byte 0x05 %zu samples, without %zu\n", with, without);
		if (with != without) { fprintf(stderr, "MFSK16: byte 0x05 in the text changed the transmission\n"); ok = false; }
	}

	// MT63: the start tone is at most 30 s, however long the setting asks,
	// and a stop during it ends it.
	{
		Settings longtone;
		longtone.ints = { { "mt63_tone_duration", 100 } };
		Keeper<mt63> k(MODE_MT63_500S, 1000, &longtone);
		k.begin("x");
		const size_t got = k.run();
		printf("MT63: start tone of 100 s asked for: %.1f s sent\n", (double)got / 8000);
		if (got > (size_t)8000 * 45) { fprintf(stderr, "MT63: the start tone was not limited\n"); ok = false; }

		struct Stopping : Audio {
			simpledigi::Modem *m = 0;
			size_t at = 0;
			void write(const double *s, int n) override { Audio::write(s, n); if (m && out.size() >= at) m->set_stopflag(true); }
		};
		NoSpectrum spectrum;
		simpledigi::RxControls rxc;
		Sink sink;
		Text src;
		src.s = "x";
		Stopping st;
		st.at = 8000;   // a stop one second into the tone
		simpledigi::ModemContext c;
		c.settings = &longtone; c.rx = &rxc; c.spectrum = &spectrum; c.events = &sink; c.tx_text = &src; c.tx_audio = &st;
		std::unique_ptr<mt63> m(new mt63(MODE_MT63_500S, c));
		st.m = m.get();
		m->init(); m->set_freq(1000); m->tx_init();
		for (long i = 0; i < 2000000 && m->tx_process() >= 0; i++) ;
		printf("MT63: stopped one second into a 100 s tone: %.1f s sent\n", (double)st.out.size() / 8000);
		if (st.out.size() > (size_t)8000 * 20) { fprintf(stderr, "MT63: a stop did not end the start tone\n"); ok = false; }
	}

	// RTTY: a modem the host kept while another mode ran, and whose baud was
	// changed meanwhile, sends at the new baud when it is started again
	// (settings_changed(), then init(), as Host's Dec::begin()).
	{
		Settings set;
		set.ints = { { "rtty_baud", 0 } };   // 45 baud
		Keeper<rtty> k(MODE_RTTY, 1000, &set);
		k.begin("RYRYRYRYRYRYRYRY");
		const size_t at45 = k.run();
		set.ints[0].second = 4;               // 75 baud
		k.m->settings_changed();
		k.m->init();
		k.m->set_freq(1000);
		k.begin("RYRYRYRYRYRYRYRY");
		const size_t again = k.run();
		Keeper<rtty> fresh(MODE_RTTY, 1000, &set);
		fresh.begin("RYRYRYRYRYRYRYRY");
		const size_t at75 = fresh.run();
		printf("RTTY: 45 baud %zu samples; kept modem after the change to 75 baud %zu; new one at 75 baud %zu\n", at45, again, at75);
		if (again != at75) { fprintf(stderr, "RTTY: a kept modem sent at its old baud\n"); ok = false; }
	}

	// SITOR-B: no text, or one character (the FEC's tail read before the text).
	{
		std::vector<double> none = transmit<navtex>(MODE_SITORB, 1000, ""), one = transmit<navtex>(MODE_SITORB, 1000, "A");
		printf("SITOR-B: no text %zu samples, one character %zu\n", none.size(), one.size());
		if (one.empty()) { fprintf(stderr, "SITOR-B sent nothing for one character\n"); ok = false; }
	}
	return ok;
}

int main()
{
	const std::string text1 = "first signal: alpha bravo charlie delta echo 11111";
	const std::string text2 = "second signal: zulu yankee xray whiskey victor uniform tango 22222";
	std::vector<double> a = transmit<psk>(MODE_PSK31, 1000, text1), b = transmit<psk>(MODE_PSK63, 1800, text2);
	if (a.empty() || b.empty()) { fprintf(stderr, "a modem transmitted nothing\n"); return 1; }
	// both in one stream of audio, each at half scale, a second of silence after
	std::vector<double> mix((std::max(a.size(), b.size()) + 8000 + 511) / 512 * 512, 0.0);
	for (size_t i = 0; i < a.size(); i++) mix[i] += 0.5 * a[i];
	for (size_t i = 0; i < b.size(); i++) mix[i] += 0.5 * b[i];

	NoSpectrum spectrum;
	simpledigi::RxControls rxc;
	Sink sink1, sink2;
	simpledigi::ModemContext c1, c2;
	c1.rx = c2.rx = &rxc;
	c1.spectrum = c2.spectrum = &spectrum;
	c1.events = &sink1;
	c2.events = &sink2;
	psk m1(MODE_PSK31, c1), m2(MODE_PSK63, c2);
	m1.init(); m1.set_freq(1000); m1.rx_init();
	m2.init(); m2.set_freq(1800); m2.rx_init();
	for (size_t i = 0; i < mix.size(); i += 512) {
		m1.rx_process(&mix[i], 512);
		m2.rx_process(&mix[i], 512);
	}
	printf("decoder 1, BPSK31 at 1000 Hz: [%s]\n", sink1.rx.c_str());
	printf("decoder 2, BPSK63 at 1800 Hz: [%s]\n", sink2.rx.c_str());
	bool ok = sink1.rx.find(text1) != std::string::npos && sink2.rx.find(text2) != std::string::npos
		&& sink1.rx.find("zulu") == std::string::npos && sink2.rx.find("alpha") == std::string::npos;

	// A host with no spectrum service at all (the pointer is null): the modem
	// runs, and the operator's reverse is kept (upper sideband is assumed).
	{
		simpledigi::RxControls rev;
		rev.reverse = true;
		Sink sink3;
		simpledigi::ModemContext c3;
		c3.rx = &rev;
		c3.events = &sink3;
		psk m3(MODE_QPSK31, c3);
		m3.init(); m3.set_freq(1000); m3.rx_init();
		for (size_t i = 0; i < mix.size() && i < 16 * 512; i += 512) m3.rx_process(&mix[i], 512);
		if (!m3.get_reverse()) { fprintf(stderr, "reverse was lost without a spectrum service\n"); ok = false; }
		m3.set_reverse(false);
		if (m3.get_reverse()) { fprintf(stderr, "reverse stayed on without a spectrum service\n"); ok = false; }
	}
	if (!host_spectrum(mix)) ok = false;
	if (!two_rtty()) ok = false;
	if (!two_scamp()) ok = false;
	if (!two_throb()) ok = false;
	if (!two_dominoex()) ok = false;
	if (!two_mt63()) ok = false;
	if (!two_navtex()) ok = false;
	if (!two_olivia()) ok = false;
	if (!two_contestia()) ok = false;
	if (!two_mfsk()) ok = false;
	if (!two_thor()) ok = false;
	if (!two_cw()) ok = false;
	if (!two_hell()) ok = false;
	if (!two_fsq()) ok = false;
	if (!two_ifkp()) ok = false;
	if (!two_wefax()) ok = false;
	if (!two_listeners()) ok = false;
	if (!reversed_rsid()) ok = false;
	if (!tx_state()) ok = false;
	puts(ok ? "PASS: the host's spectrum, two PSK, two RTTY, two SCAMP, two Throb, two DominoEX, two MT63, two NAVTEX, two Olivia, two Contestia, two MFSK, two THOR, two CW, two Hell, two FSQ, two IFKP and two WEFAX modems in one process, each decoding its own signal, and two RSIDs and two SigIDs, each beside its own decoder; and no transmit state outlives a transmission" : "FAIL");
	return ok ? 0 : 1;
}
