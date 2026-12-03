// fldigi_import.h -- the settings of fldigi or TCIdigi, from its fldigi_def.xml.
//
// For an operator who comes from fldigi or TCIdigi: the settings they chose
// there are brought over, and what they never changed is left at
// SimpleDigi's default. A value equal to fldigi's own default is taken as
// not chosen (several of SimpleDigi's defaults are better than fldigi's, and
// fldigi writes every setting to the file, chosen or not).
//
// Read: every modem setting (host/fldigi_tags.inc gives its tag), and from
// TCIdigi the TCI server, receiver and transmit time limit. Not read: the
// logbook, QRZ, eQSL and other accounts; what fldigi saved for a setting
// whose meaning is not the same here (the list in fldigi_import.cxx).
//
// plan() only reads: it says what would change, which a client shows before
// the operator says yes; apply() then makes the changes (Host::set_setting,
// one by one, so the modems and the clients hear of each).
#ifndef SIMPLEDIGI_FLDIGI_IMPORT_H
#define SIMPLEDIGI_FLDIGI_IMPORT_H
#include <string>
#include <vector>
#include "json.h"

namespace fldigi_import {

struct Change {
	std::string key;        // "modem.CWspeed"
	std::string tag;        // "CWSPEED"
	Json        from, to;   // the value now and fldigi's
};
struct Refused {
	std::string key, tag;
	std::string text;       // what fldigi saved, as text
	std::string why;        // "out of range: ..." or "not a number"
};
struct Plan {
	std::string path;
	std::vector<Change>  changes;
	std::vector<Refused> refused;
	std::vector<std::string> left;   // "TAG: why": settings fldigi saved and SimpleDigi does not take
	int not_chosen = 0;   // at fldigi's own default: left at SimpleDigi's
	int same = 0;         // already the value here
	int missing = 0;      // not in the file (an older fldigi)
};

// Where fldigi_def.xml usually is, the most likely first: TCIdigi's, then
// fldigi's.
std::vector<std::string> default_paths();
// The first of default_paths() that exists, or empty.
std::string find_default();

// Read the file and compare it with the settings now. False + err when the
// file cannot be read or is not fldigi's.
bool plan(const std::string &path, Plan &out, std::string &err);

// For settings.import's reply and the command line.
Json to_json(const Plan &p);
std::string to_text(const Plan &p);

}
#endif
