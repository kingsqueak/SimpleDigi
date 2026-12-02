// events.h -- the typed events of docs/INTERFACE.md, and the queue that
// carries them from the modem thread (and the audio sources) to the network
// thread. This queue is what stands where fldigi's REQ() queue stood: modem
// code puts an event in and returns; it never calls into a client.
#ifndef SIMPLEDIGI_EVENTS_H
#define SIMPLEDIGI_EVENTS_H
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <vector>
#include "json.h"

struct Event {
	enum Type {
		// from a modem
		TEXT,            // a = channel (0 rx, 1 echo, 2 secondary), b = style, s = text, x = audio Hz, n = offset of its first character
		MESSAGE,         // json = {timeMs, freqHz, snrDb, dtS, text, fields}
		STATUS,          // a = slot (0 main, 1 s1, 2 s2, 3 mode), s = text, x = timeout s, flag = dim
		METRIC,          // x = value, flag = squelch open
		FREQUENCY,       // x = audio Hz, y = bandwidth Hz
		SCOPE,           // a = kind (1 phase, 2 trace, 3 video, 4 xy), flag, f = values
		CHANNEL_TEXT,    // a = channel, x = audio Hz, s = text
		CHANNEL_CLEAR,   // a = channel
		IMAGE_START,     // a = image id, b = width, x = height (0: open-ended), y = kind (0 picture, 1 hell, 2 fax), flag = grey rows
		IMAGE_ROW,       // a = image id, b = row, flag = grey; bytes = one byte a pixel if grey, else RGB, 3 bytes a pixel
		IMAGE_END,       // a = image id, b = rows received, x = height
		// from the host
		SPECTRUM,        // bytes = one byte per Hz from 0, 0.5 dB steps below 0 dBFS
		STATE,           // s = event name (mode, rx, audio, audio.level, rig, tx, settings), json = fields
		REPLY,           // a = client id, json = the whole reply
		QUIT             // the engine was asked to stop
	};
	Type type;
	int a = 0, b = 0;
	double x = 0, y = 0;
	bool flag = false;
	double time_ms = 0;         // audio-clock time of what the event is about; set by the host if left 0
	int decoder = 0;            // which decoder it came from; one decoder (0) for now
	unsigned long long n = 0;   // TEXT: the stream offset, counted where the text is made
	std::string s;
	std::vector<float> f;
	std::vector<uint8_t> bytes;
	Json json;

	explicit Event(Type t) : type(t) {}
	static Event state(const char *name, const Json &fields) { Event e(STATE); e.s = name; e.json = fields; return e; }
	static Event reply(int client, const Json &j) { Event e(REPLY); e.a = client; e.json = j; return e; }
};

// Two queues in one. What a client cannot do without (state, text, messages,
// pictures, replies) is "reliable": it is never quietly left out. Spectrum
// rows and scope frames are "bulk": a newer one replaces an older one, and
// the count of those left out is handed on, so every client's frame numbers
// show the gap.
//
// The reliable queue has a limit all the same: if the network thread stops
// taking events (it should not), the engine must not grow without end. Over
// the limit the queue is compacted: the latest of each state event, the
// replies and the request to quit stay; decoded data goes, and is counted.
// The count reaches the network thread as "lost", and it tells every client
// to resynchronise (event "resync" and a new snapshot).
class EventQueue {
public:
	struct Taken {
		std::vector<Event> events;      // reliable, in order
		std::vector<Event> bulk;        // spectrum and scope, in order
		unsigned long lost = 0;         // reliable events left out since the last take
		unsigned long dropped_spectrum = 0, dropped_scope = 0;
	};

	// Called (from the pushing thread) after events were added.
	void on_push(std::function<void()> fn) { std::lock_guard<std::mutex> l(m); wake = fn; }

	// For tests: other limits than the built-in ones.
	void set_limits(size_t reliable_events, size_t reliable_bytes, size_t bulk_events)
	{
		std::lock_guard<std::mutex> l(m);
		max_events = reliable_events; max_bytes = reliable_bytes; max_bulk = bulk_events;
	}

	static bool is_bulk(const Event &e) { return e.type == Event::SPECTRUM || e.type == Event::SCOPE; }

	void push(Event &&e)
	{
		std::function<void()> w;
		{ std::lock_guard<std::mutex> l(m); add(std::move(e)); w = wake; }
		if (w) w();
	}
	void push_all(std::vector<Event> &batch)
	{
		if (batch.empty()) return;
		std::function<void()> w;
		{
			std::lock_guard<std::mutex> l(m);
			for (Event &e : batch) add(std::move(e));
			w = wake;
		}
		batch.clear();
		if (w) w();
	}
	void take(Taken &out)
	{
		out.events.clear(); out.bulk.clear();
		std::lock_guard<std::mutex> l(m);
		out.events.swap(q);
		out.bulk.swap(bulk);
		out.lost = lost; out.dropped_spectrum = dropped_spectrum; out.dropped_scope = dropped_scope;
		lost = dropped_spectrum = dropped_scope = 0;
		bytes = 0;
	}
private:
	static size_t cost(const Event &e) { return sizeof(Event) + e.s.size() + e.bytes.size() + e.f.size() * sizeof(float); }

	void add(Event &&e)
	{
		if (is_bulk(e)) {
			if (max_bulk == 0) { (e.type == Event::SPECTRUM ? dropped_spectrum : dropped_scope)++; return; }
			if (bulk.size() >= max_bulk) {   // the oldest goes: a waterfall wants the newest row
				(bulk.front().type == Event::SPECTRUM ? dropped_spectrum : dropped_scope)++;
				bulk.erase(bulk.begin());
			}
			bulk.push_back(std::move(e));
			return;
		}
		bytes += cost(e);
		q.push_back(std::move(e));
		if (q.size() > max_events || bytes > max_bytes) compact();
	}

	// See the comment above the class.
	void compact()
	{
		std::vector<Event> keep;
		std::vector<std::string> names;       // state events kept, by name ...
		std::vector<size_t> where;            // ... and where in keep
		for (Event &e : q) {
			if (e.type == Event::QUIT || e.type == Event::REPLY) { keep.push_back(std::move(e)); continue; }
			if (e.type == Event::STATE && e.s.compare(0, 3, "rx.") != 0) {
				size_t i = 0;
				while (i < names.size() && names[i] != e.s) i++;
				if (i < names.size()) {       // the newer one, at the newer place
					keep.erase(keep.begin() + (long)where[i]);
					for (size_t k = 0; k < where.size(); k++) if (where[k] > where[i]) where[k]--;
					where[i] = keep.size();
					lost++;
				} else {
					names.push_back(e.s);
					where.push_back(keep.size());
				}
				keep.push_back(std::move(e));
				continue;
			}
			lost++;
		}
		if (keep.size() > max_events / 2) {   // nothing but replies nobody takes: they go too
			std::vector<Event> fewer;
			for (Event &e : keep) {
				if (e.type == Event::REPLY) lost++;
				else fewer.push_back(std::move(e));
			}
			keep.swap(fewer);
		}
		if (lost == 0) lost = 1;              // the limit was reached: say so even if only replaced states went
		q.swap(keep);
		bytes = 0;
		for (const Event &e : q) bytes += cost(e);
	}

	std::mutex m;
	std::vector<Event> q, bulk;
	size_t bytes = 0;
	size_t max_events = 20000, max_bytes = 32u << 20, max_bulk = 256;
	unsigned long lost = 0, dropped_spectrum = 0, dropped_scope = 0;
	std::function<void()> wake;
};

double now_ms();   // Unix time in milliseconds (host.cxx)
#endif
