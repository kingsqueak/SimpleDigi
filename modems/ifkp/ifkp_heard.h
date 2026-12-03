// ifkp_heard.h -- SimpleDigi: IFKP's heard list, until IFKP is modernised.
//
// Not a copy of an fldigi file. fldigi kept one heard list widget for FSQ and
// IFKP. FSQ now owns its own list (modems/fsq/heard_list.h); IFKP, which still
// runs on fldigi's globals, reaches one through these functions
// (ifkp_station.cxx), which send its changes as "heard" message events.
#ifndef SIMPLEDIGI_IFKP_HEARD_H
#define SIMPLEDIGI_IFKP_HEARD_H
#include <string>

// call, UTC time HH:MM, S/N
void add_to_heard_list(std::string call, std::string db);
std::string heard_list();
void clear_heard_list();
void age_heard_list();            // drop entries older than progdefaults.fsq_heard_aging
#endif
