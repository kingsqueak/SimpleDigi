// feld_settings.h -- every setting the Hell (feld) modem reads.
//
// The name is fldigi's (it is the key of the settings file), and the type
// and default are those of the store (host/settings_table.inc): modem_decode
// --check-registry compares them.
//
// The settings every modem has (LowFreqCutoff, HighFreqCutoff, TxOffset,
// StatusTimeout, StatusDim) are simpledigi::BaseSettings (modem_base.h) and
// are not repeated here.
//
// Not read here any more:
// - The filter width of each mode (HELL_BW_FH, _SH, _X5, _X9, _FSKH245,
//   _FSKH105, _HELL80). fldigi's Hell wrote them, for its settings tab, and
//   nothing read them; it used the one width, HELL_BW, for every mode.
//   Here their defaults are fixed in feld::mode_filter_width(), used while
//   HELL_BW is 0 (S4i); another HELL_BW is the width for every mode.
// - HellMarquee (a scrolling receive window) and HellRcvWidth (each column
//   drawn 1 to 4 times): how the raster is drawn is the display's.
// - The sweet spot settings and the carrier saved in the program state,
//   which chose where to start in init(): a host sets the carrier with
//   set_freq() right after init().
#ifndef _FELD_SETTINGS_H
#define _FELD_SETTINGS_H

#include "context.h"

struct FeldSettings {
	double HELL_BW = 0.0;           // the receive filter's width (Hz); 0: the mode's own
	int    HellRcvHeight = 20;      // pixels in a received column (1 to 42)
	bool   HellBlackboard = false;  // received columns in reverse video
	int    HellXmtWidth = 1;        // each column of a character sent this many times
	bool   HellXmtIdle = false;     // send '.' while no text is waiting (else blank columns)
	int    HellPulseFast = 1;       // pulse edges: 0 4 ms, 1 2 ms, 2 1 ms, 3 hard
	int    hellagc = 2;             // receive AGC decay: 1 slow, 2 medium, 3 fast
	int    feldfontnbr = 4;         // the font characters are sent in (0 to 14)
};

static const simpledigi::SettingDecl feld_setting_decls[] = {
	SD_SETTING(FeldSettings, HELL_BW, "Feld Hell working bandwidth"),
	SD_SETTING(FeldSettings, HellRcvHeight, "Vertical char size in pixels"),
	SD_SETTING(FeldSettings, HellBlackboard, "Display RX in reverse video"),
	SD_SETTING(FeldSettings, HellXmtWidth, "Transmit width (number of multiple scans per character line)"),
	SD_SETTING(FeldSettings, HellXmtIdle, "Transmit periods (.) when idle"),
	SD_SETTING(FeldSettings, HellPulseFast, "Raised cosine pulse shape factor"),
	SD_SETTING(FeldSettings, hellagc, "1 - slow, 2 - medium, 3 - fast"),
	SD_SETTING(FeldSettings, feldfontnbr, "Index of raster font used for transmission"),
};
enum { FELD_SETTING_COUNT = sizeof feld_setting_decls / sizeof *feld_setting_decls };

#endif
