// Stand-in for fldigi's logbook.h. NAVTEX and SYNOP (in RTTY) can log a
// received message as a logbook (QSO) record through QsoHelper, declared in
// field_def.h (the real one). The engine has no logbook: the shim defines
// QsoHelper so that it takes the fields and drops them.
#ifndef FL_LOGBOOK_H
#define FL_LOGBOOK_H
#include "field_def.h"
#endif
