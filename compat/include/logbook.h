// Stand-in for fldigi's logbook.h and the ADIF field definitions it brings.
// NAVTEX can log a received bulletin as a logbook (QSO) record; the engine
// has no logbook, so QsoHelper takes the fields and drops them.
#ifndef FL_LOGBOOK_H
#define FL_LOGBOOK_H
#include <string>

enum ADIF_FIELD_POS { QTH, CALL, COUNTRY, GRIDSQUARE, NAME, XCHG1, SRX, NOTES };
#define ADIF_EOL "\r\n"

class QsoHelper {
public:
	QsoHelper(int) {}
	void Push(ADIF_FIELD_POS, const std::string &) {}
};
#endif
