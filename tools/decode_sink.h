// decode_sink.h -- where modem_decode's modem, RSID and SigID report: the
// text, pictures, messages and identifications of one run, kept for printing
// when it ends. Until S4f this was the shim's (compat/shim.cxx, the "UI
// hooks", reached through compat/bridge.cxx); the same things are kept, the
// same way, and the same counts printed.
#ifndef SIMPLEDIGI_DECODE_SINK_H
#define SIMPLEDIGI_DECODE_SINK_H
#include <cstddef>
#include <cstdio>
#include <string>
#include <vector>
#include "context.h"
#include "hell_ocr.h"

namespace simpledigi { class Modem; }

// The program stops with status 3: one of its limits was hit (-maxtx, -maxtext).
[[noreturn]] void decode_limit_hit(const char *what, const char *option);

class DecodeSink : public simpledigi::EventSink {
public:
	bool verbose = false;              // -v: status, log, image and CW lines on stderr
	size_t max_text = 4 << 20;         // received text, characters (-maxtext)
	const simpledigi::Modem *modem = 0;   // the one this run is about (FSQ's monitor text)

	// ---- what was received
	std::string rx_text;
	double last_metric = 0, last_freq = 0;
	enum { MAX_VIEW = 128 };           // the modem's scanner channels
	int view_freq[MAX_VIEW] = {};
	std::string view_text[MAX_VIEW];
	// -scanclear: a cleared row (a different station took the channel over,
	// or its text timed out) is kept here as a row of its own, as the browser
	// showed it, instead of the channel's next text running on after it.
	bool keep_cleared_rows = false;
	struct view_row { int freq; std::string text; };
	std::vector<view_row> view_cleared;
	// The last picture received: RGB, 3 bytes a pixel.
	struct image_rx { int width = 0, height = 0, rows = 0, pictures = 0; bool ended = false; std::vector<unsigned char> rgb; };
	image_rx image;
	hell_rx hell;                      // Hell's columns, at most max_hell_columns
	size_t max_hell_columns = 200000;  // about 3 hours of Feld Hell, 20 minutes of Hell X9
	struct proto_msg { std::string kind, text; };   // FSQ's, IFKP's, NAVTEX's messages
	std::vector<proto_msg> messages;
	struct rsid_event { long mode; int freq; bool eot, switch_requested; };
	std::vector<rsid_event> rsid_heard;
	struct sigid_mark { long mode; std::string label; double freq; int conf; };
	std::vector<sigid_mark> sigid_marks;

	// How often each kind of report came, under the names of the fldigi UI
	// functions that used to take them ("UI hook calls" in the output).
	enum Count {
		RX_CHAR, ECHO_CHAR, TX_CHAR, STATUS, STATUS1, STATUS2, MODE_STATUS, FREQ,
		BANDWIDTH, PHASE, METRIC, VIEW_CHAR, VIEW_CLEAR, LOG, SEC_CHAR, SCOPE,
		VIDEO, ZDATA, IMAGE_START, IMAGE_ROW, IMAGE_END, CW_SPEED, RSID, RSID_SWITCH,
		SIGID, HELL_COLUMN, MESSAGE, N_COUNTS };
	int counts[N_COUNTS] = {};
	void print_counts(FILE *f) const;

	// FSQ's monitor line not printed yet (with -v): print it.
	void flush_styled();

	// ---- EventSink
	void text(int channel, unsigned int c, int style) override;
	void status(int slot, const char *msg, double timeout_s, bool dim) override;
	void metric(double m) override { counts[METRIC]++; last_metric = m; }
	void frequency(double hz) override { counts[FREQ]++; last_freq = hz; }
	void bandwidth(int) override { counts[BANDWIDTH]++; }
	void phase(double, double, bool) override { counts[PHASE]++; }
	void scope(int kind, const double *, int, bool) override { counts[kind == SCOPE_VIDEO ? VIDEO : SCOPE]++; }
	void scope_xy(const std::complex<double> *, int) override { counts[ZDATA]++; }
	void channel_char(int channel, int freq, char c) override;
	void channel_clear(int channel) override;
	void log(int level, const char *func, const char *msg) override;
	void image_start(int width, int height) override;
	void image_row(int row, int width, const unsigned char *rgb) override;
	void image_end(int rows_received, int height) override;
	void image_start_kind(int kind, int width, int height) override;
	void image_row_grey(int row, int width, const unsigned char *grey) override;
	void message(const char *kind, const char *text, const char *const *fields, int nfields) override;
	void cw_speed(double wpm) override;
	void rsid(int mode, int freq, bool eot, bool switch_requested) override;
	void sigid(int mode, const char *label, double freq, int confidence) override;

private:
	int image_kind = IMAGE_PICTURE;    // of the picture open now
	std::string styled_line;           // FSQ's monitor text, a line at a time
	int styled_style = -1;
	void styled_char(unsigned int c, int style);
	void picture_start(int width, int height);
	void fax_row(int row, int width, const unsigned char *grey);
};

// Transmit text from a string: the text, then ETX once, then NODATA (the rule
// of simpledigi::TxText). NAVTEX reads until NODATA; answering ETX for ever
// made it build an endless string (2026-12-01: tens of GB). The calls after
// the end are capped too.
class DecodeTxText : public simpledigi::TxText {
public:
	explicit DecodeTxText(DecodeSink &s) : sink(s) {}
	std::string text;
	int next() override;
private:
	DecodeSink &sink;
	size_t pos = 0, after_end = 0;
};

#endif
