// Stand-in for fldigi's logbook.h. NAVTEX and SYNOP (in RTTY) can log a
// received message as a logbook (QSO) record through QsoHelper, declared in
// field_def.h (the real one). The engine has no logbook: the shim defines
// QsoHelper so that it takes the fields and drops them.
#ifndef FL_LOGBOOK_H
#define FL_LOGBOOK_H
#include "field_def.h"
#include <map>
#include <string>
// WEFAX fills a QSO record for each fax received (wefax::qso_rec_*). Here the
// record keeps its fields and WEFAX reports it as an event; nothing is logged.
struct cQsoRec {
	std::map<int, std::string> fields;
	double freq = 0;
	void putField(int f, const char *v) { fields[f] = v ? v : ""; }
	const char *getField(int f) { return fields[f].c_str(); }
	void setDateTime(bool) {}
	void setFrequency(double f) { freq = f; }
};
#endif
