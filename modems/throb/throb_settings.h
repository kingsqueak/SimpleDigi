// throb_settings.h -- every setting the Throb modem reads.
//
// The name is fldigi's (it is the key of the settings file), and the type
// and default are those of compat/fldigi/configuration.h: modem_decode
// --check-registry compares them with the store.
//
// The settings every modem has (LowFreqCutoff, HighFreqCutoff, TxOffset,
// StatusTimeout, StatusDim) are simpledigi::BaseSettings (modem_base.h) and
// are not repeated here.
//
// fldigi's Throb also read the sweet spot settings and the carrier saved in
// the program state, to choose where to start in init(): a host sets the
// carrier with set_freq() right after init(), so they are not read here.
#ifndef _THROB_SETTINGS_H
#define _THROB_SETTINGS_H

#include "context.h"

struct ThrobSettings {
	bool rx_lowercase = false;   // print received (and echoed) text in lower case
};

static const simpledigi::SettingDecl throb_setting_decls[] = {
	SD_SETTING(ThrobSettings, rx_lowercase, "Print Rx in lowercase for CW, RTTY, CONTESTIA and THROB"),
};
enum { THROB_SETTING_COUNT = sizeof throb_setting_decls / sizeof *throb_setting_decls };

#endif
