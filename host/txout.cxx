// txout.cxx -- see txout.h. The arithmetic of write() is that of fldigi's
// modem::ModulateXmtr (modems/base/modem.cxx), so a modem's transmission is
// sample for sample what it was before it was modernised.
#include <cctype>
#include <cmath>
#include <cstring>
#include "filters.h"
#include "idfont.h"
#include "txout.h"

namespace simpledigi {

static const double SIGLIMIT = 0.95;

void TxOutput::begin(int sample_rate)
{
	rate = sample_rate;
	sig_start = sig_stop = false;
	sig_smpl = 0;
}

void TxOutput::write(const double *samples, int len)
{
	if (len <= 0) return;
	buf.assign(samples, samples + len);
	double *buffer = buf.data();

	const int num = ((rate * soft_start_ms / 1000) / symlen + 1) * symlen;
	if (sig_start && sig_smpl < num) {
		for (int i = 0; i < len; i++) {
			buffer[i] *= 0.5 * (1.0 - cos(M_PI * sig_smpl / num));
			if (++sig_smpl >= num) { sig_smpl = 0; sig_start = false; break; }
		}
	}
	if (sig_stop && sig_smpl < num) {
		for (int i = 0; i < len; i++) {
			buffer[i] *= 1.0 - (0.5 * (1.0 - cos(M_PI * sig_smpl / num)));
			if (++sig_smpl >= num) { sig_smpl = 0; sig_stop = false; break; }
		}
	}

	double mult = pow(10, level_db / 20.0);
	if (mult > SIGLIMIT) mult = SIGLIMIT;
	for (int i = 0; i < len; i++) {
		buffer[i] *= mult;
		if (buffer[i] < -SIGLIMIT) buffer[i] = -SIGLIMIT;
		if (buffer[i] >  SIGLIMIT) buffer[i] = SIGLIMIT;
	}
	if (out) out(buffer, (size_t)len);
}

// ---- CW ID ----------------------------------------------------------------
// fldigi: modem::cwid_sendtext and what it calls. One call of symbol() is one
// dot length: tone or silence, with a raised-cosine edge where the two meet.

static const char *morse_of(int ch)
{
	static const struct { char c; const char *code; } TABLE[] = {
		{ 'A', ".-" }, { 'B', "-..." }, { 'C', "-.-." }, { 'D', "-.." }, { 'E', "." }, { 'F', "..-." },
		{ 'G', "--." }, { 'H', "...." }, { 'I', ".." }, { 'J', ".---" }, { 'K', "-.-" }, { 'L', ".-.." },
		{ 'M', "--" }, { 'N', "-." }, { 'O', "---" }, { 'P', ".--." }, { 'Q', "--.-" }, { 'R', ".-." },
		{ 'S', "..." }, { 'T', "-" }, { 'U', "..-" }, { 'V', "...-" }, { 'W', ".--" }, { 'X', "-..-" },
		{ 'Y', "-.--" }, { 'Z', "--.." },
		{ '0', "-----" }, { '1', ".----" }, { '2', "..---" }, { '3', "...--" }, { '4', "....-" },
		{ '5', "....." }, { '6', "-...." }, { '7', "--..." }, { '8', "---.." }, { '9', "----." },
		{ '/', "-..-." }, { '.', ".-.-.-" }, { ',', "--..--" }, { '?', "..--.." }, { '-', "-....-" }, { '=', "-...-" },
	};
	ch = toupper(ch);
	for (const auto &t : TABLE) if (t.c == ch) return t.code;
	return 0;
}

void TxOutput::cw_id(const std::string &text, double tone_hz, int wpm)
{
	if (wpm < 5) wpm = 5;
	if (wpm > 60) wpm = 60;
	const int symbollen = (int)(1.2 * rate / wpm);
	const int rt = (int)(rate * 6 / 1000.0);   // 6 ms rise and fall
	if (symbollen <= rt) return;
	std::vector<double> shape((size_t)rt), ob((size_t)symbollen);
	for (int i = 0; i < rt; i++) shape[(size_t)i] = 0.5 * (1.0 - cos(M_PI * i / rt));
	double phase = 0;
	int last = 0;
	auto nco = [&] {
		phase += 2.0 * M_PI * tone_hz / rate;
		if (phase > 2.0 * M_PI) phase -= 2.0 * M_PI;
		return sin(phase);
	};
	auto symbol = [&](int cur) {
		int at = 0;
		if (cur == 1 && last == 0) phase = 0.0;
		if (cur == 1) {
			for (int i = 0; i < rt; i++, at++) ob[(size_t)at] = last == 0 ? nco() * shape[(size_t)i] : nco();
			for (int i = 0; i < symbollen - rt; i++, at++) ob[(size_t)at] = nco();
		} else {
			for (int i = rt - 1; i >= 0; i--, at++) ob[(size_t)at] = last == 1 ? nco() * shape[(size_t)i] : 0.0;
			for (int i = 0; i < symbollen - rt; i++, at++) ob[(size_t)at] = 0.0;
		}
		write(ob.data(), symbollen);
		last = cur;
	};
	for (char ch : text) {
		if (stop()) return;
		// a word space is seven dots: the character before left two of them
		if (ch == ' ' || ch == '\n') { for (int i = 0; i < 5; i++) symbol(0); continue; }
		const char *code = morse_of((unsigned char)ch);
		if (!code) continue;
		for (const char *p = code; *p; p++) {
			symbol(0);
			symbol(1);
			if (*p == '-') { symbol(1); symbol(1); }
		}
		symbol(0);
		symbol(0);
	}
}

// ---- video ID ----------------------------------------------------------------
// fldigi: modem::wfid_text and what it calls. A row of the text is one symbol
// of IDSYMLEN samples: a tone for every lit dot of that row, all at once,
// soft limited and band-pass filtered. Rows go out bottom first, so the text
// reads the right way up as the waterfall scrolls.

void TxOutput::video_write(double *buffer, int len)
{
	// fldigi's ModulateVideo: the level times the limit, no soft start
	const double mult = SIGLIMIT * pow(10, level_db / 20.0);
	for (int i = 0; i < len; i++) {
		buffer[i] *= mult;
		if (buffer[i] < -SIGLIMIT) buffer[i] = -SIGLIMIT;
		if (buffer[i] >  SIGLIMIT) buffer[i] = SIGLIMIT;
	}
	if (out) out(buffer, (size_t)len);
}

void TxOutput::video_text(const std::string &s, double tone_hz, const Video &v)
{
	enum { MAXCHARS = 10, MAXTONES = 128 };
	const int NUMROWS = v.small_font ? 7 : 14, NUMCOLS = v.small_font ? 5 : 8, CHARSPACE = 2;
	const int TONESPACING = v.small_font ? 6 : 8, IDSYMLEN = v.small_font ? 3072 : 2560;
	const int len = (int)s.length();
	if (len == 0) return;
	int vidwidth = v.chars_per_row;
	if (v.limit_500 && vidwidth * TONESPACING * (NUMCOLS + CHARSPACE) > 500)
		vidwidth = 500 / (TONESPACING * (NUMCOLS + CHARSPACE));
	if (v.limit_mode && vidwidth * TONESPACING * (NUMCOLS + CHARSPACE) > v.mode_bandwidth)
		vidwidth = (int)ceil(v.mode_bandwidth / (TONESPACING * (NUMCOLS + CHARSPACE)));
	if (vidwidth < 1) vidwidth = 1;
	if (vidwidth > MAXCHARS) vidwidth = MAXCHARS;

	double w[MAXTONES];
	int symbols[MAXCHARS];
	C_FIR_filter filt;
	std::vector<double> ob((size_t)IDSYMLEN);
	auto make_tones = [&](int numchars) {
		const int vwidth = numchars * NUMCOLS + (numchars - 1) * CHARSPACE - 1;
		double f = tone_hz + TONESPACING * vwidth / 2.0;
		const double fhi = f + TONESPACING, flo = fhi - (vwidth + 2) * TONESPACING;
		for (int i = 1; i <= NUMCOLS * numchars; i++) {
			w[i - 1] = f * 2.0 * M_PI / rate;
			f -= TONESPACING;
			if (i % NUMCOLS == 0) f -= TONESPACING * CHARSPACE;
		}
		filt.init_bandpass(1024, 1, flo / rate, fhi / rate);
	};
	auto send = [&](int numchars) {
		for (int i = 0; i < IDSYMLEN; i++) {
			double val = 0.0;
			for (int k = 0; k < numchars; k++) {
				int sym = symbols[numchars - k - 1];
				for (int j = 0; j < NUMCOLS; j++) {
					if (sym & 1) val += sin(w[j + k * NUMCOLS] * i);
					sym >>= 1;
				}
			}
			val = (1.0 - exp(-fabs(val) / 3.0)) * (val >= 0.0 ? 1 : -1);   // soft limit
			filt.Irun(val, val);
			ob[(size_t)i] = val;
		}
		video_write(ob.data(), IDSYMLEN);
	};
	// The last piece of the text first: it scrolls down, so the first piece
	// ends up on top.
	int at = 0;
	while (at < len) at += vidwidth;
	at -= vidwidth;
	int last = 1;
	for (; at >= 0 && !stop(); at -= vidwidth) {
		const std::string piece = s.substr((size_t)at, (size_t)vidwidth);
		const int n = (int)piece.length();
		int idx[MAXCHARS];
		make_tones(n);
		for (int i = 0; i < n; i++) {
			int c = (unsigned char)piece[(size_t)i];
			if (v.small_font) { c = toupper(c); if (c > 'Z' || c < ' ') c = ' '; }
			else if (c > '~' || c < ' ') c = ' ';
			idx[i] = c - ' ';
		}
		for (int row = 0; row < NUMROWS && !stop(); row++) {
			for (int i = 0; i < n; i++) symbols[i] = (v.small_font ? idch1 : idch2)[idx[i]].byte[NUMROWS - 1 - row];
			send(n);
		}
		last = n;
	}
	// two blank rows: the filter rings out
	for (int i = 0; i < MAXCHARS; i++) symbols[i] = 0;
	send(last);
	send(last);
}

void TxOutput::pretone(double seconds, double tone_hz)
{
	const int n = rate / 10;
	const double incr = 2.0 * M_PI * tone_hz / rate;
	double phase = 0.0;
	std::vector<double> ob((size_t)n);
	auto piece = [&](int shape) {   // 1: rising, 0: steady, -1: falling
		for (int j = 0; j < n; j++) {
			const double a = shape > 0 ? 0.5 * (1.0 - cos(M_PI * j / n)) : shape < 0 ? 0.5 * (1.0 - cos(M_PI * (n - j) / n)) : 1.0;
			ob[(size_t)j] = a * sin(phase);
			phase += incr;
			if (phase > 2.0 * M_PI) phase -= 2.0 * M_PI;
		}
		write(ob.data(), n);
	};
	piece(1);
	for (int i = 0; i < seconds * 10 - 2 && !stop(); i++) piece(0);
	piece(-1);
	std::fill(ob.begin(), ob.end(), 0.0);
	write(ob.data(), n);
}

} // namespace simpledigi
