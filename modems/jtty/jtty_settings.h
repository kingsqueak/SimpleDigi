// jtty_settings.h -- every setting the JTTY modem reads.
//
// The name is the key of the settings file; the type and default are those
// of the store (host/settings_table.inc): modem_decode --check-registry
// compares them. They are WSJT-X's Wide Graph range (where to look for
// signals) and its frequency tolerance (how far from the QSO frequency a
// signal counts as the one being worked).
#ifndef SIMPLEDIGI_JTTY_SETTINGS_H
#define SIMPLEDIGI_JTTY_SETTINGS_H

#include "context.h"

struct JttySettings {
	int jtty_low_hz = 200;      // the search for signals, audio Hz
	int jtty_high_hz = 2800;
	int jtty_ftol_hz = 50;      // the QSO frequency is the carrier, plus or minus this
	int jtty_exchange = 0;      // transmit: 0 no contest, 1 Field Day, 2 RTTY Roundup
};

static const simpledigi::SettingDecl jtty_setting_decls[] = {
	SD_SETTING(JttySettings, jtty_low_hz, "Lowest audio frequency searched (Hz)"),
	SD_SETTING(JttySettings, jtty_high_hz, "Highest audio frequency searched (Hz)"),
	SD_SETTING(JttySettings, jtty_ftol_hz, "QSO frequency tolerance (Hz)"),
	SD_SETTING(JttySettings, jtty_exchange, "Exchange profile for transmit"),
};

#endif
