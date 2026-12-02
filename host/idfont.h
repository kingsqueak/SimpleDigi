// idfont.h -- see idfont.cxx.
#ifndef SIMPLEDIGI_IDFONT_H
#define SIMPLEDIGI_IDFONT_H

struct mfntchr { char c; int byte[14]; };
extern mfntchr idch1[];   // the small font: 7 rows of 5, ' ' to 'Z'
extern mfntchr idch2[];   // the large font: 14 rows of 8, ' ' to '~'

#endif
