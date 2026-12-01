// fsq_station.cxx -- SimpleDigi: FSQ's events and the heard list (FSQ, IFKP).
//
// Not a copy. The heard list follows fldigi's (dialogs/fl_digi.cxx:
// add_to_heard_list, heard_list, age_heard_list), which kept it in a list
// widget; here it is plain state, and every change is a "heard" event.
#include <ctime>
#include <string>
#include <vector>
#include "configuration.h"
#include "modem.h"
#include "trx.h"
#include "fl_digi.h"
#include "fsq_events.h"

void proto_message(const char *kind, const std::string &text,
                   const std::vector<std::string> &fields);   // compat/shim_c.cxx

void fsq_event(int kind, const std::string &call, const std::string &text,
               const std::string &a, const std::string &b)
{
	switch (kind) {
	case FSQ_EV_REPLY:
		proto_message("fsq.reply", text, { "to", call, "delayS", b.empty() ? "0" : b });
		break;
	case FSQ_EV_ALERT:
		proto_message("fsq.alert", text, {});
		break;
	case FSQ_EV_FILE_SAVE:
		proto_message("fsq.file", text, { "from", call, "name", a, "append", b == "append" ? "1" : "0" });
		break;
	case FSQ_EV_FILE_REQUEST:
		proto_message("fsq.fileRequest", text, { "from", call, "name", a, "relay", b });
		break;
	case FSQ_EV_IMAGE_SEND:
		proto_message("fsq.imageSend", text, {});
		break;
	}
}

// ---- heard list -------------------------------------------------------------------
namespace {
struct heard_entry { std::string call, hhmm, db; time_t when; };
std::vector<heard_entry> fsq_heard, ifkp_heard;   // newest first
time_t last_aging = 0;

std::vector<heard_entry> &current_list()
{
	return (active_modem && active_modem->get_mode() == MODE_IFKP) ? ifkp_heard : fsq_heard;
}
const char *current_mode()
{
	return (active_modem && active_modem->get_mode() == MODE_IFKP) ? "IFKP" : "FSQ";
}
}

void add_to_heard_list(std::string call, std::string db)
{
	std::vector<heard_entry> &l = current_list();
	time_t now = time(0);
	char hhmm[8];
	strftime(hhmm, sizeof hhmm, "%H:%M", gmtime(&now));
	for (size_t i = 0; i < l.size(); i++)
		if (l[i].call == call) { l.erase(l.begin() + i); break; }
	l.insert(l.begin(), heard_entry{ call, hhmm, db, now });
	if (l.size() > 500) l.pop_back();   // bounded
	proto_message("heard", "", { "mode", current_mode(), "call", call, "time", hhmm, "snr", db });
}

// "call, HH:MM, nn db" lines, newest first, no final line end (fldigi's format)
std::string heard_list()
{
	std::string s;
	for (const heard_entry &e : current_list()) {
		if (!s.empty()) s += "\n";
		s.append(e.call).append(", ").append(e.hhmm).append(", ").append(e.db);
	}
	return s;
}

void clear_heard_list()
{
	current_list().clear();
	proto_message("heardClear", "", { "mode", current_mode() });
}

void age_heard_list()
{
	static const int secs[] = { 0, 60, 300, 600, 1200, 1800, 3600, 5400, 7200 };
	int a = progdefaults.fsq_heard_aging;
	if (a <= 0 || a > 8) return;   // no aging
	time_t now = time(0);
	std::vector<heard_entry> &l = current_list();
	for (size_t i = l.size(); i-- > 0; )
		if (now - l[i].when >= secs[a]) {
			proto_message("heardAged", "", { "mode", current_mode(), "call", l[i].call });
			l.erase(l.begin() + i);
		}
}

void fsq_heard_aging_reset() { last_aging = time(0); }

void fsq_heard_aging_tick()
{
	time_t now = time(0);
	if (now - last_aging < 60) return;
	last_aging = now;
	age_heard_list();
}
