// Stand-in for fldigi's logbook.h. The engine has no logbook. field_def.h
// (the real one) gives the ADIF field names WEFAX's record uses; its
// QsoHelper, through which NAVTEX and SYNOP logged, has no definition here
// since both left (S4b).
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
