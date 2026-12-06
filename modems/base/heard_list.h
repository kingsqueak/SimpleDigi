// heard_list.h -- the stations an FSQ or IFKP modem has heard (SimpleDigi).
//
// Not a copy. fldigi kept the list in a widget (dialogs/fl_digi.cxx:
// add_to_heard_list, heard_list, age_heard_list), one for the program. Here
// it is plain state that a modem owns, and every change is a message event on
// the modem's sink: "heard" (mode, call, time, snr), "heardAged" and
// "heardClear" (mode, call). Times are given by the caller (seconds, UTC).
#ifndef SIMPLEDIGI_HEARD_LIST_H
#define SIMPLEDIGI_HEARD_LIST_H
#include <ctime>
#include <string>
#include <vector>
#include "context.h"

namespace simpledigi {

class HeardList {
public:
	HeardList(EventSink *sink, const char *mode) : events(sink), mode(mode) {}

	// call was heard at time now with S/N db ("12 db"); it goes to the top.
	void add(const std::string &call, const std::string &db, time_t now)
	{
		char hhmm[8];
		struct tm tm;
#ifdef _WIN32
		gmtime_s(&tm, &now);
#else
		gmtime_r(&now, &tm);
#endif
		strftime(hhmm, sizeof hhmm, "%H:%M", &tm);
		for (size_t i = 0; i < list.size(); i++)
			if (list[i].call == call) { list.erase(list.begin() + i); break; }
		list.insert(list.begin(), entry{ call, hhmm, db, now });
		if (list.size() > 500) list.pop_back();   // bounded
		send("heard", { "mode", mode, "call", call.c_str(), "time", hhmm, "snr", db.c_str() });
	}

	// "call, HH:MM, nn db" lines, newest first, no final line end (fldigi's
	// format, as FSQ's '$' answer sends it).
	std::string text() const
	{
		std::string s;
		for (const entry &e : list) {
			if (!s.empty()) s += "\n";
			s.append(e.call).append(", ").append(e.hhmm).append(", ").append(e.db);
		}
		return s;
	}

	void clear()
	{
		list.clear();
		send("heardClear", { "mode", mode });
	}

	// Drops the entries older than the aging setting says (fsq_heard_aging:
	// 0 never, 1 to 8 = 1, 5, 10, 20, 30, 60, 90, 120 minutes).
	void age(time_t now, int aging)
	{
		static const int secs[] = { 0, 60, 300, 600, 1200, 1800, 3600, 5400, 7200 };
		if (aging <= 0 || aging > 8) return;   // no aging
		for (size_t i = list.size(); i-- > 0; )
			if (now - list[i].when >= secs[aging]) {
				send("heardAged", { "mode", mode, "call", list[i].call.c_str() });
				list.erase(list.begin() + i);
			}
	}

	// Call often: ages the list once a minute (fldigi: an FLTK timer).
	void tick(time_t now, int aging)
	{
		if (now - last_aging < 60) return;
		last_aging = now;
		age(now, aging);
	}
	void start_aging(time_t now) { last_aging = now; }

private:
	struct entry { std::string call, hhmm, db; time_t when; };
	void send(const char *kind, std::vector<const char *> fields)
	{
		if (events) events->message(kind, "", fields.data(), (int)fields.size() / 2);
	}
	EventSink *events;
	const char *mode;
	std::vector<entry> list;   // newest first
	time_t last_aging = 0;
};

} // namespace simpledigi
#endif
