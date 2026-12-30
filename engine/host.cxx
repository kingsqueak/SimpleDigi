// host.cxx -- see host.h and docs/INTERFACE.md sections 3 (receive, the adapter) and 4 (transmit).
#include <config.h>
#include <algorithm>
#include <bitset>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <set>
#include <sndfile.h>
#include <samplerate.h>
#include <cctype>
#include <cerrno>
#include <fcntl.h>
#ifdef _WIN32
#include <io.h>
#include <sys/stat.h>
#else
#include <unistd.h>
#endif

#include "globals.h"
#include "listener.h"
#include "txout.h"
#include "audio_spectrum.h"
#include "level_lift.h"
#include "registry.h"
#include "rsid.h"
#include "sigid.h"
#include "trials.h"
#include "rtty.h"

#include "host.h"
#include "settings.h"
#include "settings_store.h"
#include "fldigi_import.h"
#include "iq.h"
#include "spotter.h"
#include "monitor.h"

// The modem settings, which the host reads too (the IDs, RSID, SigID).
static const simpledigi::SettingsStore &S() { return settings::modem(); }
// fldigi's videoid_modes as it set it when it started: every mode but CW,
// BPSK31 and RTTY send the video ID when the setting sendid asks for it.
static bool video_id_mode(trx_mode m) { return m != MODE_CW && m != MODE_PSK31 && m != MODE_RTTY; }

double now_ms()
{
	using namespace std::chrono;
	return (double)duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

namespace {

enum { BLOCK = 512, BASE_RATE = 8000, RECORD_MAX_S = 24 * 3600 };   // RECORD_MAX_S: one audio.record (1.4 GB)

// fldigi hands text over a byte at a time. Bytes that form UTF-8 are kept as
// they are; any other byte above 127 is taken as Latin-1, which is what the
// PSK varicode table means by it. The result is always valid UTF-8.
struct Utf8 {
	std::string pending;
	int need = 0;
	static void latin1(std::string &out, unsigned char c)
	{
		if (c < 0x80) out += (char)c;
		else { out += (char)(0xC0 | (c >> 6)); out += (char)(0x80 | (c & 0x3F)); }
	}
	void flush(std::string &out)
	{
		for (unsigned char c : pending) latin1(out, c);
		pending.clear();
		need = 0;
	}
	void feed(std::string &out, unsigned char c)
	{
		// The second byte decides whether the sequence is one UTF-8 allows:
		// not a longer form of a shorter one, not half of a surrogate pair,
		// not past U+10FFFF.
		bool fits = need > 0 && (c & 0xC0) == 0x80;
		if (fits && pending.size() == 1) {
			const unsigned char lead = (unsigned char)pending[0];
			if ((lead == 0xE0 && c < 0xA0) || (lead == 0xED && c > 0x9F) || (lead == 0xF0 && c < 0x90) || (lead == 0xF4 && c > 0x8F)) fits = false;
		}
		if (fits) {
			pending += (char)c;
			if (--need == 0) { out += pending; pending.clear(); }
			return;
		}
		flush(out);
		if (c < 0x80) out += (char)c;
		else if (c >= 0xC2 && c <= 0xDF) { pending = (char)c; need = 1; }
		else if (c >= 0xE0 && c <= 0xEF) { pending = (char)c; need = 2; }
		else if (c >= 0xF0 && c <= 0xF4) { pending = (char)c; need = 3; }
		else latin1(out, c);
	}
};

double dbfs(double v) { return v > 1e-6 ? 20.0 * log10(v) : -120.0; }

// What every decoder of the host shares, and the little a decoder needs of
// the host: the audio clock, the dial of the audio they all hear, the batch
// their events go into, and the transmit text and audio of decoder 0.
struct Shared : simpledigi::AudioClock, simpledigi::TxText {
	std::vector<Event> &batch;
	const std::atomic<bool> &scope_wanted;
	const bool verbose;
	// The audio clock: the time (Unix ms) of the first sample of the next
	// block. It follows the sources' time stamps, not the time the decoder
	// happens to run. gap_count counts jumps (dropped or missing audio).
	double clock_ms = 0;
	long gap_count = 0;
	// The time line is cut where a new source starts and where audio was
	// lost: disc counts the pieces.
	unsigned disc = 0;
	bool tx_active = false;             // a transmission or a tune is running (the modem thread's own copy of tx.state)
	double rig_hz = 0;                  // the dial frequency of the audio the decoders hear, 0: not known
	bool usb = true;
	// The spectrum of that audio: every decoder's Spectrum service, and the
	// spectrum frames sent to clients (host/audio_spectrum.h).
	simpledigi::AudioSpectrum spectrum;
	// An IQ source's channel raised to the level the modems were made for,
	// ahead of the decoders and the spectrum they read (host/level_lift.h);
	// the recording, the monitor and the waterfall's scale stay as the source
	// gave it. A sound card's audio is left as it is: there the lift's gain
	// steps upset the CW scanner (tests/sweep/stage8.md).
	simpledigi::LevelLift lift;
	std::vector<double> raw;            // Host::block(): the block before the lift
	// The signal browser is fed by scanners that cover a whole IQ window
	// (Impl::WideScan): decoder 0's own scanner, which sees only its channel
	// of the window, is not reported meanwhile.
	bool wide_scan = false;

	Shared(std::vector<Event> &b, const std::atomic<bool> &sw, bool v) : batch(b), scope_wanted(sw), verbose(v) {}

	// ---- every event goes through here ------------------------------------
	// Stamped where it is made: with the start of the block being decoded
	// (clock_ms moves on only after the modems have had the block), not with
	// the moment the batch is handed over. While transmitting no audio is
	// decoded and the clock stands still: then it is the time of day.
	double stamp() const { return floor((tx_active || clock_ms <= 0 ? now_ms() : clock_ms) + 0.5); }
	void add(Event &&e)
	{
		if (e.time_ms == 0) e.time_ms = stamp();
		e.disc = disc;
		batch.push_back(std::move(e));
	}
	// The RF frequency of an audio frequency, 0 when the dial is not known.
	double rf_of(double audio_hz) const { return rig_hz > 0 ? rig_hz + (usb ? audio_hz : -audio_hz) : 0; }

	// RSIDs lately reported, and by which detector (0: the one beside the
	// decoder; 1 and up: the extra channels of an IQ window, whose stretches
	// overlap its and each other's). One burst heard by two of them is
	// reported once. One detector's own reports are never held back: a
	// station may send several RSIDs in a row.
	struct RsidSeen { int mode; bool eot; double hz; int source; bool dropped; std::chrono::steady_clock::time_point at; };
	std::vector<RsidSeen> rsid_seen;
	// An RSID was reported (rx.rsid): Impl may start a decoder for it.
	// hz: the audio frequency of decoder 0's channel, as rx.rsid's audioHz.
	virtual void rsid_reported(int mode, double hz, bool eot) {}

	// AudioClock, for the modems
	double block_ms() const override { return clock_ms; }
	long gaps() const override { return gap_count; }
};

// One decoder: a modem at a carrier, with its receive controls, and the
// making of its events. It is the event sink of its modem, handed it in its
// context. Decoder 0's is also where RSID's and SigID's reports go
// (Impl::listener).
struct Dec : simpledigi::EventSink {
	Shared &o;
	const int number;
	const simpledigi::mode_entry *cur = 0;
	simpledigi::Modem *modem = 0;                 // the one running
	std::map<int, simpledigi::Modem *> made;      // one modem object per mode, kept (as fldigi does)
	simpledigi::RxControls rx;
	int carrier = 1500;                           // as set, whole hertz; the modem's AFC moves freq, not this
	simpledigi::ModemContext ctx;
	SRC_STATE *modem_src = 0;                     // 8 kHz -> the modem's rate, when it is not 8 kHz
	double modem_ratio = 1.0;
	int image_id = 0;
	unsigned long long messages = 0;              // rx.message events made: the last messageId
	std::map<std::string, unsigned long long> lines;   // a growing message's "_line" -> its latest messageId

	// latest values from the modem, reported a few times a second
	double cur_metric = 0, freq = 0, bw = 0;
	double sent_metric = -1, sent_freq = -1, sent_bw = -1;
	std::string last_status[4];
	double last_timeout[4] = { -1, -1, -1, -1 };
	bool last_dim[4] = { false, false, false, false };
	Utf8 utf[3];
	// The spectrum this decoder's modem asks about. A modem keeps the pointer
	// it was made with, so this stays put and forwards to the spectrum of
	// what the decoder hears now: the host's (o.spectrum) or its own channel's.
	struct SpectrumRef : simpledigi::Spectrum {
		const simpledigi::Spectrum *to;
		explicit SpectrumRef(const simpledigi::Spectrum *s) : to(s) {}
		int    span_hz() const override { return to->span_hz(); }
		double power(int hz) const override { return to->power(hz); }
		double power_density(double c, double bw) const override { return to->power_density(c, bw); }
		double peak(double c, int nb, const int (*b)[2]) const override { return to->peak(c, nb, b); }
		bool   usb() const override { return to->usb(); }
		double dial_hz() const override { return to->dial_hz(); }
		double noise_density() const override { return to->noise_density(); }
		bool   band_snr(double c, double bw, double span, double &snr, double &sigma) const override { return to->band_snr(c, bw, span, snr, sigma); }
		bool   measures_noise() const override { return to->measures_noise(); }
		long   measurements() const override { return to->measurements(); }
	} sref;
	// With an IQ source every decoder but 0 has a channel of its own (code
	// review 2026-12-07, IQ#6): anywhere in the window, with a passband that
	// suits its mode around its carrier. Decoder 0 hears the host's channel
	// (Impl::chan), as do the waterfall, the monitor, the recording, RSID and
	// SigID. None with an audio source, or before the window's centre is known.
	struct Own {
		iq::IqChannel chan;
		simpledigi::AudioSpectrum spec;     // of this channel's audio
		// Its lift: the noise from across the window (a narrow channel holds
		// too little to measure), the cap on the loudest 8 ms from its own
		// audio, so a strong station outside its passband does not turn it down.
		simpledigi::LevelLift lift;
		double dial = 0;                    // RF frequency of the channel's 0 Hz
		std::vector<float> audio;           // made from the window, not yet fed (input gain applied)
	};
	std::unique_ptr<Own> own;
	// The RF frequency of an audio frequency of this decoder, 0 when not known.
	double rf_of(double audio_hz) const { return own ? own->dial + audio_hz : o.rf_of(audio_hz); }
	// The passband: the mode's bandwidth and MARGIN_HZ each side, around where
	// the modem is tracking now; the whole 4 kHz when the mode is wider.
	static constexpr double MARGIN_HZ = 250;
	static double band_width(double bw) { return bw > 0 && bw + 2 * MARGIN_HZ < iq::AUDIO_HZ ? bw + 2 * MARGIN_HZ : iq::AUDIO_HZ; }
	// The middle of the signal: the carrier, but for a mode whose carrier is
	// not its middle (JTTY's is its lowest tone).
	double signal_middle() const { return freq + (cur ? (rx.reverse ? -cur->centre_hz : cur->centre_hz) : 0.0); }
	// Olivia and Contestia keep the whole channel. Their receivers search for
	// the signal by their own setting (modem.oliviasmargin: half tone steps
	// either side, 8 by default, up to 128); a passband that holds that
	// search copies as the whole channel does at every S/N, and on a
	// noise-free signal it lost text (tests/sweep/iq6.md).
	bool searches_wide() const
	{
		return cur && cur->adif_mode && (!strcmp(cur->adif_mode, "OLIVIA") || !strcmp(cur->adif_mode, "CONTESTI"));
	}
	void fit_band()
	{
		if (!own) return;
		const double w = searches_wide() ? (double)iq::AUDIO_HZ : band_width(modem ? modem->get_bandwidth() : 0);
		own->chan.set_band(w >= iq::AUDIO_HZ ? iq::AUDIO_HZ / 2.0 : signal_middle(), w);
	}
	// AFC or a search moved the modem: the passband follows it once it has
	// gone a quarter of the margin from the middle.
	void follow_band()
	{
		if (own && own->chan.band_width() < iq::AUDIO_HZ && fabs(signal_middle() - own->chan.band_centre()) > MARGIN_HZ / 4) fit_band();
	}
	std::string raw;                    // received bytes not yet in an event (utf[0] holds the start of a character)
	std::bitset<128> scan_text;         // scanner channels that have shown text since their last clear
	Spotter spotter;                    // callsigns in the receive text (engine/spotter.h)

	Dec(Shared &s, int n) : o(s), number(n), sref(&s.spectrum)
	{
		ctx.settings = &settings::modem();
		ctx.rx = &rx;
		ctx.spectrum = &sref;
		ctx.events = this;
		ctx.clock = &o;
	}
	~Dec()
	{
		for (auto &kv : made) delete kv.second;
		if (modem_src) src_delete(modem_src);
	}
	void add(Event &&e) { if (hidden) return; e.decoder = number; o.add(std::move(e)); }
	// A decoder started for an RSID (Impl::RsidDec): none of its events go
	// out; its received text is kept here and sent as rx.rsidText.
	bool hidden = false;
	std::string heard;                  // its text, the last few thousand characters
	unsigned long heard_total = 0;      // characters it has made in all: the last heard.size() of them are heard
	double heard_ms = 0;                // the audio clock when it last made one
	bool reused = false;                // modem came from `made`, not new

	// Another mode: the running modem is shut down and mi's takes its place,
	// as fldigi's trx loop changes modem. begin() starts it.
	void pick(const simpledigi::mode_entry *mi)
	{
		if (modem) modem->shutdown();
		close_image(img_rows, img_height);   // a picture the old modem was in the middle of ends here
		simpledigi::Modem *&slot = made[(int)mi->mode];
		reused = slot != 0;
		if (!slot) slot = mi->make(mi->mode, ctx);
		modem = slot;
		cur = mi;
	}
	void begin()
	{
		modem->settings_changed();   // one that waited in `made` has not heard of changes since
		// ... and set itself up with the old values (RTTY's baud and shift,
		// IFKP's baud, FSQ's call): restart() reads them again, as the
		// constructor of a new one did.
		if (reused) modem->restart();
		modem->init();
		modem->set_freq(carrier);
		modem->rx_init();            // fldigi's receive loop calls it each time it starts receiving
		scan_text.reset();
		spotter.reset();
		freq = modem->get_freq();
		fit_band();
		for (int i = 0; i < 4; i++) { last_status[i].clear(); last_timeout[i] = -1; }
		if (modem_src) { src_delete(modem_src); modem_src = 0; }
		const int rate = modem->get_samplerate();
		if (rate != BASE_RATE) {
			int e = 0;
			modem_src = src_new(S().get_int("sample_converter"), 1, &e);
			modem_ratio = (double)rate / BASE_RATE;
		}
	}
	// One block of 8 kHz audio through the modem. listen: what else hears the
	// same samples at the modem's rate (RSID and SigID, beside decoder 0).
	template <class Listen> void feed(const double *buf, int n, Listen listen)
	{
		if (!modem) return;
		if (!modem_src) {
			listen(buf, n);
			modem->rx_process(buf, n);
			return;
		}
		// the same conversion modem_decode does, so decodes match the corpus baseline
		float in[BLOCK], out[4096];
		double dbl[4096];
		for (int i = 0; i < n; i++) in[i] = (float)buf[i];
		SRC_DATA sd;
		memset(&sd, 0, sizeof sd);
		sd.data_in = in; sd.input_frames = n;
		sd.data_out = out; sd.output_frames = 4096;
		sd.src_ratio = modem_ratio;
		if (src_process(modem_src, &sd) != 0) return;
		for (long i = 0; i < sd.output_frames_gen; i++) dbl[i] = out[i];
		// at most 512 samples a call, as fldigi's receive loop
		// (SCBLOCKSIZE): WEFAX ignores longer blocks
		for (long i = 0; i < sd.output_frames_gen; i += 512) {
			int k = (int)std::min<long>(512, sd.output_frames_gen - i);
			listen(dbl + i, k);
			modem->rx_process(dbl + i, k);
		}
	}
	// The metric and the tracked frequency, when they changed (force: anyway).
	void report(bool force)
	{
		double mt = round(cur_metric * 10) / 10;
		if (force || mt != sent_metric) {
			Event e(Event::METRIC);
			e.x = sent_metric = mt;
			e.flag = !rx.squelch || cur_metric >= rx.squelch_level;
			add(std::move(e));
		}
		if (modem) bw = modem->get_bandwidth();
		double f = round(freq * 10) / 10;   // AFC moves it by thousandths of a hertz all the time
		if (force || f != sent_freq || bw != sent_bw) {
			Event e(Event::FREQUENCY);
			e.x = sent_freq = f;
			e.y = sent_bw = bw;
			e.rf = rf_of(f);
			add(std::move(e));
		}
	}

	// ---- EventSink: called by the modem (and, on decoder 0, by RSID and
	// ---- SigID), on the modem thread
	void text(int channel, unsigned int c, int style) override
	{
		if (c == 0 || channel < 0 || channel > 2) return;   // Throb sends NUL for an idle symbol
		if (hidden) {
			// printable (Latin-1) and new lines, as the modem gave them
			if (channel != TEXT_RX || style != STYLE_RECV || c > 255 || !(c == '\n' || (c >= 32 && c != 127 && (c < 128 || c >= 160)))) return;
			heard += (char)c;
			heard_total++;
			heard_ms = o.clock_ms;
			if (heard.size() > 8192) heard.erase(0, 4096);
			return;
		}
		std::string out;
		utf[channel].feed(out, (unsigned char)c);
		if (channel == TEXT_RX) raw += (char)c;   // as the modem gave it: what the NBEMS programs get
		if (out.empty()) return;
		// Text is joined to the event before only if it belongs to the same
		// block of audio and the same frequency: an event's time and frequency
		// are true for all of its text.
		const double t = o.stamp();
		if (!o.batch.empty()) {
			Event &last = o.batch.back();
			if (last.type == Event::TEXT && last.a == channel && last.b == style && last.time_ms == t && last.x == freq && last.disc == o.disc && last.decoder == number) {
				const unsigned long long at = text_next[channel];
				last.s += out; count_text(channel, out);
				if (channel == TEXT_RX) { last.bytes.insert(last.bytes.end(), raw.begin(), raw.end()); raw.clear(); }
				if (channel == TEXT_RX) spot(out, at, style);
				return;
			}
		}
		Event e(Event::TEXT);
		e.a = channel; e.b = style; e.s = out;
		if (channel == TEXT_RX) { e.bytes.assign(raw.begin(), raw.end()); raw.clear(); }
		e.x = freq; e.rf = rf_of(freq);
		e.n = text_next[channel];
		add(std::move(e));
		const unsigned long long at = text_next[channel];
		count_text(channel, out);
		if (channel == TEXT_RX) spot(out, at, style);
	}
	// Calls in the receive text, each as an rx.message (protocol "spot",
	// kind "callsign"; docs/PROTOCOL.md "Spotted callsigns"), with the
	// signal-to-noise and IMD the modem shows on its status lines then.
	void spot(const std::string &out, unsigned long long at, int style)
	{
		std::vector<Spot> found;
		spotter.feed(out, at, style == 2 || style == 3, found);
		for (const Spot &sp : found) {
			std::string start = std::to_string(sp.start), end = std::to_string(sp.end);
			std::string snr, imd;
			for (const std::string &st : last_status) {
				if (snr.empty()) snr = status_db(st, "s/n");
				if (imd.empty()) imd = status_db(st, "imd");
			}
			std::vector<const char *> f = { "call", sp.call.c_str(), "after", sp.after.c_str(),
				"confirmed", sp.confirmed ? "1" : "0", "start", start.c_str(), "end", end.c_str() };
			if (!snr.empty()) { f.push_back("snr"); f.push_back(snr.c_str()); }
			if (!imd.empty()) { f.push_back("imd"); f.push_back(imd.c_str()); }
			message("spot.callsign", sp.call.c_str(), f.data(), (int)f.size() / 2);
		}
	}
	// "S/N 12 dB", "s/n: -3.5 dB", "IMD -25 dB" -> "12", "-4", "-25"; "" when the line has no number after the name.
	static std::string status_db(const std::string &line, const char *name)
	{
		std::string low;
		for (char c : line) low += (char)tolower((unsigned char)c);
		size_t at = low.find(name);
		if (at == std::string::npos) return "";
		const char *p = low.c_str() + at + strlen(name);
		while (*p == ':' || *p == ' ') p++;
		char *end = 0;
		double v = strtod(p, &end);
		if (end == p || !std::isfinite(v)) return "";
		while (*end == ' ') end++;
		if (strncmp(end, "db", 2) != 0) return "";
		return std::to_string((long)lround(v));
	}
	// The offsets of the text streams are counted here, where the text is
	// made: an event that never reaches a client still moved its stream on.
	unsigned long long text_next[3] = { 0, 0, 0 };
	void count_text(int channel, const std::string &added)
	{
		for (unsigned char b : added) if ((b & 0xC0) != 0x80) text_next[channel]++;   // characters, not bytes
	}
	void status(int slot, const char *msg, double timeout_s, bool dim) override
	{
		if (slot < 0 || slot > 3 || !msg) return;
		if (last_status[slot] == msg && last_timeout[slot] == timeout_s && last_dim[slot] == dim) return;
		last_status[slot] = msg;
		last_timeout[slot] = timeout_s;
		last_dim[slot] = dim;
		Event e(Event::STATUS);
		e.a = slot; e.x = timeout_s; e.flag = dim;
		for (const char *p = msg; *p; p++) Utf8::latin1(e.s, (unsigned char)*p);
		add(std::move(e));
	}
	void metric(double m) override { cur_metric = m; }
	void frequency(double hz) override { freq = hz; }
	void bandwidth(int hz) override { bw = hz; }
	void phase(double ph, double quality, bool highlight) override
	{
		if (!o.scope_wanted) return;
		Event e(Event::SCOPE);
		e.a = 1; e.flag = highlight;
		e.f = { (float)ph, (float)quality };
		add(std::move(e));
	}
	void scope(int kind, const double *data, int len, bool autoscale) override
	{
		if (!o.scope_wanted || len <= 0 || len > 65535) return;
		Event e(Event::SCOPE);
		e.a = kind; e.flag = autoscale;
		e.f.assign(data, data + len);
		add(std::move(e));
	}
	void scope_xy(const std::complex<double> *data, int len) override
	{
		if (!o.scope_wanted || len <= 0 || len > 32767) return;
		Event e(Event::SCOPE);
		e.a = 4;
		e.f.reserve((size_t)len * 2);
		for (int i = 0; i < len; i++) { e.f.push_back((float)data[i].real()); e.f.push_back((float)data[i].imag()); }
		add(std::move(e));
	}
	void channel_char(int channel, int f, char c) override
	{
		if (!(c >= 32 || c == '\n')) return;
		if (channel < 0 || channel >= (int)scan_text.size()) return;
		if (number == 0 && o.wide_scan) return;
		scan_text[(size_t)channel] = true;
		if (!o.batch.empty()) {
			Event &last = o.batch.back();
			if (last.type == Event::CHANNEL_TEXT && last.a == channel && last.decoder == number && last.time_ms == o.stamp() && (f <= 0 || last.x == f)) {
				Utf8::latin1(last.s, (unsigned char)c);
				return;
			}
		}
		Event e(Event::CHANNEL_TEXT);
		e.a = channel; e.x = f;
		if (f > 0) e.rf = rf_of(f);
		Utf8::latin1(e.s, (unsigned char)c);
		add(std::move(e));
	}
	// fldigi's scanner clears every idle channel on every pass (about 30 calls
	// a second on live audio). Only a channel that has shown text is news.
	void channel_clear(int channel) override
	{
		if (channel < 0 || channel >= (int)scan_text.size() || !scan_text[(size_t)channel]) return;
		scan_text[(size_t)channel] = false;
		Event e(Event::CHANNEL_CLEAR);
		e.a = channel;
		add(std::move(e));
	}
	void log(int level, const char *func, const char *msg) override
	{
		if (o.verbose) fprintf(stderr, "modem log %d %s: %s\n", level, func, msg);
	}
	// Pictures. One is open at a time. kind is EventSink::IMAGE_PICTURE (MFSK,
	// THOR, IFKP: the size is known at the start), IMAGE_HELL (the raster: rows
	// are received columns and keep coming for as long as the modem runs, so
	// height is 0) or IMAGE_FAX (one row a fax line; height 0 until the fax
	// ends). Hell and fax rows are grey, one byte a pixel, and stay so.
	bool img_open = false;
	int img_kind = 0, img_width = 0, img_height = 0;
	bool img_grey = false;
	long img_rows = 0;                  // rows of the open picture sent so far
	long img_base = 0;                  // the source's number of this picture's row 0
	// An open-ended picture is cut into pictures of this many rows, so that
	// a row number always fits the 16 bits it has on the wire and no client
	// is asked to keep a picture without end.
	enum { IMAGE_MAX_ROWS = 60000 };

	void image_start(int width, int height) override { image_start_kind(IMAGE_PICTURE, width, height); }
	void image_start_kind(int kind, int width, int height) override
	{
		if (width < 1 || width > 4096 || height < 0 || height > 4096) return;
		if (kind != IMAGE_PICTURE && kind != IMAGE_HELL && kind != IMAGE_FAX) return;
		if (kind == IMAGE_PICTURE && height < 1) return;
		open_image(kind, width, height, kind != IMAGE_PICTURE, 0);
	}
	void open_image(int kind, int width, int height, bool grey, long base)
	{
		if (img_open) close_image(img_rows, img_height);   // the one before never ended
		img_open = true;
		img_kind = kind; img_width = width; img_height = height; img_grey = grey;
		img_rows = 0;
		img_base = base;
		Event e(Event::IMAGE_START);
		e.a = ++image_id; e.b = width; e.x = height; e.y = kind; e.flag = grey;
		add(std::move(e));
	}
	void close_image(long rows, int height)
	{
		if (!img_open) return;
		img_open = false;
		Event e(Event::IMAGE_END);
		e.a = image_id; e.b = (int)rows; e.x = height;
		add(std::move(e));
	}
	void put_row(long row, int width, const unsigned char *px, bool grey)
	{
		// A row with no picture open has nowhere to go: there was no start to
		// say what it belongs to (the modem was changed in the middle of one).
		if (!img_open || !px || width != img_width || grey != img_grey) return;
		row -= img_base;
		if (row < 0) return;
		if (row >= IMAGE_MAX_ROWS) {
			if (img_height != 0) return;                     // a picture of known size has no such row
			long base = img_base + row;
			open_image(img_kind, img_width, 0, img_grey, base);   // ends this one, starts the next
			row = 0;
		}
		Event e(Event::IMAGE_ROW);
		e.a = image_id; e.b = (int)row; e.flag = grey;
		e.bytes.assign(px, px + (size_t)width * (grey ? 1 : 3));
		if (row + 1 > img_rows) img_rows = row + 1;
		add(std::move(e));
	}
	void image_row(int row, int width, const unsigned char *rgb) override { put_row(row, width, rgb, false); }
	void image_row_grey(int row, int width, const unsigned char *grey) override { put_row(row, width, grey, true); }
	void image_end(int rows_received, int height) override
	{
		// rows_received is the source's count; of an open-ended picture that was cut, this is the last piece
		close_image(img_base ? img_rows : rows_received, height);
	}
	bool image_active() override { return img_open; }
	void cw_speed(double wpm) override
	{
		Json j = Json::object();
		j["wpm"] = round(wpm * 10) / 10;
		add(Event::state("rx.cwSpeed", j));
	}
	void inverted(bool on) override
	{
		Json j = Json::object();
		j["inverted"] = on;
		add(Event::state("rx.inverted", j));
	}
	void rsid(int mode, int freq, bool eot, bool switch_requested) override { rsid_from(0, mode, freq, eot, switch_requested); }
	// freq: the audio frequency in this decoder's audio. From an extra
	// channel of an IQ window it may lie below 0 or above 4000 Hz.
	void rsid_from(int source, int mode, int freq, bool eot, bool switch_requested)
	{
		const simpledigi::mode_entry *m = simpledigi::find_mode((trx_mode)mode);
		const auto now = std::chrono::steady_clock::now();
		// fldigi reports one RSID through two calls (heard; would switch): one
		// event. The second names the frequency to go to, which is the
		// decoder's own when the operator keeps the frequency.
		if (switch_requested && !o.rsid_seen.empty()) {
			const Shared::RsidSeen &p = o.rsid_seen.back();
			if (p.source == source && p.mode == mode && p.eot == eot && now - p.at < std::chrono::milliseconds(200)) {
				if (p.dropped) return;
				if (!o.batch.empty() && o.batch.back().type == Event::STATE && o.batch.back().s == "rx.rsid") {
					Json &l = o.batch.back().json;
					if (l["mode"].str() == (m ? m->name : "") && l["endOfTransmission"].boolean() == eot) {
						l["switchRequested"] = true;
						if (l["audioHz"].num() != freq) l["keepFrequency"] = true;
						return;
					}
				}
			}
		}
		bool dup = false;
		for (size_t i = 0; i < o.rsid_seen.size(); ) {
			const Shared::RsidSeen &p = o.rsid_seen[i];
			if (now - p.at > std::chrono::seconds(3)) { o.rsid_seen.erase(o.rsid_seen.begin() + i); continue; }
			if (!p.dropped && p.source != source && p.mode == mode && p.eot == eot && fabs(p.hz - freq) < 30) dup = true;
			i++;
		}
		o.rsid_seen.push_back({ mode, eot, (double)freq, source, dup, now });
		if (dup) return;
		Json j = Json::object();
		j["mode"] = m ? m->name : "";
		j["audioHz"] = freq;
		j["endOfTransmission"] = eot;
		j["switchRequested"] = switch_requested;   // fldigi would change mode here; the engine only reports
		if (rf_of(freq) > 0) j["rfHz"] = rf_of(freq);
		add(Event::state("rx.rsid", j));
		o.rsid_reported(mode, freq, eot);
	}
	void setting_changed(const char *name) override
	{
		Json j = Json::object(), v;
		j["key"] = std::string("modem.") + name;
		if (!settings::get(j["key"].str(), v)) return;
		j["value"] = v;
		Event e = Event::state("settings", j);
		o.add(std::move(e));   // the engine's, not this decoder's: as settings.set's
	}
	void sigid(int mode, const char *label, double freq, int confidence) override
	{
		const simpledigi::mode_entry *m = simpledigi::find_mode((trx_mode)mode);
		Json j = Json::object();
		j["mode"] = m ? m->name : "";
		j["label"] = label ? label : "";
		j["audioHz"] = freq;
		j["confidence"] = confidence;
		if (rf_of(freq) > 0) j["rfHz"] = rf_of(freq);
		add(Event::state("rx.sigid", j));
	}
	void sigid_text(int station, int mode, double freq, const char *text) override
	{
		const simpledigi::mode_entry *m = simpledigi::find_mode((trx_mode)mode);
		Json j = Json::object();
		j["station"] = station;
		j["mode"] = m ? m->name : "";
		j["audioHz"] = freq;
		if (rf_of(freq) > 0) j["rfHz"] = rf_of(freq);
		std::string t;
		for (const char *c = text; *c; c++) Utf8::latin1(t, (unsigned char)*c);
		j["text"] = t;
		add(Event::state("rx.sigidText", j));
	}
	void sigid_text_end(int station) override
	{
		Json j = Json::object();
		j["station"] = station;
		add(Event::state("rx.sigidTextEnd", j));
	}
	// The same for a decoder started for an RSID (Impl::RsidDec).
	void rsid_text(int station, int mode, double freq, const std::string &text)
	{
		const simpledigi::mode_entry *m = simpledigi::find_mode((trx_mode)mode);
		Json j = Json::object();
		j["station"] = station;
		j["mode"] = m ? m->name : "";
		j["audioHz"] = round(freq * 10) / 10;
		if (rf_of(freq) > 0) j["rfHz"] = round(rf_of(freq) * 10) / 10;
		std::string t;
		for (char c : text) Utf8::latin1(t, (unsigned char)c);
		j["text"] = t;
		add(Event::state("rx.rsidText", j));
	}
	void rsid_text_end(int station, const char *why)
	{
		Json j = Json::object();
		j["station"] = station;
		j["reason"] = why;
		add(Event::state("rx.rsidTextEnd", j));
	}

	// A message of a modem's own protocol (context.h) becomes rx.message.
	// kind "fsq.reply" is protocol fsq, kind reply; a kind without a dot
	// belongs to the protocol of the mode that is running.
	static Json slot_json(double start_ms, double period_ms)
	{
		Json sl = Json::object();
		sl["id"] = floor(start_ms / period_ms);   // the same number for everyone who hears this slot
		sl["startMs"] = start_ms;
		sl["periodMs"] = period_ms;
		return sl;
	}
	static std::string lower(std::string v) { for (char &c : v) c = (char)tolower((unsigned char)c); return v; }
	std::string own_protocol() const
	{
		std::string p;
		for (const char *c = cur ? cur->name : ""; *c && (isalpha((unsigned char)*c)); c++) p += (char)tolower((unsigned char)*c);
		return p.empty() ? "unknown" : p;   // FSQ -> fsq, IFKP -> ifkp, WEFAX576 -> wefax
	}
	void message(const char *kind, const char *text, const char *const *fields, int nfields) override
	{
		if (!kind || nfields < 0 || nfields > 64) return;
		const std::string k = kind;
		const size_t dot = k.find('.');
		Json j = Json::object();
		j["protocol"] = dot == std::string::npos ? own_protocol() : lower(k.substr(0, dot));
		j["kind"] = dot == std::string::npos ? k : k.substr(dot + 1);
		j["mode"] = cur ? cur->name : "";
		double audio = freq, slot_start = -1, period = 0;
		std::string line;
		Json f = Json::object();
		for (int i = 0; i < nfields; i++) {
			const char *key = fields[2 * i], *val = fields[2 * i + 1];
			if (!key || !val) continue;
			if (key[0] != '_') {
				std::string v;
				for (const char *p = val; *p; p++) Utf8::latin1(v, (unsigned char)*p);
				f[key] = v;
			}
			else if (!strcmp(key, "_audioHz")) audio = atof(val);
			else if (!strcmp(key, "_snrDb")) j["snrDb"] = atof(val);
			else if (!strcmp(key, "_dtS")) j["dtS"] = atof(val);
			else if (!strcmp(key, "_slotStartMs")) slot_start = atof(val);
			else if (!strcmp(key, "_periodMs")) period = atof(val);
			else if (!strcmp(key, "_replaces")) j["replaces"] = atof(val);
			else if (!strcmp(key, "_line")) line = val;
		}
		j["audioHz"] = audio;
		if (rf_of(audio) > 0) j["rfHz"] = rf_of(audio);
		if (slot_start >= 0 && period > 0) j["slot"] = slot_json(slot_start, period);
		std::string t;
		for (const char *p = text ? text : ""; *p; p++) Utf8::latin1(t, (unsigned char)*p);
		j["text"] = t;
		j["fields"] = f;
		Event e(Event::MESSAGE);
		e.n = ++messages;
		if (!line.empty()) {
			// A message that grows (JTTY's frames): each one replaces the
			// last of the same line. A line that ended is forgotten.
			auto it = lines.find(line);
			if (it != lines.end()) j["replaces"] = (double)it->second;
			const std::string state = ((const Json &)f)["state"].str("growing");
			if (state != "growing") { if (it != lines.end()) lines.erase(it); }
			else lines[line] = e.n;
		}
		e.json = j;
		add(std::move(e));
	}
	void message_slot(const char *protocol, double slot_start_ms, double period_ms) override
	{
		if (!protocol || !(period_ms > 0) || slot_start_ms < 0) return;
		Json j = Json::object();
		j["protocol"] = lower(protocol);
		j["slot"] = slot_json(slot_start_ms, period_ms);
		j["complete"] = true;
		j["lastMessageId"] = (double)messages;
		add(Event::state("rx.slot", j));
	}
};

// SigID's trial decoders get their modems from the registry (host/listener.h).
simpledigi::Modem *make_any_modem(int mode, const simpledigi::ModemContext &ctx)
{
	const simpledigi::mode_entry *m = simpledigi::find_mode((trx_mode)mode);
	return m && m->make ? m->make(m->mode, ctx) : 0;
}

} // namespace

struct Host::Impl : Shared {
	Host &h;
	// The decoders, by number. main is decoder 0: the one the operator tunes
	// by hand, the one that transmits, and the one RSID and SigID listen beside.
	std::map<int, Dec *> decs;
	Dec *main = 0;
	int next_number = 1;                // numbers are not used twice in a session
	enum { MAX_DECODERS = 32 };
	simpledigi::Modem *mm() const { return main->modem; }
	Dec *dec(int n) const { auto it = decs.find(n); return it == decs.end() ? 0 : it->second; }

	// ---- decoders started for RSIDs (code review 2026-12-07, stage 9 item 2) ----
	// An RSID heard away from decoder 0 starts a decoder in its mode there,
	// while modem.rsid_decoders is on: with an IQ source on a channel of its
	// own (IQ#6), with a sound card at its carrier in decoder 0's audio. It
	// is none of the client's decoders: decoder.list does not show it, and
	// its events stay in. Its received text goes out as rx.rsidText, as that
	// of the stations SigID's decoders settle does (rx.sigidText), with
	// station numbers from the same count. It stops on an end-of-transmission
	// RSID there, after RSID_IDLE_S of audio with no text (or only junk),
	// when the window moves away from it, and when the source changes.
	struct RsidDec {
		int serial;
		std::unique_ptr<Dec> dc;
		double active_ms = 0;           // audio clock: started, or its RSID heard again
		unsigned long sent = 0;         // dc->heard_total when its text last went out
		unsigned long judged = 0;       // ... when its text was last judged
		double judged_ms = 0;
	};
	std::vector<RsidDec> rsid_decs;
	enum { MAX_RSID_DECODERS = 4 };
	static constexpr double RSID_IDLE_S = 45;
	// The audio frequency of decoder 0's channel where a decoder listens.
	double hz0(const Dec *dc) const { return dc->own ? dc->own->dial + dc->freq - chan_dial : dc->freq; }
	static double near_hz(const simpledigi::mode_entry *mi) { return std::max(30.0, (mi ? mi->bandwidth : 0) / 2); }
	static double last_active(const RsidDec &r) { return std::max(r.active_ms, r.dc->heard_ms); }
	void rsid_log(const char *fmt, const Dec *dc, double hz, const char *more)
	{
		char line[256];
		const double rf = rf_of(hz);
		char where[64];
		if (iq && rf > 0) snprintf(where, sizeof where, "%.2f kHz", rf / 1000);
		else snprintf(where, sizeof where, "%.0f Hz", hz);
		snprintf(line, sizeof line, fmt, dc && dc->cur ? dc->cur->name : "", where, more);
		main->log(simpledigi::EventSink::LOG_INFO, "rsid", line);
	}
	void rsid_reported(int mode, double hz, bool eot) override
	{
		if (!S().get_bool("rsid_decoders") || !main) return;
		const simpledigi::mode_entry *mi = simpledigi::find_mode((trx_mode)mode);
		if (!mi || !mi->make || mi->receive_only || (mi->adif_mode && !strcmp(mi->adif_mode, "FAX"))) return;   // a fax has no text
		const double rf = rf_of(hz);
		if (iq ? center <= 0 || chan_dial == 0 || fabs(rf - center) > iq::HALF_SPAN_HZ : hz < 0 || hz > iq::AUDIO_HZ) return;
		auto apart = [&](const Dec *dc) { return fabs(hz0(dc) - hz); };
		if (eot) {
			// the station is done: the decoder on it stops
			for (size_t i = rsid_decs.size(); i-- > 0;)
				if (apart(rsid_decs[i].dc.get()) < near_hz(rsid_decs[i].dc->cur)) rsid_end(i, "end");
			return;
		}
		// on decoder 0's frequency the client switches, or offers to (RsidRule)
		if (fabs(main->freq - hz) <= std::max(50.0, (double)S().get_int("rsid_min_bw")) / 2) return;
		// a client's decoder is on it in that mode already
		for (auto &kv : decs)
			if (kv.second != main && kv.second->cur == mi && apart(kv.second) < near_hz(mi)) return;
		for (size_t i = rsid_decs.size(); i-- > 0;) {
			RsidDec &r = rsid_decs[i];
			if (apart(r.dc.get()) >= std::max(near_hz(mi), near_hz(r.dc->cur))) continue;
			if (r.dc->cur == mi) { r.active_ms = clock_ms; return; }   // the same station again
			rsid_end(i, "replaced");    // another mode there now
		}
		if (rsid_decs.size() >= MAX_RSID_DECODERS) {
			// the one quiet longest makes room, if it has been quiet a while
			size_t q = 0;
			for (size_t i = 1; i < rsid_decs.size(); i++) if (last_active(rsid_decs[i]) < last_active(rsid_decs[q])) q = i;
			if (clock_ms - last_active(rsid_decs[q]) < 15000) {
				rsid_log("RSID: not decoding %s at %s: %s", 0, hz, "four RSID decoders are busy");
				return;
			}
			rsid_end(q, "replaced");
		}
		RsidDec r;
		r.serial = SigIdTrials::new_serial();
		r.dc.reset(new Dec(*this, -r.serial));
		Dec *dc = r.dc.get();
		dc->hidden = true;
		dc->rx.reverse = main->rx.reverse;   // AFC on, squelch at its usual level
		if (iq) {
			dc->carrier = iq::AUDIO_HZ / 2;
			dc->freq = dc->carrier;
			place(dc, rf - dc->carrier);
		} else {
			dc->carrier = (int)lround(hz);
			dc->freq = dc->carrier;
		}
		dc->pick(mi);
		dc->begin();
		r.active_ms = r.judged_ms = clock_ms;
		rsid_decs.push_back(std::move(r));
		rsid_log("RSID: decoding %s at %s%s", dc, hz, "");
	}
	// Its new text, if any, to the clients.
	void rsid_send(RsidDec &r)
	{
		Dec *dc = r.dc.get();
		if (dc->heard_total == r.sent) return;
		const size_t n = (size_t)std::min<unsigned long>(dc->heard_total - r.sent, dc->heard.size());
		main->rsid_text(r.serial, (int)dc->cur->mode, hz0(dc), dc->heard.substr(dc->heard.size() - n));
		r.sent = dc->heard_total;
	}
	// why: "end" (its end-of-transmission RSID), "quiet", "noise", "tuned",
	// "replaced", "window", "source", "off".
	void rsid_end(size_t i, const char *why)
	{
		RsidDec &r = rsid_decs[i];
		rsid_send(r);
		if (r.sent) main->rsid_text_end(r.serial, why);   // a station begins with its first character
		char more[64];
		snprintf(more, sizeof more, " (%s)", why);
		rsid_log("RSID: stopped decoding %s at %s%s", r.dc.get(), hz0(r.dc.get()), more);
		if (r.dc->modem) r.dc->modem->shutdown();
		rsid_decs.erase(rsid_decs.begin() + (long)i);
	}
	void rsid_end_all(const char *why) { while (!rsid_decs.empty()) rsid_end(rsid_decs.size() - 1, why); }
	// About once a second of audio: text out, and the decoders done stop.
	// Junk: text that reads as no words (the decoder's squelch let noise
	// through), judged as SigID's trials judge theirs; but not data, such as
	// the base64 of an NBEMS transfer (flamp, flmsg), which reads as no words
	// either and comes in long unbroken runs, where junk comes in short bursts.
	static bool looks_like_data(const std::string &t)
	{
		int runs = 0, run = 0;
		for (char ch : t) {
			const unsigned char c = (unsigned char)ch;
			if (isalnum(c) || c == '+' || c == '/' || c == '=') { if (++run == 24) runs++; }
			else run = 0;
		}
		return runs >= 2;
	}
	void rsid_tick()
	{
		const bool on = S().get_bool("rsid_decoders");
		for (size_t i = rsid_decs.size(); i-- > 0;) {
			RsidDec &r = rsid_decs[i];
			Dec *dc = r.dc.get();
			if (!on) { rsid_end(i, "off"); continue; }
			rsid_send(r);
			// the operator took the offer: decoder 0 (or a client's decoder) is on it now
			bool tuned = false;
			for (auto &kv : decs) tuned = tuned || (kv.second->cur == dc->cur && fabs(hz0(kv.second) - hz0(dc)) < near_hz(dc->cur));
			if (tuned) { rsid_end(i, "tuned"); continue; }
			if (clock_ms - last_active(r) > RSID_IDLE_S * 1000) { rsid_end(i, "quiet"); continue; }
			if (clock_ms - r.judged_ms >= RSID_IDLE_S * 1000) {
				const size_t made = (size_t)std::min<unsigned long>(dc->heard_total - r.judged, dc->heard.size());
				double share = 0, ev = 0;
				int chars = 0;
				const std::string t = dc->heard.substr(dc->heard.size() - made);
				SigIdTrials::judge(t, &share, &ev, &chars);
				r.judged = dc->heard_total;
				r.judged_ms = clock_ms;
				if (chars >= 20 && share < 0.3 && ev < 1 && !looks_like_data(t)) { rsid_end(i, "noise"); continue; }
			}
		}
	}

	// RSID and SigID, listening beside decoder 0 when their settings
	// (modem.rsid, modem.sigid) are on: what they ask about the modem, where
	// they report, where RSID's tones go (host/listener.h).
	simpledigi::ListenerContext listener;
	cRsId *rsid = 0;
	// An IQ window is wider than the decoder's channel of it: three more
	// channels, each with a detector of its own, cover the whole window
	// (-4500 to -500, -500 to +3500 and +500 to +4500 Hz around its centre)
	// while modem.rsid and modem.rsidWideSearch are on.
	// A channel of an IQ window brought to a sound card's level. fldigi's
	// scanners (and SigID's floor) hold fixed small numbers against the noise
	// they measure, and an IQ stream can be 80 dB under that (a radio's
	// samples as they come), where those numbers hide every signal. The gain
	// goes by the channel's noise: the quietest block of the last SLOTS
	// seconds is brought to NOISE. A gain set by the whole level would rise
	// in every pause of a strong station, and a scanner would start on the
	// noise. The receive gain is not used for these channels.
	struct FloorGain {
		enum { SLOTS = 16 };
		static constexpr double NOISE = 1e-3;   // RMS
		double slot[SLOTS] = {};            // the quietest block (mean square) of each of the last seconds
		int at = 0, used = 1;
		long blocks = 0;
		void apply(double *buf, int n)      // n: a block (BLOCK samples)
		{
			double sq = 0;
			for (int k = 0; k < n; k++) sq += buf[k] * buf[k];
			sq /= n;
			if (blocks == 0 || sq < slot[at]) slot[at] = sq;
			if (++blocks % (BASE_RATE / n) == 0) {
				at = (at + 1) % SLOTS;
				slot[at] = sq;
				if (used < SLOTS) used++;
			}
			double fl = slot[0];
			for (int k = 1; k < used; k++) fl = std::min(fl, slot[k]);
			if (fl > 1e-30) {
				const double g = std::min(1e9, NOISE / sqrt(fl));
				for (int k = 0; k < n; k++) buf[k] *= g;
			}
		}
	};
	struct WideRsid {
		double offset;
		iq::IqChannel chan;
		cRsId det;
		std::vector<float> audio;
		WideRsid(double off, simpledigi::SettingsStore &st, const simpledigi::ListenerContext &lc) : offset(off), det(st, lc) { chan.set_offset(off); }
	};
	std::vector<std::unique_ptr<WideRsid>> wide;
	// SigID across an IQ window, as RSID above: it looks at the 4 kHz channel
	// it is given, so with an IQ source three of them listen, each on a
	// channel at a fixed place in the window, and the one beside decoder 0
	// rests. Their stretches overlap; each reports only the signals whose
	// middle lies in its own third of the window, so one signal is named
	// once. Hits go out as decoder 0's rx.sigid, with audioHz as a frequency
	// of its channel (it may lie below 0 or above 4000) and rfHz.
	struct WideSigid : simpledigi::EventSink {
		Impl &im;
		const double offset;                // the channel's dial, Hz from the window's centre
		const double lo, hi;                // its share of the window, Hz from the centre
		iq::IqChannel chan;
		FloorGain level;
		simpledigi::ListenerContext lc;
		SigIdReceiver det;
		std::vector<float> audio, acc;
		WideSigid(Impl &i, double off, double lo_hz, double hi_hz)
			: im(i), offset(off), lo(lo_hz), hi(hi_hz), lc(make_lc(this)), det(settings::modem(), lc)
		{
			chan.set_offset(off);
			det.start();
		}
		static simpledigi::ListenerContext make_lc(simpledigi::EventSink *me)
		{
			simpledigi::ListenerContext c;   // no modem: what decoder 0 receives is left out below
			c.events = me;
			c.make_modem = make_any_modem;
			return c;
		}
		void feed(const float *iqs, size_t n)
		{
			audio.clear();
			chan.process(iqs, n, audio);
			acc.insert(acc.end(), audio.begin(), audio.end());
			size_t at = 0;
			for (; acc.size() - at >= BLOCK; at += BLOCK) {
				double buf[BLOCK];
				float f[BLOCK];
				for (int k = 0; k < BLOCK; k++) buf[k] = acc[at + k];
				level.apply(buf, BLOCK);
				for (int k = 0; k < BLOCK; k++) f[k] = (float)buf[k];
				det.receive(f, BLOCK, iq::AUDIO_RATE);
			}
			acc.erase(acc.begin(), acc.begin() + (long)at);
		}
		void sigid(int mode, const char *label, double freq, int confidence) override
		{
			const double rel = offset + freq;
			if (rel < lo || rel >= hi || !im.main) return;
			const double hz = im.center + rel - im.chan_dial;   // as an audio frequency of decoder 0's channel
			// the signal decoder 0 is receiving in that mode is not news (as SigID itself leaves it out)
			simpledigi::Modem *m = im.mm();
			if (m && (int)m->get_mode() == mode && fabs(m->get_freq() - hz) < std::max(25.0, m->get_bandwidth() / 2)) return;
			im.main->sigid(mode, label, hz, confidence);
		}
		// A station its trial decoders settled: its text, from the one whose
		// share of the window it was in when its text began (as sigid()),
		// wherever it drifts after.
		std::set<int> texting;
		void sigid_text(int station, int mode, double freq, const char *text) override
		{
			const double rel = offset + freq;
			if (!texting.count(station)) {
				if (rel < lo || rel >= hi || !im.main) return;
				texting.insert(station);
			}
			im.main->sigid_text(station, mode, im.center + rel - im.chan_dial, text);
		}
		void sigid_text_end(int station) override
		{
			if (texting.erase(station) && im.main) im.main->sigid_text_end(station);
		}
		~WideSigid() { det.stop(); }
	};
	std::vector<std::unique_ptr<WideSigid>> wide_sigid;
	double wide_sigid_center = 0;       // the window's centre they were made for
	// The signal browser across an IQ window. A scanner (PSK's, RTTY's and CW's
	// viewers, JTTY's search) is part of a modem and looks at a stretch of the
	// 4 kHz channel that modem hears: about 3 kHz of a 9 kHz window, and which
	// 3 kHz moves with the decoder. So with an IQ source in one of those modes
	// a few more modems of the same mode run, each on a channel of its own at
	// a fixed place in the window, placed so that their scanners' stretches
	// cover it from edge to edge. Only what their scanners find is reported
	// (as rx.channelText of decoder 0, channel 1000 and up); everything else
	// they say is dropped. A signal in the overlap of two is listed once.
	struct WideScan : simpledigi::EventSink {
		Impl &im;
		const int index;
		const double offset;                // the channel's dial, Hz from the window's centre
		const double tol;                   // two rows closer than this are one signal
		iq::IqChannel chan;
		simpledigi::AudioSpectrum spec;     // of this channel's audio: what its modem asks about
		simpledigi::RxControls rx;
		simpledigi::ModemContext ctx;
		simpledigi::Modem *modem = 0;
		SRC_STATE *src = 0;
		double ratio = 1.0;
		std::vector<float> audio;
		std::vector<double> acc;
		std::map<int, double> shown;        // scanner channel -> the RF frequency of the text it has shown
		FloorGain level;

		WideScan(Impl &i, int idx, double off, double tol_hz, const simpledigi::mode_entry *mi)
			: im(i), index(idx), offset(off), tol(tol_hz)
		{
			chan.set_offset(off);
			spec.set_usb(true);
			spec.set_dial((double)(long long)(im.center + off));
			rx.afc = false;
			rx.squelch = true;
			rx.squelch_level = 100;
			ctx.settings = &settings::modem();
			ctx.rx = &rx;
			ctx.spectrum = &spec;
			ctx.events = this;
			ctx.clock = &im;
			modem = mi->make(mi->mode, ctx);
			modem->settings_changed();
			modem->init();
			modem->set_freq(1500);
			modem->rx_init();
			const int rate = modem->get_samplerate();
			if (rate != BASE_RATE) {
				int e = 0;
				src = src_new(settings::modem().get_int("sample_converter"), 1, &e);
				ratio = (double)rate / BASE_RATE;
			}
		}
		~WideScan()
		{
			modem->shutdown();
			delete modem;
			if (src) src_delete(src);
		}
		// n complex samples of the window: this channel's audio through the
		// modem, a block at a time, and then into its spectrum (as Host::block).
		void feed(const float *iqs, size_t n)
		{
			audio.clear();
			chan.process(iqs, n, audio);
			acc.insert(acc.end(), audio.begin(), audio.end());
			size_t at = 0;
			for (; acc.size() - at >= BLOCK; at += BLOCK) {
				double *buf = acc.data() + at;
				level.apply(buf, BLOCK);
				if (!src) modem->rx_process(buf, BLOCK);
				else {
					float in[BLOCK], out[4096];
					double dbl[4096];
					for (int k = 0; k < BLOCK; k++) in[k] = (float)buf[k];
					SRC_DATA sd;
					memset(&sd, 0, sizeof sd);
					sd.data_in = in; sd.input_frames = BLOCK;
					sd.data_out = out; sd.output_frames = 4096;
					sd.src_ratio = ratio;
					if (src_process(src, &sd) == 0) {
						for (long k = 0; k < sd.output_frames_gen; k++) dbl[k] = out[k];
						for (long k = 0; k < sd.output_frames_gen; k += 512)
							modem->rx_process(dbl + k, (int)std::min<long>(512, sd.output_frames_gen - k));
					}
				}
				spec.feed(buf, BLOCK);
			}
			acc.erase(acc.begin(), acc.begin() + (long)at);
		}
		// Receiving again after a transmission, or a source that starts anew.
		void restart_rx()
		{
			acc.clear();
			level = FloorGain();
			chan.reset();
			spec.clear();
			if (src) src_reset(src);
			modem->rx_init();
		}
		void channel_char(int channel, int f, char c) override
		{
			if (!(c >= 32 || c == '\n')) return;
			auto it = shown.find(channel);
			double rf = f > 0 ? im.center + offset + f : 0;
			if (it == shown.end()) {
				if (rf <= 0) return;
				// already listed by the scanner beside this one?
				for (auto &o : im.scans) {
					if (o.get() == this) continue;
					for (auto &kv : o->shown) if (fabs(kv.second - rf) < tol) return;
				}
				shown[channel] = rf;
			} else if (rf > 0) it->second = rf;
			else rf = it->second;
			const int slot = 1000 * (index + 1) + channel;
			if (!im.batch.empty()) {
				Event &last = im.batch.back();
				if (last.type == Event::CHANNEL_TEXT && last.a == slot && last.decoder == 0 && last.time_ms == im.stamp() && last.rf == rf) {
					Utf8::latin1(last.s, (unsigned char)c);
					return;
				}
			}
			Event e(Event::CHANNEL_TEXT);
			e.a = slot;
			e.x = (double)lround(rf - im.chan_dial);   // as an audio frequency of decoder 0's channel: may be below 0 or above 4000
			e.rf = rf;
			Utf8::latin1(e.s, (unsigned char)c);
			im.main->add(std::move(e));
		}
		void channel_clear(int channel) override
		{
			if (!shown.erase(channel)) return;
			Event e(Event::CHANNEL_CLEAR);
			e.a = 1000 * (index + 1) + channel;
			im.main->add(std::move(e));
		}
	};
	std::vector<std::unique_ptr<WideScan>> scans;
	// What the scanners were placed for: another mode, range or window and they are made anew.
	struct ScanKey {
		const simpledigi::mode_entry *mi = 0;
		int lo = 0, hi = 0;
		double center = 0;
		bool operator==(const ScanKey &k) const { return mi == k.mi && lo == k.lo && hi == k.hi && center == k.center; }
	};
	ScanKey scan_key;
	long scan_wait = 0;                 // samples of the window still to pass before they are made (a window being dragged)
	// The stretch of its channel a mode's scanner looks at; false: the mode has none.
	static bool scan_range(const simpledigi::mode_entry *mi, int &lo, int &hi, double &tol)
	{
		simpledigi::SettingsStore &st = settings::modem();
		switch (mi->mode) {
		case MODE_JTTY:
			lo = std::max(0, std::min(st.get_int("jtty_low_hz"), 3800));
			hi = std::max(lo + 100, std::min(st.get_int("jtty_high_hz"), 3900));
			tol = 20;
			return true;
		case MODE_RTTY:
			lo = st.get_int("LowFreqCutoff");
			hi = std::min(lo + 100 * st.get_int("VIEWERchannels"), 3900);
			tol = 40;
			return true;
		case MODE_CW:   // view_cw: every signal between the two cutoffs
			lo = std::max(100, st.get_int("LowFreqCutoff"));
			hi = std::min(st.get_int("HighFreqCutoff"), 3900);
			tol = 50;
			return true;
		case MODE_PSK31: case MODE_PSK63: case MODE_PSK63F: case MODE_PSK125: case MODE_PSK250: case MODE_PSK500:
		case MODE_PSK125R: case MODE_PSK250R: case MODE_PSK500R:
		case MODE_QPSK31: case MODE_QPSK63: case MODE_QPSK125: case MODE_QPSK250: case MODE_QPSK500:   // psk::viewer_mode()
			lo = st.get_int("LowFreqCutoff");
			hi = std::min(lo + 100 * st.get_int("VIEWERchannels"), st.get_int("HighFreqCutoff"));
			tol = std::max(30.0, 1.3 * mi->bandwidth);   // a channel one baud off a station reads it too (viewpsk.cxx, timeout_check)
			return true;
		default:
			return false;
		}
	}
	void drop_scans()
	{
		for (auto &w : scans) for (auto &kv : w->shown) {
			Event e(Event::CHANNEL_CLEAR);
			e.a = 1000 * (w->index + 1) + kv.first;
			main->add(std::move(e));
		}
		scans.clear();
		wide_scan = false;
		scan_key = ScanKey();
	}
	// Called for every piece of the window, before decoder 0's channel is taken out of it.
	void scan_window(const float *iqs, size_t n)
	{
		ScanKey want;
		double tol = 0;
		if (center > 0 && chan_dial != 0 && main && main->cur) {
			int lo = 0, hi = 0;
			if (scan_range(main->cur, lo, hi, tol) && hi - lo >= 300) { want.mi = main->cur; want.lo = lo; want.hi = hi; want.center = center; }
		}
		if (!(want == scan_key)) {
			drop_scans();
			scan_key = want;
			scan_wait = iq::RATE / 2;
		}
		if (!want.mi) return;
		if (scans.empty()) {
			if ((scan_wait -= (long)n) > 0) return;
			const int span = want.hi - want.lo;
			const int count = std::max(2, std::min(8, (int)ceil((double)iq::SPAN_HZ / span)));
			for (int k = 0; k < count; k++) {
				// the first stretch starts at the window's lower edge, the last ends at its upper one
				const double start = -iq::HALF_SPAN_HZ + k * (double)(iq::SPAN_HZ - span) / (count - 1);
				scans.emplace_back(new WideScan(*this, k, start - want.lo, tol, want.mi));
			}
			// decoder 0's own rows go: the same signals come back from these
			for (size_t ch = 0; ch < main->scan_text.size(); ch++) if (main->scan_text[ch]) main->channel_clear((int)ch);
			wide_scan = true;
		}
		for (auto &w : scans) w->feed(iqs, n);
	}
	SigIdReceiver *sigid = 0;
	bool sigid_on = false;
	uint32_t noise_seed = 12345;
	SRC_STATE *in_src = 0;              // source rate -> 8 kHz
	int in_rate = 0;
	unsigned seen_source = 0;
	std::vector<double> acc;            // 8 kHz samples not yet a full block; clock_ms is the time of acc[0]
	long blocks = 0;
	// disc_samples: the 8 kHz samples decoded in this piece of the time line.
	// Event "audio.timeline" ties a sample number to a time.
	long long disc_samples = 0;
	// What the input resampler was given and what it gave back since it was
	// last reset: the difference is audio it holds back (it adds no delay,
	// it just needs to see ahead), and the clock allows for it.
	long long src_in = 0, src_out = 0;

	// level meter, on the source's own samples
	double lv_peak = 0, lv_sumsq = 0;
	long lv_n = 0, lv_clipped = 0, lv_over = 0, lv_post_clipped = 0;

	// ---- an IQ source (docs/INTERFACE.md section 3b) ----------------------
	// rig_hz and usb above are the dial of the audio the decoder hears: the
	// radio's VFO for an audio source; the channel's own dial (chan_dial,
	// always upper sideband) for an IQ window. The radio's own report is in radio.
	Host::RigInfo radio;
	bool iq = false;                    // the source is an IQ window
	bool sound = false;                 // the source is a sound card (its own gain and level)
	double center = 0;                  // the window's centre on the air; 0: not known
	double chan_dial = 0;               // RF frequency of the decoder channel's 0 Hz; 0: not placed yet
	iq::IqSpectrum spec;
	// The noise across the window, for every decoder's squelch (iq.h,
	// code review 2026-12-07 IQ#5), and that in the decoders' audio before
	// the lift (after the input gain); 0: not known.
	iq::IqNoise win_noise;
	double win_noise_audio = 0;
	iq::IqChannel chan;
	std::vector<float> chan_audio;
	// A start waiting for the radio to confirm its VFO (tx_request)
	bool pending = false;
	unsigned pend_id = 0;
	bool pend_tune = false;
	std::function<void(bool, const Err &)> pend_done;
	double pend_set_freq = 0, pend_tone = 0;   // the modem carrier to set, and the tone that gives
	double rx_freq_before = -1;         // the receive carrier before a placed transmission set its tone; < 0: none
	double tx_rf = 0;                   // IQ: where the transmission starting or under way goes out
	// The transmit frequency held while the receiver moves (rx.set txLock):
	// the operator called, and AFC follows a station that answers off
	// frequency. With an IQ source a frequency on the air; with an audio
	// source the modem's carrier (it stays when the radio's dial moves, as
	// the receive carrier does).
	bool tx_lock = false;
	double tx_lock_carrier = 0, tx_lock_rf = 0;
	struct QsySaved {
		bool valid = false;
		unsigned long long dial_hz = 0;
		double carrier_hz = 0;
		bool usb = true;
		unsigned long long after_dial_hz = 0;
	} qsy_saved;
	// The carrier a transmission of decoder 0's mode uses with an audio source.
	double tx_carrier() const { return tx_lock && !iq ? tx_lock_carrier : (double)mm()->get_freq(); }

	// The dial of what the decoder hears changed (another source, the radio
	// moved, the channel moved): everything that names an RF frequency follows.
	void update_ref()
	{
		const double ref = iq ? (center > 0 ? chan_dial : 0) : (double)radio.vfo_hz;
		const bool u = iq ? true : radio.usb;
		const bool moved = ref != rig_hz || u != usb;
		rig_hz = ref;
		spectrum.set_dial((double)(long long)ref);   // whole hertz, as fldigi's waterfall kept it
		if (u != usb) {
			usb = u;
			spectrum.set_usb(u);
			for (auto &kv : decs) if (kv.second->modem) kv.second->modem->set_reverse(kv.second->rx.reverse);
		}
		if (moved) h.report_tracking(true);   // the same audio frequency is another RF frequency now
	}
	// The window's centre moved (or became known). The decoder keeps its RF
	// frequency while that is inside the window; otherwise it goes to the
	// window's nearest edge. A new window starts with the decoder at its centre.
	void set_center(double hz)
	{
		if (!iq) return;
		center = hz;
		if (hz > 0) {
			const double a = main->freq;
			if (chan_dial == 0) chan_dial = hz - a;
			else {
				double rf = chan_dial + a;
				if (rf < hz - iq::HALF_SPAN_HZ) rf = hz - iq::HALF_SPAN_HZ;
				if (rf > hz + iq::HALF_SPAN_HZ) rf = hz + iq::HALF_SPAN_HZ;
				chan_dial = rf - a;
			}
			chan.set_offset(chan_dial - center);
			for (auto &kv : decs) if (kv.second != main) place(kv.second);
		}
		// A held transmit frequency the window has left is let go: the next
		// transmission goes where the decoder is (rx event below).
		if (tx_lock && hz > 0 && fabs(tx_lock_rf - hz) > iq::HALF_SPAN_HZ) tx_lock = false;
		update_ref();
		// a decoder started for an RSID stays on its station, or stops when
		// the window has left it
		for (size_t i = rsid_decs.size(); i-- > 0;) {
			Dec *dc = rsid_decs[i].dc.get();
			if (hz <= 0 || !dc->own || fabs(dc->own->dial + dc->freq - hz) > iq::HALF_SPAN_HZ) rsid_end(i, "window");
			else place(dc);
		}
		h.emit_rx_all();
	}
	// IQ#6: decoder dc (not 0) on its own channel. A new one starts on
	// decoder 0's dial, so a carrierHz means what it does for decoder 0; one
	// already placed keeps its frequency on the air while that is in the
	// window, and otherwise goes to the window's nearest edge. dial: put the
	// channel's 0 Hz there instead.
	void place(Dec *dc, double dial = 0)
	{
		if (!iq || center <= 0 || chan_dial == 0) return;
		const bool fresh = !dc->own;
		if (fresh) {
			dc->own.reset(new Dec::Own);
			dc->own->spec.set_usb(true);
			dc->sref.to = &dc->own->spec;
		}
		if (dial == 0) {
			if (fresh) dial = chan_dial;
			else {
				double rf = dc->own->dial + dc->freq;
				if (rf < center - iq::HALF_SPAN_HZ) rf = center - iq::HALF_SPAN_HZ;
				if (rf > center + iq::HALF_SPAN_HZ) rf = center + iq::HALF_SPAN_HZ;
				dial = rf - dc->freq;
			}
		}
		dc->own->dial = dial;
		dc->own->chan.set_offset(dial - center);
		dc->own->spec.set_dial((double)(long long)dial);
		dc->fit_band();
	}
	// Back to hearing decoder 0's audio (an audio source, or a new IQ source
	// whose centre is not known yet).
	void unplace(Dec *dc)
	{
		dc->sref.to = &spectrum;
		dc->own.reset();
	}

	explicit Impl(Host &host)
		: Shared(host.batch, host.scope_wanted, host.verbose), h(host),
		  txo([this](const double *s, size_t n) { if (tx_active && !tuning && main->modem) write_tx(s, n, main->modem->get_samplerate()); })
	{
		main = decs[0] = new Dec(*this, 0);
		main->ctx.tx_text = this;
		main->ctx.tx_audio = &txo;
	}
	~Impl()
	{
		scans.clear();   // their modems may still report as they shut down
		wide_sigid.clear();   // they end their stations' text to decoder 0
		rsid_decs.clear();
		delete rsid;
		delete sigid;
		for (auto &kv : decs) delete kv.second;
	}

	void timeline(const char *reason)
	{
		Json j = Json::object();
		j["discontinuity"] = (double)disc;
		j["sample"] = (double)disc_samples;
		j["sampleRate"] = (int)BASE_RATE;
		j["timeMs"] = clock_ms;         // of that sample; not rounded
		j["reason"] = reason;
		add(Event::state("audio.timeline", j));
	}
	// ---- transmit (docs/INTERFACE.md section 4) ---------------------------
	bool tuning = false;
	bool tail = false;                  // the quiet noise after a recording is being fed (Host::process)
	bool stop_seen = false;
	bool tx_opening = false;            // the first step has yet to send the IDs and start the modem
	bool tx_wrote = false;              // the last tx_process() call produced audio
	long after_end = 0;                 // calls for text after the end of it
	int quiet_steps = 0;                // tx_process() calls in a row that wrote no audio
	double tx_seconds = 0;              // audio produced in this transmission
	SRC_STATE *tx_src = 0;              // modem rate -> the radio's rate
	int tx_src_from = 0, tx_src_to = 0;
	std::vector<float> tx_out;
	double tune_phase = 0, tune_gain = 0;

	// Where the modem's samples go: the level, the limiter and the
	// soft start are the host's now, and so are CW ID and video ID (host/txout.h).
	simpledigi::TxOutput txo;
	bool tx_ended = false;              // the text of this transmission has ended

	// ---- receive and transmit extras (S5h) ---------------------------------
	Monitor monitor;                    // the receive audio on a sound card output
	std::string mon_error;              // why it is not playing, when it should
	SNDFILE *rec = 0;                   // audio.record: the 8 kHz receive audio
	std::string rec_path;
	long long rec_frames = 0;

	// Transmit text source (TxText). The rule: the
	// text, ETX once, then NODATA for ever.
	int next() override
	{
		TxControl &t = h.tx;
		if (!tx_active || tuning) return NODATA;
		if (tx_ended) {
			// A modem that keeps asking and never ends: stop it. (The time limit would too.)
			if (++after_end > 100000) t.abort_with("timeout");
			return NODATA;
		}
		if (t.abort || t.stop == TxControl::STOP_NOW) { tx_ended = true; t.set_ending(); return ETX; }
		int c = t.next_char();
		if (c >= 0) return c;
		if (t.stop_when_empty || t.stop == TxControl::STOP_AFTER_QUEUE) { tx_ended = true; t.set_ending(); return ETX; }
		return NODATA;   // the modem idles until text arrives or tx.stop
	}

	// ---- identification: the host's, for every modem (docs/INTERFACE.md section 4)
	// fldigi did these in the modem base class (videoText, cwid). Before the
	// modem starts: a pretone, a text and the mode's name drawn in the
	// waterfall, each when its setting asks for it. All are off by default.
	std::string mode_id_text() const
	{
		const simpledigi::mode_entry *mi = main->cur;
		char t[40];
		const char *vid = mi->vid_name ? mi->vid_name : mi->name;
		switch (mi->mode) {
		case MODE_CONTESTIA:
			snprintf(t, sizeof t, "%s%d/%d", vid, 2 * (1 << S().get_int("contestiatones")), 125 * (1 << S().get_int("contestiabw")));
			return t;
		case MODE_OLIVIA:
			snprintf(t, sizeof t, "%s%d/%d", vid, 2 * (1 << S().get_int("oliviatones")), 125 * (1 << S().get_int("oliviabw")));
			return t;
		case MODE_RTTY:
			snprintf(t, sizeof t, "%s%d/%d", vid, (int)rtty::BAUD[S().get_int("rtty_baud")], rtty::BITS[S().get_int("rtty_bits")]);
			return t;
		case MODE_DOMINOEX4: case MODE_DOMINOEX5: case MODE_DOMINOEX8:
		case MODE_DOMINOEX11: case MODE_DOMINOEX16: case MODE_DOMINOEX22:
			return S().get_bool("DOMINOEX_FEC") ? std::string(vid) + "/FEC" : std::string(vid);
		default:
			return vid;
		}
	}
	void ids_before() { ids_before(txo, mm(), h.tx.once_mode_id); }
	void ids_before(simpledigi::TxOutput &txo, simpledigi::Modem *m, bool once_mode_id)
	{
		const double tone = m->get_txfreq_woffset();
		if (S().get_double("pretone") > 0.2) txo.pretone(S().get_double("pretone"), tone);
		simpledigi::TxOutput::Video v;
		v.small_font = S().get_bool("ID_SMALL");
		v.chars_per_row = S().get_int("videowidth");
		v.limit_500 = S().get_bool("vidlimit");
		v.limit_mode = S().get_bool("vidmodelimit");
		v.mode_bandwidth = m->get_bandwidth();
		if (S().get_bool("sendtextid") && !S().get_string("strTextid").empty()) txo.video_text(S().get_string("strTextid"), tone, v);
		if ((S().get_bool("sendid") || once_mode_id) && video_id_mode(main->cur->mode)) txo.video_text(mode_id_text(), tone, v);
	}
	// After the modem's ending: " DE " and the call in Morse, at the tone the
	// transmission was sent on. (fldigi's sat one transmit offset lower.)
	void cw_id_after() { cw_id_after(txo, mm(), h.tx.once_cw_id, true); }
	void cw_id_after(simpledigi::TxOutput &txo, simpledigi::Modem *m, bool once_cw_id, bool echo)
	{
		// fldigi's cwid_modes: every mode but CW. <CWID> (tx.start cwId) sends it in any mode.
		if (!((S().get_bool("CWid") && main->cur->mode != MODE_CW) || once_cw_id) || S().get_string("myCall").empty()) return;
		const std::string text = " DE " + S().get_string("myCall");
		if (echo) for (unsigned char c : text) main->text(simpledigi::EventSink::TEXT_ECHO, c, simpledigi::EventSink::STYLE_XMIT);
		txo.cw_id(text, m->get_txfreq_woffset(), S().get_int("CWIDwpm"));
	}

	// ---- the transmitted signal on the waterfall ------------------------------
	// While transmitting nothing is received, so the waterfall would stand
	// still. As fldigi's "view transmit signal": the audio that goes to the
	// radio is drawn in its place, at modem.TxMonitorDb, while
	// modem.viewXmtSignal is on. Rows of stream 0 as the receive ones (their
	// dial is the radio's VFO, which a transmission on an IQ source has moved);
	// for an IQ source also rows of stream 1, the same picture put where the
	// signal is in the window.
	simpledigi::AudioSpectrum tx_spectrum;
	SRC_STATE *txv_src = 0;
	int txv_rate = 0;
	std::vector<double> txv_acc;
	int txv_blocks = 0;                 // transforms since the transmission began
	void tx_view_reset()
	{
		tx_spectrum.clear();
		txv_acc.clear();
		txv_blocks = 0;
		if (txv_src) src_reset(txv_src);
	}
	void tx_view(const double *s, size_t n, int rate)
	{
		if (n == 0 || rate < 1000 || !S().get_bool("viewXmtSignal")) return;
		if (!h.spectrum_wanted && !h.wideband_wanted) return;
		const double gain = pow(10.0, S().get_int("TxMonitorDb") / 20.0);
		if (rate == BASE_RATE) {
			for (size_t i = 0; i < n; i++) txv_acc.push_back(s[i] * gain);
		} else {
			if (!txv_src || txv_rate != rate) {
				if (txv_src) src_delete(txv_src);
				int e = 0;
				txv_src = src_new(SRC_SINC_FASTEST, 1, &e);
				txv_rate = rate;
				if (!txv_src) return;
			}
			float in[512], out[2048];
			for (size_t at = 0; at < n; at += 512) {
				const size_t k = n - at < 512 ? n - at : 512;
				for (size_t i = 0; i < k; i++) in[i] = (float)(s[at + i] * gain);
				SRC_DATA sd{};
				sd.data_in = in; sd.input_frames = (long)k;
				sd.data_out = out; sd.output_frames = 2048;
				sd.src_ratio = (double)BASE_RATE / rate;
				if (src_process(txv_src, &sd)) return;
				for (long i = 0; i < sd.output_frames_gen; i++) txv_acc.push_back(out[i]);
			}
		}
		size_t at = 0;
		for (; txv_acc.size() - at >= (size_t)BLOCK; at += BLOCK) {
			tx_spectrum.feed(txv_acc.data() + at, BLOCK);
			// The transform looks at a second of audio. Until three quarters
			// of that is the transmission, what there is of it sits towards the
			// window's edge: weak, and smeared across kilohertz. Drawn, that is
			// a wide burst at every key-down which the signal does not have.
			// No rows for those three quarters of a second.
			if (txv_blocks < simpledigi::AudioSpectrum::FFT_LEN / BLOCK * 3 / 4) { txv_blocks++; continue; }
			const int span = tx_spectrum.span_hz();
			std::vector<uint8_t> row((size_t)span);
			for (int i = 0; i < span; i++) {
				double p = tx_spectrum.power(i);
				int v = p > 0 ? (int)lround(255.0 + 2.0 * (10.0 * log10(p) + 7.535)) : 0;
				row[(size_t)i] = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
			}
			const double vfo = (double)radio.vfo_hz;
			if (h.wideband_wanted && iq && center > 0 && vfo > 0) {
				Event e(Event::SPECTRUM);
				e.b = 1;
				e.time_ms = stamp();
				e.disc = disc;
				e.rf = center;
				e.a = 1;
				e.flag = true;   // the transmitted signal, not what is received
				e.bytes.assign((size_t)iq::SPAN_HZ, 0);
				// The window's byte scale ends at IqSpectrum::REF_DB (-40 dBFS), the
				// audio one at 0: 40 bytes up puts the signal 20 dB lower in the
				// window, where a strong received signal is, with the skirts of
				// the transform below the noise.
				for (int i = 1; i < span; i++) {
					if (!row[(size_t)i]) continue;
					const int v = row[(size_t)i] + 40 > 255 ? 255 : row[(size_t)i] + 40;
					const double rf = radio.usb ? vfo + i : vfo - i;
					const long k = lround(rf - (center - iq::HALF_SPAN_HZ));
					if (k >= 0 && k < iq::SPAN_HZ && v > e.bytes[(size_t)k]) e.bytes[(size_t)k] = (uint8_t)v;
				}
				batch.push_back(std::move(e));
			}
			if (h.spectrum_wanted) {
				Event e(Event::SPECTRUM);
				e.time_ms = stamp();
				e.disc = disc;
				e.rf = vfo;
				e.a = vfo > 0 ? (radio.usb ? 1 : -1) : 0;
				e.flag = true;
				e.bytes = std::move(row);
				batch.push_back(std::move(e));
			}
		}
		txv_acc.erase(txv_acc.begin(), txv_acc.begin() + (long)at);
	}

	// To the audio ring at the radio's rate, in pieces of 512 samples, each
	// waiting for room: that paces the modem, and no write, however long,
	// makes the ring grow. After an abort the samples are thrown away.
	void write_tx(const double *s, size_t n, int rate)
	{
		TxControl &t = h.tx;
		tx_wrote = true;
		if (t.abort || rate < 1000) return;
		tx_view(s, n, rate);
		tx_seconds += (double)n / rate;
		if (tx_seconds > t.limit_s) { t.abort_with("timeout"); return; }   // audio produced, not time passed: a modem cannot outrun it
		const int to = t.tx_rate;
		if (rate != to && (!tx_src || tx_src_from != rate || tx_src_to != to)) {
			if (tx_src) src_delete(tx_src);
			int e = 0;
			tx_src = src_new(SRC_SINC_MEDIUM_QUALITY, 1, &e);
			tx_src_from = rate; tx_src_to = to;
			if (!tx_src) { t.abort_with("radio"); return; }
		}
		float in[512];
		for (size_t at = 0; at < n && !t.abort; at += 512) {
			// One tx_process() call can be many seconds of audio (an Olivia
			// block, a whole NAVTEX message, a picture, a fax of many
			// minutes). Commands are answered meanwhile, and tx.stop and
			// tx.abort reach the modem now, not when the call returns: its
			// picture and fax loops look at the stop flag.
			h.service_tasks();
			if (main->modem && t.stop == TxControl::STOP_NOW && !stop_seen) {
				stop_seen = true;
				t.clear_text();
				main->modem->set_stopflag(true);
			}
			if (main->modem && t.abort) main->modem->set_stopflag(true);
			size_t k = n - at < 512 ? n - at : 512;
			for (size_t i = 0; i < k; i++) {
				double v = s[at + i];
				in[i] = (float)(v > 1.0 ? 1.0 : v < -1.0 ? -1.0 : v);
			}
			const float *out = in;
			size_t made = k;
			if (rate != to) {
				tx_out.resize(k * (size_t)to / (size_t)rate + 64);
				SRC_DATA sd;
				memset(&sd, 0, sizeof sd);
				sd.data_in = in; sd.input_frames = (long)k;
				sd.data_out = tx_out.data(); sd.output_frames = (long)tx_out.size();
				sd.src_ratio = (double)to / rate;
				if (src_process(tx_src, &sd) != 0) { t.abort_with("radio"); return; }
				out = tx_out.data();
				made = (size_t)sd.output_frames_gen;
			}
			if (made && !t.put_audio(out, made, to)) { t.abort_with("radio"); return; }   // the radio stopped taking audio
		}
	}
};

Host::Host(EventQueue &q, const std::string &settings_path, bool v)
	: tx(q), events(q), path(settings_path), verbose(v), d(new Impl(*this)) {}

Host::~Host() { stop(); delete d; }

std::string Host::adif_name(const std::string &mode)
{
	const simpledigi::mode_entry *m = simpledigi::find_mode(mode.c_str());
	if (!m) return "";
	return m->adif_submode && *m->adif_submode ? m->adif_submode : m->adif_mode ? m->adif_mode : "";
}

bool Host::start(std::string &err)
{
	if (!settings::load(path, err)) return false;
	gain_db = settings::engine.gainDb;
	at_start = settings::engine;
	at_start_call = settings::modem().get_string("myCall");
	{ std::lock_guard<std::mutex> l(swap_m); swap_list = settings::engine.iqSwapServers; }
	apply_blanker();
	double lv = settings::engine.txLevelDb;
	tx.level_db = lv > 0 ? 0 : lv < -60 ? -60 : lv;
	thread = std::thread([this] { run(); });
	return true;
}

void Host::stop()
{
	close_wav();
	if (!thread.joinable()) return;
	tx.lock("engine_exit");   // aborts a transmission; the modem thread stops waiting for the radio
	{ std::lock_guard<std::mutex> l(m); quit = true; }
	cv.notify_all();
	room.notify_all();
	thread.join();
}

void Host::emit(Event &&e) { d->add(std::move(e)); }


std::map<int, DecoderTrack> Host::take_with_tracks(EventQueue::Taken &out)
{
	std::lock_guard<std::mutex> l(track_m);   // push_batch holds it across both of its steps
	events.take(out);
	return tracks;
}

void Host::test_messages()
{
	const double period = 15000, start = floor(now_ms() / period) * period;
	char st[32], pd[32];
	snprintf(st, sizeof st, "%.0f", start);
	snprintf(pd, sizeof pd, "%.0f", period);
	const char *a[] = { "_slotStartMs", st, "_periodMs", pd, "_audioHz", "1234.5", "_snrDb", "-12", "_dtS", "0.3", "from", "SD1TEST", "to", "CQ", "grid", "FN42" };
	d->main->message("slottest.text", "CQ SD1TEST FN42", a, 8);
	char rep[32];
	snprintf(rep, sizeof rep, "%llu", d->main->messages);
	const char *b[] = { "_slotStartMs", st, "_periodMs", pd, "_audioHz", "1234.5", "_snrDb", "-11", "_dtS", "0.3", "_replaces", rep, "from", "SD1TEST", "to", "CQ", "grid", "FN43" };
	d->main->message("slottest.text", "CQ SD1TEST FN43", b, 9);
	d->main->message_slot("slottest", start, period);
	push_batch();
}

void Host::post(std::function<void()> fn)
{
	{ std::lock_guard<std::mutex> l(m); tasks.push_back(std::move(fn)); }
	cv.notify_all();
}

unsigned Host::audio_begin()
{
	std::lock_guard<std::mutex> l(m);
	chunks.clear();
	queued = 0;
	room.notify_all();
	return ++source_now;
}

// Samples as a source gave them may hold NaN or infinities (float audio
// from a radio or a file): one of them would stay in every filter after it
// for good. They become silence; a sample far beyond full scale is held at
// SANE_MAX, which no source sends and no filter's sums overflow from.
static void sane(std::vector<float> &v)
{
	const float SANE_MAX = 1000.f;
	for (float &x : v) {
		if (!std::isfinite(x)) x = 0.f;
		else if (x > SANE_MAX) x = SANE_MAX;
		else if (x < -SANE_MAX) x = -SANE_MAX;
	}
}

void Host::push_audio(unsigned source, const float *mono, size_t n, int rate, bool wait_for_room, double t0_ms)
{
	if (n == 0 || rate < 1000) return;
	std::unique_lock<std::mutex> l(m);
	if (wait_for_room) {
		// a file played faster than real time waits here for the decoder
		room.wait(l, [&] { return quit || source != source_now || queued < (size_t)rate; });
	} else if (queued > (size_t)rate * 5) {
		// a live source the decoder cannot keep up with: drop the oldest audio
		while (!chunks.empty() && queued > (size_t)rate * 2) {
			queued -= chunks.front().frames();
			chunks.pop_front();
		}
	}
	if (quit || source != source_now) return;
	chunks.push_back(Chunk{ source, rate, false, t0_ms, std::vector<float>(mono, mono + n) });
	sane(chunks.back().s);
	queued += n;
	l.unlock();
	cv.notify_all();
}

void Host::push_iq(unsigned source, const float *iqs, size_t n, double t0_ms)
{
	if (n == 0) return;
	std::unique_lock<std::mutex> l(m);
	if (queued > (size_t)iq::RATE * 5) {   // the decoder cannot keep up: drop the oldest
		while (!chunks.empty() && queued > (size_t)iq::RATE * 2) {
			queued -= chunks.front().frames();
			chunks.pop_front();
		}
	}
	if (quit || source != source_now) return;
	Chunk c{ source, iq::RATE, false, t0_ms, std::vector<float>(iqs, iqs + 2 * n) };
	sane(c.s);
	c.iq = true;
	chunks.push_back(std::move(c));
	queued += n;
	l.unlock();
	cv.notify_all();
}

void Host::push_end(unsigned source)
{
	{
		std::lock_guard<std::mutex> l(m);
		if (source != source_now) return;
		chunks.push_back(Chunk{ source, 0, true, 0, {} });
	}
	cv.notify_all();
}

void Host::audio_status(const char *source, const char *state, const std::string &detail, int rate)
{
	Json j = Json::object();
	{
		std::lock_guard<std::mutex> l(status_m);
		if (source) { st_source = source; st_state = state; st_detail = detail; st_rate = rate; }
		j["source"] = st_source;
		j["state"] = st_state;
		j["detail"] = st_detail;
		j["sampleRate"] = st_rate;
		j["gainDb"] = gain_db.load();
		// An IQ source: its window, and the I/Q swap in use.
		j["kind"] = st_iq ? "iq" : "audio";
		if (st_iq) {
			j["centerRfHz"] = st_center > 0 ? Json(st_center) : Json();
			j["spanHz"] = (int)iq::SPAN_HZ;
			// Where the centre may be moved: as far as the radio's stream reaches.
			if (st_cmin > 0 && st_cmax > st_cmin) { j["centerMinHz"] = st_cmin; j["centerMaxHz"] = st_cmax; }
			j["iqSwap"] = st_swap;
		}
	}
	events.push(Event::state("audio", j));
}

void Host::audio_kind(bool on)
{
	std::lock_guard<std::mutex> l(status_m);
	st_iq = on;
	st_center = 0;
	st_cmin = st_cmax = 0;
	st_swap = false;
}

void Host::audio_center(double hz, double min_hz, double max_hz)
{
	{
		std::lock_guard<std::mutex> l(status_m);
		if (!st_iq || (hz == st_center && min_hz == st_cmin && max_hz == st_cmax)) return;
		st_center = hz;
		st_cmin = min_hz;
		st_cmax = max_hz;
	}
	audio_status(0, 0, "", 0);
	post([this, hz] { d->set_center(hz); });
}

void Host::audio_swap(bool on)
{
	{
		std::lock_guard<std::mutex> l(status_m);
		if (!st_iq || on == st_swap) return;
		st_swap = on;
	}
	audio_status(0, 0, "", 0);
}

bool Host::iq_swap_for(const std::string &server)
{
	std::lock_guard<std::mutex> l(swap_m);
	size_t a = 0;
	while (a <= swap_list.size()) {
		size_t b = swap_list.find(';', a);
		if (b == std::string::npos) b = swap_list.size();
		if (swap_list.compare(a, b - a, server) == 0 && b - a == server.size()) return true;
		a = b + 1;
	}
	return false;
}

void Host::remember_swap(const std::string &server, bool on)
{
	if (server.empty()) return;
	std::string list;
	{
		std::lock_guard<std::mutex> l(swap_m);
		std::string out;
		size_t a = 0;
		while (a < swap_list.size()) {
			size_t b = swap_list.find(';', a);
			if (b == std::string::npos) b = swap_list.size();
			std::string one = swap_list.substr(a, b - a);
			if (!one.empty() && one != server) out += (out.empty() ? "" : ";") + one;
			a = b + 1;
		}
		if (on) out += (out.empty() ? "" : ";") + server;
		swap_list = out;
		list = out;
	}
	post([this, list] { settings::engine.iqSwapServers = list; engine_setting_changed("iqSwapServers"); });
}

// ---- WAV source ------------------------------------------------------------

bool Host::open_wav(const std::string &file, bool fast, bool loop, std::string &err)
{
	close_wav();
	SF_INFO si;
	memset(&si, 0, sizeof si);
	SNDFILE *f = sf_open(file.c_str(), SFM_READ, &si);
	if (!f) { err = std::string("cannot read ") + file + ": " + sf_strerror(0); return false; }
	if (si.channels < 1 || si.samplerate < 1000) { sf_close(f); err = "not an audio file this engine can use"; return false; }
	unsigned source = audio_begin();
	wav_quit = false;
	audio_kind(false);
	audio_status("wav", "running", file, si.samplerate);
	wav_thread = std::thread([this, f, si, fast, loop, source] {
		const int frames = si.samplerate / 20;   // 50 ms
		std::vector<float> in((size_t)frames * si.channels), mono((size_t)frames);
		auto due = std::chrono::steady_clock::now();
		const double start_ms = now_ms();   // the recording's time line starts now, also when played fast
		sf_count_t pos = 0;
		while (!wav_quit) {
			sf_count_t n = sf_readf_float(f, in.data(), frames);
			if (n <= 0) {
				if (loop && pos > 0 && sf_seek(f, 0, SEEK_SET) == 0) continue;
				push_end(source);
				break;
			}
			for (sf_count_t i = 0; i < n; i++) {
				float a = 0;
				for (int c = 0; c < si.channels; c++) a += in[(size_t)i * si.channels + c];
				mono[(size_t)i] = a / si.channels;
			}
			push_audio(source, mono.data(), (size_t)n, si.samplerate, fast, start_ms + 1000.0 * pos / si.samplerate);
			pos += n;
			if (!fast) {
				due += std::chrono::microseconds((long long)(1e6 * n / si.samplerate));
				std::this_thread::sleep_until(due);
			}
		}
		sf_close(f);
	});
	return true;
}

void Host::close_wav()
{
	if (!wav_thread.joinable()) return;
	wav_quit = true;
	audio_begin();            // releases a reader waiting for room, and drops its audio
	wav_thread.join();
}

// ---- the modem thread --------------------------------------------------------

void Host::run()
{
	EngineSettings &es = settings::engine;
	// RSID and SigID listen beside decoder 0 and report to it; RSID's tones go
	// out with its transmit audio. set_mode() keeps listener.modem its modem.
	d->listener.events = d->main;
	d->listener.make_modem = make_any_modem;
	d->listener.tx_audio = &d->txo;
	d->rsid = new cRsId(settings::modem(), d->listener);   // listens only while the setting modem.rsid is on
	d->sigid = new SigIdReceiver(settings::modem(), d->listener);
	{
		Dec &m0 = *d->main;
		m0.rx.afc = es.afc;
		m0.rx.squelch = es.squelch;
		m0.rx.squelch_level = es.squelchLevel;
		m0.rx.reverse = es.reverse;
		m0.carrier = es.carrierHz;
	}

	Err e;
	if (!set_mode(0, es.mode, e)) {
		fprintf(stderr, "simpledigi-engine: %s; starting in BPSK31\n", e.message.c_str());
		set_mode(0, "BPSK31", e);
	}
	emit_rx(0);
	apply_monitor();
	push_batch();

	for (;;) {
		std::deque<std::function<void()> > todo;
		Chunk c{ 0, 0, false, 0, {} };
		bool have = false;
		{
			std::unique_lock<std::mutex> l(m);
			// While transmitting the loop does not wait: each turn is one step
			// of the transmission, and commands are handled between steps.
			// While a start waits for the radio's VFO it looks every 10 ms.
			auto work = [&] { return quit || !tasks.empty() || !chunks.empty(); };
			if (d->tx_active) {}
			else if (d->pending) cv.wait_for(l, std::chrono::milliseconds(10), work);
			else cv.wait(l, work);
			if (quit) break;
			todo.swap(tasks);
			if (d->tx_active) {
				// Not receiving while transmitting: what the radio sends meanwhile is dropped.
				have = !chunks.empty();
				chunks.clear();
				queued = 0;
			} else if (!chunks.empty()) {
				c = std::move(chunks.front());
				chunks.pop_front();
				queued -= c.frames();
				have = true;
			}
		}
		if (have) room.notify_all();
		// Each task's replies go to the event queue as it ends: a burst of
		// commands does not pile up its replies here, out of the queue's limits.
		for (auto &fn : todo) { fn(); push_batch(); }
		if (d->pending && !d->tx_active) tx_poll();
		push_batch();   // replies go out before a transmit step, which may wait for the radio
		if (d->tx_active) tx_step();
		else if (have) process(c);
		push_batch();
	}
	if (d->tx_active) { tx.abort_with("engine_exit"); tx_finish("engine_exit"); }
	record_stop("engine_exit");
	d->monitor.close();
	push_batch();

	std::string err;
	if (!save_settings(err)) fprintf(stderr, "simpledigi-engine: %s\n", err.c_str());
}

// Commands that arrived while the modem thread is inside a transmission's
// tx_process(): run them from the audio sink's wait. Safe because every
// command that would touch the modem answers "busy" while transmitting.
void Host::service_tasks()
{
	std::deque<std::function<void()> > todo;
	{
		std::lock_guard<std::mutex> l(m);
		if (tasks.empty()) return;
		todo.swap(tasks);
	}
	for (auto &fn : todo) { fn(); push_batch(); }
}

// The level meter: the source's own samples, and the same after the gain
// (what the modem is given). gain is the factor in force for this chunk; the
// "post" numbers use the latest one, so they settle within a second of a change.
void Host::measure(const std::vector<float> &s, int rate, double gain)
{
	for (float v : s) {
		double a = fabs(v);
		if (a > d->lv_peak) d->lv_peak = a;
		if (a >= 0.999) d->lv_clipped++;
		if (a > 1.0) d->lv_over++;                    // float audio can run over full scale without being flattened
		if (a * gain >= 0.999) d->lv_post_clipped++;
		d->lv_sumsq += (double)v * v;
	}
	d->lv_n += (long)s.size();
	if (d->lv_n < rate) return;
	double pct = 100.0 * d->lv_clipped / d->lv_n;
	Json j = Json::object();
	j["peakDbfs"] = round(dbfs(d->lv_peak) * 10) / 10;
	j["rmsDbfs"] = round(dbfs(sqrt(d->lv_sumsq / d->lv_n)) * 10) / 10;
	j["clippedPct"] = round(pct * 100) / 100;
	j["clipping"] = pct > 0.1;
	j["overPct"] = round(100.0 * d->lv_over / d->lv_n * 100) / 100;
	j["postPeakDbfs"] = round(dbfs(d->lv_peak * gain) * 10) / 10;
	j["postRmsDbfs"] = round(dbfs(sqrt(d->lv_sumsq / d->lv_n) * gain) * 10) / 10;
	j["postClipping"] = 100.0 * d->lv_post_clipped / d->lv_n > 0.1;
	j["gainDb"] = gain_db.load();
	emit(Event::state("audio.level", j));
	d->lv_peak = d->lv_sumsq = 0;
	d->lv_n = d->lv_clipped = d->lv_over = d->lv_post_clipped = 0;
}

void Host::process(Chunk &c)
{
	if (c.source != source_now) return;
	if (c.source != d->seen_source) {      // a new source: start clean
		d->seen_source = c.source;
		d->acc.clear();
		if (d->in_src) src_reset(d->in_src);
		d->lv_peak = d->lv_sumsq = 0;
		d->lv_n = d->lv_clipped = d->lv_over = d->lv_post_clipped = 0;
		d->clock_ms = c.t0;
		d->lift.reset();
		d->src_in = d->src_out = 0;
		d->disc++;
		d->disc_samples = 0;
		d->timeline("source");
		d->spec.reset();
		d->win_noise.reset();
		d->win_noise_audio = 0;
		d->chan.reset();
		for (auto &kv : d->decs) if (kv.second->own) { kv.second->own->chan.reset(); kv.second->own->audio.clear(); kv.second->own->spec.clear(); kv.second->own->lift.reset(); }
		for (auto &w : d->wide) { w->chan.reset(); w->det.reset(); }
		d->wide_sigid.clear();
		for (auto &w : d->scans) w->restart_rx();
		d->rsid_end_all("source");      // the signals are others
	} else if (!c.end) {
		// Where the clock says this chunk should start, against where its
		// time stamp says it does. Follow small differences slowly (the
		// source's clock and ours drift); jump on a big one (audio was lost).
		// The resampler holds some audio back (a few ms): the next sample to
		// come out of it is that much older than this chunk's first.
		double held_ms = !c.iq && d->in_src && d->in_rate == c.rate ? d->src_in * 1000.0 / c.rate - d->src_out * 1000.0 / BASE_RATE : 0;
		double expected = d->clock_ms + d->acc.size() * 1000.0 / BASE_RATE;
		double diff = c.t0 - held_ms - expected;
		if (fabs(diff) > 250) {
			d->clock_ms += diff; d->gap_count++;
			d->disc++;
			d->disc_samples = 0;
			d->timeline("gap");
		}
		else d->clock_ms += diff * 0.02;
	}
	if (c.end) {
		// The last part block as it is (as modem_decode does), then the
		// silence this mode needs to print what is still in its interleaver.
		if (!d->acc.empty()) block(d->acc.data(), (int)d->acc.size());
		d->acc.clear();
		// Very quiet noise (about -100 dBFS), not digital zero, and the same
		// numbers modem_decode feeds: on exact zeros Olivia divides 0 by 0.
		double tail = 0;   // the longest any of the decoders needs
		for (auto &kv : d->decs) if (kv.second->cur && kv.second->cur->flush_s > tail) tail = kv.second->cur->flush_s;
		if (tail > 600) tail = 600;
		double q[BLOCK];
		d->noise_seed = 12345;
		d->lift.hold(true);   // this noise is not the source's: the lift stays as the recording left it
		d->tail = true;       // decoders on their own channels hear it too
		for (long k = 0; k < (long)(tail * BASE_RATE / BLOCK); k++) {
			for (int i = 0; i < BLOCK; i++) {
				d->noise_seed = d->noise_seed * 1664525u + 1013904223u;
				q[i] = ((d->noise_seed >> 8) / 16777216.0 - 0.5) * 2e-5;
			}
			block(q, BLOCK);
		}
		d->lift.hold(false);
		d->tail = false;
		report_tracking(true);
		push_batch();
		std::string detail;
		{ std::lock_guard<std::mutex> l(status_m); detail = st_detail; }
		audio_status("wav", "ended", detail, 0);
		return;
	}

	double g = pow(10.0, gain_db / 20.0);
	if (c.iq) iq_block(c, (float)g);   // from here on it is 8 kHz audio like any other
	if (d->iq) d->win_noise_audio = d->win_noise.audio_ms_per_hz() * g * g;
	measure(c.s, c.rate, g);

	if (c.rate == BASE_RATE) {
		for (float v : c.s) d->acc.push_back(v * g);
	} else {
		if (!d->in_src || d->in_rate != c.rate) {
			if (d->in_src) src_delete(d->in_src);
			int err = 0;
			d->in_src = src_new(SRC_SINC_MEDIUM_QUALITY, 1, &err);
			d->in_rate = c.rate;
			d->src_in = d->src_out = 0;
		}
		if (!d->in_src) return;
		if (g != 1.0) for (float &v : c.s) v = (float)(v * g);
		std::vector<float> out(c.s.size() * BASE_RATE / (size_t)c.rate + 64);
		SRC_DATA sd;
		memset(&sd, 0, sizeof sd);
		sd.data_in = c.s.data(); sd.input_frames = (long)c.s.size();
		sd.data_out = out.data(); sd.output_frames = (long)out.size();
		sd.src_ratio = (double)BASE_RATE / c.rate;
		if (src_process(d->in_src, &sd) != 0) return;
		d->src_in += sd.input_frames_used;
		d->src_out += sd.output_frames_gen;
		for (long i = 0; i < sd.output_frames_gen; i++) d->acc.push_back(out[(size_t)i]);
	}
	size_t at = 0;
	for (; at + BLOCK <= d->acc.size(); at += BLOCK) block(&d->acc[at], BLOCK);
	d->acc.erase(d->acc.begin(), d->acc.begin() + (long)at);
}

// A block of the IQ window: its spectrum (stream 1) for clients that want
// it, and the decoder's channel of it, which becomes the chunk's audio.
void Host::iq_block(Chunk &c, float gain)
{
	const size_t n = c.s.size() / 2;
	if (wideband_wanted) {
		// Rows are stamped on the audio clock: this chunk begins where the
		// clock's next sample is (the channel makes one 8 kHz sample of two).
		const double start = d->clock_ms + d->acc.size() * 1000.0 / BASE_RATE;
		size_t at = 0;
		while (at < n) {
			bool ready = false;
			at += d->spec.feed(&c.s[2 * at], n - at, ready);
			if (!ready) continue;
			Event e(Event::SPECTRUM);
			e.b = 1;                        // stream 1: the window
			e.time_ms = start + ((double)at - iq::IqSpectrum::HOP) * 1000.0 / iq::RATE;   // the first sample of the last hop
			e.disc = d->disc;
			e.rf = d->center;               // the window's centre when the row was made
			e.a = d->center > 0 ? 1 : 0;
			d->spec.row(e.bytes);
			batch.push_back(std::move(e));
		}
	}
	if (d->center > 0 && d->chan_dial != 0 && S().get_bool("rsid") && S().get_bool("rsidWideSearch")) {
		if (d->wide.empty()) {
			int source = 1;
			for (double off : { -4500.0, -500.0, 500.0 }) {
				d->wide.emplace_back(new Impl::WideRsid(off, settings::modem(), d->listener));
				Impl::WideRsid *w = d->wide.back().get();
				const int src = source++;
				w->det.standalone(iq::AUDIO_RATE, [this, w, src](int mode, int freq, bool eot, bool sw) {
					// its audio frequency, as one in the decoder's channel
					const double hz = d->center + w->offset + freq - d->chan_dial;
					d->main->rsid_from(src, mode, (int)lround(hz), eot, sw);
				});
			}
		}
		for (auto &w : d->wide) {
			w->audio.clear();
			w->chan.process(c.s.data(), n, w->audio);
			w->det.receive(w->audio.data(), w->audio.size());
		}
	}
	if (d->center > 0 && d->chan_dial != 0 && S().get_bool("sigid")) {
		if (d->wide_sigid.empty() || d->wide_sigid_center != d->center) {
			// a window that moved: the signals are others
			d->wide_sigid.clear();
			d->wide_sigid_center = d->center;
			// SigID looks at 100 to 3900 Hz of its channel
			d->wide_sigid.emplace_back(new Impl::WideSigid(*d, -4500.0, -1e9, -1500.0));
			d->wide_sigid.emplace_back(new Impl::WideSigid(*d, -2000.0, -1500.0, 1500.0));
			d->wide_sigid.emplace_back(new Impl::WideSigid(*d, 500.0, 1500.0, 1e9));
		}
		for (auto &w : d->wide_sigid) w->feed(c.s.data(), n);
	} else if (!d->wide_sigid.empty()) d->wide_sigid.clear();
	d->scan_window(c.s.data(), n);
	d->win_noise.feed(c.s.data(), n);
	// the other decoders' own channels (IQ#6), with the input gain
	auto own_audio = [&](Dec *dc) {
		Dec::Own *w = dc->own.get();
		if (!w) return;
		const size_t from = w->audio.size();
		w->chan.process(c.s.data(), n, w->audio);
		for (size_t i = from; i < w->audio.size(); i++) w->audio[i] *= gain;
	};
	for (auto &kv : d->decs) own_audio(kv.second);
	for (auto &r : d->rsid_decs) own_audio(r.dc.get());
	d->chan_audio.clear();
	d->chan.process(c.s.data(), n, d->chan_audio);
	c.s.swap(d->chan_audio);
	c.rate = iq::AUDIO_RATE;
	c.iq = false;
}

// Hands the collected events to the queue. They were stamped when they were
// made (Impl::add); the host's own record of the decoder (events.h) is
// brought up to date here.
void Host::push_batch()
{
	if (batch.empty()) return;
	// One step for both, so that take_with_track never sees the record
	// ahead of the queue.
	std::lock_guard<std::mutex> l(track_m);
	for (const Event &e : batch) {
		if (e.type == Event::STATE && e.s == "decoder.destroyed") tracks.erase(e.decoder);
		else tracks[e.decoder].apply(e);
	}
	events.push_all(batch);
}

// RSID and SigID hear the same audio as the modem, as fldigi's receive loop
// gives it to them, when their settings (modem.rsid, modem.sigid) are on.
void Host::listen(const double *buf, int n)
{
	if (d->sigid_on && !S().get_bool("sigid")) {
		// SigID turned off: its decoders stop (start() when it is on again)
		d->sigid->stop();
		d->sigid_on = false;
	}
	if (!S().get_bool("rsid") && !S().get_bool("sigid")) return;
	float f[4096];
	if (n > 4096) n = 4096;
	for (int i = 0; i < n; i++) f[i] = (float)buf[i];
	if (d->rsid && S().get_bool("rsid")) d->rsid->receive(f, n);
	// with an IQ source SigID listens across the window instead (Impl::WideSigid)
	if (!d->wide_sigid.empty()) { if (d->sigid_on) d->sigid->stop(); d->sigid_on = false; }
	else if (d->sigid && S().get_bool("sigid")) {
		if (!d->sigid_on) { d->sigid->start(); d->sigid_on = true; }
		d->sigid->receive(f, n, d->mm()->get_samplerate());
	}
}

// One block through the modem and the spectrum service: the receive loop.
void Host::block(double *buf, int n)
{
	// Decoder 0 first, with RSID and SigID listening beside it; then the
	// others, each at its own carrier in the same audio. The spectrum
	// service gets the block last: what a modem asks it is true of the
	// blocks before the one it is decoding (docs/INTERFACE.md).
	d->raw.assign(buf, buf + n);
	if (d->iq) d->lift.apply(buf, n);
	// An IQ source's noise is measured across its whole window; the
	// decoders' squelches read it through the spectrum, at the lifted level.
	// Otherwise the spectrum measures it from this audio.
	{
		const double lg = d->iq ? pow(10.0, d->lift.gain_db() / 20.0) : 0.0;
		d->spectrum.set_noise(d->iq ? d->win_noise_audio * lg * lg : 0.0);
	}
	auto feed_other = [&](Dec *dc) {
		if (!dc->own) { dc->feed(buf, n, [](const double *, int) {}); return; }
		// Its own channel, with its own lift. A channel made since decoder
		// 0's last block may be a sample short: it waits for the next block.
		// After a recording it hears the same quiet noise as decoder 0.
		Dec::Own &w = *dc->own;
		double b[BLOCK];
		int k = 0;
		if (d->tail) { k = n; for (int i = 0; i < n; i++) b[i] = d->raw[(size_t)i]; }
		else if (w.audio.size() >= (size_t)n || n < BLOCK) {
			k = (int)std::min<size_t>((size_t)n, w.audio.size());
			for (int i = 0; i < k; i++) b[i] = w.audio[(size_t)i];
			w.audio.erase(w.audio.begin(), w.audio.begin() + k);
		}
		if (k == 0) return;
		w.lift.hold(d->tail);
		w.lift.set_noise(d->win_noise_audio * iq::AUDIO_HZ);
		w.lift.apply(b, k);
		const double lift_g = pow(10.0, w.lift.gain_db() / 20.0);
		w.spec.set_noise(d->win_noise_audio * lift_g * lift_g);
		dc->feed(b, k, [](const double *, int) {});
		w.spec.feed(b, k);
		dc->follow_band();
	};
	for (auto &kv : d->decs) {
		if (kv.first == 0) kv.second->feed(buf, n, [this](const double *b, int k) { listen(b, k); });
		else feed_other(kv.second);
	}
	// the decoders started for RSIDs (one may have started in decoder 0's block)
	for (auto &r : d->rsid_decs) feed_other(r.dc.get());
	if (d->blocks % 16 == 0) d->rsid_tick();   // about once a second
	d->spectrum.feed(buf, n);
	if (d->rec) {
		if (sf_write_double(d->rec, d->raw.data(), n) != n) record_stop("error");
		else if ((d->rec_frames += n) >= (long long)BASE_RATE * RECORD_MAX_S) record_stop("limit");
	}
	d->monitor.feed(d->raw.data(), n);
	d->blocks++;
	const double block_ms = d->clock_ms;
	if (d->blocks % 156 == 0) d->timeline("periodic");   // every ten seconds of audio: where the clock is (it follows the source's)

	if (spectrum_wanted && n == BLOCK) {
		// The spectrum is |FFT|^2 of the Blackman-windowed block scaled
		// by 2/N: a full-scale sine reads 0.42^2. Add that back (7.54 dB) so
		// a full-scale sine is 0 dBFS.
		Event e(Event::SPECTRUM);
		e.time_ms = block_ms;
		e.disc = d->disc;
		e.rf = d->rig_hz;               // the dial as it was when this row was made
		e.a = d->rig_hz > 0 ? (d->usb ? 1 : -1) : 0;
		const int span = d->spectrum.span_hz();
		e.bytes.resize((size_t)span);
		const double lift_db = d->iq ? d->lift.gain_db() : 0.0;   // the waterfall reads the source's level, not the lifted one
		for (int i = 0; i < span; i++) {
			double p = d->spectrum.power(i);
			int v = p > 0 ? (int)lround(255.0 + 2.0 * (10.0 * log10(p) + 7.535 - lift_db)) : 0;
			e.bytes[(size_t)i] = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
		}
		batch.push_back(std::move(e));
	}
	if (d->blocks % 3 == 0) report_tracking(false);   // about five times a second
	// Only now does the clock move on: everything this block gave rise to
	// carries the time of its first sample.
	d->clock_ms += n * 1000.0 / BASE_RATE;
	d->disc_samples += n;
	if (batch.size() > 64) push_batch();
}

void Host::report_tracking(bool force)
{
	for (auto &kv : d->decs) kv.second->report(force);
}

// ---- commands, on the modem thread ---------------------------------------------

Json Host::mode_list()
{
	Json out = Json::array();
	for (const simpledigi::mode_entry *mi : simpledigi::all_modes()) {
		Json j = Json::object();
		j["name"] = mi->name;
		j["longName"] = mi->long_name;
		j["bandwidthHz"] = mi->bandwidth;
		j["signalCentreHz"] = mi->centre_hz;   // the signal's middle above the carrier (JTTY: its lowest tone is the carrier)
		j["adifMode"] = mi->adif_mode;
		j["adifSubmode"] = mi->adif_submode;
		j["multiDecoder"] = true;   // can run as a decoder beside decoder 0 (decoder.create): every mode can
		j["transmits"] = !mi->receive_only;   // false: tx.start, tx.tune and tx.wav are refused
		auto it = d->main->made.find((int)mi->mode);
		if (it != d->main->made.end()) j["sampleRate"] = it->second->get_samplerate();   // known once the modem has run
		out.push(j);
	}
	return out;
}

static Err no_decoder(int n) { return Err{ "out_of_range", "no decoder " + std::to_string(n) }; }

bool Host::set_mode(int n, const std::string &name, Err &err)
{
	Dec *dc = d->dec(n);
	if (!dc) { err = no_decoder(n); return false; }
	const simpledigi::mode_entry *mi = simpledigi::find_mode(name.c_str());
	if (!mi) { err = { "unknown_mode", "no mode named " + name }; return false; }
	if (n == 0 && (d->tx_active || d->pending)) { err = { "busy", "not while transmitting" }; return false; }
	dc->pick(mi);
	if (n == 0) {
		// RSID and SigID listen beside decoder 0's modem.
		d->listener.modem = dc->modem;
		d->tx_ended = false;
		if (settings::engine.mode != mi->name) { settings::engine.mode = mi->name; engine_setting_changed("mode"); }
	}
	dc->begin();
	emit_mode(n);
	dc->report(true);
	return true;
}

Json Host::mode_json(int n)
{
	const Dec *dc = d->dec(n);
	Json j = Json::object();
	j["mode"] = dc && dc->cur ? dc->cur->name : "";
	j["bandwidthHz"] = dc && dc->modem ? dc->modem->get_bandwidth() : 0.0;
	j["signalCentreHz"] = dc && dc->cur ? dc->cur->centre_hz : 0.0;
	j["sampleRate"] = dc && dc->modem ? dc->modem->get_samplerate() : 0;
	return j;
}

Json Host::rx_json(int n)
{
	const Dec *dc = d->dec(n);
	Json j = Json::object();
	if (!dc) return j;
	j["carrierHz"] = dc->carrier;
	j["afc"] = dc->rx.afc;
	j["squelch"] = dc->rx.squelch;
	j["squelchLevel"] = dc->rx.squelch_level;
	j["reverse"] = dc->rx.reverse;
	// The RF frequency of the carrier, when the dial is known; with an IQ
	// source, where in the window the decoder is tuned.
	if (dc->rf_of(dc->carrier) > 0) j["rfHz"] = dc->rf_of(dc->carrier);
	// Decoder 0 transmits: whether its transmit frequency is held, and where.
	if (n == 0) {
		j["txLock"] = d->tx_lock;
		if (d->tx_lock && d->iq) {
			j["txRfHz"] = d->tx_lock_rf;
			if (d->chan_dial > 0) j["txCarrierHz"] = d->tx_lock_rf - d->chan_dial;
		} else if (d->tx_lock) {
			j["txCarrierHz"] = d->tx_lock_carrier;
			if (dc->rf_of(d->tx_lock_carrier) > 0) j["txRfHz"] = dc->rf_of(d->tx_lock_carrier);
		}
	}
	return j;
}

void Host::emit_mode(int n)
{
	Event e = Event::state("mode", mode_json(n));
	e.decoder = n;
	d->add(std::move(e));
}

void Host::emit_rx(int n)
{
	Event e = Event::state("rx", rx_json(n));
	e.decoder = n;
	d->add(std::move(e));
}

void Host::emit_rx_all() { for (auto &kv : d->decs) emit_rx(kv.first); }

bool Host::set_rx(int n, const Json &f, Err &err)
{
	Dec *dc = d->dec(n);
	if (!dc) { err = no_decoder(n); return false; }
	const bool is_main = n == 0;
	EngineSettings &es = settings::engine;
	// check everything first, so a bad field changes nothing
	if (f.has("carrierHz") && (!f["carrierHz"].is_num() || f["carrierHz"].num() < 0 || f["carrierHz"].num() > 4000)) {
		err = { f["carrierHz"].is_num() ? "out_of_range" : "bad_request", "carrierHz must be a number from 0 to 4000" }; return false;
	}
	if (f.has("squelchLevel") && (!f["squelchLevel"].is_num() || f["squelchLevel"].num() < 0 || f["squelchLevel"].num() > 100)) {
		err = { f["squelchLevel"].is_num() ? "out_of_range" : "bad_request", "squelchLevel must be a number from 0 to 100" }; return false;
	}
	for (const char *k : { "afc", "squelch", "reverse", "snap" })
		if (f.has(k) && !f[k].is_bool()) { err = { "bad_request", std::string(k) + " must be true or false" }; return false; }
	if (f.has("rfHz") && !f["rfHz"].is_num()) { err = { "bad_request", "rfHz must be a number" }; return false; }
	if (f.has("txLock") && !f["txLock"].is_bool()) { err = { "bad_request", "txLock must be true or false" }; return false; }
	const bool hold = f.has("txLock") && f["txLock"].boolean() && !d->tx_lock;
	if (f.has("txLock") && !is_main) { err = { "not_implemented", "only decoder 0 transmits: txLock is decoder 0's" }; return false; }
	if (hold && !d->mm()) { err = { "failed", "no modem" }; return false; }
	if (hold && d->iq && !(d->tx_active || d->pending) && (d->center <= 0 || d->chan_dial == 0)) { err = { "no_radio", "the IQ window's centre is not known yet" }; return false; }
	// Decoder 0's modem is the one that transmits; the others only listen.
	if (is_main && (d->tx_active || d->pending) && (f.has("carrierHz") || f.has("reverse") || f.has("rfHz"))) { err = { "busy", "carrier and reverse cannot change while transmitting" }; return false; }
	// rfHz: tune the decoder by its frequency on the air. With an IQ source
	// anywhere in the window: the decoder's channel moves, its carrier stays
	// (every decoder has a channel of its own, IQ#6). With an audio source
	// where the radio's dial puts it, as a carrier of 0 to 4000 Hz.
	double rf = 0, rf_carrier = -1;
	const bool move_channel = d->iq;
	if (f.has("rfHz")) {
		rf = f["rfHz"].num();
		if (move_channel) {
			if (d->center <= 0) { err = { "no_radio", "the IQ window's centre is not known yet" }; return false; }
			if (fabs(rf - d->center) > iq::HALF_SPAN_HZ) {
				char b[160];
				snprintf(b, sizeof b, "rfHz must be inside the window, %.0f to %.0f", d->center - iq::HALF_SPAN_HZ, d->center + iq::HALF_SPAN_HZ);
				err = { "out_of_range", b }; return false;
			}
		} else {
			if (d->rig_hz <= 0) {
				err = { "no_radio", d->iq ? "the IQ window's centre is not known yet" : "rfHz needs a radio that reports its frequency (or an IQ source)" }; return false;
			}
			rf_carrier = d->usb ? rf - d->rig_hz : d->rig_hz - rf;
			if (rf_carrier < 0 || rf_carrier > 4000 || f.has("carrierHz")) {
				err = { "out_of_range", f.has("carrierHz") ? "give carrierHz or rfHz, not both" : d->iq ? "rfHz is not within 0 to 4000 Hz of decoder 0's channel" : "rfHz is not within 0 to 4000 Hz of the radio's dial" }; return false;
			}
		}
	}

	// txLock: the transmit frequency is held where it is now (during a
	// transmission: where that one goes out), before anything below moves
	// the receiver. true again while held keeps it where it is.
	if (hold) {
		const bool on_air = d->tx_active || d->pending;
		if (d->iq) d->tx_lock_rf = on_air && d->tx_rf > 0 ? d->tx_rf : (double)llround(d->chan_dial + d->mm()->get_freq());
		else d->tx_lock_carrier = d->mm()->get_freq();   // during a transmission the modem is at its carrier
		d->tx_lock = true;
	} else if (f.has("txLock") && !f["txLock"].boolean()) d->tx_lock = false;
	if (f.has("afc")) { dc->rx.afc = f["afc"].boolean(); if (is_main) { es.afc = dc->rx.afc; engine_setting_changed("afc"); } }
	if (f.has("squelch")) { dc->rx.squelch = f["squelch"].boolean(); if (is_main) { es.squelch = dc->rx.squelch; engine_setting_changed("squelch"); } }
	if (f.has("squelchLevel")) { dc->rx.squelch_level = f["squelchLevel"].num(); if (is_main) { es.squelchLevel = dc->rx.squelch_level; engine_setting_changed("squelchLevel"); } }
	if (f.has("reverse")) {
		dc->rx.reverse = f["reverse"].boolean();
		if (is_main) {
			es.reverse = dc->rx.reverse;
			engine_setting_changed("reverse");
		}
		if (dc->modem) dc->modem->set_reverse(dc->rx.reverse);
		dc->fit_band();
	}
	// The carrier in whole hertz, as carrierHz always is; the modem is given
	// the frequency as asked.
	auto tune = [&](double hz) {
		dc->carrier = (int)lround(hz);
		if (is_main && es.carrierHz != dc->carrier) {
			es.carrierHz = dc->carrier;
			engine_setting_changed("carrierHz");
		}
		if (dc->modem) {
			dc->modem->set_freq(hz);
			dc->freq = dc->modem->get_freq();
		}
		dc->fit_band();
	};
	if (rf_carrier >= 0) tune(rf_carrier);
	if (f.has("carrierHz")) tune((int)lround(f["carrierHz"].num()));
	// snap: the modem looks near the carrier for a signal and moves onto it
	// as it decodes (the rx events show where it went).
	if (f.has("snap") && f["snap"].boolean() && dc->modem) dc->modem->snap_to_signal();
	if (rf > 0 && move_channel) {
		// The channel moves so that the carrier (as set, AFC starting again
		// from it) is at rf. The other decoders have channels of their own:
		// they stay where they are on the air.
		if (dc->modem) {
			dc->modem->set_freq(dc->carrier);
			dc->freq = dc->modem->get_freq();
		}
		if (is_main) {
			d->chan_dial = rf - dc->freq;
			d->chan.set_offset(d->chan_dial - d->center);
			d->update_ref();
			emit_rx_all();
		} else {
			d->place(dc, rf - dc->freq);
			emit_rx(n);
		}
	} else emit_rx(n);
	dc->report(true);
	return true;
}

bool Host::qsy_plan(bool undo, QsyPlan &plan, Err &err)
{
	if (d->tx_active || d->pending) { err = { "busy", "not while transmitting" }; return false; }
	if (!d->sound || d->iq) { err = { "bad_request", "QSY is only available in sound card mode" }; return false; }
	if (d->radio.vfo_hz == 0) { err = { "no_radio", "no CAT radio connected" }; return false; }
	if (!d->main || !d->main->modem || !d->main->cur) { err = { "failed", "no modem" }; return false; }

	const trx_mode m = d->main->cur->mode;
	if ((m == MODE_IFKP && S().get_bool("ifkp_freqlock")) ||
	    (m >= MODE_MT63_FIRST && m <= MODE_MT63_LAST && (S().get_bool("mt63_at500") || S().get_bool("mt63_centered")))) {
		err = { "failed", "QSY is unavailable while this mode's frequency is locked in Settings" };
		return false;
	}

	const double bw = d->main->modem->get_bandwidth();
	double pass_lo = std::max(0.0, (double)S().get_int("LowFreqCutoff") + bw / 2.0);
	double pass_hi = std::min(4000.0, (double)S().get_int("HighFreqCutoff") - bw / 2.0);
	if (pass_lo > pass_hi) { pass_lo = 0.0; pass_hi = 4000.0; }

	const double cur_carrier = d->main->modem->get_freq();
	const unsigned long long cur_dial = d->radio.vfo_hz;
	const bool usb = d->radio.usb;

	if (!undo) {
		const double sweet = (double)S().get_int("SweetSpot");
		const double target_carrier = std::clamp(sweet, pass_lo, pass_hi);
		const long long shift_hz = llround(cur_carrier - target_carrier);
		if (shift_hz == 0) {
			plan = {};
			plan.moved = false;
			plan.new_dial = cur_dial;
			plan.new_carrier = cur_carrier;
			plan.can_undo = d->qsy_saved.valid;
			return true;
		}
		const long long signed_dial = (long long)cur_dial + (usb ? shift_hz : -shift_hz);
		if (signed_dial < 10000 || signed_dial > 25000000000LL) {
			err = { "out_of_range", "QSY target dial frequency is out of range" };
			return false;
		}
		const double new_carrier = std::clamp(cur_carrier - (double)shift_hz, pass_lo, pass_hi);
		plan = {};
		if (d->tx_lock) {
			const double new_tx = d->tx_lock_carrier - (double)shift_hz;
			if (new_tx < pass_lo || new_tx > pass_hi) {
				char b[180];
				snprintf(b, sizeof b, "QSY refused: held TX would move to %.0f Hz, outside the passband (%.0f to %.0f Hz); release HOLD TX first",
					new_tx, pass_lo, pass_hi);
				err = { "out_of_range", b };
				return false;
			}
			plan.has_tx_lock = true;
			plan.new_tx_lock_carrier = new_tx;
		}
		plan.moved = true;
		plan.undo = false;
		plan.can_undo = true;
		plan.new_dial = (unsigned long long)signed_dial;
		plan.new_carrier = new_carrier;
		plan.save_dial = cur_dial;
		plan.save_carrier = cur_carrier;
		plan.save_usb = usb;
		return true;
	}

	if (!d->qsy_saved.valid) { err = { "failed", "no previous QSY frequency to return to" }; return false; }
	if (d->qsy_saved.usb != usb) { err = { "failed", "cannot return: radio sideband changed since QSY" }; return false; }
	const unsigned long long target_dial = d->qsy_saved.dial_hz;
	if (target_dial < 10000 || target_dial > 25000000000ULL) {
		err = { "out_of_range", "saved dial frequency is out of range" };
		return false;
	}
	const double target_carrier = std::clamp(d->qsy_saved.carrier_hz, pass_lo, pass_hi);
	const unsigned long long eff_dial = (cur_dial == target_dial && d->qsy_saved.after_dial_hz != 0 && d->qsy_saved.after_dial_hz != cur_dial)
		? d->qsy_saved.after_dial_hz : cur_dial;
	const long long shift_hz = usb ? ((long long)target_dial - (long long)eff_dial) : ((long long)eff_dial - (long long)target_dial);
	plan = {};
	if (d->tx_lock) {
		const double new_tx = d->tx_lock_carrier - (double)shift_hz;
		if (new_tx < pass_lo || new_tx > pass_hi) {
			char b[180];
			snprintf(b, sizeof b, "QSY return refused: held TX would move to %.0f Hz, outside the passband (%.0f to %.0f Hz); release HOLD TX first",
				new_tx, pass_lo, pass_hi);
			err = { "out_of_range", b };
			return false;
		}
		plan.has_tx_lock = true;
		plan.new_tx_lock_carrier = new_tx;
	}
	plan.moved = true;
	plan.undo = true;
	plan.can_undo = false;
	plan.new_dial = target_dial;
	plan.new_carrier = target_carrier;
	return true;
}

void Host::qsy_apply(const QsyPlan &plan, Json &reply)
{
	if (plan.undo) d->qsy_saved = {};
	else d->qsy_saved = { true, plan.save_dial, plan.save_carrier, plan.save_usb, plan.new_dial };
	Dec *dc = d->main;
	EngineSettings &es = settings::engine;
	dc->carrier = (int)lround(plan.new_carrier);
	if (es.carrierHz != dc->carrier) {
		es.carrierHz = dc->carrier;
		engine_setting_changed("carrierHz");
	}
	if (dc->modem) {
		dc->modem->set_freq(plan.new_carrier);
		dc->freq = dc->modem->get_freq();
	}
	dc->fit_band();
	if (d->tx_lock && plan.has_tx_lock) d->tx_lock_carrier = plan.new_tx_lock_carrier;
	emit_rx(0);
	dc->report(true);
	reply["moved"] = true;
	reply["frequencyHz"] = (double)plan.new_dial;
	reply["carrierHz"] = dc->carrier;
	reply["canUndo"] = d->qsy_saved.valid;
	if (d->tx_lock) reply["txCarrierHz"] = d->tx_lock_carrier;
}

// ---- more decoders (docs/PROTOCOL.md, "Decoders") -----------------

bool Host::decoder_create(const std::string &name, const Json &f, int &number, Err &err)
{
	const simpledigi::mode_entry *mi = simpledigi::find_mode(name.c_str());
	if (!mi) { err = { "unknown_mode", "no mode named " + name }; return false; }
	if (f.has("fromTimeMs") || f.has("toTimeMs")) { err = { "not_implemented", "the engine keeps no audio to start a decoder in the past yet" }; return false; }
	const bool hc = f.has("carrierHz"), hr = f.has("rfHz");
	if (hc == hr || !f[hc ? "carrierHz" : "rfHz"].is_num()) { err = { "bad_request", "give carrierHz or rfHz, a number" }; return false; }
	double carrier = 0, rf = 0;
	if (hc) {
		carrier = f["carrierHz"].num();
		if (carrier < 0 || carrier > 4000) { err = { "out_of_range", "carrierHz must be a number from 0 to 4000" }; return false; }
	} else {
		if (d->rig_hz <= 0) { err = { "no_radio", d->iq ? "the IQ window's centre is not known yet" : "rfHz needs a radio that reports its frequency (or an IQ source)" }; return false; }
		rf = f["rfHz"].num();
		carrier = d->usb ? rf - d->rig_hz : d->rig_hz - rf;
		if (d->iq) {
			// Anywhere in the window, on a channel of its own (IQ#6). Inside
			// decoder 0's channel the carrier is where decoder 0 would hear
			// it; elsewhere in the middle of its channel.
			if (fabs(rf - d->center) > iq::HALF_SPAN_HZ) {
				char b[160];
				snprintf(b, sizeof b, "rfHz must be inside the window, %.0f to %.0f", d->center - iq::HALF_SPAN_HZ, d->center + iq::HALF_SPAN_HZ);
				err = { "out_of_range", b }; return false;
			}
			if (carrier < 0 || carrier > 4000) carrier = iq::AUDIO_HZ / 2;
		} else if (carrier < 0 || carrier > 4000) { err = { "out_of_range", "rfHz is not within 0 to 4000 Hz of the radio's dial" }; return false; }
	}
	if ((int)d->decs.size() >= Impl::MAX_DECODERS) { err = { "busy", "this engine runs " + std::to_string((int)Impl::MAX_DECODERS) + " decoders at most" }; return false; }

	Dec *dc = new Dec(*d, d->next_number++);
	dc->rx = d->main->rx;   // starts with decoder 0's receive controls; rx.set changes its own
	dc->carrier = (int)lround(carrier);
	dc->freq = dc->carrier;
	d->decs[dc->number] = dc;
	number = dc->number;
	if (rf > 0) d->place(dc, rf - dc->carrier); else d->place(dc);
	// decoder.created comes before any event of the decoder
	Json j = Json::object();
	j["mode"] = mi->name;
	j["audioHz"] = dc->carrier;
	if (dc->rf_of(dc->carrier) > 0) j["rfHz"] = dc->rf_of(dc->carrier);
	j["origin"] = "client";
	Event e = Event::state("decoder.created", j);
	e.decoder = number;
	d->add(std::move(e));
	dc->pick(mi);
	dc->begin();
	emit_mode(number);
	emit_rx(number);
	dc->report(true);
	return true;
}

bool Host::decoder_destroy(int n, Err &err)
{
	if (n == 0) { err = { "out_of_range", "decoder 0 always exists" }; return false; }
	Dec *dc = d->dec(n);
	if (!dc) { err = no_decoder(n); return false; }
	if (dc->modem) dc->modem->shutdown();
	dc->close_image(dc->img_rows, dc->img_height);
	// decoder.destroyed comes after its last event
	Json j = Json::object();
	j["reason"] = "client";
	Event e = Event::state("decoder.destroyed", j);
	e.decoder = n;
	d->add(std::move(e));
	d->decs.erase(n);
	delete dc;
	return true;
}

Json Host::decoder_list()
{
	Json out = Json::array();
	for (auto &kv : d->decs) {
		const Dec *dc = kv.second;
		Json j = Json::object();
		j["decoder"] = dc->number;
		j["mode"] = dc->cur ? dc->cur->name : "";
		j["carrierHz"] = dc->carrier;
		j["audioHz"] = round(dc->freq * 10) / 10;
		if (dc->rf_of(dc->freq) > 0) j["rfHz"] = dc->rf_of(dc->freq);
		j["origin"] = dc->number == 0 ? "engine" : "client";
		out.push(j);
	}
	return out;
}

// rx.search: the next signal above or below the decoder's carrier, as
// fldigi's waterfall wheel in search mode. The carrier moves to it; a modem
// with no search (most) stays where it is, and the reply says so.
bool Host::search(int n, bool up, bool &moved, Err &err)
{
	Dec *dc = d->dec(n);
	if (!dc) { err = no_decoder(n); return false; }
	if (!dc->modem) { err = { "busy", "the decoder has no modem yet" }; return false; }
	if (n == 0 && (d->tx_active || d->pending)) { err = { "busy", "not while transmitting" }; return false; }
	const int before = dc->modem->get_freq();
	if (up) dc->modem->searchUp(); else dc->modem->searchDown();
	dc->freq = dc->modem->get_freq();
	moved = dc->freq != before;
	if (moved) {
		dc->carrier = dc->freq;
		if (n == 0) { settings::engine.carrierHz = dc->carrier; engine_setting_changed("carrierHz"); }
		emit_rx(n);
		dc->report(true);
	}
	return true;
}

bool Host::set_gain(double db, Err &err)
{
	if (!(db >= -60 && db <= 60)) { err = { "out_of_range", "gainDb must be from -60 to 60" }; return false; }
	if (d->sound) settings::engine.soundGainDb = db; else settings::engine.gainDb = db;
	engine_setting_changed(d->sound ? "soundGainDb" : "gainDb");
	gain_db = db;
	audio_status(0, 0, "", 0);
	return true;
}

void Host::set_rig(const RigInfo &ri)
{
	d->radio = ri;
	d->update_ref();
}

void Host::set_source_kind(bool iq_source, bool sound)
{
	d->iq = iq_source;
	d->tx_lock = false;   // what it held (RF or audio) means nothing for another source
	d->qsy_saved = {};
	d->drop_scans();
	if (d->sound != sound) { d->sound = sound; apply_levels(); }
	d->center = 0;
	d->chan_dial = 0;
	d->spec.reset();
	d->chan.reset();
	for (auto &kv : d->decs) d->unplace(kv.second);
	d->rsid_end_all("source");
	d->update_ref();
	emit_rx_all();
}

// An engine setting the engine changed itself (rx.set, mode.set, audio.open,
// ...): its clients hear of it as of a settings.set, so a settings window
// shows what is in force.
void Host::engine_setting_changed(const char *name)
{
	Json j = Json::object(), v;
	j["key"] = std::string("engine.") + name;
	if (!settings::get(j["key"].str(), v)) return;
	j["value"] = v;
	emit(Event::state("settings", j));
}

void Host::apply_blanker()
{
	nb_db = settings::engine.iqBlanker ? settings::engine.iqBlankerDb : std::nan("");
}

bool Host::set_setting(const std::string &key, const Json &value, Err &err)
{
	// Decoder 0's receive controls and the receive gain work at once, as
	// rx.set and audio.set do (which keep these settings up to date and tell
	// the clients); the other engine settings are read at the next start.
	for (const char *k : { "afc", "squelch", "squelchLevel", "reverse" }) {
		if (key != std::string("engine.") + k) continue;
		Json f = Json::object();
		f[k] = value;
		return set_rx(0, f, err);
	}
	// The gain and level of the source in use work at once; the other
	// source's are only kept (in force when that kind of source is opened).
	if (key == (d->sound ? "engine.soundGainDb" : "engine.gainDb")) {
		if (!value.is_num()) { err = { "bad_request", "wrong type: " + key + " is double" }; return false; }
		return set_gain(value.num(), err);
	}
	if (key == (d->sound ? "engine.soundTxLevelDb" : "engine.txLevelDb")) {
		if (!value.is_num()) { err = { "bad_request", "wrong type: " + key + " is double" }; return false; }
		return set_tx_level(value.num(), err);
	}
	std::string msg;
	if ((d->tx_active || d->pending) && key.compare(0, 6, "modem.") == 0) { err = { "busy", "modem settings cannot change while transmitting" }; return false; }
	if (!settings::set(key, value, msg)) {
		err = { msg.compare(0, 10, "wrong type") == 0 ? "bad_request" : msg.compare(0, 12, "out of range") == 0 ? "out_of_range" : "unknown_setting", msg };
		return false;
	}
	Json j = Json::object();
	j["key"] = key;
	j["value"] = value;
	emit(Event::state("settings", j));
	if (key.compare(0, 14, "engine.monitor") == 0) apply_monitor();
	if (key.compare(0, 16, "engine.iqBlanker") == 0) apply_blanker();
	// A modem reads some settings only when it starts.
	if (key.compare(0, 6, "modem.") == 0) {
		for (auto &kv : d->decs) {
			Dec *dc = kv.second;
			if (!dc->modem) continue;
			dc->modem->settings_changed();   // a modem holds its own copy of its settings
			// The signal browser's squelch is read as it is used: no restart,
			// which would empty the browser at every step of its slider.
			if (key == "modem.VIEWER_psksquelch" || key == "modem.VIEWER_rttysquelch" || key == "modem.VIEWER_cwsquelch" || key == "modem.SweetSpot") continue;
			dc->modem->restart();
			dc->modem->set_freq(dc->carrier);
			dc->freq = dc->modem->get_freq();
			dc->fit_band();   // its bandwidth may have changed (RTTY's shift)
		}
		for (auto &w : d->scans) w->modem->settings_changed();
		// The browser's scanners across an IQ window set themselves up when
		// they are made: RTTY's take their baud, shift and bits then (S4a#1).
		// A change to one of those makes them anew, as another mode does.
		// Any other key leaves them be: made anew they clear the browser.
		if (d->scan_key.mi && d->scan_key.mi->mode == MODE_RTTY && key.compare(0, 11, "modem.rtty_") == 0) d->drop_scans();
	}
	return true;
}

void Host::apply_levels()
{
	auto clamp = [](double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; };
	const EngineSettings &e = settings::engine;
	gain_db = clamp(d->sound ? e.soundGainDb : e.gainDb, -60, 60);
	const double lv = clamp(d->sound ? e.soundTxLevelDb : e.txLevelDb, -60, 0);
	d->txo.level_db = lv;
	tx.set_level(lv);
	audio_status(0, 0, "", 0);
}

bool Host::save_settings(std::string &err)
{
	return settings::save(path, err);
}

bool Host::import_fldigi(const std::string &file, bool apply, const std::vector<std::string> &keys, Json &reply, Err &err)
{
	std::string from = file.empty() ? fldigi_import::find_default() : file;
	if (from.empty()) {
		std::string where;
		for (const std::string &p : fldigi_import::default_paths()) where += (where.empty() ? "" : ", ") + p;
		err = { "failed", "no settings of fldigi or TCIdigi found (looked for " + where + ")" };
		return false;
	}
	fldigi_import::Plan plan;
	std::string msg;
	if (!fldigi_import::plan(from, plan, msg)) { err = { "failed", msg }; return false; }
	if (!keys.empty()) {
		std::vector<fldigi_import::Change> only;
		for (const fldigi_import::Change &c : plan.changes)
			for (const std::string &k : keys)
				if (k == c.key) { only.push_back(c); break; }
		plan.changes = only;
	}
	if (apply && !plan.changes.empty()) {
		if (d->tx_active || d->pending) { err = { "busy", "settings cannot be imported while transmitting" }; return false; }
		for (const fldigi_import::Change &c : plan.changes) {
			Err e;
			if (!set_setting(c.key, c.to, e)) { err = { e.code, c.key + ": " + e.message }; return false; }
		}
		if (!save_settings(msg)) { err = { "failed", msg }; return false; }
	}
	reply = fldigi_import::to_json(plan);
	reply["applied"] = apply;
	return true;
}

// ---- transmit, on the modem thread (docs/INTERFACE.md section 4) ---------------

static int clamp_int(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

// Test only (engine/tests/e2e.py, "a start that waits"): SIMPLEDIGI_TEST_FAULT
// =slow_start:MS makes the modem thread take that long to get to a tx.start or
// tx.tune, as if it were busy, so that the test can close the source, break
// the radio link or just wait meanwhile. =slow_start:MS:FILE waits on after
// that for as long as FILE exists (30 s at most): the test holds the start
// until it has seen what it waits for, however slow the machine is.
static void test_slow_start(unsigned tx_id)
{
	const char *f = getenv("SIMPLEDIGI_TEST_FAULT");
	if (!f || strncmp(f, "slow_start:", 11) != 0) return;
	static unsigned done_for = 0;   // once for a transmission, however it gets here
	if (done_for == tx_id) return;
	done_for = tx_id;
	int ms = atoi(f + 11);
	if (ms > 0 && ms <= 20000) std::this_thread::sleep_for(std::chrono::milliseconds(ms));
	const char *file = strchr(f + 11, ':');
	if (!file || !file[1]) return;
	for (int i = 0; i < 1500; i++) {
		FILE *h = fopen(file + 1, "rb");
		if (!h) return;
		fclose(h);
		std::this_thread::sleep_for(std::chrono::milliseconds(20));
	}
}

bool Host::tx_begin(unsigned tx_id, int limit_s, Err &err)
{
	test_slow_start(tx_id);
	if (!d->mm()) { tx.fail_start(tx_id, "failed"); err = { "failed", "no modem" }; return false; }
	int rate = tx.radio_rate;
	if (rate < 8000 || rate > 384000) rate = 48000;
	d->tx_seconds = 0;
	d->after_end = 0;
	d->quiet_steps = 0;
	d->stop_seen = false;
	d->tx_opening = false;
	d->tx_ended = false;
	d->tune_phase = d->tune_gain = 0;
	if (d->tx_src) src_reset(d->tx_src);
	std::string why;
	if (!tx.begin(tx_id, limit_s, rate, why)) {
		// Cancelled between the command and now: tx.stop, tx.abort, tx.lock, the
		// source or the radio connection went, or it waited too long. The "tx"
		// event that went out when it was cancelled says which.
		err = { "failed", "cancelled before it began" };
		return false;
	}
	// From here the TCI thread keys the radio and starts asking for audio.
	d->tx_active = true;
	d->tuning = tx.state == TxControl::TUNE;
	d->tx_view_reset();
	return true;
}

bool Host::tx_start(unsigned tx_id, Err &err)
{
	if (!tx_picture_ok(tx_id, err)) return false;
	int limit = clamp_int(settings::engine.txMaxSeconds, 1, TxControl::MAX_SECONDS);
	if (!tx_begin(tx_id, limit, err)) return false;
	// The level, the soft start and the identifications are the host's
	// (host/txout.h): all of the modem's audio goes through txo.
	d->txo.level_db = tx.level_db;
	d->txo.soft_start_ms = S().get_int("SoftStart");
	d->txo.stopped = [this] { return (bool)tx.abort; };
	d->txo.begin(d->mm()->get_samplerate());
	// The IDs, tx_init and the opening RSID come in the first tx_step(), not
	// here: they are audio paced by the radio (a pretone, a video ID and an
	// RSID can take ten seconds), and the reply to tx.start goes out when
	// this returns (docs/PROTOCOL.md: at step 2, when the transmission is
	// taken up). Until S4d they were sent here and held the reply back.
	d->tx_opening = true;
	return true;
}

// WEFAX sends pictures and nothing else: started without one it would key
// the radio and end at once without a sound. A picture waiting from
// tx.picture must still fit the mode, which may have changed since.
bool Host::tx_picture_ok(unsigned tx_id, Err &err)
{
	simpledigi::Modem *m = d->mm();
	if (!m) return true;   // tx_begin says "no modem"
	int w = 0, h = 0;
	const bool waiting = tx.picture_size(w, h);
	const bool only = m->get_mode() == MODE_WEFAX_576 || m->get_mode() == MODE_WEFAX_288;
	if (only && !waiting) {
		tx.fail_start(tx_id, "failed");
		err = { "no_picture", std::string(d->main->cur->name) + " sends pictures only: send one with tx.picture first" };
		return false;
	}
	if (waiting && !m->accepts_picture(w, h)) {
		tx.fail_start(tx_id, "failed");
		char b[200];
		snprintf(b, sizeof b, "the picture waiting (%d x %d) cannot be sent in %s: tx.picture another, or tx.abort to drop it", w, h, d->main->cur->name);
		err = { "out_of_range", b };
		return false;
	}
	return true;
}

bool Host::tx_picture(TxControl::Picture &&p, Err &err, double *seconds, bool keep)
{
	simpledigi::Modem *m = d->mm();
	if (!m) { err = { "failed", "no modem" }; return false; }
	// fldigi's CAP_IMG is not the test: FSQ sends pictures without it. Every
	// mode that sends pictures takes one of 59 x 74 (THOR's smallest size,
	// and IFKP's avatar); the rest take none.
	if (!m->accepts_picture(59, 74)) {
		err = { "not_implemented", std::string(d->main->cur->name) + " sends no pictures" };
		return false;
	}
	if (!m->accepts_picture(p.width, p.height)) {
		const trx_mode md = m->get_mode();
		const bool thor = md >= MODE_THOR_FIRST && md <= MODE_THOR_LAST;
		err = { "out_of_range", std::string(d->main->cur->name) + (thor ?
			" sends pictures of these sizes only: 59x74, 120x150, 240x300, 160x120, 320x240, 640x480" :
			" does not take a picture of that size") };
		return false;
	}
	// How long it takes: the modem sends it, with no text after it, into a
	// counter. FSQ sends a picture only after its header, so that is the text.
	// Not while transmitting: the count runs on this thread, which would leave
	// the transmission without audio meanwhile (seconds -1: not counted).
	const bool on_air = d->tx_active || d->pending;
	if (seconds && on_air && !keep) { err = { "busy", "a picture is not timed while transmitting" }; return false; }
	if (seconds && on_air) *seconds = -1;
	else if (seconds) {
		const trx_mode md = m->get_mode();
		const std::string text = md == MODE_FSQ ? (p.grey ? "allcall% m" : "allcall% S") : "";
		unsigned long long n = 0;
		int rate = 0;
		Err e;
		if (!tx_samples(text, n, rate, e, &p)) {
			if (e.code == "out_of_range") {
				char b[200];
				snprintf(b, sizeof b, "in %s this picture would take more than %d minutes, the longest transmission: make it smaller",
					d->main->cur->name, TxControl::MAX_SECONDS / 60);
				err = { "out_of_range", b };
			} else err = e;
			return false;
		}
		*seconds = rate > 0 ? (double)n / rate : 0;
	}
	if (keep) tx.set_picture(std::move(p));
	return true;
}

bool Host::tx_tune(unsigned tx_id, Err &err)
{
	int limit = clamp_int(settings::engine.txTuneMaxSeconds, 1, TxControl::MAX_TUNE_SECONDS);
	if (!tx_begin(tx_id, limit, err)) return false;
	return true;
}

void Host::tx_step()
{
	// Test only (engine/tests/e2e.py, watchdog): act as a modem that hangs in
	// the middle of a transmission, to show the TCI thread unkeys without us.
	static const bool hang = getenv("SIMPLEDIGI_TEST_FAULT") && !strcmp(getenv("SIMPLEDIGI_TEST_FAULT"), "hang_tx");
	static int steps = 0;
	if (hang && ++steps > 1) for (;;) std::this_thread::sleep_for(std::chrono::seconds(1));   // after the first step: audio is waiting, the radio gets keyed

	if (tx.abort) { tx_finish("aborted"); return; }
	if (tx.seconds_keyed() > tx.limit_s) { tx.abort_with("timeout"); tx_finish("timeout"); return; }   // time passed, whatever was produced

	const int rate = tx.tx_rate;
	if (d->tuning) {
		// 20 ms of carrier at the transmit frequency, with a 5 ms ramp at each end.
		const int n = rate / 50;
		const bool stopping = tx.stop != TxControl::STOP_NONE;
		double amp = pow(10.0, tx.level_db / 20.0);
		if (amp > 0.95) amp = 0.95;
		const double step = 2.0 * M_PI * d->mm()->get_txfreq_woffset() / rate, ramp = 1.0 / (rate * 0.005);
		std::vector<float> buf((size_t)n);
		for (int i = 0; i < n; i++) {
			d->tune_gain += stopping ? -ramp : ramp;
			if (d->tune_gain > 1) d->tune_gain = 1;
			if (d->tune_gain < 0) d->tune_gain = 0;
			buf[(size_t)i] = (float)(amp * d->tune_gain * sin(d->tune_phase));
			d->tune_phase += step;
			if (d->tune_phase > 2.0 * M_PI) d->tune_phase -= 2.0 * M_PI;
		}
		{
			std::vector<double> seen(buf.begin(), buf.end());
			d->tx_view(seen.data(), seen.size(), rate);
		}
		d->tx_seconds += 0.02;
		if (d->tx_seconds > tx.limit_s) { tx.abort_with("timeout"); tx_finish("timeout"); return; }
		if (!tx.put_audio(buf.data(), buf.size(), rate)) { tx.abort_with("radio"); tx_finish("radio"); return; }
		if (stopping && d->tune_gain <= 0) {
			tx.producing = false;
			tx.ready = true;
			if (!tx.drain((unsigned long long)rate / 10) && !tx.abort) tx.abort_with("radio");
			tx_finish("stopped");
		}
		return;
	}

	if (d->tx_opening) {
		// As fldigi's transmit loop (trx.cxx): the identifications before the
		// modem starts, tx_init, an RSID first if the setting asks for one.
		d->tx_opening = false;
		d->ids_before();
		d->mm()->set_stopflag(false);
		d->mm()->tx_init();
		if (d->rsid && S().get_bool("TransmitRSid") && d->rsid->assigned(d->mm()->get_mode()))
			d->rsid->send(true);
		if (tx.abort) { tx_finish("aborted"); return; }
	}
	// A picture waiting (tx.picture) goes to the modem now: at the start,
	// after tx_init, or during the transmission at the modem's next chance.
	// One that comes after the text has ended waits for the next transmission.
	if (!d->tx_ended && tx.has_picture()) {
		TxControl::Picture p;
		if (tx.take_picture(p) && !d->mm()->send_picture(p.rgb.data(), p.width, p.height, p.grey))
			fprintf(stderr, "simpledigi-engine: %s did not take a %d x %d picture\n", d->main->cur->name, p.width, p.height);
	}
	if (tx.stop == TxControl::STOP_NOW && !d->stop_seen) {   // tx.stop: drop what is queued, let the modem end
		d->stop_seen = true;
		tx.clear_text();
		d->mm()->set_stopflag(true);
	}
	d->tx_wrote = false;
	int r = d->mm()->tx_process();
	if (tx.abort) { tx_finish("aborted"); return; }
	// Several modems write nothing on most calls (a multi-carrier PSK collects
	// symbols, an interleaver fills). Idle is many such calls in a row: CW
	// waiting for text.
	d->quiet_steps = d->tx_wrote ? 0 : d->quiet_steps + 1;
	tx.idle = d->quiet_steps > 64 && r >= 0;
	tx.ready = true;   // whatever the first step made is all there is to wait for
	if (r < 0) {
		// The modem has sent its ending. As fldigi: CW ID and a closing RSID if
		// the settings ask for them; then wait until the radio has played it all.
		d->cw_id_after();
		if (d->rsid && S().get_bool("TransmitRSid") && S().get_bool("rsid_post") && d->rsid->assigned(d->mm()->get_mode()))
			d->rsid->send(false);
		std::vector<double> tail((size_t)d->mm()->get_samplerate() / 20, 0.0);   // pushes the last samples out of the resampler
		d->write_tx(tail.data(), tail.size(), d->mm()->get_samplerate());
		tx.producing = false;
		tx.ready = true;
		if (!tx.abort && !tx.drain((unsigned long long)rate / 10) && !tx.abort) tx.abort_with("radio");
		tx_finish(tx.stop != TxControl::STOP_NONE ? "stopped" : "done");
		return;
	}
	// An idle modem (CW waiting for text) must not spin.
	if (tx.idle) std::this_thread::sleep_for(std::chrono::milliseconds(5));
}

void Host::tx_finish(const char *why)
{
	tx.end(why);   // state rx: the TCI thread unkeys
	d->tx_active = false;
	d->tuning = false;
	if (d->mm()) {
		d->mm()->set_stopflag(false);
		// A transmission placed by the VFO sent its tone at engine.txAudioHz;
		// receive goes on at the carrier it had (the channel did not move).
		if (d->rx_freq_before >= 0) d->mm()->set_freq(d->rx_freq_before);
		d->mm()->rx_init();   // as fldigi's receive loop each time it starts receiving
		d->main->freq = d->mm()->get_freq();
	}
	d->rx_freq_before = -1;
	d->tx_rf = 0;
	// receive starts clean: nothing from before the transmission is left in the converters
	d->acc.clear();
	if (d->in_src) src_reset(d->in_src);
	// The other decoders heard nothing meanwhile either.
	for (auto &kv : d->decs) {
		Dec *dc = kv.second;
		if (dc != d->main && dc->modem) dc->modem->rx_init();
		if (dc->modem_src) src_reset(dc->modem_src);
		if (dc->own) { dc->own->audio.clear(); dc->own->spec.clear(); }
	}
	for (auto &r : d->rsid_decs) {
		Dec *dc = r.dc.get();
		if (dc->modem) dc->modem->rx_init();
		if (dc->modem_src) src_reset(dc->modem_src);
		if (dc->own) { dc->own->audio.clear(); dc->own->spec.clear(); }
	}
	for (auto &w : d->scans) w->restart_rx();
	report_tracking(true);
}

// ---- transmitting on the frequency we receive on (an IQ source) ----------------

// A mode that only receives (none now; JTTY until S6b) has no CAP_TX: its tx_process
// ends at once, so a start would key the radio for nothing, and its transmit
// tone is 0 Hz, so a tune would send no tone.
static bool receives_only(simpledigi::Modem *m) { return m && !(m->get_cap() & simpledigi::Modem::CAP_TX); }

void Host::tx_request(unsigned tx_id, bool tune, double rf_hz, std::function<void(bool, const Err &)> done)
{
	Err e;
	if (receives_only(d->mm())) {
		tx.fail_start(tx_id, "failed");
		done(false, Err{ "not_implemented", std::string(d->main->cur ? d->main->cur->name : "this mode") + " receives only: choose another mode to transmit" });
		return;
	}
	if (!d->iq) {
		// An audio source: the radio's dial is where we receive, and the
		// transmission goes out at the carrier on that dial, as it always did.
		if (rf_hz > 0) {
			tx.fail_start(tx_id, "failed");
			done(false, Err{ "not_implemented", "rfHz on tx.start or tx.tune needs an IQ source" });
			return;
		}
		// A held transmit frequency: the modem goes there for the
		// transmission, and receive goes on where it was (tx_finish).
		const bool held = d->mm() && d->tx_lock;
		if (held) {
			d->rx_freq_before = d->mm()->get_freq();
			d->mm()->set_freq(d->tx_lock_carrier);
		}
		auto put_back = [&] {
			if (held && d->rx_freq_before >= 0) d->mm()->set_freq(d->rx_freq_before);
			if (held) d->rx_freq_before = -1;
		};
		if (d->mm() && d->rig_hz > 0) tx.set_rf(tx_id, d->rf_of(d->mm()->get_txfreq_woffset()));
		if (d->mm() && !tx_fits_filter(tx_id, d->mm()->get_txfreq_woffset(), e)) { put_back(); done(false, e); return; }
		bool ok = tune ? tx_tune(tx_id, e) : tx_start(tx_id, e);
		if (!ok) put_back();
		done(ok, e);
		return;
	}
	test_slow_start(tx_id);
	// A start still waiting for its VFO was cancelled, or this one could not
	// have been accepted: it is answered now, not left without a reply.
	if (d->pending) {
		d->pending = false;
		std::function<void(bool, const Err &)> old = std::move(d->pend_done);
		d->pend_done = nullptr;
		if (old) old(false, Err{ "failed", "cancelled before it began" });
	}
	if (!tune && !tx_picture_ok(tx_id, e)) { done(false, e); return; }
	if (!tx_place(tx_id, rf_hz, e)) { done(false, e); return; }
	d->pending = true;
	d->pend_id = tx_id;
	d->pend_tune = tune;
	d->pend_done = std::move(done);
}

// The VFO that puts the transmission on rf (the decoder's, AFC included,
// unless one is given): the tone goes out at engine.txAudioHz, moved by less
// than half a hertz so that the VFO is a whole number of hertz and the
// signal lands on rf exactly. Asked of the TCI thread; nothing is keyed yet.
bool Host::tx_place(unsigned tx_id, double rf_given, Err &err)
{
	auto refuse = [&](const char *reason, const char *code, const std::string &msg) {
		tx.fail_start(tx_id, reason);
		err = { code, msg };
		return false;
	};
	if (!d->mm()) return refuse("failed", "failed", "no modem");
	if (d->center <= 0 || d->chan_dial == 0) return refuse("vfo", "no_radio", "the IQ window's centre is not known yet");
	if (d->radio.vfo_hz == 0) return refuse("vfo", "no_radio", "the radio has not reported its VFO, so it cannot be placed");
	// Without rfHz: the held transmit frequency, else where the decoder is.
	const bool held = rf_given <= 0 && d->tx_lock;
	const double rf = rf_given > 0 ? rf_given : held ? d->tx_lock_rf : d->chan_dial + d->mm()->get_freq();
	if (fabs(rf - d->center) > iq::HALF_SPAN_HZ)
		return refuse("failed", "out_of_range", held ? "the held transmit frequency is outside the window: release it (rx.set txLock false)" : "rfHz must be inside the window");
	const bool usb = d->radio.usb;
	double want = settings::engine.txAudioHz;
	if (want < 200) want = 200;
	if (want > 3500) want = 3500;
	// The tone the modem really sends for a carrier near that (FSQ always
	// sends at 1500 Hz; TxOffset; a carrier too near the edge is moved):
	// asked of the modem itself, and its receive carrier put back at once.
	const double old = d->mm()->get_freq();
	long long vfo = llround(usb ? rf - want : rf + want);
	const double goal = usb ? rf - (double)vfo : (double)vfo - rf;
	d->mm()->set_freq(goal + S().get_int("TxOffset"));
	const double tone = d->mm()->get_txfreq_woffset();
	d->mm()->set_freq(old);
	if (fabs(tone - goal) > 0.01) vfo = llround(usb ? rf - tone : rf + tone);
	const double sent = usb ? (double)vfo + tone : (double)vfo - tone;
	if (vfo <= 0 || fabs(sent - rf) > 0.5 + 1e-6) return refuse("vfo", "failed", "no VFO puts this mode's tone on that frequency");
	if (!tx_fits_filter(tx_id, tone, err)) return false;
	// A VFO the radio cannot reach without moving its DDC would move the
	// whole stream, and the window with it (or out of its reach).
	const double off = (double)vfo - (d->radio.dds_hz ? (double)d->radio.dds_hz : d->center);
	if (d->radio.if_hi > d->radio.if_lo && (off < d->radio.if_lo || off > d->radio.if_hi))
		return refuse("vfo", "out_of_range", "that VFO is outside the range the radio tunes without moving its DDC centre");
	// Set again at the start, this gives the same tone: the one asked for, or
	// the one a modem with a fixed tone or a clamped carrier sends instead
	// (the VFO above was placed for that one).
	d->pend_set_freq = goal + S().get_int("TxOffset");
	d->pend_tone = tone;
	if (!tx.want_vfo(tx_id, (unsigned long long)vfo, sent)) { err = { "failed", "cancelled before it began" }; return false; }
	d->tx_rf = rf;
	return true;
}

// The tone, with the width of the signal, must be inside the radio's
// filters: the transmit filter the radio reports (TCI tx_filter_band_ex, kept
// the same as the receive filter while SimpleDigi manages the filter) and the
// receive filter, which on many radios is the transmit filter as well. Where
// both are known, the part they share: so nothing is sent where the operator
// cannot see it, nor while a new transmit filter is still on its way. Neither
// known: not checked.
bool Host::tx_fits_filter(unsigned tx_id, double tone, Err &err)
{
	int lo = 0, hi = 0;
	bool known = false;
	auto take = [&](int a, int b) {
		if (a == 0 && b == 0) return;
		a = abs(a); b = abs(b);
		if (a > b) std::swap(a, b);
		if (!known) { lo = a; hi = b; known = true; }
		else { lo = std::max(lo, a); hi = std::min(hi, b); }
	};
	take(d->radio.filter_lo, d->radio.filter_hi);
	take(d->radio.tx_filter_lo, d->radio.tx_filter_hi);
	const double bw = d->mm() ? d->mm()->get_bandwidth() : 0;
	tone += d->main->cur ? d->main->cur->centre_hz : 0;   // the signal's middle (JTTY: above its lowest tone)
	if (known && (hi <= lo || tone - bw / 2 < lo || tone + bw / 2 > hi)) {
		char b[240];
		snprintf(b, sizeof b, "the tone at %.0f Hz, %.0f Hz wide, would fall outside the radio's filter (%d to %d Hz)", tone, bw, lo, hi);
		tx.fail_start(tx_id, "tx_filter");
		err = { "out_of_range", b };
		return false;
	}
	return true;
}

// A start that waits for the radio to confirm its VFO: once it has, the
// tone is set and the transmission begins (the TCI thread keys only for a
// confirmed VFO). A start that was cancelled meanwhile (tx.stop, tx.abort, a
// lock, the source, the link, five seconds without a confirmation) ends here.
void Host::tx_poll()
{
	const unsigned id = d->pend_id;
	auto finish = [&](bool ok, const Err &e) {
		d->pending = false;
		std::function<void(bool, const Err &)> done = std::move(d->pend_done);
		d->pend_done = nullptr;
		if (done) done(ok, e);
	};
	if (tx.vfo_confirmed(id)) {
		Err e;
		if (!d->mm()) { tx.fail_start(id, "failed"); finish(false, Err{ "failed", "no modem" }); return; }
		d->rx_freq_before = d->mm()->get_freq();
		d->mm()->set_freq(d->pend_set_freq);
		if (fabs(d->mm()->get_txfreq_woffset() - d->pend_tone) > 0.01) {
			d->mm()->set_freq(d->rx_freq_before);
			d->rx_freq_before = -1;
			tx.fail_start(id, "failed");
			finish(false, Err{ "failed", "the modem's tone moved" });
			return;
		}
		const bool ok = d->pend_tune ? tx_tune(id, e) : tx_start(id, e);
		if (!ok && d->rx_freq_before >= 0) { d->mm()->set_freq(d->rx_freq_before); d->rx_freq_before = -1; }
		finish(ok, e);
		return;
	}
	if (tx.state != TxControl::STARTING || tx.tx_id != id) finish(false, Err{ "failed", "cancelled before it began" });
}

bool Host::set_tx_level(double db, Err &err)
{
	if (!(db >= -60 && db <= 0)) { err = { "out_of_range", "levelDb must be from -60 to 0" }; return false; }
	if (d->sound) settings::engine.soundTxLevelDb = db; else settings::engine.txLevelDb = db;
	engine_setting_changed(d->sound ? "soundTxLevelDb" : "txLevelDb");
	d->txo.level_db = db;
	tx.set_level(db);
	return true;
}

// ---- NBEMS (engine/nbems.h) --------------------------------------------------------

std::vector<std::string> Host::mode_names()
{
	std::vector<std::string> out;
	for (const simpledigi::mode_entry *mi : simpledigi::all_modes()) out.push_back(mi->name);
	return out;
}

bool Host::tx_samples(const std::string &text, unsigned long long &samples, int &rate, Err &err, const TxControl::Picture *pic)
{
	const simpledigi::mode_entry *mi = d->main->cur;
	if (!mi || !d->mm()) { err = { "failed", "no modem" }; return false; }
	// The text, ETX, then nothing: the rule of every transmit text source.
	struct Src : simpledigi::TxText {
		const std::string &s;
		size_t at = 0;
		bool etx = false;
		explicit Src(const std::string &t) : s(t) {}
		int next() override
		{
			if (at < s.size()) return (unsigned char)s[at++];
			if (!etx) { etx = true; return ETX; }
			return NODATA;
		}
	} src(text);
	struct Count : simpledigi::TxAudio {
		unsigned long long n = 0;
		void write(const double *, int k) override { if (k > 0) n += (unsigned long long)k; }
	} count;
	simpledigi::EventSink quiet;                 // its echo and status go nowhere
	simpledigi::RxControls rx = d->main->rx;
	simpledigi::ModemContext ctx;
	ctx.settings = &settings::modem();
	ctx.rx = &rx;
	ctx.events = &quiet;
	ctx.tx_text = &src;
	ctx.tx_audio = &count;                       // no spectrum, no clock: a modem does without them
	std::unique_ptr<simpledigi::Modem> m(mi->make(mi->mode, ctx));
	if (!m) { err = { "failed", "no modem" }; return false; }
	m->init();
	m->set_freq(d->tx_carrier());
	m->tx_init();
	if (pic && !m->send_picture(pic->rgb.data(), pic->width, pic->height, pic->grey)) { err = { "failed", std::string(mi->name) + " did not take the picture" }; return false; }
	rate = m->get_samplerate();
	const unsigned long long cap = (unsigned long long)rate * TxControl::MAX_SECONDS;
	int still = 0;
	for (;;) {
		const unsigned long long before = count.n;
		if (m->tx_process() < 0) break;
		if (count.n > cap) { err = { "out_of_range", "longer than the longest transmission" }; return false; }
		still = count.n == before ? still + 1 : 0;
		if (still > 100000) { err = { "failed", std::string(mi->name) + " did not end the transmission" }; return false; }
	}
	samples = count.n;
	return true;
}

// ---- receive and transmit extras (S5h) -------------------------------------------

// A WAV file the engine is asked to write: a whole path, ending in .wav.
// Whether a file is there already is for create_wav() to find out.
static bool wav_path_ok(const std::string &p, Err &err)
{
	const bool whole = (!p.empty() && (p[0] == '/' || p[0] == '\\')) || (p.size() > 2 && p[1] == ':' && (p[2] == '\\' || p[2] == '/'));
	if (!whole) { err = { "bad_request", "path must be a whole path (from the root of the disk)" }; return false; }
	std::string ext = p.size() >= 4 ? p.substr(p.size() - 4) : "";
	for (char &c : ext) c = (char)tolower((unsigned char)c);
	if (ext != ".wav") { err = { "bad_request", "path must end in .wav" }; return false; }
	return true;
}

// Opens a WAV file to write, in a folder that exists. Without overwrite the
// file is made new, in one step with the test that none is there: a file
// that is there but cannot be read is there all the same, and is never cut
// short (and no file can appear between a test and the opening).
static SNDFILE *create_wav(const std::string &p, bool overwrite, SF_INFO &si, Err &err)
{
	auto refused = [&](int e) {
		if (e == EEXIST) err = { "busy", "there is a file of that name already (overwrite: true replaces it)" };
		else err = { "failed", "cannot write " + p + ": " + strerror(e) };
		return (SNDFILE *)0;
	};
#ifdef _WIN32
	// libsndfile takes no descriptor from another C library on Windows:
	// the file is made here, empty, then opened by name.
	if (!overwrite) {
		int fd = _open(p.c_str(), _O_WRONLY | _O_CREAT | _O_EXCL | _O_BINARY, _S_IREAD | _S_IWRITE);
		if (fd < 0) return refused(errno);
		_close(fd);
	}
	SNDFILE *f = sf_open(p.c_str(), SFM_WRITE, &si);
	if (!f) err = { "failed", "cannot write " + p + ": " + sf_strerror(0) };
	return f;
#else
	int fd = open(p.c_str(), O_WRONLY | O_CREAT | (overwrite ? O_TRUNC : O_EXCL), 0644);
	if (fd < 0) return refused(errno);
	SNDFILE *f = sf_open_fd(fd, SFM_WRITE, &si, SF_TRUE);   // the file closes the descriptor
	if (!f) {
		err = { "failed", "cannot write " + p + ": " + sf_strerror(0) };   // libsndfile has closed the descriptor
		if (!overwrite) unlink(p.c_str());   // the empty file made just now
	}
	return f;
#endif
}

Json Host::record_json()
{
	Json j = Json::object();
	j["recording"] = d->rec != 0;
	j["path"] = d->rec_path;
	j["sampleRate"] = (int)BASE_RATE;
	j["seconds"] = (double)d->rec_frames / BASE_RATE;
	return j;
}

bool Host::record(bool on, const std::string &file, bool overwrite, Err &err)
{
	if (!on) {
		if (!d->rec) { err = { "bad_request", "nothing is being recorded" }; return false; }
		record_stop("stopped");
		return true;
	}
	if (d->rec) { err = { "busy", "already recording to " + d->rec_path + " (stop it first)" }; return false; }
	if (!wav_path_ok(file, err)) return false;
	SF_INFO si;
	memset(&si, 0, sizeof si);
	si.samplerate = BASE_RATE; si.channels = 1; si.format = SF_FORMAT_WAV | SF_FORMAT_PCM_16;
	d->rec = create_wav(file, overwrite, si, err);
	if (!d->rec) return false;
	sf_command(d->rec, SFC_SET_CLIPPING, 0, SF_TRUE);   // a loud block clips rather than wraps round
	d->rec_path = file;
	d->rec_frames = 0;
	emit(Event::state("audio.record", record_json()));
	return true;
}

void Host::record_stop(const char *why)
{
	if (!d->rec) return;
	sf_close(d->rec);
	d->rec = 0;
	Json j = record_json();
	j["reason"] = why;
	emit(Event::state("audio.record", j));
}

Json Host::monitor_json()
{
	const EngineSettings &e = settings::engine;
	Json j = Json::object();
	j["on"] = e.monitor;
	j["playing"] = d->monitor.running();
	j["output"] = d->monitor.running() ? d->monitor.device_name() : e.monitorOutput;
	j["levelDb"] = e.monitorLevelDb;
	if (!d->mon_error.empty()) j["error"] = d->mon_error;
	return j;
}

void Host::apply_monitor()
{
	const EngineSettings &e = settings::engine;
	std::string err;
	if (d->monitor.configure(e.monitor, e.monitorOutput, e.monitorLevelDb, err)) d->mon_error.clear();
	else {
		d->mon_error = err;
		fprintf(stderr, "simpledigi-engine: audio monitor: %s\n", err.c_str());
	}
	emit(Event::state("audio.monitor", monitor_json()));
}

bool Host::tx_wav(const std::string &text, const std::string &file, int rate, bool overwrite,
                  bool mode_id, bool cw_id, Json &reply, Err &err)
{
	const simpledigi::mode_entry *mi = d->main->cur;
	if (!mi || !d->mm()) { err = { "failed", "no modem" }; return false; }
	// RSID's tones go through the one listener the transmission uses, and a
	// start on its way could begin while this runs: neither may overlap.
	if (tx.state != TxControl::RX || d->pending) { err = { "busy", "not while transmitting" }; return false; }
	const trx_mode md = d->mm()->get_mode();
	if (receives_only(d->mm())) { err = { "not_implemented", std::string(mi->name) + " receives only" }; return false; }
	if (md == MODE_WEFAX_576 || md == MODE_WEFAX_288) { err = { "not_implemented", std::string(mi->name) + " sends pictures only" }; return false; }
	if (rate != 0 && (rate < 8000 || rate > 192000)) { err = { "out_of_range", "sampleRate must be from 8000 to 192000" }; return false; }
	if (!wav_path_ok(file, err)) return false;

	struct Src : simpledigi::TxText {
		const std::string &s;
		size_t at = 0;
		bool etx = false;
		explicit Src(const std::string &t) : s(t) {}
		int next() override
		{
			if (at < s.size()) return (unsigned char)s[at++];
			if (!etx) { etx = true; return ETX; }
			return NODATA;
		}
	} src(text);
	simpledigi::EventSink quiet;                 // its echo and status go nowhere
	simpledigi::RxControls rx = d->main->rx;
	simpledigi::ModemContext ctx;
	ctx.settings = &settings::modem();
	ctx.rx = &rx;
	ctx.events = &quiet;
	ctx.tx_text = &src;

	// What the transmission makes, at the modem's rate, resampled when
	// another rate was asked for, into the file.
	SNDFILE *f = 0;
	SRC_STATE *rs = 0;
	int mrate = 0, frate = 0;
	unsigned long long written = 0, cap = 0;
	bool failed = false;
	std::vector<float> fin, fout;
	auto put = [&](const double *s, size_t n, bool last) {
		if (failed || !f) return;
		fin.resize(n);
		for (size_t i = 0; i < n; i++) fin[i] = (float)(s[i] > 1 ? 1 : s[i] < -1 ? -1 : s[i]);
		const float *o = fin.data();
		size_t k = n;
		if (rs) {
			fout.resize(n * (size_t)frate / (size_t)mrate + 256);
			SRC_DATA sd; memset(&sd, 0, sizeof sd);
			sd.data_in = fin.data(); sd.input_frames = (long)n;
			sd.data_out = fout.data(); sd.output_frames = (long)fout.size();
			sd.src_ratio = (double)frate / mrate;
			sd.end_of_input = last ? 1 : 0;
			if (src_process(rs, &sd) != 0) { failed = true; return; }
			o = fout.data(); k = (size_t)sd.output_frames_gen;
		}
		if (k && sf_writef_float(f, o, (sf_count_t)k) != (sf_count_t)k) { failed = true; return; }
		written += k;
		if (written > cap) failed = true;
	};
	simpledigi::TxOutput out([&](const double *s, size_t n) { put(s, n, false); });
	ctx.tx_audio = &out;
	std::unique_ptr<simpledigi::Modem> m(mi->make(mi->mode, ctx));
	if (!m) { err = { "failed", "no modem" }; return false; }
	m->init();
	m->set_freq(d->tx_carrier());
	mrate = m->get_samplerate();
	frate = rate ? rate : mrate;
	cap = (unsigned long long)frate * TxControl::MAX_SECONDS;
	if (frate != mrate) {
		int e = 0;
		rs = src_new(SRC_SINC_MEDIUM_QUALITY, 1, &e);
		if (!rs) { err = { "failed", "no resampler" }; return false; }
	}
	SF_INFO si;
	memset(&si, 0, sizeof si);
	si.samplerate = frate; si.channels = 1; si.format = SF_FORMAT_WAV | SF_FORMAT_PCM_16;
	f = create_wav(file, overwrite, si, err);
	if (!f) { if (rs) src_delete(rs); return false; }

	// As tx_start and tx_step do: the level and soft start, the IDs before,
	// tx_init and the opening RSID, the modem to its end, CW ID and the closing RSID.
	out.level_db = tx.level_db;
	out.soft_start_ms = S().get_int("SoftStart");
	out.stopped = [&] { return failed; };
	out.begin(mrate);
	simpledigi::TxAudio *was = d->listener.tx_audio;
	d->listener.tx_audio = &out;
	const bool rsid_on = d->rsid && S().get_bool("TransmitRSid") && d->rsid->assigned(md);
	d->ids_before(out, m.get(), mode_id);
	m->tx_init();
	if (rsid_on) d->rsid->send(true);
	int still = 0;
	unsigned long long before = written;
	while (!failed) {
		if (m->tx_process() < 0) break;
		still = written == before ? still + 1 : 0;
		before = written;
		if (still > 100000) { failed = true; err = { "failed", std::string(mi->name) + " did not end the transmission" }; }
	}
	if (!failed) {
		d->cw_id_after(out, m.get(), cw_id, false);
		if (rsid_on && S().get_bool("rsid_post")) d->rsid->send(false);
		std::vector<double> tail((size_t)mrate / 20, 0.0);
		put(tail.data(), tail.size(), true);   // the last of it out of the resampler
	}
	d->listener.tx_audio = was;
	if (rs) src_delete(rs);
	sf_close(f);
	if (failed) {
		remove(file.c_str());
		if (err.code.empty()) err = written > cap ? Err{ "out_of_range", "longer than the longest transmission" } : Err{ "failed", "cannot write " + file };
		return false;
	}
	reply["path"] = file;
	reply["sampleRate"] = frate;
	reply["samples"] = (double)written;
	reply["seconds"] = (double)written / frate;
	return true;
}
