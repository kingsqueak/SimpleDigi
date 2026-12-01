// Stand-in for fldigi's notify.h (the event-notification dialogs). RSID calls
// these when it hears an RSID; compat/shim.cxx records them as RSID events.
// Without this file macOS's own <notify.h> (Darwin notifications) was found.
#ifndef NOTIFY_H
#define NOTIFY_H
#include "globals.h"
extern void notify_rsid(trx_mode mode, int afreq);
extern void notify_rsid_eot(trx_mode mode, int afreq);
#endif
