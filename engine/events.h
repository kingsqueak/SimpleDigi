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
		TEXT,            // a = channel (0 rx, 1 echo, 2 secondary), b = style, s = text, x = audio Hz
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
	std::string s;
	std::vector<float> f;
	std::vector<uint8_t> bytes;
	Json json;

	explicit Event(Type t) : type(t) {}
	static Event state(const char *name, const Json &fields) { Event e(STATE); e.s = name; e.json = fields; return e; }
	static Event reply(int client, const Json &j) { Event e(REPLY); e.a = client; e.json = j; return e; }
};

class EventQueue {
public:
	// Called (from the pushing thread) after events were added.
	void on_push(std::function<void()> fn) { std::lock_guard<std::mutex> l(m); wake = fn; }

	// The queue has a limit: if the network thread stops taking events (it
	// should not), the engine must not grow without end. Over the limit,
	// bulk data goes first, then everything.
	enum { SOFT_MAX = 20000, HARD_MAX = 200000 };
	bool room_for(const Event &e) const
	{
		if (q.size() >= HARD_MAX) return false;
		return q.size() < SOFT_MAX || !(e.type == Event::SPECTRUM || e.type == Event::SCOPE || e.type == Event::IMAGE_ROW);
	}

	void push(Event &&e)
	{
		std::function<void()> w;
		{ std::lock_guard<std::mutex> l(m); if (room_for(e)) q.push_back(std::move(e)); w = wake; }
		if (w) w();
	}
	void push_all(std::vector<Event> &batch)
	{
		if (batch.empty()) return;
		std::function<void()> w;
		{
			std::lock_guard<std::mutex> l(m);
			for (Event &e : batch) if (room_for(e)) q.push_back(std::move(e));
			w = wake;
		}
		batch.clear();
		if (w) w();
	}
	void take(std::vector<Event> &out)
	{
		out.clear();
		std::lock_guard<std::mutex> l(m);
		out.swap(q);
	}
private:
	std::mutex m;
	std::vector<Event> q;
	std::function<void()> wake;
};

double now_ms();   // Unix time in milliseconds (host.cxx)
#endif
