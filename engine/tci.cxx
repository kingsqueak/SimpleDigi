// tci.cxx -- TCI client. Based on src/rigcontrol/tci.cxx in TCIdigi: the
// same handshake, the same audio subscription, the same reading of the
// 64-byte audio header, the same way of transmitting, without the UI.
//
// Transmit (docs/INTERFACE.md section 4): this thread keys the radio with
// "trx:R,true,tci;" when the host's state says transmit AND the lock is open
// AND no abort is asked for AND the transmission was asked for on this
// connection, and unkeys as soon as one of them is no longer so. It looks at
// those flags itself on every turn of its loop (10 ms at most), so unkeying
// never waits for the modem. The radio then asks for audio with TX_CHRONO
// frames; each is answered with one TX_AUDIO frame of exactly the length
// asked for, zeros where the modem has nothing.
//
// Nothing this thread sends can hold up an unkey. Every frame goes into a
// queue (Session::out) and is written without blocking, as much as the
// socket takes each turn. To unkey, the audio frames still waiting, and a
// key command that has not gone yet, are thrown away and the unkey command
// goes to the front (behind a frame that is already part sent, which has to
// be finished first or the radio could not read what follows). If the
// kernel has not taken the unkey command UNKEY_MS later, the radio has
// stopped reading: the connection is reset, which is the other way a TCI
// server learns that the client that keyed it is gone. A transmission that
// ends by itself is the one exception: the audio already waiting goes first
// (for up to FINISH_MS), or the end of the transmission would be cut off.
//
// A radio that says it transmits while our PTT is "lost" (the link went
// while it may have been keyed) is sent the unkey command: it is most
// likely still transmitting for us.
//
// What was learned there and is kept here:
//  - ExpertSDR3 stops reading a text message at the first command it does
//    not know, so audio_start goes out in a message of its own.
//  - Subscriptions sent before the server's "ready" can be ignored, so they
//    are sent on "ready" (or after 2 s for a server that never says it).
//  - ExpertSDR3 splits big audio blocks over several WebSocket frames
//    (ws::Parser joins them).
//  - Zeus / SimpleHPSDR leaves the channel-count field of the audio header
//    at zero and sends stereo with left = right. Reading that as mono plays
//    everything at half speed, so zero means "what was negotiated" (2).
//  - The header's length field counts samples over all channels by the
//    spec; older ExpertSDR3 builds counted frames. Both are accepted.
//  - A TX_CHRONO must always be answered while transmitting, with zeros if
//    need be: ExpertSDR3 stops asking after one that is not. Never hold the
//    last sample instead of zeros: that erases a PSK signal's phase changes.
//  - TX audio goes back in the sample format of the receive stream, two
//    channels with the same sample in both (Zeus mixes the pair to mono).
//
// IQ (docs/INTERFACE.md section 3b): with an IQ source this thread asks for
// the receiver's IQ stream as well as its audio (the audio stream is what
// carries transmit audio back), takes 16 kHz complex out of the IQ with
// iq::IqDecimator and hands that to the host. The window is a segment of the
// radio's stream: its centre is the receiver's DDC centre ("dds") until the
// user moves it with set_center(), which only changes how the stream is
// mixed down here (no command to the radio), anywhere the stream reaches.
// The VFO ("vfo") is apart from both. To transmit on the
// frequency it receives on, the host asks for a VFO before the transmission
// begins (TxControl::want_vfo): this thread sends it while nothing is keyed,
// marks it confirmed when the radio reports it, and keys only for a
// confirmed VFO that the radio still reports.
#include "net.h"
#include "tci.h"
#include "ws.h"
#include "host.h"
#include "events.h"
#include "tx.h"
#include "iq.h"

#include <cctype>
#include <chrono>
#include <cmath>
#include <ctime>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <sstream>
#include <vector>

namespace {

enum { TCI_IQ = 0, TCI_RX_AUDIO = 1, TCI_TX_AUDIO = 2, TCI_TX_CHRONO = 3, TCI_LINEOUT = 4 };

// Every command this client may send; send_text() refuses anything else.
// "trx" is the one that keys the radio: send_text() lets "trx:R,true" through
// only while the transmit lock is open and the host is in a transmit state.
// "trx:R,false" (unkey) is always allowed. The radio's own "tune" and "drive"
// commands are not on the list: tune is our own carrier through "trx".
const char *const ALLOWED[] = {
	"audio_samplerate", "audio_stream_sample_type", "audio_stream_channels",
	"audio_stream_samples", "audio_start", "audio_stop", "line_out_start", "line_out_stop",
	"vfo", "modulation", "rx_filter_band", "tx_filter_band_ex", "trx",
	"iq_samplerate", "iq_start", "iq_stop", "dds",   // dds: read only (no frequency)
};

// For tci_emergency_unkey(): the socket, whether we keyed it, and a
// ready-made "trx:R,false;" frame. Atomics and a fixed buffer, so a signal
// handler may use them.
std::atomic<long long> em_sock{-1};
std::atomic<bool> em_keyed{false};
std::atomic<int> em_len{0};
char em_frame[64];
// Bytes of a frame this thread has begun to send and not yet handed to the
// kernel. If the process dies in the middle of one, the handler first fills
// the frame up with zeros, so that its own frame is read as a frame and not
// as the rest of that one.
std::atomic<long> em_pending{0};

// How long things may take on the way to the radio (docs/INTERFACE.md section 4).
enum {
	TURN_MS = 10,           // the loop looks at the transmit flags at least this often
	UNKEY_CONFIRM_MS = 2000,   // a radio that confirmed our key has not confirmed our unkey after this long: reset the connection
	REKEY_MS = 300,         // a radio that never confirmed our key: this long after the unkey command before it may be keyed again
	UNKEY_MS = 100,         // the unkey command not taken by the kernel after this long: reset the connection
	SEND_STALL_KEYED_MS = 1000,   // keyed, and the radio has taken nothing we sent for this long: abort, unkey
	SEND_STALL_MS = 2000,   // not keyed: the same, then the connection is dropped
	FINISH_MS = 1000,       // a transmission that ended by itself: its audio still waiting has this long to go before the unkey
	MAX_AUDIO_WAITING = 4,  // audio frames in the queue; a radio that asks faster than it reads gets no more
	FOLLOW_MS = 2000        // a rig.set the radio has not reported after this long gets a warning
};

// For the handler: send(), waiting a little while the socket is full (it is
// non-blocking). send() and select() are both allowed in a signal handler.
// waits is the handler's whole budget of 10 ms waits: a radio that reads
// nothing must not hold up the shutdown() that follows.

// Debug: SIMPLEDIGI_DUMP=prefix writes prefix-rx.f32 (the mono receive audio
// handed to the decoder, float32 at the stream's rate), prefix-tx.f32 (the
// transmit audio sent, float32) and prefix-blocks.csv (one line per block:
// steady-clock µs, kind, rate, frames, header length, channels, extra).
struct DebugDump {
	FILE *rx = nullptr, *tx = nullptr, *log = nullptr;
	std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
	DebugDump()
	{
		const char *p = getenv("SIMPLEDIGI_DUMP");
		if (!p || !*p) return;
		std::string b = p;
		rx = fopen((b + "-rx.f32").c_str(), "wb");
		tx = fopen((b + "-tx.f32").c_str(), "wb");
		log = fopen((b + "-blocks.csv").c_str(), "w");
		if (log) fprintf(log, "us,kind,rate,frames,length,ch,extra\n");
	}
	void line(const char *kind, unsigned rate, size_t frames, unsigned length, unsigned ch, long long extra)
	{
		if (!log) return;
		long long us = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count();
		fprintf(log, "%lld,%s,%u,%zu,%u,%u,%lld\n", us, kind, rate, frames, length, ch, extra);
		fflush(log);
	}
};
DebugDump &dbg() { static DebugDump d; return d; }

bool em_send(sock_t s, const char *p, int n, int &waits)
{
	int off = 0;
	while (off < n) {
		int r = (int)send(s, p + off, n - off, 0);
		if (r > 0) { off += r; continue; }
		if (waits-- <= 0) return false;
		fd_set w;
		FD_ZERO(&w);
		FD_SET(s, &w);
		timeval tv = { 0, 10000 };
		select((int)s + 1, 0, &w, 0, &tv);
	}
	return true;
}

std::string lower(std::string s)
{
	for (char &c : s) c = (char)tolower((unsigned char)c);
	return s;
}
std::string trim(const std::string &s)
{
	size_t a = 0, b = s.size();
	while (a < b && isspace((unsigned char)s[a])) a++;
	while (b > a && isspace((unsigned char)s[b - 1])) b--;
	return s.substr(a, b - a);
}
bool is_lsb(const std::string &m)
{
	std::string s = lower(m);
	return s == "lsb" || s == "digl" || s == "cwl" || s == "cw-l" || s == "lcw" || s.find("lsb") != std::string::npos;
}
unsigned long long parse_hz(const std::string &s)
{
	char *end = 0;
	double v = strtod(s.c_str(), &end);
	if (end == s.c_str() || !(v >= 1.0 && v <= 25e9)) return 0;   // NaN fails both: not converted
	return (unsigned long long)(v + 0.5);
}

} // namespace

void tci_emergency_unkey()
{
	if (!em_keyed.exchange(false)) return;
	long long s = em_sock;
	int n = em_len;
	if (s < 0) return;
	long pad = em_pending;
	static const char zeros[4096] = { 0 };
	int waits = 30;   // 300 ms in all, then the shutdown below whatever was sent
	bool ok = pad >= 0 && pad <= (1L << 20);
	while (ok && pad > 0) {   // finish the frame that was on its way
		int k = pad > 4096 ? 4096 : (int)pad;
		ok = em_send((sock_t)s, zeros, k, waits);
		pad -= k;
	}
	if (ok && n > 0) em_send((sock_t)s, em_frame, n, waits);
	// Whether or not that arrived: closing the connection is the second way
	// a TCI server learns that the client which keyed it is gone.
#ifdef _WIN32
	shutdown((sock_t)s, SD_BOTH);
#else
	shutdown((sock_t)s, SHUT_RDWR);
#endif
}

struct TciClient::Session {
	TciClient &c;
	sock_t s = SOCK_NONE;
	unsigned source = 0;
	bool subscribed = false;
	bool audio_running = false;
	int channels = 2;          // negotiated; used when the frame header says 0
	time_t last_rx_audio = 0;
	// rig state as the server reports it
	std::string protocol, device, modulation = "";
	unsigned long long freq = 0;
	int filt_lo = 0, filt_hi = 0;
	bool trx = false, dirty = true;
	unsigned long long dds = 0;   // the receiver's DDC centre: the middle of the radio's IQ stream; 0 not known
	unsigned long long window = 0;   // the IQ window's centre (dds unless the user moved it); 0 not known
	bool filter_sent = false;     // the receive filter has been asked for (or is left alone)
	bool filter_heard = false;    // and the radio has reported its filter since
	// The transmit filter ("tx_filter_band_ex", no receiver): kept the same as
	// the receive filter while SimpleDigi manages the filter.
	int tx_lo = 0, tx_hi = 0;
	bool tx_known = false;        // the radio has reported it
	bool tx_asked = false, tx_answered = false;   // asked for tx_ask_lo..hi; a report came since
	int tx_ask_lo = 0, tx_ask_hi = 0;
	int if_lo = 0, if_hi = 0;     // how far the VFO may be from the DDC centre ("if_limits"); 0, 0 not known
	// The last rig.set sent: the frequency and mode the radio is to report
	// within FOLLOW_MS (0, empty: reported, or nothing asked), and the
	// warning for the user when it did not ("rigWarning").
	unsigned long long follow_hz = 0;
	std::string follow_mod;
	std::chrono::steady_clock::time_point follow_at;
	std::string rig_warning;
	// IQ
	iq::IqDecimator dec;
	iq::IqBlanker nb;          // set up (rate 0: not yet) while the noise blanker is on
	std::vector<float> iq_in, iq_out;
	bool iq_rate_warned = false;
	// transmit
	bool keyed = false;        // we sent trx true and have not sent trx false since
	unsigned keyed_id = 0;     // the transmission (txId) the key command was sent for
	bool broken = false;       // a send failed: the connection is to be dropped
	int rx_fmt = 3;            // sample format of the receive stream; TX audio goes back in it
	std::chrono::steady_clock::time_point keyed_at, last_chrono;
	// Transmit audio, per transmission (logged at the unkey): requests,
	// requests left unanswered because the queue was full, the longest time
	// between two requests, the block size and rate asked for.
	unsigned chronos = 0, chronos_answered = 0, chronos_skipped = 0, chrono_frames = 0, chrono_rate = 0;
	double chrono_gap_max_ms = 0;
	unsigned long long holes_at_key = 0;
	std::vector<float> tx_buf;
	unsigned gen = 0;          // number of this radio session (TxControl::radio_ready), 0 until it is ready
	// What waits to be written to the radio. Only flush() writes.
	struct Frame { std::string bytes; bool audio; bool unkey; bool key = false; bool pong = false; };
	std::deque<Frame> out;
	size_t out_off = 0;        // bytes of out.front() the kernel has taken
	std::chrono::steady_clock::time_point progress = std::chrono::steady_clock::now();   // when the queue was last empty or moved
	bool unkey_waiting = false;   // an unkey command is in the queue and not yet with the kernel
	bool confirmed_on = false;    // the radio has said it transmits since we last keyed it
	std::chrono::steady_clock::time_point finish_by;   // a transmission that ended by itself: unkey by then at the latest (0: not ending)
	std::chrono::steady_clock::time_point unkey_sent_at;
	std::chrono::steady_clock::time_point unkey_due;

	explicit Session(TciClient &cl) : c(cl) {}

	void enqueue(std::string &&bytes, bool audio = false)
	{
		if (out.empty()) progress = std::chrono::steady_clock::now();
		out.push_back(Frame{ std::move(bytes), audio, false });
	}

	// A pong answers the latest ping (RFC 6455 5.5.3): one not yet begun is
	// replaced, so a server that pings faster than it reads cannot make the
	// queue grow without end.
	void enqueue_pong(std::string &&bytes)
	{
		for (size_t i = out_off > 0 ? 1 : 0; i < out.size(); i++)
			if (out[i].pong) { out[i].bytes = std::move(bytes); return; }
		enqueue(std::move(bytes));
		out.back().pong = true;
	}

	// Writes what the socket takes, without waiting. Sets broken on an error.
	// em_pending (for the crash handler) is not zero only while a frame is
	// part sent, so that a crash between frames, the usual case, sends its
	// unkey frame as it is. (It is updated just after each send() returns: a
	// crash in between pads wrongly, the radio sees a broken stream and then
	// the connection close. Best effort.)
	void flush()
	{
		while (!broken && !out.empty()) {
			Frame &f = out.front();
			size_t want = f.bytes.size() - out_off;
			int r = net::send_some(s, f.bytes.data() + out_off, (int)(want > 65536 ? 65536 : want));
			if (r == -2) return;
			if (r <= 0) { broken = true; return; }
			out_off += (size_t)r;
			progress = std::chrono::steady_clock::now();
			if (out_off < f.bytes.size()) { em_pending = (long)(f.bytes.size() - out_off); continue; }
			em_pending = 0;
			if (f.unkey) {   // the kernel has it: nothing left for the crash handler to do
				unkey_waiting = false; em_keyed = false;
				if (c.host.tx.ptt != TxControl::PTT_OFF) c.host.tx.set_ptt(TxControl::PTT_UNKEY_SENT);
				unkey_sent_at = std::chrono::steady_clock::now();
			}
			out.pop_front();
			out_off = 0;
		}
	}

	// flush(), waiting up to ms for the socket. For the few frames sent when
	// the connection is being closed in good order.
	void drain(int ms)
	{
		const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
		for (;;) {
			flush();
			if (broken || out.empty()) return;
			long left = (long)std::chrono::duration_cast<std::chrono::milliseconds>(until - std::chrono::steady_clock::now()).count();
			if (left <= 0) return;
			net::wait_writable(s, (int)(left > 20 ? 20 : left));
		}
	}

	bool send_text(const std::string &cmds)
	{
		// check every command in the message against the allowlist
		std::stringstream ss(cmds);
		std::string one;
		while (std::getline(ss, one, ';')) {
			one = trim(one);
			if (one.empty()) continue;
			std::string name = lower(one.substr(0, one.find(':')));
			bool ok = false;
			for (const char *a : ALLOWED) ok = ok || name == a;
			if (!ok) {
				fprintf(stderr, "simpledigi-engine: refused to send TCI command '%s' (not on the list)\n", name.c_str());
				return false;
			}
			if (name == "dds" && one.find(',') != std::string::npos) {
				// The engine only reads the DDC centre: its IQ window moves inside
				// the stream, and other programs on the radio keep their view.
				fprintf(stderr, "simpledigi-engine: refused to move the radio's DDC centre\n");
				return false;
			}
			if (name == "trx") {
				// Anything but a plain "false" is taken as keying, and keying needs
				// the lock open and the host transmitting, checked here, last.
				std::string args = lower(one.substr(one.find(':') + 1));
				size_t comma = args.find(',');
				std::string on = comma == std::string::npos ? "" : trim(args.substr(comma + 1));
				TxControl &t = c.host.tx;
				if (on != "false" && !may_transmit()) {
					fprintf(stderr, "simpledigi-engine: refused to key the radio: transmit is locked or not asked for\n");
					return false;
				}
			}
			if ((name == "vfo" || name == "modulation" || name == "dds") && (keyed || unkey_waiting || c.host.tx.state != TxControl::RX)) {
				// Looked at here, last, by the thread that keys: the radio is
				// never retuned between our key and our unkey.
				fprintf(stderr, "simpledigi-engine: dropped a rig command (%s): a transmission is starting or running\n", name.c_str());
				return false;
			}
		}
		std::string frame;
		ws::encode(frame, ws::OP_TEXT, cmds.data(), cmds.size(), true);
		enqueue(std::move(frame));
		return true;
	}

	// Key the radio. The command goes into the queue; flush() writes it.
	void key_on(unsigned id)
	{
		char b[64];
		snprintf(b, sizeof b, "trx:%d,true,tci;", c.receiver);   // "tci": audio from this connection, not the microphone
		em_keyed = true;   // before the send: from here on the radio may be keyed
		if (!send_text(b)) { em_keyed = keyed || unkey_waiting; return; }   // refused
		out.back().key = true;   // an unkey before it has gone takes it out of the queue
		finish_by = {};
		keyed = true;
		keyed_id = id;   // the transmission the caller looked at before it decided to key, not whichever runs now
		confirmed_on = false;
		c.host.tx.set_ptt(TxControl::PTT_KEY_SENT);
		keyed_at = last_chrono = std::chrono::steady_clock::now();
		chronos = chronos_answered = chronos_skipped = chrono_frames = chrono_rate = 0;
		chrono_gap_max_ms = 0;
		holes_at_key = c.host.tx.holes.load();
		flush();
	}

	// Unkey the radio, now. Audio frames not yet begun are thrown away (not
	// one more block reaches the radio), and so is a key command not yet
	// begun: the unkey command goes in front of everything except a frame
	// that is already part sent, and must not be followed by a key. The
	// emergency unkey stays armed until the kernel has the command (flush()).
	void unkey()
	{
		if (keyed && chronos > 0)
			fprintf(stderr, "simpledigi-engine: transmit audio: %u requests of %u frames at %u Hz, %u answered, %u left unanswered (queue full), longest gap between requests %.0f ms, %llu samples of zeros while the modem was behind\n",
			        chronos, chrono_frames, chrono_rate, chronos_answered, chronos_skipped, chrono_gap_max_ms, c.host.tx.holes.load() - holes_at_key);
		for (size_t i = out_off > 0 ? 1 : 0; i < out.size();) {
			if (out[i].audio || out[i].key) out.erase(out.begin() + (long)i); else i++;
		}
		finish_by = {};
		char b[64];
		snprintf(b, sizeof b, "trx:%d,false;", c.receiver);
		std::string frame;
		ws::encode(frame, ws::OP_TEXT, b, strlen(b), true);
		if (out.empty()) progress = std::chrono::steady_clock::now();
		out.insert(out.begin() + (out_off > 0 ? 1 : 0), Frame{ std::move(frame), false, true });
		keyed = false;
		if (!unkey_waiting) {
			unkey_waiting = true;
			unkey_due = std::chrono::steady_clock::now() + std::chrono::milliseconds(UNKEY_MS);
		}
		flush();
	}

	// The radio does not transmit for us, as far as can be known: it has
	// confirmed our unkey (or was never keyed); or it never confirmed the
	// key, and the unkey command went to it REKEY_MS ago. A radio that
	// confirmed the key and has not confirmed the unkey is not "off": it is
	// not keyed again and gets no rig command, and after UNKEY_CONFIRM_MS
	// the loop resets the connection.
	bool radio_off(std::chrono::steady_clock::time_point now) const
	{
		if (keyed || unkey_waiting) return false;
		if (c.host.tx.ptt == TxControl::PTT_OFF) return true;
		if (confirmed_on) return false;
		return now - unkey_sent_at > std::chrono::milliseconds(REKEY_MS);
	}

	bool may_transmit() const
	{
		const TxControl &t = c.host.tx;
		// keyable: TX or TUNE, not a start that has not begun. And only for a
		// transmission that was asked for on this very connection.
		return t.keyable() && !t.locked && !t.abort && gen != 0 && t.tx_radio_gen == gen && t.radio_gen == gen;
	}

	size_t audio_waiting() const
	{
		size_t n = 0;
		for (const Frame &f : out) n += f.audio ? 1 : 0;
		return n;
	}
	// The transmission we keyed for ended by itself (not an abort, not the
	// lock, nothing else begun, the same radio session) and some of its audio
	// is still in the queue: that goes before the unkey, for up to FINISH_MS.
	bool finishing() const
	{
		const TxControl &t = c.host.tx;
		return keyed && t.state == TxControl::RX && t.tx_id == keyed_id && !t.abort && !t.locked &&
		       gen != 0 && t.tx_radio_gen == gen && t.radio_gen == gen && audio_waiting() > 0;
	}

	// Called on every turn of the loop and between any two messages from the
	// radio: follow the host's transmit state, and the lock and the abort flag
	// directly; send what other threads asked for. Never waits.
	void service()
	{
		TxControl &t = c.host.tx;
		const auto now = std::chrono::steady_clock::now();
		const unsigned id = t.tx_id;   // read before the checks: a key sent below is for this transmission and no other
		bool want = may_transmit();
		// 1. Unkey first. Also when the transmission that is running is not
		// the one the radio was keyed for: one ended and the next began
		// before this thread looked. The radio is unkeyed, the unkey is
		// confirmed, and only then is it keyed again, with a new clock for
		// the watchdog: one key for one txId.
		if (keyed && (!want || t.tx_id != keyed_id)) {
			if (!finishing()) unkey();
			else if (finish_by == std::chrono::steady_clock::time_point{}) finish_by = now + std::chrono::milliseconds(FINISH_MS);
			else if (now > finish_by) {
				fprintf(stderr, "simpledigi-engine: the radio did not take the last %zu blocks of transmit audio in %d ms: unkeyed without them\n", audio_waiting(), (int)FINISH_MS);
				unkey();
			}
		}
		if (keyed) {
			// The radio has stopped asking for audio. Checked here, on this
			// thread's clock, because an idling modem writes nothing and so
			// would never notice (the writer's own check is in TxControl::put_audio).
			if (now - last_chrono > std::chrono::milliseconds(TxControl::STALL_MS)) {
				fprintf(stderr, "simpledigi-engine: PTT watchdog: the radio asked for no audio for %d ms: unkeyed\n", (int)TxControl::STALL_MS);
				t.abort_with("radio");
				unkey();
			}
			// ... or stopped reading what we send.
			else if (!out.empty() && now - progress > std::chrono::milliseconds(SEND_STALL_KEYED_MS)) {
				fprintf(stderr, "simpledigi-engine: PTT watchdog: the radio took nothing we sent for %d ms: unkeyed\n", (int)SEND_STALL_KEYED_MS);
				t.abort_with("radio");
				unkey();
			}
			// This thread's own clock: unkey even if the modem thread never notices the limit.
			else if (std::chrono::duration<double>(now - keyed_at).count() > t.limit_s + TxControl::WATCHDOG_GRACE_S) {
				fprintf(stderr, "simpledigi-engine: PTT watchdog: keyed for %.0f s, limit %d s: unkeyed\n",
					std::chrono::duration<double>(now - keyed_at).count(), t.limit_s.load());
				t.abort_with("timeout");
				unkey();
			}
		} else if (!out.empty() && now - progress > std::chrono::milliseconds(SEND_STALL_MS)) {
			broken = true;   // not keyed, and the server reads nothing: drop the connection, try again
		}
		// 2. Rig commands from other threads. rig.set is accepted only while
		// nothing is starting or running, so whatever is here was asked for
		// (and answered ok) before the transmission that may be about to
		// begin: it goes out before the key command below, in the same
		// queue, never after it, and never while keyed. While an unkey is
		// not confirmed (radio_off) it waits here, ahead of the next key.
		// Anything from an earlier connection is dropped.
		// This is the one way a vfo or modulation command passes while the
		// state is not RX; send_text refuses all others.
		std::deque<TciClient::Request> todo;
		{ std::lock_guard<std::mutex> l(c.req_m); todo.swap(c.requests); }
		const bool off = radio_off(now);
		std::deque<TciClient::Request> held;
		for (const TciClient::Request &r : todo) {
			if (r.gen != gen || gen == 0) continue;
			if (keyed) { fprintf(stderr, "simpledigi-engine: dropped a rig command: the radio is keyed\n"); continue; }
			if (!off) { held.push_back(r); continue; }
			std::string frame;
			ws::encode(frame, ws::OP_TEXT, r.cmds.data(), r.cmds.size(), true);
			enqueue(std::move(frame));
			follow_hz = r.hz != 0 && r.hz != freq ? r.hz : 0;
			follow_mod = !r.mod.empty() && lower(r.mod) != lower(modulation) ? r.mod : "";
			follow_at = now;
			if (!rig_warning.empty()) { rig_warning.clear(); push_rig(true); }
		}
		if (!held.empty()) {
			std::lock_guard<std::mutex> l(c.req_m);
			c.requests.insert(c.requests.begin(), held.begin(), held.end());
		}
		check_follow(now);
		// 2b. The VFO a starting transmission is to go out with (an IQ
		// source: transmit on the frequency we receive on). Sent once, while
		// the start is STARTING, after any rig command asked for before it,
		// and only to a radio that is not keyed and has confirmed its last
		// unkey; for the connection the start was asked on. A radio already
		// at that VFO has confirmed it by its last report.
		{
			unsigned pid = 0;
			const unsigned long long pv = t.vfo_pending(pid);
			if (pv && gen != 0 && t.tx_radio_gen == gen && t.radio_gen == gen) {
				if (freq == pv) t.vfo_reported(freq);
				else if (t.vfo_sent_id != pid && !keyed && !unkey_waiting && off && !t.locked && !t.abort) {
					char b[96];
					snprintf(b, sizeof b, "vfo:%d,0,%llu;", c.receiver, pv);
					std::string frame;
					ws::encode(frame, ws::OP_TEXT, b, strlen(b), true);
					enqueue(std::move(frame));
					t.vfo_sent(pid);
				}
			}
		}
		// 3. Key, once the radio is off: never while the unkey of the
		// transmission before is not confirmed. A transmission that asked for
		// a VFO only once the radio has confirmed it and still reports it.
		if (want && off && subscribed && t.ready && t.placement_ok(id, freq)) {
			key_on(id);
			// The lock may have closed, or this transmission ended and the next
			// begun, between the check and the send: look again, at once.
			if (keyed && (!may_transmit() || t.tx_id != keyed_id)) unkey();
		}
		flush();
	}

	// A rig.set the radio has not reported FOLLOW_MS after it was sent: a
	// warning for the user, in the rig event, until the next rig.set or a
	// change of frequency or mode on the radio. ExpertSDR3 with its VFO
	// locked takes the command and does nothing (rig.set has already answered
	// ok: it says only that the request was accepted).
	void check_follow(std::chrono::steady_clock::time_point now)
	{
		if (follow_hz == 0 && follow_mod.empty()) return;
		if (now - follow_at < std::chrono::milliseconds(FOLLOW_MS)) return;
		char b[400];
		std::string w;
		if (follow_hz) {
			snprintf(b, sizeof b, "The radio did not move to %.6f MHz (it reports %.6f MHz): is its VFO (tuning) locked? Unlock it and tune again.",
				follow_hz / 1e6, freq / 1e6);
			w = b;
		}
		if (!follow_mod.empty()) {
			snprintf(b, sizeof b, "The radio did not change its mode to %s (it reports %s)%s",
				follow_mod.c_str(), modulation.empty() ? "nothing" : modulation.c_str(),
				follow_hz ? "." : ": it may not have that mode, or it may be locked.");
			if (!w.empty()) w += " ";
			w += b;
		}
		fprintf(stderr, "simpledigi-engine: %s\n", w.c_str());
		follow_hz = 0;
		follow_mod.clear();
		rig_warning = w;
		push_rig(true);
	}

	// The radio asks for a block of transmit audio.
	void on_chrono(uint32_t rate, uint32_t length, uint32_t ch)
	{
		if (!keyed) return;
		TxControl &t = c.host.tx;
		{
			const auto now = std::chrono::steady_clock::now();
			if (chronos > 0) chrono_gap_max_ms = std::max(chrono_gap_max_ms, std::chrono::duration<double, std::milli>(now - last_chrono).count());
			chronos++;
			chrono_frames = length / (ch == 1 ? 1u : 2u);
			chrono_rate = rate;
			last_chrono = now;
		}
		if (!may_transmit() || t.tx_id != keyed_id) {   // not one more block after a lock or an abort, or for another transmission
			if (finishing()) chronos_skipped++;          // ... or after the end: what is queued goes, then the unkey
			else unkey();
			return;
		}
		if (rate >= 8000 && rate <= 384000) t.radio_rate = (int)rate;
		if ((int)rate != t.tx_rate) {   // the audio was made for another rate: it would go out at the wrong pitch
			fprintf(stderr, "simpledigi-engine: the radio asks for transmit audio at %u Hz, not %d: aborted\n", rate, t.tx_rate.load());
			t.abort_with("radio");
			unkey();
			return;
		}
		// A radio that asks for audio and does not read it gets no more: the
		// queue stays short, and service() aborts when nothing has moved for a second.
		size_t waiting = 0;
		for (const Frame &f : out) waiting += f.audio ? 1 : 0;
		if (waiting >= MAX_AUDIO_WAITING) { chronos_skipped++; return; }
		size_t frames = length / (ch == 1 ? 1u : 2u);   // length counts samples over all channels
		if (frames < 64) frames = 2048;
		if (frames > 65536) frames = 65536;
		tx_buf.resize(frames);
		// Up to a quarter of a second for the modem: in normal running the ring
		// is ahead and there is no wait at all; a radio that asks faster than
		// the modem produces (the test server) is held to the modem's pace.
		// (An abort or a closing lock ends the wait at once.)
		t.take_audio(tx_buf.data(), frames, 250);
		if (dbg().tx) {
			fwrite(tx_buf.data(), sizeof(float), frames, dbg().tx);
			fflush(dbg().tx);
			dbg().line("chrono", rate, frames, length, ch, (long long)t.holes.load());
		}
		if ((!may_transmit() || t.tx_id != keyed_id) && !finishing()) { unkey(); return; }   // looked at again: the wait may have been long enough for the next transmission to begin

		const int fmt = rx_fmt, chans = channels == 1 ? 1 : 2;
		const int bps = fmt == 0 ? 2 : fmt == 1 ? 3 : 4;
		uint32_t hdr[16];
		memset(hdr, 0, sizeof hdr);
		hdr[0] = (uint32_t)c.receiver;
		hdr[1] = rate;
		hdr[2] = (uint32_t)fmt;
		hdr[5] = (uint32_t)(frames * (size_t)chans);
		hdr[6] = TCI_TX_AUDIO;
		hdr[7] = (uint32_t)chans;
		std::string body((const char *)hdr, 64);
		body.resize(64 + frames * (size_t)chans * (size_t)bps);
		char *p = &body[64];
		for (size_t i = 0; i < frames; i++) {
			float v = tx_buf[i];
			if (!(v <= 1.f)) v = 1.f;   // also catches NaN
			if (v < -1.f) v = -1.f;
			unsigned char enc[4];
			if (fmt == 0) { int16_t x = (int16_t)lrintf(v * 32767.f); memcpy(enc, &x, 2); }
			else if (fmt == 1) { int32_t x = (int32_t)lrintf(v * 8388607.f); enc[0] = x & 0xff; enc[1] = (x >> 8) & 0xff; enc[2] = (x >> 16) & 0xff; }
			else if (fmt == 2) { int32_t x = (int32_t)lrint((double)v * 2147483647.0); memcpy(enc, &x, 4); }
			else memcpy(enc, &v, 4);
			for (int k = 0; k < chans; k++) { memcpy(p, enc, (size_t)bps); p += bps; }
		}
		std::string frame;
		ws::encode(frame, ws::OP_BINARY, body.data(), body.size(), true);
		enqueue(std::move(frame), true);
		chronos_answered++;
		flush();
	}

	void subscribe()
	{
		if (subscribed) return;
		subscribed = true;
		gen = c.host.tx.radio_ready();
		char b[64];
		snprintf(b, sizeof b, "audio_start:%d;", c.receiver);
		std::string start = b;
		send_text(start);
		// Line-out is the receiver copy every client gets; with it a SunSDR
		// starts audio without a transmit.
		snprintf(b, sizeof b, "line_out_start:%d;", c.receiver);
		send_text(b);
		send_text("audio_samplerate:48000;audio_stream_sample_type:float32;"
		          "audio_stream_channels:2;audio_stream_samples:2048;");
		send_text(start);
		if (c.iq_mode) {
			// One command a message (ExpertSDR3 stops reading a message at a
			// command it does not know). The audio stream stays on: transmit
			// audio goes back through it.
			// Asked for, not relied on: some servers send at the radio's own
			// rate whatever is asked (SimpleHPSDR); on_iq takes what comes.
			send_text("iq_samplerate:48000;");
			snprintf(b, sizeof b, "iq_start:%d;", c.receiver);
			send_text(b);
			snprintf(b, sizeof b, "dds:%d;", c.receiver);   // where the window is, if the server has not said
			send_text(b);
		}
		send_text("tx_filter_band_ex;");   // the transmit filter, if the server tells it
		update_identity();
	}

	// The server as its I/Q swap is remembered: host:port/device.
	void update_identity()
	{
		std::string dev;
		for (char ch : device) if (ch != ';' && (unsigned char)ch >= 32) dev += ch;
		char b[320];
		snprintf(b, sizeof b, "%s:%d/%s", c.server.c_str(), c.port, dev.c_str());
		bool changed;
		{
			std::lock_guard<std::mutex> l(c.id_m);
			changed = c.ident != b;
			c.ident = b;
		}
		if (changed && c.iq_mode) {
			const bool on = c.host.iq_swap_for(b);
			c.swap = on;
			c.host.audio_swap(on);
		}
	}

	// A block of the receiver's IQ stream: float32, I and Q interleaved
	// (length counts both), swapped if this server is set so, taken down to
	// 16 kHz and handed to the host.
	void on_iq(const std::string &data, uint32_t rate, uint32_t fmt, uint32_t length)
	{
		if (fmt != 3) return;   // TCI: the IQ stream is always float32
		if (!dec.set_rate((int)rate)) {
			if (!iq_rate_warned) fprintf(stderr, "simpledigi-engine: TCI IQ at %u Hz: not a rate this engine takes (a multiple of 16 kHz from 48 to 1536 kHz)\n", rate);
			iq_rate_warned = true;
			return;
		}
		place_window((int)rate);
		const size_t avail = (data.size() - 64) / 4;
		size_t floats = length > 0 && length <= avail ? length : avail;
		if (length > 0 && (size_t)length * 2 == avail) floats = avail;   // a server that counts complex samples
		const size_t n = floats / 2;
		if (n == 0) return;
		iq_in.resize(2 * n);
		memcpy(iq_in.data(), data.data() + 64, 2 * n * sizeof(float));
		if (c.swap) for (size_t i = 0; i < n; i++) std::swap(iq_in[2 * i], iq_in[2 * i + 1]);
		for (float &v : iq_in) if (!std::isfinite(v)) v = 0.f;   // no NaN or infinity into the filters
		const double nb_db = c.host.iq_blanker();
		if (std::isnan(nb_db)) {
			if (nb.rate()) nb.set_rate(0);   // off: turned on again, it starts afresh
		} else {
			if (nb.rate() != (int)rate) nb.set_rate((int)rate);
			if (nb.get_level() != nb_db) nb.set_level(nb_db);
			nb.process(iq_in.data(), n);
		}
		iq_out.clear();
		dec.process(iq_in.data(), n, iq_out);
		if (!audio_running) {
			audio_running = true;
			char detail[300];
			snprintf(detail, sizeof detail, "%s:%d", c.server.c_str(), c.port);
			c.host.audio_status("tci", "running", detail, (int)rate);
		}
		if (!iq_out.empty())
			c.host.push_iq(source, iq_out.data(), iq_out.size() / 2, now_ms() - 1000.0 * n / rate);
	}

	// Where the window sits in the stream: where the user put it, while the
	// stream reaches that far, otherwise the stream's centre (a request that
	// the stream no longer reaches, after the radio was retuned, is dropped).
	void place_window(int rate)
	{
		if (dds == 0) return;
		const long long lim = (long long)floor(iq::IqDecimator::max_shift(rate));
		const long long lo = (long long)dds - lim, hi = (long long)dds + lim;
		bool moved = c.window_min.exchange(lo) != lo;
		moved = c.window_max.exchange(hi) != hi || moved;
		unsigned long long want = c.window_want.load(), w = dds;
		if (want != 0) {
			if ((long long)want >= lo && (long long)want <= hi) w = want;
			else c.window_want.compare_exchange_strong(want, 0);
		}
		const double shift = (double)w - (double)dds;
		if (shift != dec.shift()) dec.set_shift(shift);
		if (w != window || moved) { window = w; push_rig(true); }
	}

	// The receive filter, once, when the radio is opened: 0 to N Hz in the
	// sideband's sense. Only while nothing is keyed or starting.
	void ask_filter()
	{
		const int want = c.filter_want.load();
		if (filter_sent || !subscribed || want < 0) return;
		if (keyed || c.host.tx.state != TxControl::RX) return;
		filter_sent = true;
		if (want == 0) return;
		char b[80];
		if (is_lsb(modulation)) snprintf(b, sizeof b, "rx_filter_band:%d,%d,0;", c.receiver, -want);
		else snprintf(b, sizeof b, "rx_filter_band:%d,0,%d;", c.receiver, want);
		send_text(b);
	}

	// The transmit filter follows the receive filter, while SimpleDigi
	// manages the filter (engine.tciFilterHz > 0) and once the radio has
	// answered the receive filter request: at open, and whenever the receive
	// filter changes on the radio after that, so that what the operator sees
	// is what can be sent. Asked once per receive filter; never while a
	// transmission is starting or keyed.
	void track_tx_filter()
	{
		if (!filter_heard || c.filter_want.load() <= 0) return;
		if (filt_lo == 0 && filt_hi == 0) return;
		if (tx_known && tx_lo == filt_lo && tx_hi == filt_hi) return;
		if (tx_asked && tx_ask_lo == filt_lo && tx_ask_hi == filt_hi) return;
		if (keyed || c.host.tx.state != TxControl::RX) return;
		char b[80];
		snprintf(b, sizeof b, "tx_filter_band_ex:%d,%d;", filt_lo, filt_hi);
		if (!send_text(b)) return;
		tx_asked = true;
		tx_answered = false;
		tx_ask_lo = filt_lo;
		tx_ask_hi = filt_hi;
	}

	void push_rig(bool connected)
	{
		Json j = Json::object();
		j["connected"] = connected;
		j["protocol"] = protocol;
		j["device"] = device;
		j["frequencyHz"] = freq;
		j["modulation"] = modulation;
		j["sideband"] = is_lsb(modulation) ? "lsb" : "usb";
		j["filterLoHz"] = filt_lo;
		j["filterHiHz"] = filt_hi;
		j["transmitting"] = connected && trx;
		if (tx_known) { j["txFilterLoHz"] = tx_lo; j["txFilterHiHz"] = tx_hi; }
		if (connected && !rig_warning.empty()) j["rigWarning"] = rig_warning;
		// The filter SimpleDigi asked for and the radio did not take: the
		// audio (and the waterfall of an audio source) is cut by it, and a
		// transmission's tone must fit inside it.
		const int want = c.filter_want.load();
		const int width = abs(filt_hi - filt_lo);
		if (connected && filter_heard && want > 0 && (filt_lo != 0 || filt_hi != 0) && width < want - 50) {
			char w[400];
			snprintf(w, sizeof w, c.iq_mode
				? "The radio kept its receive filter at %d to %d Hz (SimpleDigi asked for %d Hz): set it on the radio, or a transmission can only be placed where its tone fits inside it."
				: "The radio kept its receive filter at %d to %d Hz (SimpleDigi asked for %d Hz): set it on the radio, or be aware that the waterfall shows only what passes it.",
				filt_lo, filt_hi, want);
			j["filterWarning"] = std::string(w);
		} else if (connected && tx_asked && tx_answered && (tx_lo != tx_ask_lo || tx_hi != tx_ask_hi)) {
			char w[400];
			snprintf(w, sizeof w, "The radio kept its transmit filter at %d to %d Hz (SimpleDigi asked for %d to %d Hz, the receive filter): set it on the radio, or a transmission can only be placed where it fits inside it.",
				tx_lo, tx_hi, tx_ask_lo, tx_ask_hi);
			j["filterWarning"] = std::string(w);
		}
		c.events.push(Event::state("rig", j));
		unsigned long long f = connected ? freq : 0;   // no radio: the dial frequency is not known
		bool usb = !is_lsb(modulation);
		Host *h = &c.host;
		Host::RigInfo ri;
		ri.vfo_hz = f;
		ri.usb = usb;
		ri.filter_lo = filt_lo; ri.filter_hi = filt_hi;
		if (tx_known) { ri.tx_filter_lo = tx_lo; ri.tx_filter_hi = tx_hi; }
		ri.if_lo = if_lo; ri.if_hi = if_hi;
		ri.dds_hz = connected ? dds : 0;
		h->post([h, ri] { h->set_rig(ri); });
		if (c.iq_mode) {
			const double centre = connected ? (double)(window ? window : dds) : 0;
			c.host.audio_center(centre, connected ? (double)c.window_min.load() : 0, connected ? (double)c.window_max.load() : 0);
		}
		dirty = false;
	}

	void on_text(const std::string &msg)
	{
		std::stringstream all(msg);
		std::string one;
		while (std::getline(all, one, ';')) {
			one = trim(one);
			if (one.empty()) continue;
			size_t colon = one.find(':');
			std::string name = lower(one.substr(0, colon));
			std::vector<std::string> av;
			if (colon != std::string::npos) {
				std::stringstream as(one.substr(colon + 1));
				std::string item;
				while (std::getline(as, item, ',')) av.push_back(trim(item));
			}
			int rx = c.receiver;
			if (name == "ready") {
				subscribe();
			} else if (name == "protocol" && !av.empty()) {
				protocol = one.substr(colon + 1); dirty = true;
			} else if (name == "device" && !av.empty()) {
				device = av[0]; dirty = true;
				if (subscribed) update_identity();
			} else if (name == "dds" && av.size() >= 2) {
				if (atoi(av[0].c_str()) != rx) continue;
				unsigned long long hz = parse_hz(av[1]);
				if (hz != 0 && hz != dds) { dds = hz; dirty = true; }
			} else if (name == "tx_filter_band_ex" && av.size() >= 2) {
				int lo = atoi(av[0].c_str()), hi = atoi(av[1].c_str());
				if (!tx_known || lo != tx_lo || hi != tx_hi) { tx_lo = lo; tx_hi = hi; tx_known = true; dirty = true; }
				if (tx_asked && !tx_answered) { tx_answered = true; dirty = true; }
			} else if (name == "if_limits" && av.size() >= 2) {
				int lo = atoi(av[0].c_str()), hi = atoi(av[1].c_str());
				if (lo < hi && (lo != if_lo || hi != if_hi)) { if_lo = lo; if_hi = hi; dirty = true; }
			} else if (name == "vfo" && av.size() >= 2) {
				if (atoi(av[0].c_str()) != rx) continue;
				int channel = av.size() >= 3 ? atoi(av[1].c_str()) : 0;
				unsigned long long hz = parse_hz(av.size() >= 3 ? av[2] : av[1]);
				if (channel != 0 || hz == 0) continue;
				if (hz == follow_hz) follow_hz = 0;
				if (hz != freq) { freq = hz; dirty = true; rig_warning.clear(); }
				c.host.tx.vfo_reported(hz);   // confirms the VFO a starting transmission waits for
			} else if ((name == "modulation" || name == "mode") && av.size() >= 2) {
				if (atoi(av[0].c_str()) != rx) continue;
				if (!follow_mod.empty() && lower(av[1]) == lower(follow_mod)) follow_mod.clear();
				if (lower(av[1]) != lower(modulation)) { modulation = av[1]; dirty = true; rig_warning.clear(); }
			} else if (name == "rx_filter_band" && av.size() >= 3) {
				if (atoi(av[0].c_str()) != rx) continue;
				int lo = atoi(av[1].c_str()), hi = atoi(av[2].c_str());
				if (lo != filt_lo || hi != filt_hi) { filt_lo = lo; filt_hi = hi; dirty = true; }
				if (filter_sent && !filter_heard) { filter_heard = true; dirty = true; }
			} else if (name == "trx" && av.size() >= 2) {
				if (atoi(av[0].c_str()) != rx) continue;
				std::string b = lower(av[1]);
				bool on = b == "true" || b == "1";
				if (on != trx) { trx = on; dirty = true; }
				// The radio's word on our keying. A "false" while our key is
				// still on its way is an older report, and is not taken for one.
				TxControl &t = c.host.tx;
				const int p = t.ptt;
				if (on && p == TxControl::PTT_KEY_SENT) { confirmed_on = true; t.set_ptt(TxControl::PTT_ON); }
				else if (!on && (p == TxControl::PTT_ON || p == TxControl::PTT_UNKEY_SENT || p == TxControl::PTT_LOST)) {
					confirmed_on = false;
					t.set_ptt(TxControl::PTT_OFF);
				} else if (on && p == TxControl::PTT_LOST && !keyed && !unkey_waiting) {
					// The link went while it may have been keyed, and it still
					// transmits: most likely for us. Unkeyed; its "false" then
					// makes PTT off.
					fprintf(stderr, "simpledigi-engine: the radio still transmits after the link to it was lost: unkeyed\n");
					unkey();
				}
			} else if (name == "audio_stream_channels" && !av.empty()) {
				int ch = atoi(av.back().c_str());
				if (ch == 1 || ch == 2) channels = ch;
			}
		}
		ask_filter();
		track_tx_filter();
		if (dirty) push_rig(true);
	}

	void on_binary(const std::string &data)
	{
		if (data.size() < 64) return;
		uint32_t hdr[16];
		memcpy(hdr, data.data(), 64);   // little-endian on the wire and on every system this builds for
		uint32_t rate = hdr[1], fmt = hdr[2], length = hdr[5], type = hdr[6], ch = hdr[7];
		if (type == TCI_TX_CHRONO) {
			on_chrono(rate, length, ch);
			return;
		}
		if (type == TCI_IQ) {
			if (c.iq_mode && hdr[0] == (uint32_t)c.receiver) on_iq(data, rate, fmt, length);
			return;
		}
		if (type == TCI_RX_AUDIO) {
			last_rx_audio = time(0);
			// Line-out is always float32: only the receiver stream says what format the server wants back.
			if (fmt <= 3) rx_fmt = (int)fmt;
			if (rate >= 8000 && rate <= 384000 && c.host.tx.state == TxControl::RX) c.host.tx.radio_rate = (int)rate;
			if (c.iq_mode) return;   // the decoder hears the IQ window, not this
		} else if (type == TCI_LINEOUT) {
			if (c.iq_mode) return;
			// use line-out only while no receiver audio is arriving
			time_t now = time(0);
			if (last_rx_audio != 0 && now - last_rx_audio < 2) { dbg().line("lineout-skipped", rate, 0, length, ch, (long long)fmt); return; }
		} else {
			return;
		}
		if (rate < 8000 || rate > 384000 || fmt > 3) return;
		int bps = fmt == 0 ? 2 : fmt == 1 ? 3 : 4;
		size_t avail = (data.size() - 64) / (size_t)bps;
		int chans = (ch == 1 || ch == 2) ? (int)ch : channels;
		size_t frames;
		if (length > 0 && (size_t)length * chans == avail) frames = length;          // old ExpertSDR3: length in frames
		else if (length > 0 && length <= avail) frames = length / (size_t)chans;     // the spec: length in samples
		else frames = avail / (size_t)chans;
		if (frames < 1) return;

		std::vector<float> mono(frames);
		const unsigned char *p = (const unsigned char *)data.data() + 64;
		for (size_t i = 0; i < frames; i++) {
			float acc = 0.f;
			for (int k = 0; k < chans; k++) {
				float v;
				if (fmt == 0) { int16_t x; memcpy(&x, p, 2); v = x / 32768.f; }
				else if (fmt == 1) {
					int32_t x = p[0] | (p[1] << 8) | (p[2] << 16);
					if (x & 0x800000) x |= ~0xffffff;
					v = x / 8388608.f;
				}
				else if (fmt == 2) { int32_t x; memcpy(&x, p, 4); v = x / 2147483648.f; }
				else { memcpy(&v, p, 4); if (!std::isfinite(v)) v = 0.f; }   // no NaN or infinity into the sum
				p += bps;
				acc += v;
			}
			mono[i] = acc / chans;
		}
		if (!audio_running) {
			audio_running = true;
			char detail[300];
			snprintf(detail, sizeof detail, "%s:%d", c.server.c_str(), c.port);
			c.host.audio_status("tci", "running", detail, (int)rate);
		}
		if (dbg().rx) {
			fwrite(mono.data(), sizeof(float), mono.size(), dbg().rx);
			fflush(dbg().rx);
			dbg().line(type == TCI_RX_AUDIO ? "rx" : "lineout", rate, frames, length, ch, (long long)fmt);
		}
		// time of the block's first sample: now, less its own length
		c.host.push_audio(source, mono.data(), mono.size(), (int)rate, false, now_ms() - 1000.0 * mono.size() / rate);
	}
};

TciClient::TciClient(Host &h, EventQueue &q) : host(h), events(q) {}
TciClient::~TciClient() { close(); }

void TciClient::open(const std::string &h, int p, int rx, bool iq)
{
	close();
	server = h; port = p; receiver = rx < 0 ? 0 : rx;
	iq_mode = iq;
	swap = false;
	window_want = 0;
	window_min = 0;
	window_max = 0;
	{ std::lock_guard<std::mutex> l(id_m); ident.clear(); }
	quit = false;
	thread = std::thread([this] { run(); });
}

void TciClient::close()
{
	if (!thread.joinable()) return;
	quit = true;
	thread.join();
	std::lock_guard<std::mutex> l(req_m);
	requests.clear();
}

bool TciClient::set_rig(unsigned long long hz, const std::string &modulation)
{
	if (!host.tx.radio_up) return false;
	char b[96];
	std::string cmds;
	if (hz > 0) { snprintf(b, sizeof b, "vfo:%d,0,%llu;", receiver, hz); cmds += b; }
	if (!modulation.empty()) {
		for (char ch : modulation) if (!isalnum((unsigned char)ch) && ch != '-' && ch != '_') return false;   // nothing that could end the command
		if (modulation.size() > 16) return false;
		snprintf(b, sizeof b, "modulation:%d,%s;", receiver, modulation.c_str());
		cmds += b;
	}
	if (cmds.empty()) return false;
	std::lock_guard<std::mutex> l(req_m);
	if (requests.size() >= 16) return false;
	requests.push_back(Request{ cmds, host.tx.radio_gen.load(), hz, modulation });
	return true;
}

bool TciClient::set_center(unsigned long long hz, std::string &code, std::string &message)
{
	if (!iq_mode) { code = "bad_request"; message = "centerRfHz moves an IQ source's window: open one first (audio.open kind iq)"; return false; }
	const long long lo = window_min.load(), hi = window_max.load();
	if (!host.tx.radio_up || lo == 0) { code = "no_radio"; message = "the radio's IQ stream has not started yet"; return false; }
	if ((long long)hz < lo || (long long)hz > hi) {
		char b[300];
		snprintf(b, sizeof b, "the window's centre must be from %lld to %lld Hz, where the radio's IQ stream reaches; tune the radio to go further", lo, hi);
		code = "out_of_range"; message = b;
		return false;
	}
	window_want = hz;
	return true;
}

std::string TciClient::identity()
{
	std::lock_guard<std::mutex> l(id_m);
	return ident;
}

void TciClient::run()
{
	char detail[300];
	snprintf(detail, sizeof detail, "%s:%d", server.c_str(), port);
	while (!quit) {
		Session ss(*this);
		ss.source = host.audio_begin();
		host.audio_status("tci", "connecting", detail, 0);
		std::string err;
		ss.s = net::connect_tcp(server, port, 3000, err);
		// A send buffer of fixed size (about four blocks of transmit audio): left
		// to itself the kernel grows it to megabytes, and a radio that has
		// stopped reading would go unnoticed for many seconds of audio.
		if (ss.s != SOCK_NONE) net::set_sndbuf(ss.s, 65536);
		bool up = false;
		std::string buf;
		if (ss.s != SOCK_NONE) {
			std::string key, req = ws::client_request(server, port, key);
			net::send_all(ss.s, req.data(), req.size(), 2000);
			auto until = std::chrono::steady_clock::now() + std::chrono::seconds(5);
			char tmp[8192];
			while (!quit && buf.find("\r\n\r\n") == std::string::npos && std::chrono::steady_clock::now() < until) {
				if (!net::wait_readable(ss.s, 200)) continue;
				int r = net::recv_some(ss.s, tmp, sizeof tmp);
				if (r == -2) continue;
				if (r <= 0) break;
				buf.append(tmp, (size_t)r);
			}
			size_t end = buf.find("\r\n\r\n");
			if (end != std::string::npos && ws::client_check(buf.substr(0, end + 2), key)) {
				buf.erase(0, end + 4);
				up = true;
			} else err = "the server did not accept the WebSocket";
		}
		if (up) {
			// ready for tci_emergency_unkey(): the socket and the frame it would send
			{
				char b[64];
				snprintf(b, sizeof b, "trx:%d,false;", receiver);
				std::string f;
				ws::encode(f, ws::OP_TEXT, b, strlen(b), true);
				em_len = 0;
				if (f.size() <= sizeof em_frame) { memcpy(em_frame, f.data(), f.size()); em_len = (int)f.size(); }
				em_pending = 0;
				em_sock = (long long)ss.s;
			}
			ws::Parser parser(false);
			auto connected_at = std::chrono::steady_clock::now();
			char tmp[65536];
			bool alive = true, reset = false;
			while (!quit && alive) {
				int op;
				std::string payload;
				int r;
				while ((r = parser.next(buf, op, payload)) == 1) {
					// Between any two messages: a burst of them must not hold up an unkey.
					ss.service();
					if (ss.broken) { alive = false; break; }
					if (op == ws::OP_TEXT) ss.on_text(payload);
					else if (op == ws::OP_BINARY) ss.on_binary(payload);
					else if (op == ws::OP_PING) {
						std::string pong;
						ws::encode(pong, ws::OP_PONG, payload.data(), payload.size(), true);
						ss.enqueue_pong(std::move(pong));
					} else if (op == ws::OP_CLOSE) { alive = false; break; }
				}
				if (r < 0) alive = false;
				if (!alive) break;
				if (!ss.subscribed && std::chrono::steady_clock::now() - connected_at > std::chrono::seconds(2))
					ss.subscribe();   // a server that never says "ready"
				ss.ask_filter();  // once, when the wanted width is known (it comes from the host thread)
				ss.track_tx_filter();
				ss.service();     // key or unkey, the watchdogs, requests from other threads; writes what the socket takes
				if (ss.broken) { alive = false; break; }
				if (ss.unkey_waiting && std::chrono::steady_clock::now() > ss.unkey_due) {
					// The radio is not reading: the unkey command cannot reach it.
					// Reset the connection; a TCI server stops transmitting for a
					// client that is gone.
					fprintf(stderr, "simpledigi-engine: PTT watchdog: the radio did not take the unkey command in %d ms: connection reset\n", (int)UNKEY_MS);
					reset = true;
					break;
				}
				if (ss.confirmed_on && host.tx.ptt == TxControl::PTT_UNKEY_SENT &&
				    std::chrono::steady_clock::now() - ss.unkey_sent_at > std::chrono::milliseconds(UNKEY_CONFIRM_MS)) {
					// It told us it was transmitting, it has been sent the unkey
					// command, and it does not say it stopped. The one thing left
					// that a TCI server acts on: the client going away.
					fprintf(stderr, "simpledigi-engine: PTT watchdog: the radio did not confirm the unkey in %d ms: connection reset\n", (int)UNKEY_CONFIRM_MS);
					reset = true;
					break;
				}
				bool readable = false, writable = false;
				net::wait_io(ss.s, !ss.out.empty(), TURN_MS, readable, writable);   // TURN_MS: how long an unkey may wait for this thread
				if (!readable) continue;
				int n = net::recv_some(ss.s, tmp, sizeof tmp);
				if (n == -2) continue;
				if (n <= 0) { alive = false; break; }
				buf.append(tmp, (size_t)n);
			}
			// However the loop ended: this connection keys nothing any more.
			if (!reset && !ss.broken) {
				if (ss.keyed) ss.unkey();
				if (quit) {
					char b[64];
					if (iq_mode) {
						snprintf(b, sizeof b, "iq_stop:%d;", receiver);
						ss.send_text(b);
					}
					snprintf(b, sizeof b, "audio_stop:%d;", receiver);
					ss.send_text(b);
					snprintf(b, sizeof b, "line_out_stop:%d;", receiver);
					ss.send_text(b);
				}
				ss.drain(ss.unkey_waiting ? UNKEY_MS : 500);
				reset = ss.unkey_waiting;   // still not taken: the reset is what is left
			}
			if (reset) {
				em_sock = -1;
				net::reset(ss.s);
				ss.s = SOCK_NONE;
			}
			err = "connection lost";
		}
		em_keyed = false;
		em_sock = -1;
		// A transmission cannot go on without the radio. (If the link broke, the
		// server stops transmitting for a client that is gone.)
		host.tx.radio_lost();
		if (host.tx.ptt != TxControl::PTT_OFF) host.tx.set_ptt(TxControl::PTT_LOST);   // it never said it stopped: not known
		{ std::lock_guard<std::mutex> l(req_m); requests.clear(); }   // nothing asked of this connection goes to the next
		net::close(ss.s);
		ss.push_rig(false);
		if (quit) break;
		host.audio_status("tci", "error", std::string(detail) + ": " + err + "; retrying", 0);
		for (int i = 0; i < 30 && !quit; i++) std::this_thread::sleep_for(std::chrono::milliseconds(100));
	}
}
