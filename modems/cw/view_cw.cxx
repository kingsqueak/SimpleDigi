// ----------------------------------------------------------------------------
// view_cw.cxx  --  the CW scanner: every Morse signal in the passband, for
// the signal browser. How it works is at the top of view_cw.h.
//
// This file is part of SimpleDigi.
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

#include "view_cw.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace {

const double BIN_HZ = (double)view_cw::RATE / view_cw::NFFT;
const int    FPS = view_cw::FRAMES_PER_S;

// The key has changed once the level has been across the threshold this long.
const int    DEBOUNCE = 3;
// A bin's peak falls back to nothing in a few seconds.
const double PEAK_DECAY = exp(-1.0 / (2.0 * FPS));
// The noise of a bin: this percentile of its power, which for noise alone
// is Q_BIAS times the mean. A Morse signal is key-up for longer than that.
const double Q = 0.15;
const double Q_BIAS = 0.1625;   // -ln(1 - Q)
const double Q_STEP = 0.01;
const int    WARM = 50;         // frames averaged before anything is judged
// No signal is listed more than 60 dB under the strongest: under a strong
// signal that deep are the skirts of the window, not stations.
const double DYNAMIC_RANGE = 1e-6;
// Dot lengths a channel accepts, in frames: 75 to 4.6 words a minute.
const int    MIN_DOT = 8;
const int    MAX_DOT = 130;
const int    MIN_MARK = 4;      // shorter is a click
const int    LOCK_MARKS = 6;    // key-downs needed to tell the speed
const int    HELD_MARKS = 40;
// After a pause of this many dots (and no less than MIN_PAUSE frames, no
// more than MAX_PAUSE) the next station on the frequency may send at another
// speed: it is measured again.
const double PAUSE_DOTS = 9.0;
const int    MIN_PAUSE = 150;
const int    MAX_PAUSE = 2 * FPS;
// A row is shown after this many characters that are Morse ...
const int    SHOW_GOOD = 5;
// ... of at least this many dots and dashes each on average (noise reads
// as E and T), two of them with both a dot and a dash (clicks read as E, I,
// S and H).
const double SHOW_ELEMENTS = 1.7;

}   // namespace

view_cw::view_cw(const CwSettings &cw_settings, const simpledigi::BaseSettings &base_settings,
                 simpledigi::EventSink *event_sink, cMorse *morse_table)
	: cfg(cw_settings), base(base_settings), events(event_sink), morse(morse_table)
{
	for (int i = 0; i < NFFT; i++)
		window[i] = (float)(0.5 - 0.5 * cos(2.0 * M_PI * i / NFFT));
	for (int i = 0; i < NFFT / 2; i++) {
		cos_t[i] = (float)cos(2.0 * M_PI * i / NFFT);
		sin_t[i] = (float)sin(2.0 * M_PI * i / NFFT);
	}
	for (int i = 0; i < NFFT; i++) {
		int r = 0;
		for (int b = 1, v = i; b < NFFT; b <<= 1, v >>= 1) r = (r << 1) | (v & 1);
		rev[i] = r;
	}
	history.assign((size_t)HISTORY * NBIN, 0.0f);
	restart();
}

void view_cw::restart()
{
	for (int ch = 0; ch < CHANNELS; ch++) release(ch);
	memset(ring, 0, sizeof ring);
	ring_at = hop_fill = 0;
	frame = 0;
	for (int k = 0; k < NBIN; k++) { power[k] = peak[k] = noise[k] = warm[k] = logq[k] = 0; masked[k] = false; }
	floor_ = 0;
	std::fill(history.begin(), history.end(), 0.0f);
}

double view_cw::squelch() const
{
	return pow(10.0, std::max(3.0, std::min(cfg.VIEWER_cwsquelch, 40.0)) / 10.0);
}

double view_cw::get_wpm(int ch) const
{
	if (ch < 0 || ch >= CHANNELS || !chan[ch].used || chan[ch].dot <= 0) return 0;
	return 1.2 * FPS / unit(chan[ch]);
}

void view_cw::release(int ch)
{
	if (chan[ch].shown && events) events->channel_clear(ch);
	chan[ch] = Channel();
}

int view_cw::rx_process(const double *buf, int len)
{
	for (int i = 0; i < len; i++) {
		ring[ring_at] = (float)buf[i];
		ring_at = (ring_at + 1) & (NFFT - 1);
		if (++hop_fill < HOP) continue;
		hop_fill = 0;
		spectrum();
		levels();
		if (frame > WARM) {
			for (int ch = 0; ch < CHANNELS; ch++)
				if (chan[ch].used) run_channel(ch, power[chan[ch].bin]);
			if (frame % (FPS / 10) == 0) find_signals();
		}
		frame++;
	}
	return 0;
}

// The power in every bin of the last NFFT samples.
void view_cw::spectrum()
{
	float re[NFFT], im[NFFT];
	for (int i = 0; i < NFFT; i++) {
		re[rev[i]] = ring[(ring_at + i) & (NFFT - 1)] * window[i];
		im[rev[i]] = 0;
	}
	for (int len = 2; len <= NFFT; len <<= 1) {
		const int half = len / 2, step = NFFT / len;
		for (int i = 0; i < NFFT; i += len)
			for (int k = 0; k < half; k++) {
				const float wr = cos_t[k * step], wi = -sin_t[k * step];
				const int a = i + k, b = a + half;
				const float tr = re[b] * wr - im[b] * wi, ti = re[b] * wi + im[b] * wr;
				re[b] = re[a] - tr; im[b] = im[a] - ti;
				re[a] += tr; im[a] += ti;
			}
	}
	for (int k = 0; k < NBIN; k++) power[k] = (double)re[k] * re[k] + (double)im[k] * im[k];
}

// Each bin's noise and recent peak.
void view_cw::levels()
{
	if (frame <= WARM) {
		for (int k = 0; k < NBIN; k++) {
			warm[k] += power[k];
			if (frame == WARM) logq[k] = log(std::max(warm[k] / (WARM + 1) * Q_BIAS, 1e-30));
		}
		if (frame < WARM) return;
	}
	for (int k = 0; k < NBIN; k++) {
		const double lp = log(std::max(power[k], 1e-30));
		logq[k] += Q_STEP * (lp > logq[k] ? Q : Q - 1.0);
		noise[k] = exp(logq[k]) / Q_BIAS;
		peak[k] = std::max(power[k], peak[k] * PEAK_DECAY);
	}
	float *h = &history[(size_t)(frame % HISTORY) * NBIN];
	for (int k = 0; k < NBIN; k++) h[k] = (float)power[k];
}

// Ten times a second: channels for the signals that have come up, and the
// channels that have had their time are let go.
void view_cw::find_signals()
{
	lo_bin = std::max(3, (int)ceil(base.LowFreqCutoff / BIN_HZ));
	hi_bin = std::min(NBIN - 4, (int)floor(base.HighFreqCutoff / BIN_HZ));
	double top = 0;
	for (int k = lo_bin; k <= hi_bin; k++) top = std::max(top, peak[k]);
	floor_ = top * DYNAMIC_RANGE;
	// Keying puts clicks beside a signal: d bins away they are about
	// 20 log d + 8 dB under it in this filter (4 ms edges). What is not
	// well over that beside a stronger signal is taken for its clicks.
	for (int k = lo_bin; k <= hi_bin; k++) {
		masked[k] = false;
		for (int j = lo_bin; j <= hi_bin && !masked[k]; j++) {
			const int d = abs(j - k);
			if (d >= 2 && peak[j] > peak[k] * d * d) masked[k] = true;
		}
	}
	const double sq = squelch();
	const long long text_hold = (long long)std::max(1, cfg.VIEWERtimeout) * FPS;

	for (int ch = 0; ch < CHANNELS; ch++) {
		Channel &c = chan[ch];
		if (!c.used) continue;
		if (c.shown ? frame - c.last_text > text_hold : frame - std::max(c.last_mark, c.born) > 10 * FPS) {
			release(ch);
			continue;
		}
		// a signal first seen on its skirt, or one that has moved a little:
		// the strongest of its first bin and the two beside it, and no
		// further, or noise would walk a channel off its signal
		int to = c.bin;
		for (int k = std::max(lo_bin, c.home - 1); k <= std::min(hi_bin, c.home + 1); k++)
			if (peak[k] > 1.5 * peak[to]) to = k;
		if (to != c.bin && !c.key) {
			bool taken = false;
			for (int o = 0; o < CHANNELS; o++)
				if (o != ch && chan[o].used && abs(chan[o].bin - to) <= 1) taken = true;
			if (!taken) { c.bin = to; c.freq = bin_freq(to); }
		}
	}

	for (int k = lo_bin; k <= hi_bin; k++) {
		if (peak[k] < sq * std::max(noise[k], floor_)) continue;
		if (peak[k] < peak[k - 1] || peak[k] < peak[k + 1]) continue;
		bool skip = false;
		for (int ch = 0; ch < CHANNELS && !skip; ch++)
			if (chan[ch].used && abs(chan[ch].bin - k) <= 2) skip = true;
		if (skip || masked[k]) continue;

		int ch = -1;
		for (int i = 0; i < CHANNELS && ch < 0; i++) if (!chan[i].used) ch = i;
		if (ch < 0) {
			// none free: the one that has waited longest without a row, or
			// else the row that has been silent longest
			long long oldest = frame;
			for (int i = 0; i < CHANNELS; i++)
				if (!chan[i].shown && chan[i].last_mark < oldest) { oldest = chan[i].last_mark; ch = i; }
			if (ch < 0) {
				oldest = frame - 30 * FPS;
				for (int i = 0; i < CHANNELS; i++)
					if (chan[i].last_text < oldest) { oldest = chan[i].last_text; ch = i; }
			}
			if (ch < 0) return;
			release(ch);
		}
		Channel &c = chan[ch];
		c.used = true;
		c.bin = c.home = k;
		c.freq = bin_freq(k);
		c.born = c.last_mark = c.last_text = frame;
		// what it missed while its signal was coming up: from the first dot
		const long long back = std::min<long long>(HISTORY - 1, frame - WARM);
		for (long long f = frame - back; f <= frame; f++)
			run_channel(ch, history[(size_t)(f % HISTORY) * NBIN + k]);
	}
}

// The frequency of the signal whose peak is in bin k, from that bin and
// the two beside it.
double view_cw::bin_freq(int k) const
{
	const double la = log(std::max(peak[k - 1], 1e-30)), lb = log(std::max(peak[k], 1e-30)), lc = log(std::max(peak[k + 1], 1e-30));
	const double curve = la - 2 * lb + lc;
	const double d = curve < 0 ? 0.5 * (la - lc) / curve : 0;
	return (k + std::max(-0.5, std::min(d, 0.5))) * BIN_HZ;
}

// One frame of one channel: is the key down?
void view_cw::run_channel(int ch, double p)
{
	Channel &c = chan[ch];
	const double n = std::max(noise[c.bin], floor_);
	const double sq = squelch();
	const double pk = peak[c.bin];
	// Key-down is 9 dB under the recent peak or more: off the air the first
	// dash after a pause is often some dB weaker than the rest, and signals
	// fade. That low, the filter's skirts make every key-down a little longer
	// and every gap as much shorter, which decode_gap() allows for.
	const double on = std::max(0.12 * pk, 0.4 * sq * n);
	const bool now = c.key ? p > 0.5 * on : (pk >= sq * n && !masked[c.bin] && p > on);

	c.run++;
	if (now != c.key) {
		if (++c.flip >= DEBOUNCE) {
			const int len = c.run - DEBOUNCE;
			c.run = DEBOUNCE;
			c.flip = 0;
			if (c.key) {
				c.key = false;
				mark_ended(c, ch, len);
			} else {
				c.key = true;
				c.last_mark = frame;
				c.last_gap = c.gap_base + len;
				if (c.dot > 0) decode_gap(c, ch, c.last_gap);
				else if (!c.held.empty()) c.held.push_back(c.last_gap);
			}
		}
	} else c.flip = 0;
	if (!c.key) gap(c, ch, c.gap_base + c.run);
}

void view_cw::mark_ended(Channel &c, int ch, int len)
{
	if (len < MIN_MARK || (c.dot > 0 && len < 0.4 * c.dot)) {
		// a click: the key-up time goes on as if it had not been
		if (c.dot == 0 && !c.held.empty()) c.held.pop_back();
		c.gap_base = c.last_gap + len;
		return;
	}
	c.gap_base = 0;
	if (c.dot > 0) {
		decode_mark(c, len);
		return;
	}
	c.held.push_back(len);
	if (fits_hint(c, 3, 0.75, 1.3)) {
		// the same speed as before the pause: no need to measure it again
		c.dot = c.hint_dot;
		c.dash = c.hint_dash;
		replay(c, ch);
	} else if (lock(c, false)) replay(c, ch);
	else if ((int)c.held.size() > 2 * HELD_MARKS)
		c.held.erase(c.held.begin(), c.held.begin() + HELD_MARKS);   // an even number: it still starts with a mark
}

// The key is up and has been for len frames.
void view_cw::gap(Channel &c, int ch, int len)
{
	if (c.dot == 0) {
		if (c.held.empty()) return;
		if (len > 3 * FPS / 2) {
			// too few key-downs to be sure of the speed, and no more coming:
			// the speed this frequency had before the pause if they fit it,
			// or else what the few say, if they say it clearly
			if (fits_hint(c, 1, 0.6, 1.5)) {
				c.dot = c.hint_dot;
				c.dash = c.hint_dash;
				replay(c, ch);
			} else if (lock(c, true)) replay(c, ch);
			else c.held.clear();
		}
		if (c.dot == 0) return;
	}
	decode_gap(c, ch, len);
	if (c.dot > 0 && c.rep.empty() && len > std::max((double)MIN_PAUSE, std::min(PAUSE_DOTS * unit(c), (double)MAX_PAUSE))) {
		c.hint_dot = c.dot;
		c.hint_dash = c.dash;
		c.dot = c.dash = 0;
		c.held.clear();
	}
}

// The speed, from the key-downs held: they must be of two lengths, one about
// three times the other.
// few: a short transmission has ended and this is all there is; then four
// key-downs will do, if they are clearly of two lengths.
bool view_cw::lock(Channel &c, bool few)
{
	std::vector<int> m;
	for (size_t i = 0; i < c.held.size(); i += 2) m.push_back(c.held[i]);
	if ((int)m.size() < (few ? 4 : LOCK_MARKS)) return false;
	if (m.size() > 24) m.erase(m.begin(), m.end() - 24);
	std::sort(m.begin(), m.end());
	const size_t n = m.size();
	size_t split = 0;
	double best = 0;
	for (size_t i = 1; i < n; i++) {
		const double r = (double)m[i] / m[i - 1];
		if (r > best) { best = r; split = i; }
	}
	if (best < 1.6 || split < (few ? 1 : 2) || n - split < (few ? 1 : 2)) return false;
	double a = 0, b = 0;
	for (size_t i = 0; i < split; i++) a += m[i];
	for (size_t i = split; i < n; i++) b += m[i];
	a /= split;
	b /= n - split;
	if (a < MIN_DOT || a > MAX_DOT) return false;
	if (few) {
		if (b < 2.5 * a || b > 3.8 * a) return false;
		if (m[split - 1] > 1.4 * m[0] || m[n - 1] > 1.4 * m[split]) return false;
	}
	if (b < 2.2 * a || b > 4.6 * a) return false;
	if (m[split - 1] > 1.9 * m[0] || m[n - 1] > 1.9 * m[split]) return false;
	c.dot = a;
	c.dash = b;
	return true;
}

// Are the key-downs held (at least `least` of them) all dots and dashes of
// the speed before the pause?
bool view_cw::fits_hint(const Channel &c, int least, double lo, double hi) const
{
	if (c.hint_dot <= 0 || (int)(c.held.size() + 1) / 2 < least) return false;
	for (size_t i = 0; i < c.held.size(); i += 2) {
		const double m = c.held[i];
		if (!((m > lo * c.hint_dot && m < hi * c.hint_dot) || (m > lo * c.hint_dash && m < hi * c.hint_dash))) return false;
	}
	return true;
}

// The speed is known now: what was held is read from its first character.
void view_cw::replay(Channel &c, int ch)
{
	std::vector<int> v;
	v.swap(c.held);
	c.rep.clear();
	c.too_long = false;
	for (size_t i = 0; i < v.size() && c.dot > 0; i++) {
		if (i % 2 == 0) decode_mark(c, v[i]);
		else decode_gap(c, ch, v[i]);
	}
}

void view_cw::decode_mark(Channel &c, int len)
{
	if (len < 0.4 * c.dot) return;
	if (len > 2.5 * c.dash) {   // a carrier, not a dash
		c.rep.clear();
		c.too_long = false;
		return;
	}
	bool fits = false;
	if (len < 0.5 * (c.dot + c.dash)) {
		if (c.rep.size() < 9) c.rep += '.';
		if (len > 0.6 * c.dot && len < 1.5 * c.dot) { c.dot += (len - c.dot) / 8; fits = true; }
	} else {
		if (c.rep.size() < 9) c.rep += '-';
		if (len > 0.6 * c.dash && len < 1.5 * c.dash) { c.dash += (len - c.dash) / 8; fits = true; }
	}
	// key-downs that are neither a dot nor a dash of this speed, one after
	// another: another station, at another speed. Measure again.
	if (fits) { if (c.misfit > 0) c.misfit--; }
	else if ((c.misfit += 2) >= 6) {
		c.misfit = 0;
		c.hint_dot = c.hint_dash = 0;
		c.dot = c.dash = 0;
		c.rep.clear();
		c.too_long = false;
		return;
	}
	c.dot = std::max((double)MIN_DOT / 2, std::min(c.dot, 1.5 * MAX_DOT));
	c.dash = std::max(2.0 * c.dot, std::min(c.dash, 4.6 * c.dot));
	if (c.rep.size() > 7) c.too_long = true;
}

// Key-up for len frames at a known speed: the end of a character at two
// dots, of a word at five.
void view_cw::decode_gap(Channel &c, int ch, int len)
{
	// A dash is two units longer than a dot however much longer the
	// detector makes them both; a gap is shorter by what a dot is longer.
	const double u = unit(c);
	const double g = len + std::max(-0.4 * u, std::min(c.dot - u, 0.6 * u));
	if (!c.rep.empty() && g >= 2 * u) put_char(c, ch);
	if (c.dot > 0 && !c.space_sent && g >= 5 * u) {
		c.space_sent = true;
		if (!c.lone.empty()) {
			// a word of one dot or one dash: far more often noise than an E or a T
			c.lone.clear();
			c.good--;
			c.elements--;
		} else out(c, ch, " ");
	}
}

void view_cw::put_char(Channel &c, int ch)
{
	const int elements = (int)c.rep.size();
	const bool mixed = c.rep.find('.') != std::string::npos && c.rep.find('-') != std::string::npos;
	const std::string s = c.too_long ? std::string() : morse->rx_lookup(c.rep);
	c.rep.clear();
	c.too_long = false;
	if (s.empty()) {
		c.bad++;
		c.recent_bad += 2;
		if (c.recent_bad >= 8) {
			// mostly not Morse at this speed: measure it again
			c.recent_bad = 0;
			c.hint_dot = c.hint_dash = 0;
			c.dot = c.dash = 0;
			c.held.clear();
			if (!c.shown) { c.good = c.bad = c.elements = c.mixed = 0; c.pending.clear(); c.lone.clear(); c.space_sent = true; }
		}
		return;
	}
	c.good++;
	c.elements += elements;
	if (mixed) c.mixed++;
	if (c.recent_bad > 0) c.recent_bad--;
	if (c.space_sent && elements == 1) {
		c.lone = s;
		c.space_sent = false;
		return;
	}
	c.space_sent = false;
	if (c.lone.empty()) out(c, ch, s);
	else {
		const std::string both = c.lone + s;
		c.lone.clear();
		out(c, ch, both);
	}
}

void view_cw::out(Channel &c, int ch, const std::string &s)
{
	c.last_text = frame;
	if (!c.shown) {
		if (!(s == " " && c.pending.empty())) c.pending += s;
		if (c.good >= SHOW_GOOD && 4 * c.bad <= c.good && c.elements >= SHOW_ELEMENTS * c.good && c.mixed >= 2) {
			c.shown = true;
			if (events) for (char ch_ : c.pending) events->channel_char(ch, (int)(c.freq + 0.5), ch_);
			c.pending.clear();
		} else if (c.good + c.bad >= 16) {
			c.good = c.bad = c.elements = c.mixed = 0;
			c.pending.clear();
		}
		return;
	}
	if (events) for (char ch_ : s) events->channel_char(ch, (int)(c.freq + 0.5), ch_);
}
