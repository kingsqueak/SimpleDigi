// shim_c.cxx -- the UI hooks of the Group C modems (Hell, FSQ, IFKP, WEFAX).
//
// Kept apart from compat/shim.cxx so that work on the engine host and on
// these modems does not touch the same file. Same rules as there: each hook
// calls the engine's sink when one is installed (compat/hooksink.h), and
// otherwise keeps what modem_decode needs, bounded.
#include <config.h>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>

#include "configuration.h"
#include "fl_digi.h"
#include "confdialog.h"
#include "testsigs.h"
#include "poc.h"
#include "poc_c.h"
#include "hooksink.h"

namespace poc {
	hell_rx hell;
	size_t max_hell_columns = 200000;   // about 3 hours of Feld Hell, 20 minutes of Hell X9
	std::vector<proto_msg> proto_msgs;
	int calls_c[N_HOOKS_C];
	const char *hook_names_c[N_HOOKS_C] = { "put_rx_data", "-", "message", "display_fsq_rx_text", "display_fsq_mon_text", "fsq queue line", "enableSELCAL", "activate_ifkp_image_item", "activate_wefax_image_item" };
}
using namespace poc;
#define HOOK_C(n) calls_c[n]++

// ---- Hell -----------------------------------------------------------------------
// feld.cxx calls put_rx_data once a received column (SimpleDigi change; fldigi
// called it HellRcvWidth times to widen the picture). data holds the previous
// column, then the new one: fldigi stacks the two so that a character cut by
// the column phase is still seen whole. Only the new column leaves here; a
// display can stack it with the one before.
static Raster raster;
Raster *FHdisp = &raster;
static PocValuator w_sldrHellBW;
Fl_Value_Slider2 *sldrHellBW = &w_sldrHellBW;

void put_rx_data(int *data, int len)
{
	HOOK_C(0);
	int n = len / 2;
	if (n < 1 || n > 4096) return;
	unsigned char col[4096];
	for (int i = 0; i < n; i++) {
		int v = data[n + i];
		col[i] = (unsigned char)(v < 0 ? 0 : v > 255 ? 255 : v);
	}
	if (simpledigi::hook_sink) {
		static int width = 0, row = 0;
		if (width != n || !simpledigi::hook_sink->image_active()) {   // first column, the column height setting changed, or the sink ended the picture
			if (width && simpledigi::hook_sink->image_active()) simpledigi::hook_sink->image_end(row, 0);
			width = n; row = 0;
			simpledigi::hook_sink->image_start_kind(simpledigi::HookSink::IMAGE_HELL, n, 0);
		}
		simpledigi::hook_sink->image_row_grey(row++, n, col);
		return;
	}
	if (hell.len != n) { hell.columns.clear(); hell.len = n; }
	if (hell.columns.size() >= max_hell_columns) return;   // bounded: keep the first ones
	hell.columns.emplace_back(col, col + n);
}

// ---- protocol messages (FSQ, IFKP) ---------------------------------------------
// The modem's protocol logic (who called, which trigger) stays in the modem;
// what it wants shown or done arrives here as a message (hooksink.h).
void proto_message(const char *kind, const std::string &text, const std::vector<std::string> &fields)
{
	HOOK_C(2);
	if (simpledigi::hook_sink) {
		std::vector<const char *> f;
		for (const std::string &x : fields) f.push_back(x.c_str());
		simpledigi::hook_sink->message(kind, text.c_str(), f.data(), (int)f.size() / 2);
		return;
	}
	if (proto_msgs.size() >= 10000) return;   // bounded
	std::string t;   // one line: line ends written as \n
	for (char c : text) { if (c == '\n') t += "\\n"; else if (c != '\r') t += c; }
	for (size_t i = 0; i + 1 < fields.size(); i += 2) t += " [" + fields[i] + "=" + fields[i + 1] + "]";
	proto_msgs.push_back({ kind, t });
}

static const char *fsq_style(int style)
{
	switch (style) {
	case FTextBase::FSQ_DIR: return "directed";
	case FTextBase::FSQ_UND: return "undirected";
	case FTextBase::ALTR:    return "alert";
	case FTextBase::CTRL:    return "control";
	case FTextBase::FSQ_TX:  return "tx";
	default:                 return "text";
	}
}

// FSQ's main pane: directed messages to this station (and, with "directed"
// off, all text). Each call is one piece of text: a message event.
void display_fsq_rx_text(std::string text, int style)
{
	HOOK_C(3);
	proto_message("fsq.rx", text, { "style", fsq_style(style) });
}

// FSQ's monitor pane: the received characters go to the receive text in the
// modem (put_rx_char); what arrives here is markers (<bot>, time, <eol>,
// <eot>), the modem's settings dump, alerts, and the characters it sends.
void display_fsq_mon_text(std::string text, int style)
{
	HOOK_C(4);
	if (style == FTextBase::FSQ_TX) {
		for (unsigned char c : text) put_echo_char(c);
		return;
	}
	if (simpledigi::hook_sink) {   // markers: text with their style (a display may dim or hide them)
		for (unsigned char c : text) simpledigi::hook_sink->text(simpledigi::HookSink::TEXT_RX, c, style);
		return;
	}
	if (verbose) fprintf(stderr, "fsq monitor (%s): %s\n", fsq_style(style), text.c_str());
}

// the transmit queue line ("SEND: ...") and its clearing: the events say it already
void write_fsq_que(std::string) { HOOK_C(5); }
void fsq_que_clear() { HOOK_C(5); }

// SELCAL: "ACTIVE" (answer directed messages) or "ASLEEP" (only '*' wakes it).
// Starts active, as fldigi's button does.
static PocSwitch w_btn_SELCAL;   // starts at 1
PocSwitch *btn_SELCAL = &w_btn_SELCAL;
void enableSELCAL() { HOOK_C(6); w_btn_SELCAL.value(1); }

// UTC date and time strings (fldigi's tod_clock.cxx)
static char ztbuf[32];
static void zfill()
{
	time_t t = time(0);
	strftime(ztbuf, sizeof ztbuf, "%Y%m%d %H%M%S", gmtime(&t));
}
const char *zdate(void) { zfill(); ztbuf[8] = 0; return ztbuf; }
const char *ztime(void) { zfill(); return ztbuf + 9; }
const char *zshowtime(void) { zfill(); ztbuf[13] = 0; return ztbuf + 9; }

// fldigi's temp folder: FSQ writes its heard and audit logs there when they are
// switched on (settings fsq_enable_heard_log, fsq_enable_audit_log; off by
// default). Empty: the current folder.
std::string TempDir;

// ---- IFKP ------------------------------------------------------------------------
void activate_ifkp_image_item(bool) { HOOK_C(7); }   // the "send picture" menu item
static PocWidget w_btnOffsetOn;
PocWidget *btnOffsetOn = &w_btnOffsetOn;
static PocOffset w_ctrl_freq_offset;
PocOffset *ctrl_freq_offset = &w_ctrl_freq_offset;

// ---- WEFAX -----------------------------------------------------------------------
void activate_wefax_image_item(bool) { HOOK_C(8); }   // the picture menu items

// modem_decode only (no engine): a received fax grows the last picture one
// line at a time; at most max_fax_rows lines are kept.
static const int max_fax_rows = 4000;   // a typical fax has about 1300
void wefax_fax_row_store(int row, int width, const unsigned char *grey)
{
	image_rx &im = image;
	if (im.width != width || row >= max_fax_rows) return;
	if (row >= im.height) {
		im.height = row + 1;
		im.rgb.resize((size_t)im.width * im.height * 3, 255);
	}
	unsigned char *p = &im.rgb[(size_t)row * width * 3];
	for (int i = 0; i < width; i++) p[3 * i] = p[3 * i + 1] = p[3 * i + 2] = grey[i];
	im.rows++;
}

// fldigi's debug.cxx: LOG_PERROR (a failed system call with errno). WEFAX
// uses it; it was missing, which only the Linux link noticed.
#include <cerrno>
#include "debug.h"
void debug::elog(const char *func, const char *srcf, int line, const char *text)
{
	debug::log(debug::ERROR_LEVEL, func, srcf, line, "%s: %s", text, strerror(errno));
}
