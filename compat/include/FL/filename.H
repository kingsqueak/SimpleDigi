// Stand-in for FLTK's <FL/filename.H> (file-name helpers). THOR includes it and uses
// nothing from it. Without this file a system FLTK in /usr/local/include was picked up.
#include "fltk_stub.h"
#ifndef SIMPLEDIGI_FL_FILENAME_NAME
#define SIMPLEDIGI_FL_FILENAME_NAME
#include <cstring>
// IFKP: the file-name part of a path (FLTK's fl_filename_name), / or \ separated.
inline const char *fl_filename_name(const char *n)
{
	if (!n) return n;
	const char *p = n;
	for (const char *q = n; *q; q++) if (*q == '/' || *q == '\\') p = q + 1;
	return p;
}
#endif
