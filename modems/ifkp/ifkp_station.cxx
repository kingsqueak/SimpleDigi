// ifkp_station.cxx -- SimpleDigi: IFKP's heard list (ifkp_heard.h).
//
// Not a copy. The list is simpledigi::HeardList (modems/fsq/heard_list.h),
// which FSQ owns one of per modem. IFKP still uses fldigi's globals, so its
// list is one for the program, as fldigi's widget was, and its events go to
// the shim's message hook. This file goes when IFKP is modernised.
#include <ctime>
#include <string>
#include <vector>
#include "configuration.h"
#include "heard_list.h"
#include "ifkp_heard.h"

void proto_message(const char *kind, const std::string &text,
                   const std::vector<std::string> &fields);   // compat/shim_c.cxx

namespace {
struct ShimMessages : simpledigi::EventSink {
	void message(const char *kind, const char *text, const char *const *fields, int nfields) override
	{
		std::vector<std::string> f;
		for (int i = 0; i < 2 * nfields; i++) f.push_back(fields[i] ? fields[i] : "");
		proto_message(kind, text ? text : "", f);
	}
};
ShimMessages shim_messages;
simpledigi::HeardList ifkp_heard(&shim_messages, "IFKP");
}

void add_to_heard_list(std::string call, std::string db) { ifkp_heard.add(call, db, time(0)); }
std::string heard_list() { return ifkp_heard.text(); }
void clear_heard_list() { ifkp_heard.clear(); }
void age_heard_list() { ifkp_heard.age(time(0), progdefaults.fsq_heard_aging); }
