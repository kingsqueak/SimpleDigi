// scamp_settings.h -- every setting the SCAMP modem reads.
//
// The names are fldigi's (they are the keys of the settings file), and the
// type and default of each are those of compat/fldigi/configuration.h:
// modem_decode --check-registry compares them with the store.
//
// The settings every modem has (LowFreqCutoff, HighFreqCutoff, TxOffset,
// StatusTimeout, StatusDim) are simpledigi::BaseSettings (modem_base.h) and
// are not repeated here.
//
// SCAMP no longer reads any RTTY setting: fldigi's SCAMP carried a copy of
// RTTY's signal browser (view_scamp) that read them, but never made one.
#ifndef _SCAMP_SETTINGS_H
#define _SCAMP_SETTINGS_H

#include "context.h"

struct ScampSettings {
	int ScampResync = 0;   // resync frames sent before each character, 0-9
	int ScampRepeat = 1;   // times each frame is sent, 1-9
};

static const simpledigi::SettingDecl scamp_setting_decls[] = {
	SD_SETTING(ScampSettings, ScampResync, "SCAMP Resync Frames 0-9"),
	SD_SETTING(ScampSettings, ScampRepeat, "SCAMP Repeat Frames 1-9"),
};
enum { SCAMP_SETTING_COUNT = sizeof scamp_setting_decls / sizeof *scamp_setting_decls };

#endif
