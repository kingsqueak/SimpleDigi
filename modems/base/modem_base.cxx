// modem_base.cxx -- see modem_base.h. The arithmetic is that of fldigi's
// modem class (modem.cxx), so a modem moved onto this class decodes and
// transmits exactly as before.
#include <cstring>
#include "modem_base.h"

namespace simpledigi {

const RxControls ModemBase::default_rx;

void load_settings(const SettingsSource &src, const SettingDecl *decls, int n, void *obj)
{
	for (int i = 0; i < n; i++) {
		void *p = (char *)obj + decls[i].offset;
		switch (decls[i].type) {
		case SettingDecl::BOOL: src.get(decls[i].name, *(bool *)p); break;
		case SettingDecl::INT: src.get(decls[i].name, *(int *)p); break;
		case SettingDecl::DOUBLE: src.get(decls[i].name, *(double *)p); break;
		case SettingDecl::STRING: src.get(decls[i].name, *(std::string *)p); break;
		}
	}
}

static const SettingDecl base_decls[] = {
	SD_SETTING(BaseSettings, LowFreqCutoff, "Lowest frequency a carrier may be set to (Hz)"),
	SD_SETTING(BaseSettings, HighFreqCutoff, "Highest frequency a carrier may be set to (Hz)"),
	SD_SETTING(BaseSettings, TxOffset, "Difference between RX and TX freq (rig offset)"),
	SD_SETTING(BaseSettings, StatusTimeout, "Dim or Clear timeout (seconds)"),
	SD_SETTING(BaseSettings, StatusDim, "Status (S/N and IMD) fields: dim (true) or clear (false) after the timeout"),
	SD_SETTING(BaseSettings, SquelchSignal, "The squelch also wants the host's S/N to show a signal in the modem's band"),
};

ModemBase::ModemBase(trx_mode m, const ModemContext &context) : ctx(context), mode(m)
{
	for (int i = 0; i < QUALITYDEPTH; i++) quality[i] = 0;
	memset(outbuf, 0, sizeof outbuf);
	if (ctx.settings) load_settings(*ctx.settings, base_decls, sizeof base_decls / sizeof *base_decls, &base);
}

// The base class reads its own settings here; a modem's are read too, once
// its constructor has run (it calls this at its end) and at every change.
void ModemBase::settings_changed()
{
	if (!ctx.settings) return;
	load_settings(*ctx.settings, base_decls, sizeof base_decls / sizeof *base_decls, &base);
	const SettingDecl *decls; int n; void *obj;
	own_settings(decls, n, obj);
	if (decls && obj) load_settings(*ctx.settings, decls, n, obj);
}

bool ModemBase::signal_heard()
{
	if (!heard_used || !base.SquelchSignal || !ctx.spectrum || !ctx.spectrum->measures_noise()) return true;
	const long now = ctx.spectrum->measurements();
	if (now == heard_seen) return heard_now;
	heard_seen = now;
	const double bw = heard_width() > 10.0 ? heard_width() : 10.0;
	double span = HEARD_BW_S / bw;
	span = span < HEARD_MIN_S ? HEARD_MIN_S : span > HEARD_MAX_S ? HEARD_MAX_S : span;
	for (;; span *= 2) {
		double snr = 0, sigma = 1;
		// no figure yet (before the first 64 ms): nothing is heard
		if (!ctx.spectrum->band_snr(heard_centre(), bw, span, snr, sigma)) return heard_now = false;
		if (snr > HEARD_Z * sigma) { heard_until = now + (long)(heard_hold_s / Spectrum::MEASURE_S + 0.5); break; }
		if (span >= HEARD_MAX_S) break;
		if (span * 2 > HEARD_MAX_S) span = HEARD_MAX_S / 2;
	}
	return heard_now = now <= heard_until;
}

int ModemBase::settings_table(SettingRef *out, int max)
{
	int k = 0;
	for (size_t i = 0; i < sizeof base_decls / sizeof *base_decls && k < max; i++)
		out[k++] = { &base_decls[i], (const char *)&base + base_decls[i].offset };
	const SettingDecl *decls; int n; void *obj;
	own_settings(decls, n, obj);
	for (int i = 0; decls && obj && i < n && k < max; i++)
		out[k++] = { &decls[i], (const char *)obj + decls[i].offset };
	return k;
}

void ModemBase::init()
{
	stopflag = false;
	tx_text_ended = false;
	set_reverse(rx().reverse);
}

void ModemBase::set_freq(double freq)
{
	const double lo = base.LowFreqCutoff + bandwidth / 2, hi = base.HighFreqCutoff - bandwidth / 2;
	frequency = freq < lo ? lo : freq > hi ? hi : freq;   // fldigi's CLAMP
	if (!freqlock) tx_frequency = frequency;
	if (ctx.events) ctx.events->frequency(frequency);
}

void ModemBase::set_freqlock(bool on)
{
	freqlock = on;
	set_freq(frequency);
}

void ModemBase::set_bandwidth(double bw)
{
	bandwidth = bw;
	if (ctx.events) ctx.events->bandwidth((int)bandwidth);
}

// The host says whether the operator wants the sidebands swapped; on a
// lower-sideband receiver they are swapped once already. A host with no
// spectrum service says nothing about the sideband: upper is assumed.
void ModemBase::set_reverse(bool on)
{
	const bool lsb = ctx.spectrum && !ctx.spectrum->usb();
	reverse = on ^ lsb;
}

void ModemBase::display_metric(double m)
{
	metric = m;
	if (ctx.events) ctx.events->metric(m);
}

void ModemBase::status(int slot, const char *msg, bool timed)
{
	if (ctx.events) ctx.events->status(slot, msg, timed ? base.StatusTimeout : 0.0, timed && base.StatusDim);
}

// Averages a 0-100 value over the last QUALITYDEPTH calls; by default
// returns only 100, 90, 75, 50, 25, 10 or 0, so a display does not jump.
int ModemBase::get_quality(int how) const
{
	int average = 0;
	for (int i = 0; i < QUALITYDEPTH; i++) average += quality[i];
	average /= QUALITYDEPTH;
	if (how != 0) return average;
	if (average > 90) return 100;
	if (average > 80) return 90;
	if (average > 60) return 75;
	if (average > 40) return 50;
	if (average > 20) return 25;
	if (average > 9) return 10;
	return 0;
}

int ModemBase::update_quality(int value, int how)
{
	if (value > 100) value = 100;
	else if (value < 0) value = 0;
	quality[quality_index++] = value;
	if (quality_index == QUALITYDEPTH) quality_index = 0;
	return get_quality(how);
}

} // namespace simpledigi
