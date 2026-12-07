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
		TEXT,            // a = channel (0 rx, 1 echo, 2 secondary), b = style, s = text, x = audio Hz, n = offset of its first character;
		                 // channel rx: bytes = the same text as the modem gave it, before s was made valid UTF-8 (for NBEMS)
		MESSAGE,         // n = messageId, json = the fields of rx.message (docs/PROTOCOL.md)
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
		SPECTRUM,        // bytes = one byte per Hz from 0, 0.5 dB steps below 0 dBFS; rf = the dial frequency then (0: not known), a = +1 usb, -1 lsb;
		                 // b = stream: 0 the decoder's audio, 1 the window of an IQ source (bytes from -4500 Hz; rf = the window's centre)
		STATE,           // s = event name (mode, rx, audio, audio.level, rig, tx, settings), json = fields
		REPLY,           // a = client id, json = the whole reply
		QUIT             // the engine was asked to stop
	};
	Type type;
	int a = 0, b = 0;
	double x = 0, y = 0;
	bool flag = false;
	double time_ms = 0;         // audio-clock time of what the event is about; set by the host if left 0
	int decoder = 0;            // which decoder it came from (0: the one that always exists, and everything that is no decoder's)
	unsigned long long n = 0;   // TEXT: the stream offset, counted where the text is made. MESSAGE: its messageId.
	double rf = 0;              // the RF frequency of x (an audio frequency) when the dial is known, else 0
	unsigned disc = 0;          // which stretch of the audio time line it was stamped on (audio.timeline)
	std::string s;
	std::vector<float> f;
	std::vector<uint8_t> bytes;
	Json json;

	explicit Event(Type t) : type(t) {}
	static Event state(const char *name, const Json &fields) { Event e(STATE); e.s = name; e.json = fields; return e; }
	static Event reply(int client, const Json &j) { Event e(REPLY); e.a = client; e.json = j; return e; }
};

// What a client that connects in the middle needs to know about a decoder
// (there is one of these for each),
// kept from the events themselves: where its text streams are, its tracked
// frequency and metric, what its status slots say, the picture it is in the
// middle of. Two copies exist: the host keeps one as it makes the events
// (always right), the server one from the events it has sent (what clients
// have seen). After the queue between them overflowed, the server takes the
// host's.
struct DecoderTrack {
	unsigned long long text_next[3] = { 0, 0, 0 };
	unsigned long long message_last = 0;
	bool have_freq = false, have_metric = false;
	double audio_hz = 0, bw = 0, rf_hz = 0, metric = 0;
	bool squelch_open = false;
	struct Slot { std::string text; double timeout_s = 0, time_ms = 0; bool dim = false; } slot[4];
	bool image = false, image_grey = false;
	int image_id = 0, image_w = 0, image_kind = 0;
	double image_h = 0;
	long image_rows = 0;

	void apply(const Event &e)
	{
		switch (e.type) {
		case Event::TEXT:
			if (e.a >= 0 && e.a < 3) {
				unsigned long long at = e.n;
				for (unsigned char b : e.s) if ((b & 0xC0) != 0x80) at++;
				text_next[e.a] = at;
			}
			break;
		case Event::MESSAGE: message_last = e.n; break;
		case Event::STATUS:
			if (e.a >= 0 && e.a < 4) { slot[e.a].text = e.s; slot[e.a].timeout_s = e.x; slot[e.a].dim = e.flag; slot[e.a].time_ms = e.time_ms; }
			break;
		case Event::METRIC: have_metric = true; metric = e.x; squelch_open = e.flag; break;
		case Event::FREQUENCY: have_freq = true; audio_hz = e.x; bw = e.y; rf_hz = e.rf; break;
		case Event::IMAGE_START:
			image = true; image_id = e.a; image_w = e.b; image_h = e.x; image_kind = (int)e.y; image_grey = e.flag; image_rows = 0;
			break;
		case Event::IMAGE_ROW: if (image && e.a == image_id && e.b + 1 > image_rows) image_rows = e.b + 1; break;
		case Event::IMAGE_END: if (e.a == image_id) image = false; break;
		case Event::STATE:
			if (e.s == "mode") for (Slot &sl : slot) sl = Slot();   // another modem: its status lines start empty
			break;
		default: break;
		}
	}
	static const char *kind_name(int k) { return k == 1 ? "hell" : k == 2 ? "fax" : "picture"; }
	Json json() const
	{
		static const char *const CHANNEL[] = { "rx", "echo", "secondary" };
		static const char *const SLOT[] = { "main", "s1", "s2", "mode" };
		Json j = Json::object();
		if (have_freq) {
			Json f = Json::object();
			f["audioHz"] = audio_hz; f["bandwidthHz"] = bw;
			if (rf_hz > 0) f["rfHz"] = rf_hz;
			j["frequency"] = f;
		} else j["frequency"] = Json();
		if (have_metric) {
			Json m = Json::object();
			m["value"] = metric; m["squelchOpen"] = squelch_open;
			j["metric"] = m;
		} else j["metric"] = Json();
		Json st = Json::object();
		for (int i = 0; i < 4; i++) {
			Json one = Json::object();
			one["text"] = slot[i].text; one["timeoutS"] = slot[i].timeout_s; one["dim"] = slot[i].dim; one["timeMs"] = slot[i].time_ms;
			st[SLOT[i]] = one;
		}
		j["status"] = st;
		Json tx = Json::object();
		for (int i = 0; i < 3; i++) { Json one = Json::object(); one["next"] = (double)text_next[i]; tx[CHANNEL[i]] = one; }
		j["text"] = tx;
		Json ms = Json::object();
		ms["last"] = (double)message_last;
		j["messages"] = ms;
		if (image) {
			Json im = Json::object();
			im["imageId"] = image_id; im["width"] = image_w; im["height"] = image_h;
			im["format"] = image_grey ? "gray8" : "rgb8"; im["kind"] = kind_name(image_kind); im["rows"] = (double)image_rows;
			j["image"] = im;
		} else j["image"] = Json();
		return j;
	}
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
		unsigned long lost_replies = 0; // replies among them (only when replies alone filled the queue)
		unsigned long dropped_spectrum = 0, dropped_scope = 0, dropped_wideband = 0;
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
		out.lost = lost; out.lost_replies = lost_replies; out.dropped_spectrum = dropped_spectrum; out.dropped_scope = dropped_scope;
		out.dropped_wideband = dropped_wideband;
		lost = lost_replies = dropped_spectrum = dropped_scope = dropped_wideband = 0;
		bytes = 0;
	}
private:
	// What an event holds, in bytes, near enough: a reply's JSON counts (a
	// settings.list is tens of kilobytes), so the byte limit holds for replies too.
	static size_t json_cost(const Json &j)
	{
		size_t n = sizeof(Json) + j.str().size();
		for (const Json &v : j.elems()) n += json_cost(v);
		for (const auto &kv : j.items()) n += kv.first.size() + json_cost(kv.second);
		return n;
	}
	static size_t cost(const Event &e) { return sizeof(Event) + e.s.size() + e.bytes.size() + e.f.size() * sizeof(float) + json_cost(e.json); }

	void add(Event &&e)
	{
		if (is_bulk(e)) {
			if (max_bulk == 0) { dropped(e); return; }
			if (bulk.size() >= max_bulk) {   // the oldest goes: a waterfall wants the newest row
				dropped(bulk.front());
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
			// A decoder's coming and going is never left out, and stays where
			// it is among the others: the receiver's list of decoders is right,
			// and a decoder's state still comes after its decoder.created.
			if (e.type == Event::STATE && e.s.compare(0, 8, "decoder.") == 0) { keep.push_back(std::move(e)); continue; }
			if (e.type == Event::STATE && e.s.compare(0, 3, "rx.") != 0) {
				const std::string key = e.s + "#" + std::to_string(e.decoder);   // mode and rx are one per decoder
				size_t i = 0;
				while (i < names.size() && names[i] != key) i++;
				if (i < names.size()) {       // the newer one, at the newer place
					keep.erase(keep.begin() + (long)where[i]);
					for (size_t k = 0; k < where.size(); k++) if (where[k] > where[i]) where[k]--;
					where[i] = keep.size();
					lost++;
				} else {
					names.push_back(key);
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
				if (e.type == Event::REPLY) { lost++; lost_replies++; }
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
	unsigned long lost = 0, lost_replies = 0, dropped_spectrum = 0, dropped_scope = 0, dropped_wideband = 0;
	void dropped(const Event &e) { (e.type != Event::SPECTRUM ? dropped_scope : e.b == 1 ? dropped_wideband : dropped_spectrum)++; }
	std::function<void()> wake;
};

double now_ms();   // Unix time in milliseconds (host.cxx)
#endif
