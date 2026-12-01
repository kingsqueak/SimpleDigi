// tx.h -- transmit state shared by the three threads that take part in a
// transmission (docs/INTERFACE.md section 4):
//
//   network thread  checks the lock and the holder, turns commands into requests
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
#include "events.h"
#include "json.h"

// Unkeys the radio from a signal handler or just before the process stops:
// writes a ready-made "trx off" frame to the TCI socket and shuts the socket
// down. Only calls that are safe in a signal handler. Does nothing unless
// this engine keyed the radio. (tci.cxx)
void tci_emergency_unkey();

class TxControl {
public:
	enum State { RX = 0, TX = 1, TUNE = 2 };
	enum Stop { STOP_NONE = 0, STOP_NOW = 1, STOP_AFTER_QUEUE = 2 };   // "now": at the modem's next character

	// Hard limits. No command or setting lifts them.
	enum {
		MAX_TEXT = 16000,          // bytes of text waiting to be sent
		MAX_SECONDS = 1800,        // one transmission, whatever engine.txMaxSeconds says
		MAX_TUNE_SECONDS = 120,    // one tune, whatever engine.txTuneMaxSeconds says
		HOLD_MS = 250,             // the writer waits while the ring holds more than this
		RING_MAX_MS = 2000,        // the ring never holds more than this
		STALL_MS = 3000,           // radio keyed but taking no audio for this long: abort
		WATCHDOG_GRACE_S = 5       // past the limit by this much, the TCI thread unkeys by itself
	};

	explicit TxControl(EventQueue &q) : events(q) {}

	// ---- flags: any thread reads them ------------------------------------
	std::atomic<bool> locked{true};        // true at start, never stored
	std::atomic<int>  holder{0};           // clientId that unlocked; 0 = nobody
	std::atomic<int>  state{RX};
	std::atomic<bool> abort{false};        // stop now; cleared when the next transmission starts
	std::atomic<int>  stop{STOP_NONE};     // end cleanly
	std::atomic<bool> stop_when_empty{true};
	std::atomic<bool> producing{false};    // the modem is still making audio (the TCI thread may wait a moment for it)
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
	std::atomic<unsigned> abort_seq{0};    // counts aborts, so a start asked for before one is not carried out after it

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
	// TCI thread: the connection to the radio is gone. Under the same mutex as
	// begin(), so a transmission cannot begin between the two halves of this
	// and then be keyed by the next connection.
	void radio_lost()
	{
		std::lock_guard<std::mutex> l(m);
		radio_up = false;
		if (state != RX) { abort_locked("radio"); publish(); }
	}
	// Modem thread: a transmission begins. False (with a word for the client)
	// when it may not: the lock closed, the holder changed, or an abort came
	// after the start was asked for.
	bool begin(State s, int client, unsigned seq_when_asked, int limit_seconds, int rate, bool when_empty, std::string &why_not)
	{
		std::lock_guard<std::mutex> l(m);
		if (locked) { why_not = "tx_locked"; return false; }
		if (holder != client) { why_not = "not_holder"; return false; }
		if (state != RX) { why_not = "busy"; return false; }
		if (!radio_up) { why_not = "no_radio"; return false; }
		if (abort_seq != seq_when_asked) { why_not = "failed"; return false; }
		ring.clear();
		taken = 0;
		reason.clear();
		abort = false;
		stop = STOP_NONE;
		ready = false;
		idle = false;
		stop_when_empty = when_empty;
		limit_s = limit_seconds;
		tx_rate = rate;
		producing = true;
		began = std::chrono::steady_clock::now();
		state = s;
		publish();
		return true;
	}
	// Modem thread: the transmission is over. why is used unless an abort already gave one.
	void end(const char *why)
	{
		std::lock_guard<std::mutex> l(m);
		if (state == RX) return;
		if (reason.empty()) reason = why;
		last_reason = reason;
		state = RX;
		producing = false;
		ready = false;
		stop = STOP_NONE;
		ring.clear();
		if (abort) text.clear();
		publish();
		room.notify_all();
		filled.notify_all();
	}
	// Network thread: tx.stop (or tune off) arrived while nothing is being
	// transmitted. A start that is still on its way to the modem thread must
	// not be carried out after it.
	void cancel_pending()
	{
		std::lock_guard<std::mutex> l(m);
		abort_seq++;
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
	// False, and nothing added, when the queue would go over MAX_TEXT.
	bool add_text(const std::string &t, size_t &queued)
	{
		std::lock_guard<std::mutex> l(m);
		queued = text.size();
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
		while (ring.size() > hold && !abort && state != RX) {
			room.wait_for(l, std::chrono::milliseconds(50));
			auto now = std::chrono::steady_clock::now();
			if (taken != seen) { seen = taken; since = now; }
			else if (now - since > std::chrono::milliseconds(STALL_MS)) return false;
		}
		if (abort || state == RX) return true;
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
		abort_seq++;
		text.clear();
		if (state != RX && !abort) {
			if (reason.empty()) reason = why;
			abort = true;
		}
		room.notify_all();
		filled.notify_all();
	}
	Json json_locked()
	{
		static const char *const NAME[] = { "rx", "tx", "tune" };
		Json j = Json::object();
		j["locked"] = locked.load();
		j["holder"] = holder != 0 ? Json(holder.load()) : Json();
		j["state"] = NAME[state.load()];
		j["queued"] = (int)text.size();
		j["levelDb"] = level_db.load();
		if (!last_reason.empty()) j["reason"] = last_reason;
		return j;
	}
	// Pushed with the mutex held, so "tx" events reach clients in the order the changes were made.
	void publish() { events.push(Event::state("tx", json_locked())); }

	EventQueue &events;
	std::mutex m;
	std::condition_variable room, filled;
	std::deque<char> text;
	std::deque<float> ring;
	unsigned long long taken = 0;          // samples handed to the radio in this transmission, zeros included
	std::string reason, last_reason;       // why this transmission is ending; why the last one ended
	std::chrono::steady_clock::time_point began = std::chrono::steady_clock::now();
};
#endif
