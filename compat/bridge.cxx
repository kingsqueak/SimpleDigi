// bridge.cxx -- see bridge.h
#include <config.h>
#include <cstdarg>
#include <cstring>
#include <string>
#include <vector>

#include "trx.h"
#include "fl_digi.h"
#include "Viewer.h"
#include "waterfall.h"
#include "debug.h"
#include "picture.h"
#include "bridge.h"
#include "poc_c.h"

extern void callback_set_metric(double metric);

namespace simpledigi {

Modem *main_modem = 0;
TxAudio *main_tx = 0;

void main_tx_write(double *buf, int len)
{
	if (main_tx) main_tx->write(buf, len);
}

namespace {

// ---- spectrum: the waterfall stand-in ----------------------------------------
struct GlobalSpectrum : Spectrum {
	int    span_hz() const override { return IMAGE_WIDTH; }
	double power(int hz) const override { return wf ? wf->Pwr(hz) : 0.0; }
	double power_density(double f0, double bw) const override { return wf ? wf->powerDensity(f0, bw) : 0.0; }
	// As waterfall::powerDensityMaximum (compat/shim.cxx), around centre.
	double peak(double centre_hz, int nbands, const int (*bw)[2]) const override
	{
		const int carrier = (int)centre_hz;
		if (!wf || nbands < 1) return carrier;
		std::vector<int> fmax(nbands, carrier);
		std::vector<double> pnbw(nbands, 0.0);
		for (int i = 0; i < nbands; i++) {
			int lo = carrier + bw[i][0]; if (lo <= 0) lo = 0;
			int hi = carrier + bw[i][1]; if (hi > IMAGE_WIDTH) hi = IMAGE_WIDTH;
			double mx = 0;
			for (int n = lo; n < hi; n++) {
				double p = wf->Pwr(n);
				if (p > mx) { mx = p; fmax[i] = n; }
				pnbw[i] += p;
			}
			if (pnbw[i] == 0) return carrier;
		}
		int fmid = 0;
		double total = 0;
		for (int i = 0; i < nbands; i++) total += pnbw[i];
		for (int i = 0; i < nbands; i++) fmid += fmax[i] * pnbw[i] / total;
		return fmid;
	}
	bool   usb() const override { return wf ? wf->USB() : true; }
	double dial_hz() const override { return wf ? (double)wf->rfcarrier() : 0.0; }
};

// ---- events: the shim's hooks ------------------------------------------------
// Only the kinds of event a modernised modem emits so far are handed on.
// Moving a modem that emits another kind adds it here.
struct ShimEvents : EventSink {
	void text(int channel, unsigned int c, int style) override
	{
		// FSQ's monitor text: not the decoded text (compat/shim_c.cxx). Only
		// FSQ sends alert text (its settings, from its constructor, before it is
		// the main modem); control text only while FSQ runs, since CW's
		// prosigns (<BT>, <SK>) are decoded text in the control style.
		if (channel == TEXT_RX && (style == STYLE_ALTR
		    || (style == STYLE_CTRL && main_modem && main_modem->get_mode() == MODE_FSQ))) { rx_styled_char(c, style); return; }
		rx_styled_flush();
		if (channel == TEXT_RX) put_rx_char(c, style);
		else if (channel == TEXT_ECHO) put_echo_char(c, style);
		else if (channel == TEXT_SECONDARY) put_sec_char((char)c);
	}
	void status(int slot, const char *msg, double timeout_s, bool dim) override
	{
		const status_timeout a = dim ? STATUS_DIM : STATUS_CLEAR;
		if (slot == STATUS_MAIN) put_status(msg, timeout_s, a);
		else if (slot == STATUS_1) put_Status1(msg, timeout_s, a);
		else if (slot == STATUS_2) put_Status2(msg, timeout_s, a);
		else if (slot == STATUS_MODE) put_MODEstatus("%s", msg);
	}
	void metric(double m) override { callback_set_metric(m); }
	void frequency(double hz) override { put_freq(hz); }
	void bandwidth(int hz) override { put_Bandwidth(hz); }
	void phase(double ph, double quality, bool highlight) override { set_phase(ph, quality, highlight); }
	void scope(int kind, const double *data, int len, bool autoscale) override
	{
		if (kind == SCOPE_VIDEO) set_video(const_cast<double *>(data), len, autoscale);
		else set_scope(const_cast<double *>(data), len, autoscale);
	}
	void scope_xy(const std::complex<double> *data, int len) override { set_zdata(const_cast<cmplx *>(data), len); }
	void channel_char(int channel, int freq, char c) override { viewaddchr(channel, freq, c, 0); }
	void channel_clear(int channel) override { viewclearchannel(channel); }
	void log(int level, const char *func, const char *msg) override
	{
		rx_styled_flush();
		debug::log((debug::level_e)level, func, "", 0, "%s", msg);
	}
	// MFSK's and THOR's pictures: the image-row hooks (compat/include/picture.h).
	void image_start(int width, int height) override { rx_styled_flush(); put_image_start(width, height); }
	void image_row(int row, int width, const unsigned char *rgb) override { put_image_row(row, width, rgb); }
	void image_end(int rows_received, int height) override
	{
		if (kind == IMAGE_HELL) hell_image_end(rows_received);
		else put_image_end(rows_received, height);
	}
	// Hell's received columns and WEFAX's fax lines: rows of an open-ended
	// grey picture (compat/shim_c.cxx).
	int kind = IMAGE_PICTURE;   // of the picture open now
	void image_start_kind(int k, int width, int height) override
	{
		kind = k;
		if (k == IMAGE_HELL) hell_image_start(width);
		else if (k == IMAGE_FAX) fax_image_start(width);
		else image_start(width, height);
	}
	void image_row_grey(int row, int width, const unsigned char *grey) override
	{
		if (kind == IMAGE_HELL) hell_image_row(row, width, grey);
		else if (kind == IMAGE_FAX) fax_image_row(row, width, grey);
		else EventSink::image_row_grey(row, width, grey);
	}
	bool image_active() override { return kind == IMAGE_HELL ? hell_image_active() : true; }
	// NAVTEX's bulletins: the way FSQ's messages go (fl_digi.h).
	void message(const char *kind, const char *text, const char *const *fields, int nfields) override
	{
		std::vector<std::string> f;
		for (int i = 0; i < 2 * nfields; i++) f.push_back(fields[i] ? fields[i] : "");
		proto_message(kind, text ? text : "", f);
	}
	// CW's measured receive speed: the hook the engine's state rx.cwSpeed comes from.
	void cw_speed(double wpm) override { put_cwRcvWPM(wpm); }
};

struct ShimTxText : TxText {
	int next() override { return get_tx_char(); }
};

} // namespace

Spectrum &global_spectrum() { static GlobalSpectrum s; return s; }
EventSink &shim_events() { static ShimEvents s; return s; }
TxText &shim_tx_text() { static ShimTxText s; return s; }

} // namespace simpledigi
