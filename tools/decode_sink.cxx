// decode_sink.cxx -- see decode_sink.h
#include <cstdio>
#include <cstring>
#include <unistd.h>
#include "decode_sink.h"
#include "modem_api.h"

void decode_limit_hit(const char *what, const char *option)
{
	fprintf(stderr, "modem_decode: stopped: %s over the limit%s%s%s\n", what,
		option ? " (raise it with " : "", option ? option : "", option ? ")" : "");
	fflush(stderr);
	_exit(3);
}

// ---- text ---------------------------------------------------------------------
// FSQ's monitor pane (<bot>, the time, <eol>, <eot>, the settings it prints on
// a restart, alerts) comes as receive text in the control or alert style. It
// is not the decoded text: it is kept out of that and, with -v, printed on
// stderr a line at a time. Alert text only FSQ sends; control text counts as
// monitor text only while the modem is FSQ, since CW's prosigns (<BT>, <SK>)
// are decoded text in the control style.
void DecodeSink::text(int channel, unsigned int c, int style)
{
	if (channel == TEXT_RX && (style == STYLE_ALTR
	    || (style == STYLE_CTRL && modem && modem->get_mode() == MODE_FSQ))) { styled_char(c, style); return; }
	flush_styled();
	if (channel == TEXT_RX) {
		counts[RX_CHAR]++;
		if (!c) return;   // Throb sends NUL for idle symbols; a text widget shows nothing
		if (rx_text.size() >= max_text) decode_limit_hit("received text", "-maxtext");
		rx_text += (char)c;
	}
	else if (channel == TEXT_ECHO) counts[ECHO_CHAR]++;
	else if (channel == TEXT_SECONDARY) counts[SEC_CHAR]++;   // DominoEX's secondary channel
}

void DecodeSink::flush_styled()
{
	if (styled_style >= 0 && verbose)
		fprintf(stderr, "fsq monitor (%s): %s\n", styled_style == STYLE_ALTR ? "alert" : styled_style == STYLE_CTRL ? "control" : "text", styled_line.c_str());
	styled_line.clear();
	styled_style = -1;
}

void DecodeSink::styled_char(unsigned int c, int style)
{
	if (style != styled_style) flush_styled();
	styled_style = style;
	if (c == '\n') { flush_styled(); return; }
	if (styled_line.size() < 4096) styled_line += (char)c;   // bounded
}

// The multi-signal scanner's text (the "PSK browser"), bounded per channel.
void DecodeSink::channel_char(int ch, int freq, char c)
{
	counts[VIEW_CHAR]++;
	if (ch < 0 || ch >= MAX_VIEW) return;
	if (freq > 0 && freq < 4000) view_freq[ch] = freq;
	if (view_text[ch].size() >= 65536) return;
	if (c >= 32 || c == '\n') view_text[ch] += (c == '\n' ? ' ' : c);
}

void DecodeSink::channel_clear(int ch)
{
	counts[VIEW_CLEAR]++;
	if (!keep_cleared_rows || ch < 0 || ch >= MAX_VIEW || view_text[ch].empty()) return;
	if (view_cleared.size() < 4096) view_cleared.push_back({view_freq[ch], view_text[ch]});
	view_text[ch].clear();
}

// ---- status and log ---------------------------------------------------------------
void DecodeSink::status(int slot, const char *msg, double, bool)
{
	static const char *const name[4] = { "status", "status1", "status2", "mode" };
	if (slot < 0 || slot > 3 || !msg) return;
	counts[STATUS + slot]++;
	if (verbose) fprintf(stderr, "%s: %s\n", name[slot], msg);
}

void DecodeSink::log(int, const char *func, const char *msg)
{
	flush_styled();
	counts[LOG]++;
	if (verbose) fprintf(stderr, "log %s: %s\n", func, msg);
}

void DecodeSink::cw_speed(double wpm)
{
	counts[CW_SPEED]++;
	if (verbose) fprintf(stderr, "cw: %.0f wpm\n", wpm);
}

// ---- pictures ---------------------------------------------------------------------
// The last one is kept for -image: MFSK's and THOR's (and FSQ's and IFKP's) as
// they come, WEFAX's growing a line at a time; Hell's columns apart (hell).
void DecodeSink::picture_start(int width, int height)
{
	counts[IMAGE_START]++;
	image.width = width; image.height = height; image.rows = 0; image.ended = false;
	image.pictures++;
	image.rgb.assign((size_t)width * height * 3, 0);
	if (verbose) fprintf(stderr, "image: start %dx%d\n", width, height);
}

void DecodeSink::image_start(int width, int height)
{
	flush_styled();
	picture_start(width, height);
}

void DecodeSink::image_row(int row, int width, const unsigned char *rgb)
{
	counts[IMAGE_ROW]++;
	if (row < 0 || row >= image.height || width != image.width) return;
	memcpy(&image.rgb[(size_t)row * width * 3], rgb, (size_t)width * 3);
	image.rows++;
}

void DecodeSink::image_end(int rows_received, int height)
{
	if (image_kind == IMAGE_HELL) return;   // Hell's columns have no end
	counts[IMAGE_END]++;
	image.ended = true;
	if (verbose) fprintf(stderr, "image: end, %d of %d rows\n", rows_received, height);
}

void DecodeSink::image_start_kind(int kind, int width, int height)
{
	image_kind = kind;
	if (kind == IMAGE_HELL) {
		if (hell.len != width) { hell.columns.clear(); hell.len = width; }
	}
	else if (kind == IMAGE_FAX) picture_start(width, 0);
	else image_start(width, height);
}

void DecodeSink::image_row_grey(int row, int width, const unsigned char *grey)
{
	if (image_kind == IMAGE_HELL) {
		counts[HELL_COLUMN]++;
		if (width != hell.len) return;
		if (hell.columns.size() >= max_hell_columns) return;   // bounded: keep the first ones
		hell.columns.emplace_back(grey, grey + width);
	}
	else if (image_kind == IMAGE_FAX) fax_row(row, width, grey);
	else EventSink::image_row_grey(row, width, grey);
}

// A received fax grows the last picture one line at a time; at most
// max_fax_rows lines are kept.
void DecodeSink::fax_row(int row, int width, const unsigned char *grey)
{
	static const int max_fax_rows = 4000;   // a typical fax has about 1300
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

// ---- messages and identifications -------------------------------------------------
// A modem's protocol messages, one line each: line ends written as \n, then
// the fields.
void DecodeSink::message(const char *kind, const char *text, const char *const *fields, int nfields)
{
	counts[MESSAGE]++;
	if (messages.size() >= 10000) return;   // bounded
	std::string t;
	for (const char *p = text ? text : ""; *p; p++) { if (*p == '\n') t += "\\n"; else if (*p != '\r') t += *p; }
	for (int i = 0; i < nfields; i++)
		t += std::string(" [") + (fields[2 * i] ? fields[2 * i] : "") + "=" + (fields[2 * i + 1] ? fields[2 * i + 1] : "") + "]";
	messages.push_back({ kind ? kind : "", t });
}

// RSID reports one code twice when it would also switch (heard; would switch): one record.
void DecodeSink::rsid(int mode, int freq, bool eot, bool switch_requested)
{
	counts[switch_requested ? RSID_SWITCH : RSID]++;
	if (!rsid_heard.empty()) {
		rsid_event &l = rsid_heard.back();
		if (l.mode == mode && l.freq == freq && l.eot == eot) { l.switch_requested |= switch_requested; return; }
	}
	rsid_heard.push_back({ (long)mode, freq, eot, switch_requested });
}

void DecodeSink::sigid(int mode, const char *label, double freq, int confidence)
{
	counts[SIGID]++;
	sigid_marks.push_back({ (long)mode, label ? label : "", freq, confidence });
}

void DecodeSink::print_counts(FILE *f) const
{
	// fldigi's names, in the order they have always been printed
	static const char *const name[N_COUNTS] = {
		"put_rx_char", "put_echo_char", "get_tx_char", "put_status", "put_Status1",
		"put_Status2", "put_MODEstatus", "put_freq", "put_Bandwidth", "set_phase",
		"callback_set_metric", "viewaddchr", "viewclearchannel", "debug::log",
		"put_sec_char", "set_scope", "set_video", "set_zdata", "put_image_start",
		"put_image_row", "put_image_end", "put_cwRcvWPM", "notify_rsid", "init_modem",
		"note_sigid", "put_rx_data", "message" };
	fputs("UI hook calls:", f);
	for (int i = 0; i < N_COUNTS; i++) if (counts[i]) fprintf(f, " %s=%d", name[i], counts[i]);
	fputc('\n', f);
}

// ---- transmit text ------------------------------------------------------------------
int DecodeTxText::next()
{
	sink.counts[DecodeSink::TX_CHAR]++;
	if (pos < text.size()) return (unsigned char)text[pos++];
	if (after_end++ == 0) return ETX;
	if (after_end > 10000000) decode_limit_hit("calls for transmit text after its end", 0);
	return NODATA;
}
