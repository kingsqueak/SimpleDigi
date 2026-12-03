// wefax_settings.h -- every setting the WEFAX modems (IOC 576, IOC 288) read.
//
// The name is fldigi's (it is the key of the settings file), and the type
// and default are those of compat/fldigi/configuration.h: modem_decode
// --check-registry compares them with the store.
//
// The settings every modem has (LowFreqCutoff, HighFreqCutoff, TxOffset,
// StatusTimeout, StatusDim) are simpledigi::BaseSettings (modem_base.h) and
// are not repeated here. AFC is the decoder's receive control (rx().afc).
//
// Not read here: fldigi's other WEFAX settings belong to its picture windows
// (wefax_slant, wefax_autocenter, WEFAX_NoiseMargin, WEFAX_NoiseThreshold,
// wefax_auto_after, wefax_align_stop, wefax_align_rows, WEFAX_HideTx) or to
// its files (wefax_save_dir, wefax_load_dir): display work and files are the
// host's.
#ifndef _WEFAX_SETTINGS_H
#define _WEFAX_SETTINGS_H

#include "context.h"

struct WefaxSettings {
	int    WEFAX_Center = 1900;          // the fax carrier, audio Hz: the modem receives and sends there
	int    WEFAX_Shift = 800;            // black to white, Hz (100 to 1000; otherwise 800)
	int    wefax_filter = 0;             // receive filter: 0 narrow, 1 medium, 2 wide (others: 0)
	double wefax_correlation = 0.05;     // line-to-line correlation below which a fax ends
	int    wefax_correlation_rows = 15;  // lines the correlation is averaged over
	int    WEFAX_MaxRows = 4000;         // a received fax ends at this many lines
	bool   WEFAX_AdifLog = false;        // report each received fax as a log record (wefax.log)
	int    wefax_lpm_288 = 3;            // lines a minute, IOC 288: 0 = 240, 1 = 120, 2 = 90, 3 = 60
	int    wefax_lpm_576 = 1;            // lines a minute, IOC 576: the same indices
};

static const simpledigi::SettingDecl wefax_setting_decls[] = {
	SD_SETTING(WefaxSettings, WEFAX_Center, "Signal centered on freq (Standard 1900Hz)"),
	SD_SETTING(WefaxSettings, WEFAX_Shift, "Shift (Standard 800Hz)"),
	SD_SETTING(WefaxSettings, wefax_filter, "Input filter for image reception"),
	SD_SETTING(WefaxSettings, wefax_correlation, "Threshold level for signal detection"),
	SD_SETTING(WefaxSettings, wefax_correlation_rows, "Compute correlation on NN (2 ... 25)"),
	SD_SETTING(WefaxSettings, WEFAX_MaxRows, "Received fax maximum number of rows\n1200 rows standard for IOC576 transmission."),
	SD_SETTING(WefaxSettings, WEFAX_AdifLog, "Logs wefax file names in Adif log file"),
	SD_SETTING(WefaxSettings, wefax_lpm_288, "default lines per minute, 3 = 60, 2 = 90, 1 = 120, 0 = 240"),
	SD_SETTING(WefaxSettings, wefax_lpm_576, "default lines per minute, 3 = 60, 2 = 90, 1 = 120, 0 = 240"),
};

#endif
