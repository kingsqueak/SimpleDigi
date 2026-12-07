// tx.h -- transmit state shared by the three threads that take part in a
// transmission (docs/INTERFACE.md section 4):
//
//   network thread  checks the lock and the holder, accepts a start (state STARTING)
//   modem thread    runs the modem; its audio goes into the ring here
//   TCI thread      keys the radio and answers its requests for audio from the ring
//
// Everything in here is bounded, and the flags that stop a transmission
// (locked, abort) are atomics any thread may set and every thread looks at
// for itself: no thread waits for another before it stops.
#ifndef SIMPLEDIGI_TX_H
#define SIMPLEDIGI_TX_H
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <vector>
#include "events.h"
#include "json.h"

// Unkeys the radio from a signal handler or just before the process stops:
// writes a ready-made "trx off" frame to the TCI socket and shuts the socket
// down. Only calls that are safe in a signal handler. Does nothing unless
// this engine keyed the radio. (tci.cxx)
void tci_emergency_unkey();

class TxControl {
public:
	// STARTING: tx.start or tx.tune was accepted and is on its way to the modem
	// thread. Nothing is keyed in it, and everything that must not happen
	// during a transmission is refused from then on (rig.set, a second start).
	enum State { RX = 0, STARTING = 1, TX = 2, TUNE = 3 };
	enum Stop { STOP_NONE = 0, STOP_NOW = 1, STOP_AFTER_QUEUE = 2 };   // "now": at the modem's next character

	// Hard limits. No command or setting lifts them.
	enum {
		MAX_TEXT = 16000,          // bytes of text waiting to be sent
		MAX_PICTURE_SIDE = 4095,   // a picture's width or height (tx.picture)
		MAX_PICTURE_PIXELS = 4000000,   // pixels in one picture: 12 MB of RGB, which fits a WebSocket message in base64
		MAX_SECONDS = 1800,        // one transmission, whatever engine.txMaxSeconds says
		MAX_TUNE_SECONDS = 120,    // one tune, whatever engine.txTuneMaxSeconds says
		HOLD_MS = 250,             // the writer waits while the ring holds more than this
		RING_MAX_MS = 2000,        // the ring never holds more than this
		STALL_MS = 3000,           // radio keyed but taking no audio for this long: abort
		WATCHDOG_GRACE_S = 5,      // past the limit by this much, the TCI thread unkeys by itself
		START_EXPIRY_MS = 5000     // a start the modem thread has not begun after this long is cancelled
	};

	explicit TxControl(EventQueue &q) : events(q) {}

	// ---- flags: any thread reads them ------------------------------------
	std::atomic<bool> locked{true};        // true at start, never stored
	std::atomic<int>  holder{0};           // clientId that unlocked; 0 = nobody
	std::atomic<int>  state{RX};
	std::atomic<bool> abort{false};        // stop now; cleared when the next transmission starts
	std::atomic<int>  stop{STOP_NONE};     // end cleanly
	std::atomic<bool> stop_when_empty{true};
	// This transmission only (tx.start modeId, cwId: fldigi's <ID> and <CWID>):
	// the mode's name on the waterfall before it, the call in Morse after it.
	std::atomic<bool> once_mode_id{false};
	std::atomic<bool> once_cw_id{false};
	std::atomic<bool> producing{false};    // the modem is still making audio (the TCI thread may wait a moment for it)
	std::atomic<unsigned long long> holes{0};   // samples sent as zeros because the modem was behind (a diagnostic)
	std::atomic<bool> idle{false};         // ... but has nothing to send just now (CW waiting for text): do not wait for it
	// Audio is waiting (an eighth of a second, or all there is): the radio may
	// be keyed. Keying first and filling afterwards leaves a hole in the first
	// block the radio asks for, which a short multi-carrier PSK transmission
	// does not survive.
	std::atomic<bool> ready{false};
	std::atomic<bool> radio_up{false};     // a TCI server is connected and ready (set by the TCI thread)
	std::atomic<int>  radio_rate{48000};   // rate the radio's audio streams run at (TCI thread)
	std::atomic<int>  tx_rate{48000};      // rate this transmission's audio was made for (modem thread)
	std::atomic<int>  limit_s{300};        // this transmission's time limit (modem thread)
	std::atomic<double> level_db{-6.0};
	// Every accepted tx.start or tx.tune gets a new number. The work posted to
	// the modem thread carries it; begin() carries it out only if it is still
	// the transmission in STARTING, so a start that was cancelled (or that
	// waited through a source change or a reconnect) can never key anything.
	std::atomic<unsigned> tx_id{0};        // the transmission that is starting or running, else the last one; 0: none yet
	// Counts radio sessions: it goes up when a TCI connection becomes ready
	// and when one is lost. A transmission belongs to the session it was asked
	// for on (tx_radio_gen); the TCI thread keys only for its own session.
	std::atomic<unsigned> radio_gen{0};
	std::atomic<unsigned> tx_radio_gen{0};
	// What is known of the radio's PTT, as far as this engine's own keying
	// goes (the TCI thread sets it): the state above says what the engine is
	// doing, this says how far the radio has followed.
	//   off         not keyed by us; the radio said so, or we never keyed it
	//   key_sent    the key command is on its way; the radio has not confirmed
	//   on          the radio says it transmits
	//   unkey_sent  the unkey command is with the kernel; the radio has not confirmed
	//   lost        the connection went while it was not "off": not known
	enum Ptt { PTT_OFF, PTT_KEY_SENT, PTT_ON, PTT_UNKEY_SENT, PTT_LOST };
	std::atomic<int> ptt{PTT_OFF};
	std::atomic<bool> ending{false};       // the modem has been given the end of the text: what follows is its tail
	// Transmitting on the frequency we receive on, with an IQ source
	// (docs/INTERFACE.md section 4): the modem thread works out the VFO that
	// puts the decoder's RF frequency at a clean audio offset and asks for it
	// here while the start is STARTING; the TCI thread sends it (never to a
	// keyed radio) and marks it confirmed when the radio reports that VFO.
	// Only then does the modem thread begin the transmission, and the TCI
	// thread keys only for a confirmed VFO. 0: no move asked for.
	std::atomic<unsigned long long> vfo_want{0};
	std::atomic<unsigned> vfo_ok_id{0};    // the transmission whose VFO the radio has confirmed
	std::atomic<unsigned> vfo_sent_id{0};  // the transmission the VFO command has been sent for
	std::atomic<double> rf_hz{0};          // the RF frequency of the transmission starting, running or last; 0: not known

	// TX or TUNE: the only states in which the radio may be keyed.
	bool keyable() const { int s = state; return s == TX || s == TUNE; }

	// ---- lock and state: any thread; each announces itself with a "tx" event
	// False when another client holds transmit.
	bool unlock(int client)
	{
		std::lock_guard<std::mutex> l(m);
		if (!locked && holder != 0 && holder != client) return false;
		locked = false;
		holder = client;
		publish();
		return true;
	}
	// Closes the lock; a transmission in progress is aborted for this reason.
	void lock(const char *why)
	{
		std::lock_guard<std::mutex> l(m);
		locked = true;
		holder = 0;
		abort_locked(why);
		publish();
	}
	// Stops a transmission now and empties the text queue. Never refused.
	void abort_with(const char *why)
	{
		std::lock_guard<std::mutex> l(m);
		abort_locked(why);
		publish();
	}
	// TCI thread: a connection to the radio is ready for use. Returns the
	// number of this radio session.
	unsigned radio_ready()
	{
		std::lock_guard<std::mutex> l(m);
		radio_up = true;
		return ++radio_gen;
	}
	// TCI thread: the connection to the radio is gone. Under the same mutex as
	// request_start() and begin(), so a transmission cannot be asked for or
	// begin between the two halves of this and then be keyed by the next
	// connection.
	void radio_lost()
	{
		std::lock_guard<std::mutex> l(m);
		radio_up = false;
		++radio_gen;
		if (state != RX) { abort_locked("radio"); publish(); }
	}
	// Network thread: the audio source is being closed or changed. A
	// transmission, or a start still on its way, does not outlive it.
	void source_changed()
	{
		std::lock_guard<std::mutex> l(m);
		if (state != RX) { abort_locked("radio"); publish(); }
	}
	// Network thread: tx.start or tx.tune arrived. Everything is checked and
	// the state is set to STARTING here, at once and under the mutex, before
	// any work is handed to the modem thread. False (with a word for the
	// client) when it may not start.
	bool request_start(State kind, int client, bool when_empty, unsigned &id, std::string &why_not, bool mode_id = false, bool cw_id = false)
	{
		std::lock_guard<std::mutex> l(m);
		if (locked) { why_not = "tx_locked"; return false; }
		if (holder != client) { why_not = "not_holder"; return false; }
		// busy: the text queued belongs to the transmission starting or
		// running, and stays. Any other refusal of the holder's start, and
		// every cancelled start, empties the queue (cancel_start_locked):
		// what was queued for a transmission that did not happen is never
		// sent at the head of a later one. (tx_locked: the lock emptied it.)
		if (state != RX) { why_not = "busy"; return false; }
		if (!radio_up) { why_not = "no_radio"; text.clear(); picture = Picture(); publish(); return false; }
		id = ++next_id;
		tx_id = id;
		want = kind;
		tx_radio_gen = radio_gen.load();
		asked = std::chrono::steady_clock::now();
		reason.clear();
		abort = false;
		stop = STOP_NONE;
		ready = false;
		idle = false;
		producing = false;
		stop_when_empty = when_empty;
		once_mode_id = mode_id && kind == TX;
		once_cw_id = cw_id && kind == TX;
		ending = false;
		vfo_want = 0;
		vfo_ok_id = 0;
		vfo_sent_id = 0;
		rf_hz = 0;
		state = STARTING;
		publish();
		return true;
	}
	// Modem thread: the transmission with this number begins. False when it
	// was cancelled meanwhile (whoever cancelled it has said why in a "tx"
	// event), or may not begin after all: then this cancels it.
	bool begin(unsigned id, int limit_seconds, int rate, std::string &why_not)
	{
		std::lock_guard<std::mutex> l(m);
		if (state != STARTING || tx_id != id) { why_not = "cancelled"; return false; }
		// None of these can be so without the start having been cancelled
		// already; they are looked at again all the same, here, last.
		const char *bad = locked ? "locked" : !radio_up || radio_gen != tx_radio_gen ? "radio" :
			std::chrono::steady_clock::now() - asked > std::chrono::milliseconds(START_EXPIRY_MS) ? "timeout" : 0;
		if (bad) { cancel_start_locked(bad); publish(); why_not = "cancelled"; return false; }
		ring.clear();
		taken = 0;
		limit_s = limit_seconds;
		tx_rate = rate;
		producing = true;
		began = std::chrono::steady_clock::now();
		state = want;
		publish();
		return true;
	}
	// Modem thread: the RF frequency the transmission with this number goes
	// out on, for the "tx" event. False when it was cancelled meanwhile.
	bool set_rf(unsigned id, double hz)
	{
		std::lock_guard<std::mutex> l(m);
		if (state != STARTING || tx_id != id) return false;
		rf_hz = hz;
		publish();
		return true;
	}
	// Modem thread: the transmission with this number needs the radio's VFO
	// at hz first. False when it was cancelled meanwhile.
	bool want_vfo(unsigned id, unsigned long long hz, double rf)
	{
		std::lock_guard<std::mutex> l(m);
		if (state != STARTING || tx_id != id || hz == 0) return false;
		vfo_want = hz;
		vfo_ok_id = 0;
		vfo_sent_id = 0;
		rf_hz = rf;
		publish();
		return true;
	}
	// TCI thread: the VFO the start in progress waits for and has not got
	// confirmed, with its txId; 0 when there is none.
	unsigned long long vfo_pending(unsigned &id)
	{
		std::lock_guard<std::mutex> l(m);
		if (state != STARTING || vfo_want == 0 || vfo_ok_id == tx_id) return 0;
		id = tx_id;
		return vfo_want;
	}
	// TCI thread: the VFO command for this start has been handed to the queue.
	void vfo_sent(unsigned id)
	{
		std::lock_guard<std::mutex> l(m);
		if (state == STARTING && tx_id == id) vfo_sent_id = id;
	}
	// TCI thread: the radio reports its VFO at hz. Confirms the start that
	// waits for exactly that.
	void vfo_reported(unsigned long long hz)
	{
		std::lock_guard<std::mutex> l(m);
		if (state != STARTING || vfo_want == 0 || hz != vfo_want || vfo_ok_id == tx_id) return;
		vfo_ok_id = tx_id.load();
	}
	// Modem thread: has the radio confirmed the VFO of this start?
	bool vfo_confirmed(unsigned id)
	{
		std::lock_guard<std::mutex> l(m);
		return state == STARTING && tx_id == id && vfo_want != 0 && vfo_ok_id == id;
	}
	// TCI thread, before it keys: a transmission that asked for a VFO move
	// may be keyed only once the radio confirmed it, and only while the radio
	// still reports that VFO (reported_hz).
	bool placement_ok(unsigned id, unsigned long long reported_hz)
	{
		std::lock_guard<std::mutex> l(m);
		if (vfo_want == 0) return true;
		return tx_id == id && vfo_ok_id == id && reported_hz == vfo_want;
	}
	// Modem thread: the transmission with this number cannot begin (no modem,
	// a mode that sends only pictures).
	void fail_start(unsigned id, const char *why)
	{
		std::lock_guard<std::mutex> l(m);
		if (state != STARTING || tx_id != id) return;
		cancel_start_locked(why);
		publish();
	}
	// Network thread, every turn of its loop: a start the modem thread has not
	// begun in START_EXPIRY_MS (it is hung, or very busy) is cancelled, so
	// that it cannot begin at some later moment nobody expects.
	void expire_start()
	{
		if (state != STARTING) return;
		std::lock_guard<std::mutex> l(m);
		if (state != STARTING || std::chrono::steady_clock::now() - asked <= std::chrono::milliseconds(START_EXPIRY_MS)) return;
		// A start that waited for the radio to confirm its VFO says so.
		cancel_start_locked(vfo_want != 0 && vfo_ok_id != tx_id ? "vfo" : "timeout");
		publish();
	}
	// Modem thread: the transmission is over. why is used unless an abort already gave one.
	void end(const char *why)
	{
		std::lock_guard<std::mutex> l(m);
		if (state == RX) return;
		const bool was_tx = state == TX;
		if (reason.empty()) reason = why;
		last_reason = reason;
		state = RX;
		producing = false;
		ready = false;
		ending = false;
		stop = STOP_NONE;
		ring.clear();
		if (abort) { text.clear(); picture = Picture(); }
		// Text that came in the moment the modem was given the end (between
		// its last next_char() and set_ending()) is not kept for the next
		// transmission either. A tune's queue is the next transmission's.
		else if (was_tx) text.clear();
		publish();
		room.notify_all();
		filled.notify_all();
	}
	// Network thread: tx.stop, or tx.tune off. A transmission ends cleanly; a
	// start that has not begun yet is cancelled and will not begin. One step
	// under the mutex: between "is it transmitting?" and "then stop it" a
	// start could otherwise begin and be left running.
	void request_stop(bool after_queue)
	{
		std::lock_guard<std::mutex> l(m);
		if (state == STARTING) { cancel_start_locked("stopped"); publish(); }
		else if (state != RX) {
			stop = after_queue ? STOP_AFTER_QUEUE : STOP_NOW;
			if (!after_queue) { picture = Picture(); publish(); }   // "stopping" from here; a picture not begun is dropped with the text
		}
	}
	// What is starting or running: TX, TUNE, or RX for neither.
	State kind()
	{
		std::lock_guard<std::mutex> l(m);
		return state == STARTING ? want : (State)state.load();
	}
	void set_ptt(Ptt p)
	{
		std::lock_guard<std::mutex> l(m);
		if (ptt == p) return;
		ptt = p;
		publish();
	}
	// Modem thread: the end of the text has been handed to the modem.
	void set_ending()
	{
		std::lock_guard<std::mutex> l(m);
		if (ending || state == RX || state == STARTING) return;
		ending = true;
		publish();
	}
	void set_level(double db)
	{
		std::lock_guard<std::mutex> l(m);
		level_db = db;
		publish();
	}
	double seconds_keyed() const
	{
		return std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
	}

	// ---- text queue ------------------------------------------------------
	// False, and nothing added, when the queue would go over MAX_TEXT
	// (ending false), or when a transmission of text is ending (ending
	// true): its modem has had the end of the text or is told to stop, so
	// the text would be left over for the next one, unasked. During a tune
	// text waits for the transmission after it.
	bool add_text(const std::string &t, size_t &queued, bool &ending_now)
	{
		std::lock_guard<std::mutex> l(m);
		queued = text.size();
		ending_now = state == TX && (abort || stop == STOP_NOW || ending);
		if (ending_now) return false;
		if (t.size() > (size_t)MAX_TEXT || text.size() + t.size() > (size_t)MAX_TEXT) return false;
		text.insert(text.end(), t.begin(), t.end());
		queued = text.size();
		return true;
	}
	int next_char()   // -1: nothing waiting
	{
		std::lock_guard<std::mutex> l(m);
		if (text.empty()) return -1;
		int c = (unsigned char)text.front();
		text.pop_front();
		return c;
	}
	void clear_text() { std::lock_guard<std::mutex> l(m); text.clear(); }
	size_t queued_text() { std::lock_guard<std::mutex> l(m); return text.size(); }

	// ---- the picture waiting to be sent (tx.picture) ---------------------
	// One at a time; a new one takes the place of one still waiting. It goes
	// with the text: what empties the text queue (tx.abort, tx.lock, tx.stop
	// without afterQueue, the holder going away) drops it too.
	struct Picture {
		std::vector<unsigned char> rgb;   // width x height x 3, rows top to bottom
		int width = 0, height = 0;
		bool grey = false;                // send it in grey (where the mode has a choice)
	};
	void set_picture(Picture &&p)
	{
		std::lock_guard<std::mutex> l(m);
		picture = std::move(p);
		publish();
	}
	bool has_picture() { std::lock_guard<std::mutex> l(m); return picture.width > 0; }
	// The picture's size, without taking it; false when none is waiting.
	bool picture_size(int &w, int &h)
	{
		std::lock_guard<std::mutex> l(m);
		w = picture.width; h = picture.height;
		return picture.width > 0;
	}
	// Modem thread: takes the picture waiting, to hand it to the modem.
	bool take_picture(Picture &out)
	{
		std::lock_guard<std::mutex> l(m);
		if (picture.width <= 0) return false;
		out = std::move(picture);
		picture = Picture();
		publish();
		return true;
	}

	// ---- audio ring: modem thread writes, TCI thread reads ---------------
	// Waits while the ring holds more than HOLD_MS. Returns false when the
	// radio took nothing for STALL_MS (the caller aborts); true otherwise,
	// also when the samples were thrown away because of an abort.
	bool put_audio(const float *s, size_t n, int rate)
	{
		std::unique_lock<std::mutex> l(m);
		const size_t hold = (size_t)rate * HOLD_MS / 1000, max = (size_t)rate * RING_MAX_MS / 1000;
		unsigned long long seen = taken;
		auto since = std::chrono::steady_clock::now();
		while (ring.size() > hold && !abort && keyable()) {
			room.wait_for(l, std::chrono::milliseconds(50));
			auto now = std::chrono::steady_clock::now();
			if (taken != seen) { seen = taken; since = now; }
			else if (now - since > std::chrono::milliseconds(STALL_MS)) return false;
		}
		if (abort || !keyable()) return true;
		if (ring.size() + n > max) return true;   // cannot happen while the writer waits above; a limit all the same
		ring.insert(ring.end(), s, s + n);
		if (ring.size() >= hold / 2) ready = true;
		l.unlock();
		filled.notify_all();
		return true;
	}
	// Waits until the radio has taken everything and extra_samples more
	// (zeros it asked for after the end, so the last real audio has been
	// played). False on a stall or an abort.
	bool drain(unsigned long long extra_samples)
	{
		std::unique_lock<std::mutex> l(m);
		unsigned long long seen = taken, target = 0;
		bool empty_seen = false;
		auto since = std::chrono::steady_clock::now();
		for (;;) {
			if (abort) return false;
			if (ring.empty() && !empty_seen) { empty_seen = true; target = taken + extra_samples; }
			if (empty_seen && taken >= target) return true;
			room.wait_for(l, std::chrono::milliseconds(20));
			auto now = std::chrono::steady_clock::now();
			if (taken != seen) { seen = taken; since = now; }
			else if (now - since > std::chrono::milliseconds(STALL_MS)) return false;
		}
	}
	// TCI thread: n samples for the radio, zeros where the ring has none.
	// While the modem is producing (and not idling) and the ring is short,
	// waits up to wait_ms for it, so a block is not sent with a hole in it.
	// An abort ends the wait at once.
	void take_audio(float *out, size_t n, int wait_ms)
	{
		std::unique_lock<std::mutex> l(m);
		if (ring.size() < n && producing && !idle && !abort && wait_ms > 0)
			filled.wait_for(l, std::chrono::milliseconds(wait_ms), [&] { return ring.size() >= n || !producing || idle || abort; });
		size_t have = abort ? 0 : (ring.size() < n ? ring.size() : n);
		if (have < n && producing && !idle && !abort) holes += n - have;   // the modem fell behind: zeros in the middle of a transmission
		for (size_t i = 0; i < have; i++) { out[i] = ring.front(); ring.pop_front(); }
		for (size_t i = have; i < n; i++) out[i] = 0.f;
		taken += n;
		l.unlock();
		room.notify_all();
	}

	Json json()
	{
		std::lock_guard<std::mutex> l(m);
		return json_locked();
	}

private:
	void abort_locked(const char *why)
	{
		text.clear();
		picture = Picture();
		if (state == STARTING) cancel_start_locked(why);
		else if (state != RX && !abort) {
			if (reason.empty()) reason = why;
			abort = true;
		}
		room.notify_all();
		filled.notify_all();
	}
	// A start that has not begun is over before it began: back to RX, with
	// the reason. The text and the picture queued for it go with it, so that
	// a later start does not send them unasked (docs/PROTOCOL.md, "A
	// transmission, step by step").
	void cancel_start_locked(const char *why)
	{
		reason = why;
		last_reason = reason;
		state = RX;
		text.clear();
		picture = Picture();
	}
	Json json_locked()
	{
		static const char *const NAME[] = { "rx", "starting", "tx", "tune" };
		static const char *const PTT[] = { "off", "key_sent", "on", "unkey_sent", "lost" };
		Json j = Json::object();
		j["locked"] = locked.load();
		j["holder"] = holder != 0 ? Json(holder.load()) : Json();
		// "stopping": a transmission or a tune that has been told to end, or
		// has sent all its text, and is not over yet (the modem's tail, the
		// last audio on its way to the radio).
		const int st = state;
		const bool stopping = (st == TX || st == TUNE) && (abort || stop == STOP_NOW || ending);
		j["state"] = stopping ? "stopping" : NAME[st];
		j["ptt"] = PTT[ptt.load()];
		j["decoder"] = 0;               // whose modem makes the audio; one decoder for now
		j["txId"] = tx_id != 0 ? Json((double)tx_id.load()) : Json();
		j["queued"] = (int)text.size();
		// A picture waiting for the modem (tx.picture): its size. null: none.
		if (picture.width > 0) {
			Json p = Json::object();
			p["width"] = picture.width;
			p["height"] = picture.height;
			p["grey"] = picture.grey;
			j["picture"] = p;
		} else j["picture"] = Json();
		j["levelDb"] = level_db.load();
		// The RF frequency the transmission starting, running or last goes
		// out on, and the VFO it was placed with (IQ sources).
		if (rf_hz > 0) j["rfHz"] = rf_hz.load();
		if (vfo_want != 0) j["vfoHz"] = (double)vfo_want.load();
		if (!last_reason.empty()) j["reason"] = last_reason;
		return j;
	}
	// Pushed with the mutex held, so "tx" events reach clients in the order the changes were made.
	void publish() { events.push(Event::state("tx", json_locked())); }

	EventQueue &events;
	std::mutex m;
	std::condition_variable room, filled;
	std::deque<char> text;
	Picture picture;                       // width 0: none waiting
	std::deque<float> ring;
	unsigned next_id = 0;                  // last transmission number given out
	State want = RX;                       // what the transmission in STARTING will be: TX or TUNE
	std::chrono::steady_clock::time_point asked = std::chrono::steady_clock::now();   // when it was asked for
	unsigned long long taken = 0;          // samples handed to the radio in this transmission, zeros included
	std::string reason, last_reason;       // why this transmission is ending; why the last one ended
	std::chrono::steady_clock::time_point began = std::chrono::steady_clock::now();
};
#endif
