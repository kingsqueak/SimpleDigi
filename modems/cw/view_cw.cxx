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

// A channel's narrow filter: the Hann window's output averaged over this
// share of a dot at the station's speed; its smoothing a share of a dot as
// well. As the main decoder's (cw.cxx): a whole dot measured 0.8 dB better
// in white noise but ran away on an off-air recording there. Taking the
// window's own 32 ms off the average measured 1 dB worse.
const double NARROW_DOTS = 0.75;
const double SMOOTH_DOTS = 1.0 / 3;
// Until a channel knows its station's speed: that of 30 WPM, so a fast
// station is not smeared out of reach.
const double START_UNIT = 0.04 * FPS;
// How much longer a key-down reads per frame of filter length (and a key-up
// shorter): the edges cross the key's thresholds that much later.
const double STRETCH = 0.4;
// How far a channel may follow its station from where it was found, or
// where it last read a character, Hz.
const double LEASH_HZ = 25.0;
// A signal's peak this far over its noise (its key-up level) is keyed.
const double KEYED = 4.0;
// A channel with no row restarts on a signal this much over its recent peak.
const double RISE = 4.0;
// A channel's own squelch is the setting less CH_SQ_LESS, dB over its
// narrow filter's noise, and no less than CH_SQ_MIN: the narrow filter's
// noise varies less than one bin's, so a channel can key nearer to it than
// the spectrum can find a signal. A key-down counts only if it stood the
// setting less MARK_LESS over the noise at its height: noise alone crosses
// the key's threshold now and then (tests/sweep/cw-browser.md).
const double CH_SQ_LESS = 5.0;
const double MARK_LESS = 4.0;
const double CH_SQ_MIN = 5.0;
// A new signal this much stronger than a channel without a row beside it
// takes that channel over.
const double STEAL = 4.0;
// A channel with no row that has followed this far starts again there.
const double RESTART_HZ = 8.0;
// Two channels this close are one station.
const double SAME_HZ = 15.0;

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
	// The Hann window's outputs a few frames apart share samples, so their
	// noise is correlated: the narrow filter's noise power, against one output's.
	double rho[NFFT / HOP], w2 = 0;
	for (int i = 0; i < NFFT; i++) w2 += (double)window[i] * window[i];
	for (int d = 0; d < NFFT / HOP; d++) {
		double a = 0;
		for (int i = 0; i + d * HOP < NFFT; i++) a += (double)window[i] * window[i + d * HOP];
		rho[d] = a / w2;
	}
	ngain[0] = 1;
	for (int L = 1; L <= ZH; L++) {
		double g = 1;
		for (int d = 1; d < L && d < NFFT / HOP; d++) g += 2.0 * (1.0 - (double)d / L) * rho[d];
		ngain[L] = g / L;
	}
	aud.assign(AUD, 0.0f);
	restart();
}

void view_cw::restart()
{
	for (int ch = 0; ch < CHANNELS; ch++) release(ch);
	memset(ring, 0, sizeof ring);
	ring_at = hop_fill = 0;
	frame = 0;
	nsamp = 0;
	std::fill(aud.begin(), aud.end(), 0.0f);
	for (int k = 0; k < NBIN; k++) { power[k] = peak[k] = noise[k] = warm[k] = logq[k] = 0; masked[k] = false; }
	floor_ = 0;
}

double view_cw::squelch() const
{
	return pow(10.0, std::max(3.0, std::min(cfg.VIEWER_cwsquelch, 40.0)) / 10.0);
}

double view_cw::channel_squelch() const
{
	const double db = std::max(3.0, std::min(cfg.VIEWER_cwsquelch, 40.0)) - CH_SQ_LESS;
	return pow(10.0, std::max(CH_SQ_MIN, db) / 10.0);
}

double view_cw::mark_squelch() const
{
	const double db = std::max(3.0, std::min(cfg.VIEWER_cwsquelch, 40.0)) - MARK_LESS;
	return pow(10.0, std::max(CH_SQ_MIN, db) / 10.0);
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
		aud[(size_t)(nsamp & (AUD - 1))] = (float)buf[i];
		nsamp++;
		if (++hop_fill < HOP) continue;
		hop_fill = 0;
		spectrum();
		levels();
		if (frame > WARM) {
			for (int ch = 0; ch < CHANNELS; ch++)
				if (chan[ch].used) receive(ch, nsamp);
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
	// well over that beside a stronger keyed signal is taken for its clicks.
	// A steady carrier has none (its noise, its key-up level, is its peak).
	for (int k = lo_bin; k <= hi_bin; k++) {
		masked[k] = false;
		for (int j = lo_bin; j <= hi_bin && !masked[k]; j++) {
			const int d = abs(j - k);
			if (d >= 2 && peak[j] > peak[k] * d * d && keyed(j)) masked[k] = true;
		}
	}
	const double sq = squelch();
	const long long text_hold = (long long)std::max(1, cfg.VIEWERtimeout) * FPS;

	for (int ch = 0; ch < CHANNELS; ch++) {
		Channel &c = chan[ch];
		if (!c.used) continue;
		if (c.again && !c.shown) {
			// all it has heard, as far back as the audio goes
			start_channel(ch, std::max(lo_bin, std::min(c.bin, hi_bin)), c.again_hz, frame - c.born);
			continue;
		}
		c.again = false;
		if (c.shown ? frame - c.last_text > text_hold : frame - std::max(c.last_mark, c.born) > 10 * FPS) {
			release(ch);
			continue;
		}
		// two channels that have followed onto one station: the one with a
		// row keeps it, or else the elder
		for (int o = 0; o < ch; o++) {
			Channel &b = chan[o];
			if (!b.used || fabs(b.freq - c.freq) > SAME_HZ) continue;
			const bool drop_c = b.shown || (!c.shown && b.born <= c.born);
			release(drop_c ? ch : o);
			break;
		}
	}

	for (int k = lo_bin; k <= hi_bin; k++) {
		if (peak[k] < sq * std::max(noise[k], floor_)) continue;
		// the top of its signal (a steady carrier beside it is no signal)
		if ((peak[k] < peak[k - 1] && keyed(k - 1)) || (peak[k] < peak[k + 1] && keyed(k + 1))) continue;
		if (masked[k]) continue;
		// a channel already near: this is its signal, unless that channel
		// has no row and this is far stronger than what it hears (it may be
		// on noise beside the station, and would keep the station out)
		bool skip = false, near = false;
		for (int o = 0; o < CHANNELS && !skip; o++) {
			const Channel &b = chan[o];
			if (!b.used || abs(b.bin - k) > 2) continue;
			near = true;
			if (b.shown || b.bin == k || peak[k] < STEAL * peak[b.bin]) skip = true;
		}
		if (skip) continue;
		int ch = -1;
		if (near)
			for (int o = 0; o < CHANNELS; o++)
				if (chan[o].used && abs(chan[o].bin - k) <= 2) {
					release(o);
					if (ch < 0) ch = o;
				}
		if (ch >= 0) {
			start_channel(ch, k, 0, HISTORY - 1);
			continue;
		}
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
		start_channel(ch, k, 0, HISTORY - 1);
	}
}

// A new channel for the signal whose peak is in bin k: from what it missed
// while its signal was coming up, from the first dot. When the turn of its
// phase there says it is some hertz off the signal, it starts again there.
void view_cw::start_channel(int ch, int k, double hz, long long back)
{
	if (hz <= 0) hz = bin_freq(k);
	const long long born = chan[ch].used && chan[ch].again ? chan[ch].born : frame;
	double at = hz, top = 0;
	for (int pass = 0; pass < 2; pass++) {
		chan[ch] = Channel();
		Channel &c = chan[ch];
		c.used = true;
		c.home = hz;
		c.born = born;
		c.last_mark = c.last_text = frame;
		c.cpeak = top;
		c.trial = pass == 0;   // the first pass only measures: no row
		tune(c, at);
		c.start_hz = c.freq;
		set_filters(c, 1, 1);
		fit_filters(c);
		replay_audio(ch, back);
		follow(c, true);
		at = c.freq;
		top = c.top;
	}
	chan[ch].start_hz = chan[ch].freq;
	chan[ch].again = false;
}

void view_cw::replay_audio(int ch, long long back)
{
	Channel &c = chan[ch];
	back = std::min(back, std::min<long long>((AUD - NFFT) / HOP - 2, frame - WARM));
	const long long first = nsamp - (long long)HOP * back;   // the end of the first frame's window
	for (long long s = first - NFFT; s < first - HOP; s++) {
		const float x = aud[(size_t)(s & (AUD - 1))];
		c.mix[s & (NFFT - 1)] = std::complex<float>((float)(x * c.rot.real()), (float)(x * c.rot.imag()));
		c.rot *= c.step;
	}
	for (long long e = first; e <= nsamp; e += HOP) receive(ch, e);
}

// The channel's mixer to hz, within its leash of where it was found.
void view_cw::tune(Channel &c, double hz)
{
	hz = std::max(c.home - LEASH_HZ, std::min(hz, c.home + LEASH_HZ));
	c.freq = hz;
	c.step = std::polar(1.0, -2 * M_PI * hz / RATE);
	c.bin = std::max(1, std::min(NBIN - 2, (int)lround(hz / BIN_HZ)));
}

// One frame of a channel's receiver: the window ending at sample end.
void view_cw::receive(int ch, long long end)
{
	Channel &c = chan[ch];
	for (long long s = end - HOP; s < end; s++) {
		const float x = aud[(size_t)(s & (AUD - 1))];
		c.mix[s & (NFFT - 1)] = std::complex<float>((float)(x * c.rot.real()), (float)(x * c.rot.imag()));
		c.rot *= c.step;
	}
	c.rot /= std::abs(c.rot);
	cplx z = 0;
	for (int i = 0; i < NFFT; i++) {
		const std::complex<float> &m = c.mix[(end - NFFT + i) & (NFFT - 1)];
		z += cplx((double)window[i] * m.real(), (double)window[i] * m.imag());
	}
	c.nsum += z - c.zh[(c.zpos - c.nlen + ZH) % ZH];
	c.zh[c.zpos] = z;
	c.zpos = (c.zpos + 1) % ZH;
	const double a = std::abs(c.nsum) / c.nlen;
	c.asum += a - c.ah[(c.apos - c.slen + AH) % AH];
	c.ah[c.apos] = a;
	c.apos = (c.apos + 1) % AH;
	if (++c.fresh >= 4096) set_filters(c, c.nlen, c.slen);
	const double p = c.asum > 0 ? (c.asum / c.slen) * (c.asum / c.slen) : 0;
	// a channel with no row yet that hears a signal far stronger than what it
	// has heard so far starts again on it: what it holds is likely noise
	if (!c.shown && c.zcount > 2 * FPS && p > RISE * c.cpeak && !c.again) { c.again = true; c.again_hz = 0; }
	c.cpeak = std::max(p, c.cpeak * PEAK_DECAY);
	c.top = std::max(c.top, p);

	// the turn of the phase while the key is down, from outputs as old as
	// the filters make the key's decision
	const int d = std::min((c.nlen + c.slen) / 2, ZH - LAG - 2);
	if (c.key && c.zcount > d + LAG) {
		const cplx &now = c.zh[(c.zpos - 1 - d + 2 * ZH) % ZH];
		const cplx &then = c.zh[(c.zpos - 1 - d - LAG + 2 * ZH) % ZH];
		c.turn += now * std::conj(then);
		c.turns++;
	}
	c.zcount++;

	run_channel(ch, p);
	if (c.used && ++c.tick >= FPS / 2) {
		c.tick = 0;
		follow(c, false);
	}
}

void view_cw::set_filters(Channel &c, int nlen, int slen)
{
	c.nlen = std::max(1, std::min(nlen, ZH - LAG - 2));
	c.slen = std::max(1, std::min(slen, AH - 1));
	c.nsum = 0;
	for (int i = 1; i <= c.nlen; i++) c.nsum += c.zh[(c.zpos - i + ZH) % ZH];
	c.asum = 0;
	for (int i = 1; i <= c.slen; i++) c.asum += c.ah[(c.apos - i + AH) % AH];
	c.fresh = 0;
}

// The narrow filter and the smoothing for the speed the channel reads at.
void view_cw::fit_filters(Channel &c)
{
	double u = START_UNIT;
	if (c.dot > 0) u = unit(c);
	else if (c.hint_dot > 0) u = std::min(u, std::max(0.5 * (c.hint_dash - c.hint_dot), 0.5 * c.hint_dot));
	const int nl = std::max(1, (int)lround(NARROW_DOTS * u));
	const int sl = std::max(1, (int)lround(SMOOTH_DOTS * u));
	if (abs(nl - c.nlen) * 10 <= c.nlen && abs(sl - c.slen) * 10 <= c.slen) return;
	// what has been measured through the old filters, as the new would read it
	const double grow = STRETCH * ((nl - c.nlen) + (sl - c.slen));
	if (c.dot > 0) {
		c.dot = std::max(1.0, c.dot + grow);
		c.dash = std::max(c.dot + 1, c.dash + grow);
	} else if (c.hint_dot > 0) {
		c.hint_dot = std::max(1.0, c.hint_dot + grow);
		c.hint_dash = std::max(c.hint_dot + 1, c.hint_dash + grow);
	}
	set_filters(c, nl, sl);
}

// Toward the station, by the turn of its phase while the key was down: a
// part of the way each half second; jump: all of it, at once.
void view_cw::follow(Channel &c, bool jump)
{
	if (c.turns < (jump ? 20 : 30)) return;
	const double hz = std::arg(c.turn) / (2 * M_PI * LAG * HOP / RATE);
	c.turn = 0;
	c.turns = 0;
	// (a channel with no row yet goes faster: it has nothing to lose)
	const double most = c.shown ? 3.0 : 10.0;
	tune(c, c.freq + (jump ? hz : std::max(-most, std::min(0.5 * hz, most))));
	// one with no row yet that has moved far onto a signal: it starts again
	// there, from as far back as the audio goes, and the leash with it
	if (!jump && !c.shown && !c.again && fabs(c.freq - c.start_hz) > RESTART_HZ) {
		c.again = true;
		c.again_hz = c.freq;
	}
}

// Is the signal in bin k keyed? A steady carrier's key-up level, its noise
// here, is its peak.
bool view_cw::keyed(int k) const
{
	return peak[k] > KEYED * noise[k];
}

// Is bin j a steady carrier beside the signal in bin k: not keyed, and its
// level far over k's noise?
bool view_cw::steady(int j, int k) const
{
	return !keyed(j) && noise[j] > KEYED * noise[k];
}

// The frequency of the signal whose peak is in bin k, from that bin and
// the two beside it.
double view_cw::bin_freq(int k) const
{
	// (a steady carrier beside it is not part of it)
	const double a = steady(k - 1, k) ? std::min(peak[k - 1], peak[k]) : peak[k - 1];
	const double c = steady(k + 1, k) ? std::min(peak[k + 1], peak[k]) : peak[k + 1];
	const double la = log(std::max(a, 1e-30)), lb = log(std::max(peak[k], 1e-30)), lc = log(std::max(c, 1e-30));
	const double curve = la - 2 * lb + lc;
	const double d = curve < 0 ? 0.5 * (la - lc) / curve : 0;
	return (k + std::max(-0.5, std::min(d, 0.5))) * BIN_HZ;
}

// One frame of one channel: is the key down?
void view_cw::run_channel(int ch, double p)
{
	Channel &c = chan[ch];
	// the noise around it: of the bins beside it the quietest (a steady
	// carrier is its bin's noise)
	const double nb = std::min(noise[c.bin], std::min(noise[c.bin - 1], noise[c.bin + 1]));
	const double n = std::max(nb, floor_) * ngain[c.nlen];
	const double sq = channel_squelch();
	const double pk = c.cpeak;
	// Key-down is 9 dB under the recent peak or more: off the air the first
	// dash after a pause is often some dB weaker than the rest, and signals
	// fade. That low, the filter's skirts make every key-down a little longer
	// and every gap as much shorter, which decode_gap() allows for.
	const double on = std::max(0.12 * pk, 0.4 * sq * n);
	const bool now = c.key ? p > 0.5 * on : (pk >= sq * n && !masked[c.bin] && p > on);

	c.run++;
	if (c.key || now) c.mmax = std::max(c.mmax, p);
	if (now != c.key) {
		if (++c.flip >= DEBOUNCE) {
			const int len = c.run - DEBOUNCE;
			c.run = DEBOUNCE;
			c.flip = 0;
			if (c.key) {
				c.key = false;
				// a key-down counts only if it stood high enough over the
				// noise: the narrow filter's noise crosses the key's
				// threshold now and then, most of all as the recent peak of
				// a station that has stopped falls away
				mark_ended(c, ch, len, c.mmax < mark_squelch() * n);
				c.mmax = 0;
			} else {
				c.key = true;
				c.last_mark = frame;
				c.last_gap = c.gap_base + len;
				if (c.dot > 0) decode_gap(c, ch, c.last_gap);
				else if (!c.held.empty()) c.held.push_back(c.last_gap);
			}
		}
	} else {
		c.flip = 0;
		if (!c.key) c.mmax = 0;
	}
	if (!c.key) gap(c, ch, c.gap_base + c.run);
}

void view_cw::mark_ended(Channel &c, int ch, int len, bool weak)
{
	if (weak || len < MIN_MARK || (c.dot > 0 && len < 0.4 * c.dot)) {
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
	// in a word space the filters follow the speed: there a new length
	// cannot break a character (in the main decoder, between the elements of
	// one, it did: tests/sweep/cw-narrow.md)
	if (c.dot > 0 && c.rep.empty() && c.space_sent && len == (int)lround(6 * unit(c))) fit_filters(c);
	if (c.dot > 0 && c.rep.empty() && len > std::max((double)MIN_PAUSE, std::min(PAUSE_DOTS * unit(c), (double)MAX_PAUSE))) {
		c.hint_dot = c.dot;
		c.hint_dash = c.dash;
		c.dot = c.dash = 0;
		c.held.clear();
		fit_filters(c);
	}
}

// The speed, from the key-downs held: they must be of two lengths, one about
// three times the other.
// few: a short transmission has ended and this is all there is; then four
// key-downs will do, if they are clearly of two lengths.
bool view_cw::lock(Channel &c, bool few)
{
	std::vector<int> all;
	for (size_t i = 0; i < c.held.size(); i += 2) all.push_back(c.held[i]);
	const size_t need = few ? 4 : LOCK_MARKS;
	// the first few may be noise from before the station: without them
	for (size_t st = 0; st + need <= all.size(); st++) {
		std::vector<int> m(all.begin() + std::max(st, all.size() > 24 ? all.size() - 24 : 0), all.end());
		if (m.size() < need || !lock_marks(c, m, few)) continue;
		if (st > 0) c.held.erase(c.held.begin(), c.held.begin() + 2 * st);   // it still starts with a mark
		return true;
	}
	return false;
}

bool view_cw::lock_marks(Channel &c, std::vector<int> &m, bool few)
{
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
	c.home = c.freq;   // on a station: the leash goes with it as it drifts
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
		if (!c.trial && c.good >= SHOW_GOOD && 4 * c.bad <= c.good && c.elements >= SHOW_ELEMENTS * c.good && c.mixed >= 2) {
			c.shown = true;
			c.home = c.freq;   // the leash from where its station is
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
