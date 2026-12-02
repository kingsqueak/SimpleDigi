// mt63_settings.h -- every setting the MT63 modem reads.
//
// The name is fldigi's (it is the key of the settings file), and the type
// and default are those of compat/fldigi/configuration.h: modem_decode
// --check-registry compares them with the store.
//
// The settings every modem has (LowFreqCutoff, HighFreqCutoff, TxOffset,
// StatusTimeout, StatusDim) are simpledigi::BaseSettings (modem_base.h) and
// are not repeated here.
//
// fldigi's MT63 also read the carrier saved in the program state and the
// waterfall's, to choose where to start in init(): a host sets the carrier
// with set_freq() right after init(), so they are not read here.
// mt63_at500 and mt63_centered are read: they hold the modem at a fixed place
// whatever carrier it is given, not only at the start.
#ifndef _MT63_SETTINGS_H
#define _MT63_SETTINGS_H

#include "context.h"

struct Mt63Settings {
	bool mt63_8bit = true;              // characters above 127, sent as an escape (127) and the low seven bits
	bool mt63_rx_integration = false;   // long receive integration (32 symbols, not 16)
	bool mt63_twotones = true;          // the upper start tone as well (with mt63_usetones)
	bool mt63_usetones = true;          // start tones before the transmission
	int  mt63_tone_duration = 4;        // their length (s)
	bool mt63_at500 = false;            // the lowest carrier always at 500 Hz
	bool mt63_centered = false;         // always centred at 1500 Hz
};

static const simpledigi::SettingDecl mt63_setting_decls[] = {
	SD_SETTING(Mt63Settings, mt63_8bit, "8-bit extended characters"),
	SD_SETTING(Mt63Settings, mt63_rx_integration, "Long receive integration"),
	SD_SETTING(Mt63Settings, mt63_twotones, "Also transmit upper start tone (only if MT63USETONES is enabled)"),
	SD_SETTING(Mt63Settings, mt63_usetones, "Transmit lower start tone"),
	SD_SETTING(Mt63Settings, mt63_tone_duration, "Tone duration (seconds)"),
	SD_SETTING(Mt63Settings, mt63_at500, "Always transmit lowest tone at 500 Hz"),
	SD_SETTING(Mt63Settings, mt63_centered, "Always transmit centered at 1500 Hz (SHARES requirement)"),
};
enum { MT63_SETTING_COUNT = sizeof mt63_setting_decls / sizeof *mt63_setting_decls };

#endif
