// ifkp_settings.h -- every setting the IFKP modem reads.
//
// The name is fldigi's (it is the key of the settings file), and the type
// and default are those of compat/fldigi/configuration.h: modem_decode
// --check-registry compares them with the store.
//
// The settings every modem has (LowFreqCutoff, HighFreqCutoff, TxOffset,
// StatusTimeout, StatusDim) are simpledigi::BaseSettings (modem_base.h) and
// are not repeated here.
//
// Not read here any more:
// - myCall and ifkp_lowercase: fldigi's IFKP copied the call, in lower case
//   if asked, into a member that nothing read (its macros used the setting).
// - ifkp_enable_heard_log, ifkp_heard_log, ifkp_enable_audit_log,
//   ifkp_audit_log: two log files in fldigi's temp folder. They were written
//   only where the host had set that folder (TempDir), and no host did; the
//   heard events and the receive text carry what they held. Files are the
//   host's, as for FSQ.
// - ifkp_avatar_image_file, operCall and the avatar folder: fldigi loaded the
//   avatar it sends from a file (a macro, m_ifkp_send_avatar); a host hands
//   the picture to ifkp::send_avatar() or send_picture() (59 x 74) instead.
// - The sweet spot settings and the waterfall's carrier, which chose where the
//   modem started: the host sets the carrier with set_freq() after init().
// - ifkp_lowercase_call and the transmit filter setting: fldigi's IFKP did
//   not read them either.
#ifndef _IFKP_SETTINGS_H
#define _IFKP_SETTINGS_H

#include "context.h"

struct IfkpSettings {
	int    ifkp_baud = 1;           // 0: 0.5x speed (symbols twice as long), 1: normal, 2: 2x speed
	bool   ifkp_freqlock = true;    // receive and transmit at 1500 Hz whatever the carrier
};

static const simpledigi::SettingDecl ifkp_setting_decls[] = {
	SD_SETTING(IfkpSettings, ifkp_baud, "1, 2, 3"),
	SD_SETTING(IfkpSettings, ifkp_freqlock, "0 - NO, 1 - YES\nAlways t/r at 1500 Hz"),
};

#endif
