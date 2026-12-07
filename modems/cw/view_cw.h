// ----------------------------------------------------------------------------
// view_cw.h  --  the CW scanner: every Morse signal in the passband, for the
// signal browser
//
// This file is part of SimpleDigi. It is new code, not fldigi's view_cw
// (which listened on fixed 100 Hz slots and decoded with the main decoder's
// method).
//
// SimpleDigi is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// SimpleDigi is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.
// ----------------------------------------------------------------------------
//
// How it works:
//
// 1. One short FFT (256 samples of 8 kHz audio, a Hann window, a new one
//    every 2 ms) gives the level of every 31 Hz of the passband 500 times a
//    second. That is the receive filter of every channel at once.
// 2. For each of those bins it keeps the noise (a low percentile of the
//    level over time: the key-up level of a keyed signal, so a steady
//    carrier is its own noise and is never listed) and the recent peak.
// 3. A bin whose peak stands out of its noise by the squelch, and of its
//    neighbours, gets a channel.
// 4. A channel times the key-down and key-up periods. It holds the first
//    ones until they show two lengths, a dot and a dash three times as
//    long, then decodes from the first character at that speed and follows
//    the speed from there. Every channel has its own speed.
// 5. A channel gets a row in the browser only once it has read a few
//    characters that are Morse: noise is not.
//
// Tuned on generated stations in noise (tests/cw_scan_check.py) and on
// off-air recordings of a contest: there the first dash after a pause came
// in some dB weak, which is why key-down is taken 9 dB under the peak.
#ifndef VIEW_CW_H
#define VIEW_CW_H

#include <algorithm>
#include <string>
#include <vector>

#include "context.h"
#include "modem_base.h"
#include "morse.h"
#include "cw_settings.h"

class view_cw {
public:
	enum {
		RATE = 8000,
		NFFT = 256,              // 32 ms; a bin is 31.25 Hz
		HOP = 16,                // a frame every 2 ms
		FRAMES_PER_S = RATE / HOP,
		NBIN = NFFT / 2,
		CHANNELS = 30,
		HISTORY = 300            // frames kept: a new channel starts 0.6 s back, at its signal's first dot
	};

	view_cw(const CwSettings &cw_settings, const simpledigi::BaseSettings &base_settings,
	        simpledigi::EventSink *event_sink, cMorse *morse_table);

	// Forget everything heard and empty the browser's rows.
	void restart();
	int  rx_process(const double *buf, int len);

	// for tests and the tune-to-row of a host
	int  get_freq(int ch) const { return ch >= 0 && ch < CHANNELS && chan[ch].used ? (int)(chan[ch].freq + 0.5) : 0; }
	// the speed a channel reads at, words a minute; 0: not known yet
	double get_wpm(int ch) const;

private:
	struct Channel {
		bool   used = false;
		int    bin = 0;
		int    home = 0;         // the bin it was first given
		double freq = 0;
		// the key
		bool   key = false;
		int    run = 0;          // frames the key has been as it is
		int    flip = 0;         // frames it has looked the other way
		int    gap_base = 0;     // key-up frames before a click that was thrown out
		int    last_gap = 0;     // the key-up time before the last key-down
		// timing: frames
		double dot = 0;          // 0: the speed is not known yet
		double dash = 0;
		double hint_dot = 0, hint_dash = 0;   // the speed before a pause
		std::vector<int> held;   // mark, space, mark, space ... while the speed is not known
		// decoding
		std::string rep;         // the dots and dashes of the character being received
		bool   too_long = false;
		bool   space_sent = true;
		std::string lone;        // a first E or T of a word, kept until a second character follows
		// the row
		bool   shown = false;
		std::string pending;     // text read before the row is shown
		int    good = 0, bad = 0, elements = 0, mixed = 0;
		int    misfit = 0;       // key-downs that were neither a dot nor a dash of this speed
		int    recent_bad = 0;   // of the last characters, how many were not Morse
		long long last_text = 0;    // frame of the last character
		long long last_mark = 0;    // frame of the last key-down
		long long born = 0;
	};

	const CwSettings &cfg;
	const simpledigi::BaseSettings &base;
	simpledigi::EventSink *events;
	cMorse *morse;

	// the filter bank
	float  window[NFFT];
	float  cos_t[NFFT / 2], sin_t[NFFT / 2];
	int    rev[NFFT];
	float  ring[NFFT];
	int    ring_at = 0;
	int    hop_fill = 0;
	long long frame = 0;	// long is 32 bits on Windows: 49 days
	double power[NBIN];
	double peak[NBIN];
	double logq[NBIN];           // ln of the low percentile of the power
	double noise[NBIN];
	double warm[NBIN];
	bool   masked[NBIN];         // under the keying clicks of a stronger signal
	int    lo_bin = 3, hi_bin = NBIN - 4;
	std::vector<float> history;  // the power of every bin, the last HISTORY frames
	double floor_ = 0;           // no bin's noise counts as less than this

	Channel chan[CHANNELS];

	void   spectrum();
	void   levels();
	void   find_signals();
	void   run_channel(int ch, double p);
	void   mark_ended(Channel &c, int ch, int len);
	void   gap(Channel &c, int ch, int len);
	bool   lock(Channel &c, bool few);
	bool   fits_hint(const Channel &c, int least, double lo, double hi) const;
	double bin_freq(int k) const;
	void   replay(Channel &c, int ch);
	void   decode_mark(Channel &c, int len);
	void   decode_gap(Channel &c, int ch, int len);
	void   put_char(Channel &c, int ch);
	void   out(Channel &c, int ch, const std::string &s);
	void   release(int ch);
	double squelch() const;
	// the length of a dot as sent, frames
	double unit(const Channel &c) const { return std::max(0.5 * (c.dash - c.dot), 0.5 * c.dot); }
};

#endif
