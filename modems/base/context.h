// context.h -- what a host hands a modem: the six things of
// docs/INTERFACE.md section 1, as C++ interfaces.
//
// A modernised modem (docs/MODERNISING.md) gets a ModemContext when it is
// made and reaches the world through it and nothing else: no global
// settings, no waterfall, no UI hooks, no sound card. That is what lets a
// host run many of them at once, each with its own context.
//
// Every call on these interfaces comes from the modem's own thread, and
// every one returns without waiting for a client. TxAudio::write is the one
// that may block: it paces a transmission to the radio.
//
// No fldigi header is included here, and none may be.
#ifndef SIMPLEDIGI_CONTEXT_H
#define SIMPLEDIGI_CONTEXT_H
#include <complex>
#include <cstddef>
#include <string>
#include <type_traits>

namespace simpledigi {

// ---- 1. Settings ------------------------------------------------------------
// A read-only view of named values. A modem declares the ones it uses in a
// table (SettingDecl) beside a plain struct that holds them; its base class
// fills the struct from this view when the modem is made and again each time
// the host says a value changed (Modem::settings_changed). DSP code reads the
// struct, never the view.
class SettingsSource {
public:
	virtual ~SettingsSource() {}
	// The value of a named setting. False: the host has none of that name
	// and type, and v is left alone (the modem keeps its own default).
	virtual bool get(const char *name, bool &v) const = 0;
	virtual bool get(const char *name, int &v) const = 0;
	virtual bool get(const char *name, double &v) const = 0;
	virtual bool get(const char *name, std::string &v) const = 0;
};

// One setting a modem uses: its name (the key a client sets it by, under
// "modem."), its type, where it lives in the modem's settings struct, and a
// line of text for a person. The default is the struct member's initialiser.
struct SettingDecl {
	enum Type { BOOL, INT, DOUBLE, STRING };
	const char *name;
	Type        type;
	size_t      offset;
	const char *doc;
};
template <class T> constexpr SettingDecl::Type setting_type()
{
	// only these four types can be settings; anything else does not compile
	static_assert(std::is_same<T, bool>::value || std::is_same<T, int>::value
	           || std::is_same<T, double>::value || std::is_same<T, std::string>::value,
	              "a setting is a bool, an int, a double or a std::string");
	return std::is_same<T, bool>::value ? SettingDecl::BOOL
	     : std::is_same<T, int>::value ? SettingDecl::INT
	     : std::is_same<T, double>::value ? SettingDecl::DOUBLE
	     : SettingDecl::STRING;
}
// SD_SETTING(PskSettings, ACQsn, "PSK signal acquisition S/N (dB)")
#define SD_SETTING(struct_, member_, doc_) \
	{ #member_, simpledigi::setting_type<decltype(struct_::member_)>(), offsetof(struct_, member_), doc_ }

// Reads every declared setting the source has into the struct at obj.
void load_settings(const SettingsSource &src, const SettingDecl *decls, int n, void *obj);

// The receive controls of one decoder. The host owns the struct and changes
// it between two blocks of audio; the modem reads it as it goes (fldigi:
// progStatus.afconoff, sqlonoff, sldrSquelchValue).
struct RxControls {
	bool   afc = true;
	bool   squelch = true;
	double squelch_level = 5.0;   // 0 to 100, compared with the modem's metric
	// The operator wants the sidebands swapped. A modem reads this in init();
	// when it changes later the host also calls Modem::set_reverse().
	bool   reverse = false;
};

// ---- 2. Spectrum service ----------------------------------------------------
// Power per frequency of the audio this modem is decoding, as of the blocks
// before the one it is being handed. Several decoders on the same audio
// share one. A modem must not assume the span or the resolution.
class Spectrum {
public:
	virtual ~Spectrum() {}
	virtual int    span_hz() const = 0;            // power is known for 0 < hz < span_hz()
	virtual double power(int hz) const = 0;        // 0 outside the span
	// Mean power per hertz in the band bandwidth_hz wide around centre_hz;
	// 0 when the band does not fit in the span.
	virtual double power_density(double centre_hz, double bandwidth_hz) const = 0;
	// The power-weighted frequency of the strongest bin of each band; a band
	// is { lowest, highest } in hertz from centre_hz. centre_hz when a band
	// holds no power. (fldigi's powerDensityMaximum: used for AFC.)
	virtual double peak(double centre_hz, int nbands, const int (*bands)[2]) const = 0;
	// About the audio itself: which sideband it was received on, and the
	// radio's dial frequency in hertz (0: not known).
	virtual bool   usb() const = 0;
	virtual double dial_hz() const = 0;

	// ---- the noise, measured once by the host (host/noise_floor.h) --------
	// For an IQ source it comes from the whole 9 kHz window, otherwise from
	// the audio. A host that does not measure it keeps these defaults.
	// The noise alone: its mean power per hertz as power_density() reads it.
	// 0: not known.
	virtual double noise_density() const { return 0; }
	// Is there a signal in a band? The power from centre_hz - bw_hz / 2 to
	// centre_hz + bw_hz / 2 over the last span_s seconds (as far back as the
	// host keeps), less the noise, over the noise: 0 on noise alone, 1 for a
	// signal as strong as the noise in that band. sigma is the spread that
	// figure has on noise alone (one standard deviation, for that band and
	// that time); a signal is there when snr is several sigma. False: not
	// known (no noise measured yet), snr and sigma left alone.
	virtual bool band_snr(double centre_hz, double bw_hz, double span_s, double &snr, double &sigma) const { return false; }
	// Does the host measure the noise at all? (Until it has a figure,
	// band_snr() returns false.)
	virtual bool measures_noise() const { return false; }
	// Counts the host's measurements, one every MEASURE_S of audio:
	// band_snr() gives the same answer until this changes.
	virtual long measurements() const { return 0; }
	static constexpr double MEASURE_S = 0.064;
};

// ---- 3. Event sink ----------------------------------------------------------
// Where every result goes: one call per event (docs/INTERFACE.md section 2).
// The host adds the decoder's number and the audio time. Everything has an
// empty default, so a sink implements only what it wants to hear.
struct EventSink {
	enum { TEXT_RX, TEXT_ECHO, TEXT_SECONDARY };           // text(): channel
	enum { STYLE_RECV, STYLE_XMIT, STYLE_CTRL, STYLE_SKIP, STYLE_ALTR };   // text(): style
	enum { STATUS_MAIN, STATUS_1, STATUS_2, STATUS_MODE }; // status(): slot. STATUS_MODE: the mode label as a
	                                                       // modem words it (put_MODEstatus with text)
	enum { SCOPE_TRACE = 2, SCOPE_VIDEO = 3 };             // scope(): kind

	virtual ~EventSink() {}
	virtual void text(int channel, unsigned int c, int style) {}
	virtual void status(int slot, const char *msg, double timeout_s, bool dim) {}
	virtual void metric(double m) {}
	virtual void frequency(double hz) {}
	virtual void bandwidth(int hz) {}
	virtual void phase(double phase, double quality, bool highlight) {}
	virtual void scope(int kind, const double *data, int len, bool autoscale) {}
	virtual void scope_xy(const std::complex<double> *data, int len) {}
	// The multi-signal scanner inside one modem: text on another signal.
	virtual void channel_char(int channel, int freq, char c) {}
	virtual void channel_clear(int channel) {}
	// A line for the engine's own log; not an event. level: LOG_ERROR to
	// LOG_DEBUG (the numbers of fldigi's debug levels).
	enum { LOG_ERROR = 1, LOG_WARN, LOG_INFO, LOG_VERBOSE, LOG_DEBUG };
	virtual void log(int level, const char *func, const char *msg) {}
	// Received pictures: start, then rows of RGB (3 bytes a pixel), then end.
	virtual void image_start(int width, int height) {}
	virtual void image_row(int row, int width, const unsigned char *rgb) {}
	virtual void image_end(int rows_received, int height) {}
	// False when the sink has no picture open (it ended one itself, at a
	// change of mode for instance): a source of open-ended pictures (Hell)
	// then starts a new one before its next row.
	virtual bool image_active() { return true; }
	// Pictures of other kinds, grey rows.
	// kind: IMAGE_PICTURE (as image_start), IMAGE_HELL (each row is one received
	// Hell column, first-received pixel first; width = pixels a column; height 0:
	// rows keep coming while the modem runs), IMAGE_FAX (one row per fax line).
	enum { IMAGE_PICTURE, IMAGE_HELL, IMAGE_FAX };
	virtual void image_start_kind(int kind, int width, int height) { image_start(width, height); }
	// One row of 8-bit grey pixels. The default hands it on as RGB.
	virtual void image_row_grey(int row, int width, const unsigned char *grey)
	{
		unsigned char rgb[3 * 4096];
		if (width > 4096) width = 4096;
		for (int i = 0; i < width; i++) rgb[3 * i] = rgb[3 * i + 1] = rgb[3 * i + 2] = grey[i];
		image_row(row, width, rgb);
	}
	// A message from a modem's own protocol (FSQ, IFKP): directed text, a
	// station heard, a reply the protocol asks the host to send, a file or
	// picture request. kind names it ("fsq.reply", "heard", ...); fields are
	// key/value pairs (nfields pairs: fields[2i] key, fields[2i+1] value).
	// The modem never transmits by itself: a reply is a request to the host.
	//
	// A field whose key starts with "_" is not a field of the protocol but
	// something about the message itself, for the host to put where it
	// belongs (docs/PROTOCOL.md, rx.message): "_audioHz" where in the audio
	// it was, "_snrDb" its S/N in 2500 Hz, "_slotStartMs" and "_periodMs" the
	// time slot it was sent in (Unix ms, ms), "_dtS" how much later than the
	// slot's start it began, "_replaces" the messageId it corrects. "_line"
	// names a message that grows (JTTY): the host makes each message of a
	// line replace the line's last one, until a field "state" other than
	// "growing" ends the line.
	virtual void message(const char *kind, const char *text, const char *const *fields, int nfields) {}
	// A slot protocol has handed over every message of the slot that started
	// at slot_start_ms (Unix ms) and lasts period_ms.
	virtual void message_slot(const char *protocol, double slot_start_ms, double period_ms) {}
	// CW: the receive speed the decoder measures (words a minute).
	virtual void cw_speed(double wpm) {}
	// RTTY: the signal being received is upside down (mark and space
	// exchanged: the other sideband, or a station sending reversed), or no
	// longer is. Reported when it changes.
	virtual void inverted(bool on) {}

	// Not from a modem: what the host's listeners beside a decoder heard
	// (RSID and SigID, host/listener.h).
	// RSID: fldigi's mode number, the audio frequency, whether it marks the
	// end of a transmission, and whether fldigi would now switch to the mode.
	virtual void rsid(int mode, int freq, bool eot, bool switch_requested) {}
	// SigID: a signal identified in the passband (fldigi's mode number, its
	// label, the audio frequency, confidence in percent).
	virtual void sigid(int mode, const char *label, double freq, int confidence) {}
	// SigID's decoding of a look-alike it settled (sigid/trials.h): the
	// decoder that won keeps decoding that station, and its text comes here
	// as it grows. station numbers the decoder (never used again); text is
	// what is new since the last call, printable Latin-1 and newlines; freq
	// is where the decoder listens now. Then sigid_text_end once, when it
	// stops (the signal gone, SigID off or started again).
	virtual void sigid_text(int station, int mode, double freq, const char *text) {}
	virtual void sigid_text_end(int station) {}
	// A listener changed a setting itself (RSID: the RTTY speed and shift of
	// a code it heard, DominoEX's FEC, "rsid" with rsid_auto_disable). The
	// store holds the new value; the host tells its clients.
	virtual void setting_changed(const char *name) {}
};

// ---- 4. Transmit text source ------------------------------------------------
// The modem pulls. The rule every source keeps: the text, then ETX once
// (end of transmission), then NODATA for ever.
class TxText {
public:
	enum { NODATA = -1, ETX = -3 };
	virtual ~TxText() {}
	virtual int next() = 0;   // a character (0 to 255), NODATA (nothing waiting) or ETX
};

// ---- 5. Transmit audio sink -------------------------------------------------
// Samples at the modem's own rate, full scale 1.0, as the modem makes them.
// What happens between here and the radio is the host's: the transmit
// level, limiting, the soft start, CW ID, video ID (host/txout.h). write()
// may block until the radio wants more, and always returns: after an abort
// the samples are thrown away.
class TxAudio {
public:
	virtual ~TxAudio() {}
	virtual void write(const double *samples, int n) = 0;
	// The samples that follow begin (end) a transmission: shape their start
	// (end) with a raised cosine, in whole symbols of symbol_len samples.
	// How long the shape is, and whether there is one, is the host's setting.
	virtual void soft_start(int symbol_len) {}
	virtual void soft_stop(int symbol_len) {}
	// Take back a soft start (stop) asked for and not yet made to its end: the
	// shape stops where it is (fldigi: sig_start = false). THOR does at the end
	// of a transmission and of a picture.
	virtual void soft_start_cancel() {}
	virtual void soft_stop_cancel() {}
	// The transmission was aborted: what is written now is thrown away. For a
	// modem that makes a long transmission in one tx_process() call (NAVTEX),
	// so that it can stop part way.
	virtual bool aborted() const { return false; }
};

// ---- 6. Audio clock ---------------------------------------------------------
// When the block being handed over was received: the time (UTC, Unix
// milliseconds) of its first sample, from the source's time stamps and not
// from when the decoder runs. A modem never reads the wall clock.
class AudioClock {
public:
	virtual ~AudioClock() {}
	virtual double block_ms() const = 0;   // 0: not known
	virtual long   gaps() const = 0;       // places where audio was lost, so far
};

// All six. The host owns what the pointers point to and keeps it alive for
// as long as the modem lives. tx_text and tx_audio may be null for a decoder
// that never transmits, clock for a host that keeps no time, spectrum for
// a host that has none (the modem then does without what it gives, and
// takes the audio as upper sideband).
struct ModemContext {
	const SettingsSource *settings = 0;
	const RxControls     *rx = 0;
	Spectrum             *spectrum = 0;
	EventSink            *events = 0;
	TxText               *tx_text = 0;
	TxAudio              *tx_audio = 0;
	AudioClock           *clock = 0;
};

} // namespace simpledigi
#endif
