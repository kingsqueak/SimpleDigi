// navtex_settings.h -- every setting the NAVTEX and SITOR-B modem reads.
//
// The name is fldigi's (it is the key of the settings file), and the type
// and default are those of compat/fldigi/configuration.h: modem_decode
// --check-registry compares them with the store.
//
// The settings every modem has (LowFreqCutoff, HighFreqCutoff, TxOffset,
// StatusTimeout, StatusDim) are simpledigi::BaseSettings (modem_base.h) and
// are not repeated here.
//
// fldigi's NAVTEX also read NVTX_AdifLog, NVTX_KmlLog and myLocator, to log
// each message in the logbook and to a KML file, with the station looked up
// in a station list near the operator's locator. SimpleDigi has no logbook,
// no KML feed and no station list (all three were stand-ins that dropped
// what they were given), so that code is gone and those settings are not
// read; they leave the Settings window.
#ifndef _NAVTEX_SETTINGS_H
#define _NAVTEX_SETTINGS_H

#include "context.h"

struct NavtexSettings {
	bool ITA2 = false;                  // figures case: ITA2 (else US TTY); RTTY reads it too
	int  NVTX_MinSizLoggedMsg = 0;      // a received message shorter than this is not put out
};

static const simpledigi::SettingDecl navtex_setting_decls[] = {
	SD_SETTING(NavtexSettings, ITA2, "Use ITA2 shift if true"),
	SD_SETTING(NavtexSettings, NVTX_MinSizLoggedMsg, "Minimum length of logged messages"),
};
enum { NAVTEX_SETTING_COUNT = sizeof navtex_setting_decls / sizeof *navtex_setting_decls };

#endif
