// fsq_settings.h -- every setting the FSQ modem reads.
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
// - fsq_sounder: a transmission every 1 to 60 minutes. fldigi's modem ran it
//   from a thread of its own; here the modem never transmits by itself, and
//   a sounder is the host's to run.
// - fsq_notify_time_out: how long fldigi's notifier window stayed open for a
//   '|' alert. The alert is a message event; how long it shows is the client's.
// - fsq_enable_heard_log, fsq_heard_log, fsq_enable_audit_log,
//   fsq_audit_log: two log files in fldigi's temp folder. They were written
//   only where the host had set that folder (TempDir), and no host did; the
//   heard and message events carry what they held. Files are the host's.
// - fsq_img_filter, fsq_show_monitor, fsq_fastavg, fsq_time_out: fldigi's own
//   FSQ did not read them either.
#ifndef _FSQ_SETTINGS_H
#define _FSQ_SETTINGS_H

#include <string>
#include "context.h"

struct FsqSettings {
	double fsqbaud = 4.5;           // 1.5, 2, 3, 4.5 or 6 baud ('>' and '<' from a station change it for this modem)
	int    fsqhits = 3;             // a symbol needs this many blocks in a row on the same tone
	int    fsq_movavg = 4;          // moving average of each tone bin (1 to 15 blocks)
	bool   fsq_directed = true;     // (on since S4h) send "call:crc" (directed); off: plain text with the call only
	bool   fsq_lowercase = true;    // (on since S4h) the station's call, as triggers are matched, in lower case
	int    fsq_heard_aging = 0;     // drop heard stations after 0 never, 1 1 min, 2 5, 3 10, 4 20, 5 30, 6 60, 7 90, 8 120 min
	bool   add_fsq_msg_dt = true;   // a received '#' message begins with the date and time
	bool   always_append = true;    // a '#' message is appended to its file (else it replaces it)
	std::string fsqQTCtext;             // (empty since S4h) the answer to '&'
	std::string myCall = "";        // this station
	std::string myQth = "";         // the answer to '@'
};

static const simpledigi::SettingDecl fsq_setting_decls[] = {
	SD_SETTING(FsqSettings, fsqbaud, "6, 4.5, 3 or 2 baud"),
	SD_SETTING(FsqSettings, fsqhits, "3 / 6"),
	SD_SETTING(FsqSettings, fsq_movavg, "size of moving average filter for bin filtering"),
	SD_SETTING(FsqSettings, fsq_directed, "FSQCALL directed mode"),
	SD_SETTING(FsqSettings, fsq_lowercase, "convert operator MYCALL to lower case for directed call triggers"),
	SD_SETTING(FsqSettings, fsq_heard_aging, "Heard list aging: 0 never, 1 1 min, 2 5, 3 10, 4 20, 5 30 minutes, ..."),
	SD_SETTING(FsqSettings, add_fsq_msg_dt, "Add date-time stamp to each # type received message"),
	SD_SETTING(FsqSettings, always_append, "Enable to always append # directive messages to named file"),
	SD_SETTING(FsqSettings, fsqQTCtext, "QTC text string"),
	SD_SETTING(FsqSettings, myCall, "Station callsign"),
	SD_SETTING(FsqSettings, myQth, "Operator QTH"),
};

#endif
