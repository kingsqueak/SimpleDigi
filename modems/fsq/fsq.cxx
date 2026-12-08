// ----------------------------------------------------------------------------
// fsq.cxx  --  fsq modem
//
// Copyright (C) 2015
//		Dave Freese, W1HKJ
//
// This file is part of fldigi.
//
// Fldigi is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// Fldigi is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with fldigi.  If not, see <http://www.gnu.org/licenses/>.
// ----------------------------------------------------------------------------

#include <config.h>
#include "tcidigi_version.h"

#include <stdlib.h>
#include <string>
#include <string_view>
#include <cstring>
#include <sstream>
#include <iomanip>
#include <cmath>
#include <vector>

#include "fsq.h"
#include "complex.h"
#include "misc.h"
#include "ascii.h"

#include "fsq_varicode.cxx"

// SimpleDigi: text styles, as fldigi's text panes had them (FTextBase); the
// first five are the event sink's (context.h).
enum { FSQ_STYLE_RECV = simpledigi::EventSink::STYLE_RECV, FSQ_STYLE_CTRL = simpledigi::EventSink::STYLE_CTRL,
       FSQ_STYLE_ALTR = simpledigi::EventSink::STYLE_ALTR, FSQ_STYLE_TX = 5, FSQ_STYLE_DIR, FSQ_STYLE_UND };

// FLTK's fl_filename_name: the file-name part of a path, / or \ separated
static const char *fl_filename_name(const char *n)
{
	if (!n) return n;
	const char *p = n;
	for (const char *q = n; *q; q++) if (*q == '/' || *q == '\\') p = q + 1;
	return p;
}


#define SQLFILT_SIZE 64

#define NIT std::string::npos
#define txcenterfreq  1500.0

// SimpleDigi: fldigi's fsq::symlen was one static for every FSQ modem; it is
// the base class's symlen now (set by adjust_for_speed).

static const char *FSQBOL = " \n";
static const char *FSQEOL = "\n ";
static const char *FSQEOT = "  \b  ";
static const char *fsq_lf = "\n";
static const char *fsq_bot = "<bot>";
static const char *fsq_eol = "<eol>";
static const char *fsq_eot = "<eot>";

#include "fsq-pic.cxx"

// SimpleDigi: fldigi showed a notifier window; here the alert is an event.
// (Its time out, fsq_notify_time_out, is the client's.)
void fsq::post_alert(std::string s1, std::string s2)
{
	if (!s2.empty()) {
		send_ack(s2);
	}
	fsq_event(FSQ_EV_ALERT, "", s1);
	display_fsq_mon_text(s1, FSQ_STYLE_ALTR);
}

// SimpleDigi: what fldigi did outside the modem, as events.
// fldigi's FSQ wrote to its own windows (the FSQ receive pane, the monitor
// pane, the heard list widget, a notifier, a transmit queue) and to files in
// its temp folder. Here the protocol logic stays in the modem (who called,
// which trigger, what to answer) and everything it wants done outside it is
// a message event on its sink (compat/HOOKS.md, FSQ):
//   fsq.rx           the line for the FSQ pane; style: directed, alert, ...
//   fsq.reply        what the protocol answers: to, delayS
//   fsq.alert        a '|' message
//   fsq.file         a '#' message to store: from, name, append
//   fsq.fileRequest  a '+' request to send a file back: from, name, relay
//   fsq.imageSend    a picture follows the next transmission (its header)
// The monitor pane's markers (<bot>, the time, <eol>, <eot>), the settings it
// prints on a restart and alerts are receive text with the control or alert
// style; the characters it sends, echo text.
static const char *fsq_style(int style)
{
	switch (style) {
	case FSQ_STYLE_DIR:  return "directed";
	case FSQ_STYLE_UND:  return "undirected";
	case FSQ_STYLE_ALTR: return "alert";
	case FSQ_STYLE_CTRL: return "control";
	case FSQ_STYLE_TX:   return "tx";
	default:             return "text";
	}
}

void fsq::fsq_event(int kind, const std::string &call, const std::string &text,
                    const std::string &a, const std::string &b)
{
	if (!ctx.events) return;
	std::string append = b == "append" ? "1" : "0", delay = b.empty() ? "0" : b;
	switch (kind) {
	case FSQ_EV_REPLY: {
		const char *f[] = { "to", call.c_str(), "delayS", delay.c_str() };
		ctx.events->message("fsq.reply", text.c_str(), f, 2);
		break; }
	case FSQ_EV_ALERT:
		ctx.events->message("fsq.alert", text.c_str(), 0, 0);
		break;
	case FSQ_EV_FILE_SAVE: {
		const char *f[] = { "from", call.c_str(), "name", a.c_str(), "append", append.c_str() };
		ctx.events->message("fsq.file", text.c_str(), f, 3);
		break; }
	case FSQ_EV_FILE_REQUEST: {
		const char *f[] = { "from", call.c_str(), "name", a.c_str(), "relay", b.c_str() };
		ctx.events->message("fsq.fileRequest", text.c_str(), f, 3);
		break; }
	case FSQ_EV_IMAGE_SEND:
		ctx.events->message("fsq.imageSend", text.c_str(), 0, 0);
		break;
	}
}

// FSQ's main pane: directed messages to this station. Each call is one piece
// of text: a message event.
void fsq::display_fsq_rx_text(std::string text, int style)
{
	if (!ctx.events) return;
	const char *f[] = { "style", fsq_style(style) };
	ctx.events->message("fsq.rx", text.c_str(), f, 1);
}

// FSQ's monitor pane: the received characters are the receive text
// (write_rx_mon_char); what comes here is markers, the settings, alerts
// (receive text with their style: a display may dim or hide them) and the
// characters sent (echo text).
void fsq::display_fsq_mon_text(std::string text, int style)
{
	if (style == FSQ_STYLE_TX) {
		for (unsigned char c : text) put_echo_char(c);
		return;
	}
	for (unsigned char c : text) put_rx_char(c, style);
}

// The time of day for the heard list, the monitor's stamps and '#' messages:
// the audio's, when the host keeps a clock (fldigi: the computer's).
time_t fsq::now_utc() const
{
	double ms = ctx.clock ? ctx.clock->block_ms() : 0;
	return ms > 0 ? (time_t)(ms / 1000) : time(0);
}

static std::string zstring(time_t t, const char *fmt)
{
	char buf[32];
	struct tm tm;
#ifdef _WIN32
	gmtime_s(&tm, &t);
#else
	gmtime_r(&t, &tm);
#endif
	strftime(buf, sizeof buf, fmt, &tm);
	return buf;
}

// nibbles table used for fast conversion from tone difference to symbol


//static int nibbles[199];
void fsq::init_nibbles()
{
	int nibble = 0;
	for (int i = 0; i < 199; i++) {
		nibble = floor(0.5 + (i - 99)/3.0);
		// allow for wrap-around (33 tones for 32 tone differences)
		if (nibble < 0) nibble += 33;
		if (nibble > 32) nibble -= 33;
		// adjust for +1 symbol at the transmitter
		nibble--;
		nibbles[i] = nibble;
	}
}


void fsq::write_rx_mon_char(int ch)
{
	int ach = ch & 0xFF;
	// SimpleDigi: with "directed" off fldigi also copied every character to
	// the FSQ pane; here that text is the receive text (below), once.
	// SimpleDigi: the monitor's received characters are the receive text
	put_rx_char(ach, FSQ_STYLE_RECV);
}

void fsq::write_mon_tx_char(int ch)
{
	int ach = ch & 0xFF;

	display_fsq_mon_text(fsq_ascii[ach], FSQ_STYLE_TX);
	if (ach == '\n')
		display_fsq_mon_text(fsq_lf, FSQ_STYLE_TX);
}

void fsq::printit(double speed, int bandwidth, int symlen, int bksize, int peak_hits, int tone)
{
	std::ostringstream it;
	it << "\nSpeed.......... " << speed     << "\nBandwidth...... " << bandwidth;
	it << "\nSymbol length.. " << symlen    << "\nBlock size..... " << bksize;
	it << "\nMinimum Hits... " << peak_hits << "\nBasetone....... " << tone << "\n";
	display_fsq_mon_text(it.str(), FSQ_STYLE_ALTR);
}

void fsq::own_settings(const simpledigi::SettingDecl *&decls, int &n, void *&obj)
{
	decls = fsq_setting_decls;
	n = sizeof fsq_setting_decls / sizeof *fsq_setting_decls;
	obj = &cfg;
}

// The speed '>' and '<' changed is the setting's again.
void fsq::settings_changed()
{
	simpledigi::ModemBase::settings_changed();
	baud = cfg.fsqbaud;
}

static int movavg_limit(int n) { return n < 1 ? 1 : n > MOVAVGLIMIT ? MOVAVGLIMIT : n; }

fsq::fsq(trx_mode md, const simpledigi::ModemContext &context)
	: simpledigi::ModemBase(md, context), heard(context.events, "FSQ"), picRx(context.events)
{
	settings_changed();		// reads cfg: before anything uses a setting

	simpledigi::ModemBase::set_freq(1500); // default Rx/Tx center frequency

	samplerate = SR;
	// SimpleDigi: read before anything set them in fldigi, on its zeroed heap
	speed = 0;
	bandwidth = 0;
	prev_peak = prev_symbol = 0;
	b_bot = b_eol = b_eot = false;
	send_bot = send_eot = false;
	tone = prevtone = 0;
	image_mode = 0;
	picW = picH = row = col = rgb = pixelnbr = 0;
	byte = 0; picf = picpeak = 0;
	tx_pixel = 0; tx_pixelnbr = 0;
	pixel = amplitude = 0;
	image_counter = 0;
	RXspp = TXspp = 10;
	state = TEXT;
	memset(lfpair, 0, sizeof lfpair); strcpy(lfpair, "01");
	memset(bstrng, 0, sizeof bstrng); strcpy(bstrng, "012");
	memset(szestimate, 0, sizeof szestimate);
	memset(fft_data, 0, sizeof fft_data);
	memset(tones, 0, sizeof tones);

	fft = new g_fft<double>(FFTSIZE);
	snfilt = new Cmovavg(SQLFILT_SIZE);

	noisefilt = new Cmovavg(32);
	sigfilt = new Cmovavg(8);

//	baudfilt = new Cmovavg(3);
	movavg_size = movavg_limit(cfg.fsq_movavg);
	for (int i = 0; i < NUMBINS; i++) binfilt[i] = new Cmovavg(movavg_size);
	spacing = 3;
	txphase = 0;
	basetone = 333;

	picfilter = new C_FIR_filter();
	picfilter->init_lowpass(257, 1, 500.0 / samplerate);
	phase = 0;
	phidiff = 2.0 * M_PI * frequency / samplerate;
	prevz = cmplx(0,0);

	bkptr = 0;
	peak_counter = 0;
	peak = last_peak = 0;
	max = 0;
	curr_nibble = prev_nibble = 0;
	s2n = 0;
	ch_sqlch_open = false;
	metric = 0;
	memset(rx_stream, 0, sizeof(rx_stream));
	rx_text.clear();

	for (int i = 0; i < BLOCK_SIZE; i++)
		a_blackman[i] = blackman(1.0 * i / BLOCK_SIZE);

	fsq_tx_image = false;

	init_nibbles();

	heard.start_aging(now_utc());	// fldigi: an FLTK timer

	show_mode();

	restart();
}

fsq::~fsq()
{
	delete fft;
	delete snfilt;

	delete sigfilt;
	delete noisefilt;

	for (int i = 0; i < NUMBINS; i++)
		delete binfilt[i];
//	delete baudfilt;
	delete picfilter;
};

void  fsq::tx_init()
{
	tone = prevtone = 0;
	txphase = 0;
	send_bot = true;
	// SimpleDigi: a picture staged for an earlier transmission that ended
	// before its text did (an abort in the preamble) is not sent with this
	// one. The host hands this transmission's picture over after tx_init().
	fsq_tx_image = false;
	txpic_staged = false;
	mycall = cfg.myCall;
	if (cfg.fsq_lowercase)
		for (size_t n = 0; n < mycall.length(); n++) mycall[n] = tolower((unsigned char)mycall[n]);
	// SimpleDigi: the video ID is the host's (host/txout.h)
}

void  fsq::rx_init()
{
	set_freq(frequency);
	bandwidth = 33 * spacing * samplerate / FSQ_SYMLEN;
	bkptr = 0;
	peak_counter = 0;
	peak = last_peak = 0;
	max = 0;
	curr_nibble = prev_nibble = 0;
	s2n = 0;
	ch_sqlch_open = false;
	metric = 0;
	memset(rx_stream, 0, sizeof(rx_stream));

	rx_text.clear();
	for (int i = 0; i < NUMBINS; i++) {
		tones[i] = 0.0;
		binfilt[i]->reset();
	}

	pixel = 0;
	amplitude = 0;
	phase = 0;
	prevz = cmplx(0,0);
	image_counter = 0;
	RXspp = 10; // 10 samples per pixel
	state = TEXT;
}

void fsq::init()
{
	simpledigi::ModemBase::init();

	// SimpleDigi: the sounder (fsq_sounder) is the host's to run

	rx_init();
}

void fsq::set_freq(double f)
{
	frequency = f;
	simpledigi::ModemBase::set_freq(frequency);
	basetone = ceil(1.0*(frequency - bandwidth / 2) * FSQ_SYMLEN / samplerate);
	// fldigi's modem::get_txfreq gave 1500 for FSQ, whatever the carrier
	tx_basetone = ceil(((cap & CAP_TX ? 1500 : 0) - bandwidth / 2) * FSQ_SYMLEN / samplerate );
	basetone -= basetone % spacing;
	// SimpleDigi: its own rounding (fldigi took the receive carrier's, which
	// moved the text a few Hz as that carrier moved)
	tx_basetone -= tx_basetone % spacing;
}

void fsq::show_mode()
{
        if (speed == 1.5 )
      		put_MODEstatus("FSQ-1.5");
	else if (speed == 2.0)
		put_MODEstatus("FSQ-2");
	else if (speed == 3.0)
		put_MODEstatus("FSQ-3");
	else if (speed == 4.5)
		put_MODEstatus("FSQ-4.5");
	else
		put_MODEstatus("FSQ-6");
}

void fsq::adjust_for_speed()
{
	speed = baud;

	if( speed == 1.5 ) {
	        symlen = 8192;
	} else if (speed == 2.0) {
		symlen = 6144;
	} else if (speed == 3.0) {
		symlen = 4096;
	} else if (speed == 4.5) {
		symlen = 3072;
	} else { // speed == 6
		symlen = 2048;
	}
	show_mode();
}

// SimpleDigi: fldigi's heard and audit log files (toggle_logs) are gone: they
// were written only where the host had set fldigi's temp folder, which no host
// did. The heard and message events carry what they held.

void fsq::restart()
{
	set_freq(frequency);

	peak_hits = cfg.fsqhits;
	adjust_for_speed();

	mycall = cfg.myCall;
	if (cfg.fsq_lowercase)
		for (size_t n = 0; n < mycall.length(); n++) mycall[n] = tolower((unsigned char)mycall[n]);

	movavg_size = movavg_limit(cfg.fsq_movavg);

	for (int i = 0; i < NUMBINS; i++) binfilt[i]->setLength(movavg_size);

	printit(speed, bandwidth, symlen, SHIFT_SIZE, peak_hits, basetone);

}

bool fsq::valid_char(int ch)
{
	if ( ch ==  10 || ch == 163 || ch == 176 ||
		ch == 177 || ch == 215 || ch == 247 ||
		(ch > 31 && ch < 128))
		return true;
	return false;
}

//=====================================================================
// receive processing
//=====================================================================

bool fsq::fsq_squelch_open()
{
	// No signal_heard() (code review 2026-12-07, IQ#5): FSQ copies at -8.6
	// dB S/N in its band, too low for that test, which cost it 1.4 dB.
	return (ch_sqlch_open || 
			metric >= rx().squelch_level  ||
			state == IMAGE);
}

static constexpr std::string_view triggers = " !#$%&'()*+,-.;<=>?@[\\]^_{|}~";   // SimpleDigi: was a std::string
static const char *allcall = "allcall";
static const char *cqcqcq = "cqcqcq";

// SimpleDigi: the call sign pattern is the member call_re (fsq.h).

// test for valid callsign
// returns:
// 0 - not a callsign
// 1 - mycall
// 2 - allcall
// 4 - cqcqcq
// 8 - any other valid call

int fsq::valid_callsign(std::string s)
{
	if (s.length() < 3) return 0;
	if (s.length() > 20) return 0;

	if (s == allcall) return 2;
	if (s == cqcqcq) return 4;
	if (s == mycall) return 1;
	if (s.find("Heard") != std::string::npos) return 0;

	char sz[21];
	memset(sz, 0, 21);
	strcpy(sz, s.c_str());
	bool matches = std::regex_search(sz, call_re);
	return (matches ? 8 : 0);
}

void fsq::parse_rx_text()
{
	toprint.clear();

	if (rx_text.empty()) return;
	if (rx_text.length() > 65536) {
		rx_text.clear();
		return;
	}

	state = TEXT;
	size_t p = rx_text.find(':');
	if (p == 0) {
		rx_text.erase(0,1);
		return;
	}
	if (p == std::string::npos ||
		rx_text.length() < p + 2) {
		return;
	}

	std::string rxcrc = rx_text.substr(p+1,2);

	station_calling.clear();

	int max = p+1;
	if (max > 20) max = 20;
	std::string substr;
	for (int i = 1; i < max; i++) {
		if (rx_text[p-i] <= ' ' || rx_text[p-i] > 'z') {
			rx_text.erase(0, p+1);
			return;
		}
		substr = rx_text.substr(p-i, i);
		if ((crc.sval(substr) == rxcrc) && valid_callsign(substr)) {
			station_calling = substr;
			break;
		}
	}

	if (station_calling == mycall) { // do not display any of own rx stream
		log(simpledigi::EventSink::LOG_ERROR, __func__, ("Station calling is mycall: " + station_calling).c_str());
		rx_text.erase(0, p+3);
		return;
	}
	if (!station_calling.empty()) {
		heard.add(station_calling, szestimate, now_utc());
	}

// remove station_calling, colon and checksum
	rx_text.erase(0, p+3);

// extract all directed callsigns
// look for 'allcall', 'cqcqcq' or mycall

	bool all = false;
	bool directed = false;

// test next word in std::string
	size_t tr_pos = 0;
	char tr = rx_text[tr_pos];
	size_t trigger = triggers.find(tr);

// strip any leading spaces before either text or first directed callsign

	while (rx_text.length() > 1 &&
		triggers.find(rx_text[0]) != std::string::npos)
		rx_text.erase(0,1);

// find first word
	while ( tr_pos < rx_text.length()
			&& ((trigger = triggers.find(rx_text[tr_pos])) == std::string::npos) ) {
		tr_pos++;
	}

	while (trigger != std::string::npos && tr_pos < rx_text.length()) {
		int word_is = valid_callsign(rx_text.substr(0, tr_pos));

		if (word_is == 0) {
			rx_text.insert(0," ");
			break; // not a callsign
		}
		if (word_is == 1) {
			directed = true; // mycall
		}
		// test for cqcqcq and allcall
		else if (word_is != 8)
			all = true;

		rx_text.erase(0, tr_pos);

		while (rx_text.length() > 1 &&
			(rx_text[0] == ' ' && rx_text[1] == ' '))
			rx_text.erase(0,1);

		if (rx_text[0] != ' ') break;
		rx_text.erase(0, 1);

		tr_pos = 0;
		tr = rx_text[tr_pos];
		trigger = triggers.find(tr);
		while ( tr_pos < rx_text.length() && (trigger == std::string::npos) ) {
			tr_pos++;
			tr = rx_text[tr_pos];
			trigger = triggers.find(tr);
		}
	}

	if ( (all == false) && (directed == false)) {
		rx_text.clear();
		return;
	}

// remove eot if present
	if (rx_text.length() > 3) rx_text.erase(rx_text.length() - 3);

	toprint.assign(station_calling).append(":");

// test for trigger
	tr = rx_text[0];
	trigger = triggers.find(tr);

	if (trigger == NIT) {
		tr = ' '; // force to be text line
		rx_text.insert(0, " ");
	}

// if asleep suppress all but the * trigger

	if (!selcal_active) {
		if (tr == '*') parse_star();
		rx_text.clear();
		return;
	}

// now process own call triggers
	if (directed) {
		switch (tr) {
			case ' ': parse_space(false);   break;
			case '?': parse_qmark();   break;
			case '*': parse_star();    break;
			case '+': parse_plus();    break;
			case '-': break;//parse_minus();   break;
			case ';': parse_relay();    break;
			case '!': parse_repeat();    break;
			case '~': parse_delayed_repeat();   break;
			case '#': parse_pound();   break;
			case '$': parse_dollar();  break;
			case '@': parse_at();      break;
			case '&': parse_amp();     break;
			case '^': parse_carat();   break;
			case '%': parse_pcnt();    break;
			case '|': parse_vline();   break;
			case '>': parse_greater(); break;
			case '<': parse_less();    break;
			case '[': parse_relayed(); break;
		}
	}

// if allcall; only respond to the ' ', '*', '#', '%', and '[' triggers
	else {
		switch (tr) {
			case ' ': parse_space(true);   break;
			case '*': parse_star();    break;
			case '#': parse_pound();   break;
			case '%': parse_pcnt();    break;
			case '[': parse_relayed(); break;
		}
	}

	rx_text.clear();
}

void fsq::parse_space(bool all)
{
	display_fsq_rx_text(toprint.append(rx_text).append("\n"), FSQ_STYLE_DIR);
}

void fsq::parse_qmark(std::string relay)
{
	std::string response = station_calling;
	if (!relay.empty()) response.append(";").append(relay);
	response.append(" snr=").append(szestimate);
	reply(response);
	display_fsq_rx_text(toprint.append(rx_text).append("\n"), FSQ_STYLE_DIR);
}

void fsq::parse_dollar(std::string relay)
{
	std::string response = station_calling;
	if (!relay.empty()) response.append(";").append(relay);
	response.append(" Heard:\n");
	response.append(heard.text());
	reply(response);
	display_fsq_rx_text(toprint.append(rx_text).append("\n"), FSQ_STYLE_DIR);
}

void fsq::parse_star()
{
	selcal_active = true;
	reply(std::string(station_calling).append(" ack"));
}

// immediate repeat of msg
void fsq::parse_repeat()
{
	std::string response;
	rx_text.erase(0, 1);
	if (rx_text[0] != ' ') rx_text.insert(0, " ");
	response.assign(" ");
	response.append(rx_text);
	reply(response);
	display_fsq_rx_text(toprint.append(rx_text).append("\n"), FSQ_STYLE_DIR);
}

// delayed repeat of msg
void fsq::parse_delayed_repeat()
{
	std::string response;
	rx_text.erase(0, 1);
	if (rx_text[0] != ' ') rx_text.insert(0, " ");
	response.assign(" ");
	response.append(rx_text);
	delayed_reply(response, 15);
	display_fsq_rx_text(toprint.append(rx_text).append("\n"), FSQ_STYLE_DIR);
}

// extended relay of msg
// k2a sees : k1a:; k3a hi
// k2a sends: k2a:22k3a[k1a] hi
void fsq::parse_relay()
{
	std::string send_txt = rx_text;
	send_txt.erase(0,1); // remove ';'
	if (send_txt.empty()) return;
	while (send_txt[0] == ' ' && !send_txt.empty())
		send_txt.erase(0,1); // remove leading spaces
	// find trigger
	size_t p = 0;
	while ((triggers.find(send_txt[p]) == NIT) && p < send_txt.length()) p++;
	std::string response = std::string("[").append(station_calling).append("]");
	send_txt.insert(p, response);
	if ((p = send_txt.find('^')) != NIT) send_txt.insert(p, "^");
	display_fsq_rx_text(toprint.append(rx_text).append("\n"), FSQ_STYLE_DIR);
	reply(send_txt);
}

// k3a sees : k2a: [k1a]@
// or       : k2a:[k1a]@
void fsq::parse_relayed()
{
	std::string relayed = "";

	size_t p1 = rx_text.find('[');
	if (p1 == NIT) {
		log(simpledigi::EventSink::LOG_ERROR, __func__, "missing open bracket");
		return;
	}
	rx_text.erase(0,p1 + 1);
	if (rx_text.empty()) return;

	size_t p2 = rx_text.find(']');
	if (p2 == NIT) {
		log(simpledigi::EventSink::LOG_ERROR, __func__, "missing end bracket");
		return;
	}
	relayed = rx_text.substr(0, p2);
	rx_text.erase(0, p2 + 1);
	if (rx_text.empty()) return;

	if (triggers.find(rx_text[0]) == NIT) {
		log(simpledigi::EventSink::LOG_ERROR, __func__, "invalid relay trigger");
		return;
	}
// execute trigger
	switch (rx_text[0]) {
		case ' ' : {
			std::string response = station_calling;
			response.append(";").append(relayed).append(rx_text);
			display_fsq_rx_text(toprint.append(response).append("\n"), FSQ_STYLE_DIR);
		} break;
		case '$' : parse_dollar(relayed); break;
		case '&' : parse_amp(relayed); break;
		case '?' : parse_qmark(relayed); break;
		case '@' : parse_at(relayed); break;
		case '^' : parse_carat(relayed); break;
		case '|' : parse_vline(relayed); break;
		case '#' : parse_pound(relayed); break;
		case '<' : parse_less(relayed); break;
		case '>' : parse_greater(relayed); break;
		default : break;
	}
}

// rx_text[0] will be '#'

void fsq::parse_pound(std::string relay)
{
	size_t p1 = NIT, p2 = NIT;
	std::string fname = "";
	p1 = rx_text.find('[');
	if (p1 != NIT) {
		p2 = rx_text.find(']', p1);
		if (p2 != NIT) {
			fname = rx_text.substr(p1 + 1, p2 - p1 - 1);
			fname = fl_filename_name(fname.c_str());
		} else p2 = 0;
	} else p2 = 0;
	if (fname.empty()) {
		if (!relay.empty()) fname = relay;
		else fname = station_calling;
		fname.append(".txt");
	}
	if (fname.find(".txt") == std::string::npos) fname.append(".txt");
	if (rx_text[rx_text.length() -1] != '\n') rx_text.append("\n");

	size_t p3 = NIT;
	while( (p3 = fname.find("/")) != NIT) fname[p3] = '.';
	while( (p3 = fname.find("\\")) != NIT) fname[p3] = '.';

	// SimpleDigi: fldigi wrote the message to a file in its temp folder. Here
	// it is an event; the host decides whether and where to save it.
	std::string body;
	if (cfg.add_fsq_msg_dt)
		body.append("Received: ").append(zstring(now_utc(), "%Y%m%d, %H%M%S")).append("\n")
			.append(rx_text.substr(p2+1)).append("\n");
	else
		body = rx_text.substr(p2+1);
	fsq_event(FSQ_EV_FILE_SAVE, station_calling, body, fname, cfg.always_append ? "append" : "");

	display_fsq_rx_text(toprint.append(rx_text).append("\n"), FSQ_STYLE_DIR);

	std::string response = station_calling;
	if (!relay.empty()) response.append(";").append(relay);
	response.append(" ack");
	reply(response);
}

void fsq::parse_plus(std::string relay)
{
	size_t p1 = NIT, p2 = NIT;
	std::string fname = "";
	p1 = rx_text.find('[');
	if (p1 != NIT) {
		p2 = rx_text.find(']', p1);
		if (p2 != NIT) {
			fname = rx_text.substr(p1 + 1, p2 - p1 - 1);
			fname = fl_filename_name(fname.c_str());
		} else p2 = 0;
	}
	if (fname.empty()) {
		if (!relay.empty()) fname = relay;
		else fname = station_calling;
		fname.append(".txt");
	}
	// SimpleDigi: fldigi read the file from its temp folder and sent it at
	// once ("call [name]\n" and the contents, or "call not found"). Here the
	// request is an event; sending a file is the host's decision.
	fsq_event(FSQ_EV_FILE_REQUEST, station_calling, rx_text, fname, relay);
}

void fsq::parse_minus()
{
	display_fsq_rx_text(toprint.append(rx_text).append(" nia\n"), FSQ_STYLE_DIR);
	reply(std::string(station_calling).append(" not supported"));
}

void fsq::parse_at(std::string relay)
{
	std::string response = station_calling;
	if (!relay.empty()) response.append(";").append(relay);
	response.append(" ").append(cfg.myQth);
	reply(response);
	display_fsq_rx_text(toprint.append(rx_text).append("\n"), FSQ_STYLE_DIR);
}

void fsq::parse_amp(std::string relay)
{
	std::string response = station_calling;
	if (!relay.empty()) response.append(";").append(relay);
	response.append(" ").append(cfg.fsqQTCtext);
	reply(response);
	display_fsq_rx_text(toprint.append(rx_text).append("\n"), FSQ_STYLE_DIR);
}

void fsq::parse_carat(std::string relay)
{
	std::string response = station_calling;
	if (!relay.empty()) response.append(";").append(relay);
	response.append(" " TCIDIGI_NAME " " TCIDIGI_VERSION);
	reply(response);
	display_fsq_rx_text(toprint.append(rx_text).append("\n"), FSQ_STYLE_DIR);
}

void fsq::parse_pcnt()
{
	// SimpleDigi: from the air. A directive too short, or with a size letter
	// that is none of these, opens no picture (fldigi read past the end, or
	// went on with the last size)
	switch (rx_text.length() > 2 ? rx_text[2] : 0) {
		case 'L' :
			image_mode = 0; picW = 320; picH = 240;
			break;
		case 'S' :
			image_mode = 1; picW = 160; picH = 120;
			break;
		case 'F' :
			image_mode = 2; picW = 640; picH = 480;
			break;
		case 'V' :
			image_mode = 3; picW = 640; picH = 480;
			break;
		case 'P' :
			image_mode = 4; picW = 240; picH = 300;
			break;
		case 'p' :
			image_mode = 5; picW = 240; picH = 300;
			break;
		case 'M' :
			image_mode = 6; picW = 120; picH = 150;
			break;
		case 'm' :
			image_mode = 7; picW = 120; picH = 150;
			break;
		default :
			display_fsq_rx_text(toprint.append(rx_text).append("\n"), FSQ_STYLE_DIR);
			return;
	}
	fsq_showRxViewer(picW, picH);

	image_counter = 0;

	picf = 0;
	row = col = rgb = 0;
	state = IMAGE;

	display_fsq_rx_text(toprint.append(rx_text).append("\n"), FSQ_STYLE_DIR);
}

void fsq::parse_vline(std::string relay)
{
	display_fsq_rx_text(toprint.append(rx_text).append("\n"), FSQ_STYLE_DIR);

	std::string alert = "Message received from ";
	if (relay.empty()) alert.append(station_calling);
	else alert.append(relay);
	alert.append("\n").append("at: ").append(zstring(now_utc(), "%H%M")).append("\n");
	alert.append(rx_text.substr(1));

	post_alert(alert, relay);
}

void fsq::send_ack(std::string relay)
{
	std::string response = station_calling;
	if (!relay.empty()) response.append(";").append(relay);
	response.append(" ack");
	reply(response);
}


void fsq::parse_greater(std::string relay)
{
	std::string response;
	response.assign(station_calling);
	if (!relay.empty()) response.append(";").append(relay);

	double spd = baud;
	if (spd == 1.5 ) {
	        spd = 2.0;
	        response.append(" 2.0 baud");
	} else if (spd == 2.0) {
		spd = 3.0;
		response.append(" 3.0 baud");
	} else if (spd == 3.0) {
		spd = 4.5;
		response.append(" 4.5 baud");
	} else if (spd == 4.5) {
		spd = 6.0;
		response.append(" 6.0 baud");
	} else if (spd == 6.0) {
		response.append(" 6.0 baud");
	}
	baud = spd;	// SimpleDigi: fldigi wrote the setting
	adjust_for_speed();
	reply(response);
	display_fsq_rx_text(toprint.append(rx_text).append("\n"), FSQ_STYLE_DIR);
}

void fsq::parse_less(std::string relay)
{
	std::string response;
	response.assign(station_calling);
	if (!relay.empty()) response.append(";").append(relay);

	double spd = baud;
	if (spd == 2.0) {
	  	spd = 1.5;
		response.append(" 1.5 baud");
	} else if (spd == 3.0) {
		spd = 2.0;
		response.append(" 2.0 baud");
	} else if (spd == 4.5) {
		spd = 3.0;
		response.append(" 3.0 baud");
	} else if (spd == 6.0) {
		spd = 4.5;
		response.append(" 4.5 baud");
	}
	baud = spd;	// SimpleDigi: fldigi wrote the setting
	adjust_for_speed();
	reply(response);
	display_fsq_rx_text(toprint.append(rx_text).append("\n"), FSQ_STYLE_DIR);
}

void fsq::lf_check(int ch)
{
	// SimpleDigi: lfpair and bstrng were statics here: members now
	lfpair[0] = lfpair[1];
	lfpair[1] = 0xFF & ch;

	bstrng[0] = bstrng[1];
	bstrng[1] = bstrng[2];
	bstrng[2] = 0xFF & ch;

	b_bot = b_eol = b_eot = false;
	if (bstrng[0] == FSQEOT[0]    // find SP SP BS SP
		&& bstrng[1] == FSQEOT[1]
		&& bstrng[2] == FSQEOT[2]
		) {
		b_eot = true;
	} else if (lfpair[0] == FSQBOL[0] && lfpair[1] == FSQBOL[1]) {
		b_bot = true;
	} else if (lfpair[0] == FSQEOL[0] && lfpair[1] == FSQEOL[1]) {
		b_eol = true;
	}
}

void fsq::process_symbol(int sym)
{
	int nibble = 0;
	int curr_ch = -1;

	symbol = sym;

	nibble = symbol - prev_symbol;
	if (nibble < -99 || nibble > 99) {
		prev_symbol = symbol;
		return;
	}
	nibble = nibbles[nibble + 99];

// -1 is our idle symbol, indicating we already have our symbol
	if (nibble >= 0) { // process nibble
		curr_nibble = nibble;

// single-nibble characters
		if ((prev_nibble < 29) & (curr_nibble < 29)) {
			curr_ch = wsq_varidecode[prev_nibble];

// double-nibble characters
		} else if ( (prev_nibble < 29) &&
					 (curr_nibble > 28) &&
					 (curr_nibble < 32)) {
			curr_ch = wsq_varidecode[prev_nibble * 32 + curr_nibble];
		}
		if (curr_ch > 0) {
			lf_check(curr_ch);

			if (b_bot) {
				ch_sqlch_open = true;
				rx_text.clear();
			}

			if (fsq_squelch_open()) {
				write_rx_mon_char(curr_ch);
				if (b_bot)
				  {
				    display_fsq_mon_text( zstring(now_utc(), "%m/%d %H:%M:%S "), FSQ_STYLE_CTRL);
				    display_fsq_mon_text( fsq_bot, FSQ_STYLE_CTRL);
				  }
				if (b_eol) {
					display_fsq_mon_text( fsq_eol, FSQ_STYLE_CTRL);
					noisefilt->reset();
					noisefilt->run(1);
					sigfilt->reset();
					sigfilt->run(1);
					snprintf(szestimate, sizeof(szestimate), "%.0f db", s2n );
				}
				if (b_eot) {
					snprintf(szestimate, sizeof(szestimate), "%.0f db", s2n );
					noisefilt->reset();
					noisefilt->run(1);
					sigfilt->reset();
					sigfilt->run(1);
					display_fsq_mon_text( fsq_eot, FSQ_STYLE_CTRL);
				}
			}

			if ( valid_char(curr_ch) || b_eol || b_eot ) {
				if (rx_text.length() > 32768) rx_text.clear();
				if ( fsq_squelch_open() || !rx().squelch ) {
					rx_text += curr_ch;
					if (b_eot) {
						parse_rx_text();
						if (state == TEXT) {
							ch_sqlch_open = false;
							metric = 0;
						}
					}
				}
			}
			if (fsq_squelch_open() && (b_eot || b_eol)) {
				ch_sqlch_open = false;
				metric = 0;
			}
		}
		prev_nibble = curr_nibble;
	}

	prev_symbol = symbol;
}

// find the maximum bin
// 908 Hz and 1351 Hz respectively for original center frequency of 1145 Hz
// 1280 to 1720 for a 1500 Hz center frequency

void fsq::process_tones()
{
	max = 0;
	peak = NUMBINS / 2;

// examine FFT bin contents over bandwidth +/- ~ 50 Hz
	int firstbin = frequency * FSQ_SYMLEN / samplerate - NUMBINS / 2;
	// SimpleDigi: keep the window inside the FFT (below about 211 Hz fldigi
	// read before it)
	firstbin = CLAMP(firstbin, 0, FFTSIZE - NUMBINS);

	double sigval = 0;

	double min = 3.0e8;
    int minbin = NUMBINS / 2;

	for (int i = 0; i < NUMBINS; ++i) {
		val = norm(fft_data[i + firstbin]);
// looking for maximum signal
		tones[i] = binfilt[i]->run(val);
		if (tones[i] > max) {
			max = tones[i];
			peak = i;
		}
// looking for minimum signal in a 3 bin sequence
        if (tones[i] < min) {
            min = tones[i];
            minbin = i;
        }
	}

	sigval = tones[(peak-1) < 0 ? (NUMBINS - 1) : (peak - 1)] + 
             tones[peak] + 
             tones[(peak+1) == NUMBINS ? 0 : (peak + 1)];

	min = tones[(minbin-1) < 0 ? (NUMBINS - 1) : (minbin - 1)] + 
          tones[minbin] + 
          tones[(minbin+1) == NUMBINS ? 0 : (minbin + 1)];

	if (min == 0) min = 1e-10;

	s2n = 10 * log10( snfilt->run(sigval/min)) - 34.0 + movavg_size / 4;

	if (s2n <= 0) metric = 2 * (25 + s2n);
	if (s2n > 0) metric = 50 * ( 1 + s2n / 45);
	metric = clamp(metric, 0, 100);

	display_metric(metric);

	if (metric < rx().squelch_level && ch_sqlch_open)
		ch_sqlch_open = false;

// requires consecutive hits
	if (peak == prev_peak) {
		peak_counter++;
	} else {
		peak_counter = 0;
	}

	if ((peak_counter >= peak_hits) &&
		(peak != last_peak) &&
		(fsq_squelch_open() || !rx().squelch)) {
		process_symbol(peak);
		peak_counter = 0;
		last_peak = peak;
	}

	prev_peak = peak;
}

void fsq::recvpic(double smpl)
{
	phase -= phidiff;
	if (phase < 0) phase += 2.0 * M_PI;

	cmplx z = smpl * cmplx( cos(phase), sin(phase ) );
	picfilter->run( z, currz);
	pixel += arg(conj(prevz) * currz);// * samplerate / TWOPI;
	amplitude += norm(currz);
	prevz = currz;

	if (image_counter <= -RXspp) {
		pixel = 0;
		amplitude = 0;
		image_counter++;
		return;
	}

	if ((image_counter++ % RXspp) == 0) {

		amplitude /= RXspp;
		pixel /= RXspp;
		pixel *= (samplerate / TWOPI);
		byte = pixel / 1.5 + 128;
		byte = (int)clamp( byte, 0.0, 255.0);

// FSQCAL sends blue-green-red
		static const int RGB[] = {2, 1, 0};

		if (image_mode == 2 || image_mode == 5 || image_mode == 7) { // grey scale
			pixelnbr = 3 * (col + row * picW);
			fsq_updateRxPic(byte, pixelnbr);
			fsq_updateRxPic(byte, pixelnbr + 1);
			fsq_updateRxPic(byte, pixelnbr + 2);
			if (++ col == picW) {
				col = 0;
				row++;
				if (row >= picH) {
					state = TEXT;
					fsq_enableshift();
					metric = 0;
				}
			}
		} else {
			pixelnbr = RGB[rgb] + 3 * (col + row * picW);
			fsq_updateRxPic(byte, pixelnbr);
			if (++col == picW) {
				col = 0;
				if (++rgb == 3) {
					rgb = 0;
					row ++;
				}
			}
			if (row >= picH) {
				state = TEXT;
				fsq_enableshift();
				metric = 0;
			}
		}

		pixel = 0;
		amplitude = 0;
	}
}

int fsq::rx_process(const double *buf, int len)
{
	if (peak_hits != cfg.fsqhits) restart();
	if (movavg_size != movavg_limit(cfg.fsq_movavg)) restart();
	if (speed != baud) restart();

	heard.tick(now_utc(), cfg.fsq_heard_aging);   // SimpleDigi: once a minute (was an FLTK timer)

	if (bkptr < 0) bkptr = 0;
	if (bkptr >= SHIFT_SIZE) bkptr = 0;

	if (len > 512) {
		log(simpledigi::EventSink::LOG_ERROR, __func__, ("fsq rx stream overrun " + std::to_string(len)).c_str());
	}

	if (fsq_rx_abort) {
		state = TEXT;
		fsq_rx_abort = false;
		fsq_clear_rximage();
	}

	while (len) {
		if (state == IMAGE) {
			recvpic(*buf);
			len--;
			buf++;
		} else {
			rx_stream[BLOCK_SIZE + bkptr] = *buf;
			len--;
			buf++;
			bkptr++;

			if (bkptr == SHIFT_SIZE) {
				bkptr = 0;
				memmove(rx_stream,							// to
						&rx_stream[SHIFT_SIZE],				// from
						BLOCK_SIZE*sizeof(*rx_stream));	// # bytes
                // fft_data gets overwritten each time with a fixed number of
                // elements. Do we need to zero it out?
				//memset(fft_data, 0, sizeof(fft_data));
				for (int i = 0; i < BLOCK_SIZE; i++) {
					double d = rx_stream[i] * a_blackman[i];
					fft_data[i] = cmplx(d, d);
				}
				fft->ComplexFFT(fft_data);
				process_tones();
			}
		}
	}
	return 0;
}

//=====================================================================
// transmit processing
//=====================================================================

// implement the symbol counter using a new thread whose thread loop
// time is equal to a symbol length 4096/12000 = 341 milliseconds
// symbol loop decrements symbol counts and send_symbol increments them
// flush_buffer will then awake for the symbol count to be zero
// have not observed a remaining count > 1 so this might be an over kill!
// typical awake period is 90 msec

void fsq::flush_buffer()
{
	for (int i = 0; i < 64; i++) outbuf[i] = 0;
	ModulateXmtr(outbuf, 64);
	return;
}

void fsq::send_tone(int tone)
{
	double phaseincr;
	double freq;

	if (speed != baud) restart();

	freq = (tx_basetone + tone * spacing) * samplerate / FSQ_SYMLEN;

	phaseincr = 2.0 * M_PI * freq / samplerate;
	prevtone = tone;

	int send_symlen = symlen;
	if (fsq_tx_image) send_symlen = 4096; // must use 3 baud symlen for image xfrs

	for (int i = 0; i < send_symlen; i++) {
		outbuf[i] = cos(txphase);
		txphase -= phaseincr;
		if (txphase < 0) txphase += TWOPI;
	}
	ModulateXmtr(outbuf, send_symlen);
}

void fsq::send_symbol(int sym)
{

	tone = (prevtone + sym + 1) % 33;
	send_tone(tone);
}

void fsq::send_idle()
{
	send_symbol(28);
	send_symbol(30);
}

// SimpleDigi: send_eot was a file static: a member now
void fsq::send_char(int ch)
{
	if (!ch) return send_idle();

	ch &= 0xFF;	// SimpleDigi: a char above 127 arrives negative
	int sym1 = fsq_varicode[ch][0];
	int sym2 = fsq_varicode[ch][1];

	send_symbol(sym1);
	if (sym2 > 28)
		send_symbol(sym2);

	if (valid_char(ch) && !(send_bot || send_eot))
		put_echo_char(ch);

	write_mon_tx_char(ch);
}

void fsq::send_image()
{
	int W = 640, H = 480;  // grey scale transfer (FAX)
	bool color = true;
	float freq, phaseincr;
	float radians = 2.0 * M_PI / samplerate;

	if (!txpic_staged) {
		return;
	}

	switch (txpic_size) {
		case 0 : W = 160; H = 120; break;
		case 1 : W = 320; H = 240; break;
		case 2 : W = 640; H = 480; color = false; break;
		case 3 : W = 640; H = 480; break;
		case 4 : W = 240; H = 300; break;
		case 5 : W = 240; H = 300; color = false; break;
		case 6 : W = 120; H = 150; break;
		case 7 : W = 120; H = 150; color = false; break;
	}

	// SimpleDigi: fldigi cleared its send window and stopped its transmit
	// timer (deadman) here; both are the host's.

	// SimpleDigi: pictures go out at 1500 Hz, as the text does (fldigi sent
	// them at the receive carrier)
	const float picbase = 1500 - 200;
	freq = picbase;
	#define PHASE_CORR  200
	phaseincr = radians * freq;
	for (int n = 0; n < PHASE_CORR; n++) {
		outbuf[n] = cos(txphase);
		txphase -= phaseincr;
		if (txphase < 0) txphase += TWOPI;
	}
	ModulateXmtr(outbuf, 10);

	if (color == false) {  // grey scale image
		for (int row = 0; row < H; row++) {
			memset(outbuf, 0, 10 * sizeof(*outbuf));
			for (int col = 0; col < W; col++) {
				if (stopflag) return;
				tx_pixelnbr = col + row * W;
				tx_pixel =	0.3 * fsqpic_TxGetPixel(tx_pixelnbr, 0) +   // red
							0.6 * fsqpic_TxGetPixel(tx_pixelnbr, 1) +   // green
							0.1 * fsqpic_TxGetPixel(tx_pixelnbr, 2);    // blue
				freq = picbase + tx_pixel * 1.5;
				phaseincr = radians * freq;
				for (int n = 0; n < 10; n++) {
					outbuf[n] = cos(txphase);
					txphase -= phaseincr;
					if (txphase < 0) txphase += TWOPI;
				}
				ModulateXmtr(outbuf, 10);
			}
		}
	} else {
		for (int row = 0; row < H; row++) {
			for (int color = 2; color >= 0; color--) {
				memset(outbuf, 0, 10 * sizeof(*outbuf));
				for (int col = 0; col < W; col++) {
					if (stopflag) return;
					tx_pixelnbr = col + row * W;
					tx_pixel = fsqpic_TxGetPixel(tx_pixelnbr, color);
					freq = picbase + tx_pixel * 1.5;
					phaseincr = radians * freq;
					for (int n = 0; n < 10; n++) {
						outbuf[n] = cos(txphase);
						txphase -= phaseincr;
						if (txphase < 0) txphase += TWOPI;
					}
					ModulateXmtr(outbuf, 10);
				}
			}
		}
	}
}

void fsq::send_string(std::string s)
{
	for (size_t n = 0; n < s.length(); n++)
		send_char(s[n]);
	if ((s == FSQEOT || s == FSQEOL) && fsq_tx_image) send_image();
}

// SimpleDigi: the picture follows the next transmission that ends a line
// (send_string); the host sends the header text s ("call% S").
void fsq::fsq_send_image(std::string s) {
	fsq_tx_image = true;
	fsq_event(FSQ_EV_IMAGE_SEND, "", s);
}

int fsq::tx_process()
{
	if (send_bot) {
		std::string send;
		send.assign(" ").append(FSQBOL).append(mycall).append(":");
		if (cfg.fsq_directed)
			send.append(crc.sval(mycall));
		send_string(send);
		send_bot = false;
	}
	int c = get_tx_char();

	if (c == simpledigi::TxText::ETX  || c == simpledigi::TxText::NODATA) { // end of text or empty tx buffer
		send_eot = true;
		if (cfg.fsq_directed)
			send_string(std::string(FSQEOT));
		else
			send_string(std::string(FSQEOL));
		send_eot = false;
		put_echo_char('\n');
		flush_buffer();
		stopflag = false;
		fsq_tx_image = false;
		return -1;
	}
	if ( stopflag ) { // aborts transmission
		static constexpr std::string_view aborted = " !ABORTED!\n";
		for (size_t n = 0; n < aborted.length(); n++)
			put_echo_char(aborted[n]);
		fsq_tx_image = false;
		stopflag = false;
		return -1;
	}
	send_char(c);
	return 0;
}

//==============================================================================
// SimpleDigi: replies, heard-list aging and the sounder.
//
// fldigi queued replies for transmission itself (try_transmit, waiting for
// the squelch to close, with Fl timeouts), aged the heard list on an FLTK
// timer, and sounded from a thread of its own. Here the modem keys nothing:
// a reply is an event (FSQ_EV_REPLY, with the delay fldigi would have waited)
// and the host decides whether to send it, through its transmit lock. The
// heard list is aged from rx_process once a minute (now_utc). The sounder
// (a periodic transmission, setting fsq_sounder) is the host's to run.
//==============================================================================

void fsq::reply(std::string s)
{
	fsq_event(FSQ_EV_REPLY, station_calling, s, "", "0");
}

void fsq::delayed_reply(std::string s, int delay)
{
	fsq_event(FSQ_EV_REPLY, station_calling, s, "", std::to_string(delay));
}

// SimpleDigi: bitmaps.cxx (FLTK bitmaps for the S/N meter) is not brought in.
