// contestia_settings.h -- every setting the Contestia modem reads.
//
// The name is fldigi's (it is the key of the settings file), and the type
// and default are those of the store (host/settings_table.inc): modem_decode
// --check-registry compares them.
//
// The settings every modem has (LowFreqCutoff, HighFreqCutoff, TxOffset,
// StatusTimeout, StatusDim) are simpledigi::BaseSettings (modem_base.h) and
// are not repeated here.
//
// contestiatones and contestiabw are read by the variable mode (CONTESTIA)
// only; the others (Cont-8/500, ...) have their tones and bandwidth in the
// name. fldigi's fixed modes wrote theirs into these two settings when made,
// for its settings tab; a modem does not write settings, so they do not.
//
// fldigi's Contestia also read the carrier saved in the program state, the
// waterfall's, and StartAtSweetSpot/PSKsweetspot, to choose where to start in
// init(): a host sets the carrier with set_freq() right after init(), so they
// are not read here.
#ifndef _CONTESTIA_SETTINGS_H
#define _CONTESTIA_SETTINGS_H

#include "context.h"
#include "olivia_settings.h"   // olivia_fec_depth(): Contestia's is the same

struct ContestiaSettings {
	int  contestiatones = 2;            // the variable mode's tones: 2 << contestiatones (2 = 8 tones)
	int  contestiabw = 2;               // its bandwidth: 125 << contestiabw Hz (2 = 500 Hz)
	int  contestiasmargin = 8;          // receive tune margin, in tone spacings
	int  contestiasinteg = 4;           // receive sync integration period, in FEC blocks
	bool contestia8bit = false;         // (off since S4h: Contestia cannot send them) characters above 127, sent as an escape (127) and the low seven bits
	bool contestia_reset_fec = false;   // use the mode's own integration period instead (olivia_fec_depth)
	bool contestia_start_tones = true;  // a pair of tones at either edge before and after the transmission
	bool rx_lowercase = false;          // print received (and echoed) text in lower case
};

static const simpledigi::SettingDecl contestia_setting_decls[] = {
	SD_SETTING(ContestiaSettings, contestiatones, "Number of tones. Values are as follows:\n  0: 2; 1: 4; 2: 8; 3: 16; 4: 32; 5: 64; 6: 128; 7: 256"),
	SD_SETTING(ContestiaSettings, contestiabw, "Bandwidth (Hz). Values are as follows:\n  0: 125; 1: 250; 2: 500; 3: 1000; 4: 2000."),
	SD_SETTING(ContestiaSettings, contestiasmargin, "Tune margin (tone frequency spacing)"),
	SD_SETTING(ContestiaSettings, contestiasinteg, "Integration period (FEC blocks)"),
	SD_SETTING(ContestiaSettings, contestia8bit, "8-bit extended characters"),
	SD_SETTING(ContestiaSettings, contestia_reset_fec, "Force Integration (FEC) depth to be reset when new BW/Tones selected"),
	SD_SETTING(ContestiaSettings, contestia_start_tones, "Send start/stop tones"),
	SD_SETTING(ContestiaSettings, rx_lowercase, "Print Rx in lowercase for CW, RTTY, CONTESTIA and THROB"),
};
enum { CONTESTIA_SETTING_COUNT = sizeof contestia_setting_decls / sizeof *contestia_setting_decls };

#endif
