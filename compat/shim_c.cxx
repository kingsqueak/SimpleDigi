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
	// 3-6: FSQ's panes, queue line and SELCAL button, which left with S4b
	const char *hook_names_c[N_HOOKS_C] = { "put_rx_data", "-", "message", "-", "-", "-", "-", "activate_ifkp_image_item", "activate_wefax_image_item" };
}
using namespace poc;
#define HOOK_C(n) calls_c[n]++

// ---- Hell -----------------------------------------------------------------------
// The modernised Hell modem sends each received column as a row of an
// open-ended grey picture (feld::put_rx_data); the bridge hands those events
// here. With a hook sink (an engine running the shim) they go on to it;
// without one (modem_decode) the columns are kept for -ocr and -image.
// The first hook count, "put_rx_data", counts the columns, as it did when
// the modem called that hook.
void hell_image_start(int width)
{
	if (simpledigi::hook_sink) { simpledigi::hook_sink->image_start_kind(simpledigi::HookSink::IMAGE_HELL, width, 0); return; }
	if (hell.len != width) { hell.columns.clear(); hell.len = width; }
}

void hell_image_row(int row, int width, const unsigned char *col)
{
	HOOK_C(0);
	if (simpledigi::hook_sink) { simpledigi::hook_sink->image_row_grey(row, width, col); return; }
	if (width != hell.len) return;
	if (hell.columns.size() >= max_hell_columns) return;   // bounded: keep the first ones
	hell.columns.emplace_back(col, col + width);
}

void hell_image_end(int rows)
{
	if (simpledigi::hook_sink) simpledigi::hook_sink->image_end(rows, 0);
}

bool hell_image_active()
{
	return simpledigi::hook_sink ? simpledigi::hook_sink->image_active() : true;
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

// ---- receive text in the control or alert style ---------------------------------
// FSQ's monitor pane (<bot>, the time, <eol>, <eot>, the settings it prints
// on a restart, alerts) reaches the bridge as receive text with the control
// or alert style; the bridge sends it here while the modem is FSQ. An engine gets it as text with its style (a display may dim
// or hide it). It is not the decoded text: modem_decode keeps it out of that
// and, with -v, prints it on stderr a line at a time. (Until S4b FSQ called
// display_fsq_mon_text, which printed each piece it was handed.)
static std::string styled_line;
static int styled_style = -1;
static const char *style_name(int style)
{
	return style == FTextBase::ALTR ? "alert" : style == FTextBase::CTRL ? "control" : "text";
}
void rx_styled_flush()
{
	if (styled_style >= 0 && verbose) fprintf(stderr, "fsq monitor (%s): %s\n", style_name(styled_style), styled_line.c_str());
	styled_line.clear();
	styled_style = -1;
}
void rx_styled_char(unsigned int c, int style)
{
	if (simpledigi::hook_sink) { simpledigi::hook_sink->text(simpledigi::HookSink::TEXT_RX, c, style); return; }
	if (style != styled_style) rx_styled_flush();
	styled_style = style;
	if (c == '\n') { rx_styled_flush(); return; }
	if (styled_line.size() < 4096) styled_line += (char)c;   // bounded
}

// UTC date and time strings (fldigi's tod_clock.cxx), for IFKP
static char ztbuf[32];
static void zfill()
{
	time_t t = time(0);
	strftime(ztbuf, sizeof ztbuf, "%Y%m%d %H%M%S", gmtime(&t));
}
const char *zdate(void) { zfill(); ztbuf[8] = 0; return ztbuf; }
const char *ztime(void) { zfill(); return ztbuf + 9; }

// fldigi's temp folder: IFKP writes its heard and audit logs there when they
// are switched on (settings ifkp_enable_heard_log, ifkp_enable_audit_log) and
// this is set, which no host does.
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
