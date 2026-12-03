// olivia_settings.h -- every setting the Olivia modem reads.
//
// The name is fldigi's (it is the key of the settings file), and the type
// and default are those of the store (host/settings_table.inc): modem_decode
// --check-registry compares them.
//
// The settings every modem has (LowFreqCutoff, HighFreqCutoff, TxOffset,
// StatusTimeout, StatusDim) are simpledigi::BaseSettings (modem_base.h) and
// are not repeated here.
//
// oliviatones and oliviabw are read by the variable mode (OLIVIA) only; the
// others (OLIVIA-8/500, ...) have their tones and bandwidth in the name.
// fldigi's fixed modes wrote theirs into these two settings when made, for its
// settings tab; a modem does not write settings, so they do not.
//
// fldigi's Olivia also read the carrier saved in the program state, the
// waterfall's, and StartAtSweetSpot/PSKsweetspot, to choose where to start in
// init(): a host sets the carrier with set_freq() right after init(), so they
// are not read here.
#ifndef _OLIVIA_SETTINGS_H
#define _OLIVIA_SETTINGS_H

#include "context.h"

struct OliviaSettings {
	int  oliviatones = 2;             // the variable mode's tones: 2 << oliviatones (2 = 8 tones)
	int  oliviabw = 2;                // its bandwidth: 125 << oliviabw Hz (2 = 500 Hz)
	int  oliviasmargin = 8;           // receive tune margin, in tone spacings
	int  oliviasinteg = 4;            // receive sync integration period, in FEC blocks
	bool olivia_reset_fec = false;    // use the mode's own integration period instead (olivia_fec_depth)
	bool olivia8bit = true;           // characters above 127, sent as an escape (127) and the low seven bits
	bool olivia_start_tones = true;   // a pair of tones at either edge before and after the transmission
};

static const simpledigi::SettingDecl olivia_setting_decls[] = {
	SD_SETTING(OliviaSettings, oliviatones, "Number of tones. Values are as follows:\n  0: 2; 1: 4; 2: 8; 3: 16; 4: 32; 5: 64; 6: 128; 7: 256"),
	SD_SETTING(OliviaSettings, oliviabw, "Bandwidth (Hz). Values are as follows:\n  0: 125; 1: 250; 2: 500; 3: 1000; 4: 2000."),
	SD_SETTING(OliviaSettings, oliviasmargin, "Tune margin (tone frequency spacing)"),
	SD_SETTING(OliviaSettings, oliviasinteg, "Integration period (FEC blocks)"),
	SD_SETTING(OliviaSettings, olivia_reset_fec, "Force Integration (FEC) depth to be reset when new BW/Tones selected"),
	SD_SETTING(OliviaSettings, olivia8bit, "8-bit extended characters"),
	SD_SETTING(OliviaSettings, olivia_start_tones, "Send start/stop tones"),
};
enum { OLIVIA_SETTING_COUNT = sizeof olivia_setting_decls / sizeof *olivia_setting_decls };

// The integration period (FEC blocks) that fits a mode of 2 << tones tones
// and 125 << bw Hz: what fldigi set the integration setting to when a mode was
// chosen and "reset FEC" was on (its set_olivia_tab_widgets and
// set_contestia_tab_widgets; RSID applies it when it chooses a mode,
// cRsId::reset_fec_depth). Olivia and Contestia read it in place of the setting then.
static inline int olivia_fec_depth(int tones, int bw)
{
	if (tones < 1) tones = 1;
	int depth = (8 * (1 << bw)) / (1 << tones), lo = 4, hi = 4 * (1 << bw);
	return depth < lo ? lo : depth > hi ? hi : depth;
}

#endif
