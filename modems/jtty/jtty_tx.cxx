// jtty_tx.cxx -- JTTY transmit (see jtty_tx.h).
//
// The waveform is compiled with -ffp-contract=off (CMakeLists.txt) so that
// it is the same on every machine: x86-64 builds of WSJT-X do not fuse
// multiply-adds either.
//
// Copyright (C) 2026 the WSJT-X authors (the Fortran and C++ ported) and the
// SimpleDigi authors (this port). GNU General Public License, version 3 or later.
#include "jtty_tx.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace jtty {

const char FILLER[6] = "<<<<<";

// ---- text ------------------------------------------------------------------

namespace {

bool is_source_char(unsigned char c)
{
	return (c >= 'a' && c <= 'z') || (c != 0 && strchr(ALPHABET, c) != 0);
}

bool is_blank(unsigned char c) { return c == ' ' || (c >= 9 && c <= 13); }

std::string trim(const std::string &s)
{
	size_t a = 0, b = s.size();
	while (a < b && is_blank((unsigned char)s[a])) a++;
	while (b > a && is_blank((unsigned char)s[b - 1])) b--;
	return s.substr(a, b - a);
}

bool blank_text(const std::string &s) { return trim(s).empty(); }

} // namespace

std::string prepare_text(const std::string &in, bool *substituted)
{
	std::string out;
	out.reserve(in.size());
	bool sub = false;
	for (size_t i = 0; i < in.size(); ) {
		const unsigned char c = (unsigned char)in[i];
		if (c < 0x80) {
			i++;
			if (c == 0 || c == '~') { out += ' '; sub = true; }
			else if (c == '\n' || c == '\r') out += '\n';
			else if (is_source_char(c)) out += (char)c;
			else { out += '#'; sub = true; }
			continue;
		}
		// a UTF-8 sequence: one character, '#' for each UTF-16 unit it makes
		int len = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
		int k = 1;
		while (k < len && i + k < in.size() && ((unsigned char)in[i + k] & 0xC0) == 0x80) k++;
		out += (len == 4 && k == 4) ? "##" : "#";
		sub = true;
		i += k;
	}
	if (substituted) *substituted = sub;
	return out;
}

int next_segment_length(const std::string &line, int offset, int maximum)
{
	const int size = (int)line.size();
	if (offset < 0 || offset >= size || maximum <= 0) return 0;
	int length = std::min(std::min(size - offset, maximum), (int)MESSAGE_LEN);
	if (offset + length < size && line[offset + length] != ' ') {
		for (int i = length - 1; i > 0; --i) {
			if (line[offset + i] == ' ' && !blank_text(line.substr(offset, i))) {
				length = i + 1;
				break;
			}
		}
	}
	return length;
}

size_t plan_commit(const std::string &u, bool force)
{
	if (u.empty()) return 0;
	if (force) return u.size();
	// the end of the last word followed by a space (or a line break)
	for (size_t i = u.size(); i > 0; i--) {
		const char c = u[i - 1];
		if (c != ' ' && c != '\n') continue;
		// a complete word must lie before it
		for (size_t j = 0; j + 1 < i; j++)
			if (u[j] != ' ' && u[j] != '\n') return i;
		return 0;
	}
	return 0;
}

std::string strip_filler(const std::string &text)
{
	auto is_filler = [&](size_t k) { return k + 5 <= text.size() && text.compare(k, 5, FILLER) == 0; };
	std::string collapsed;
	for (size_t i = 0; i < text.size(); ) {
		size_t k = i;
		while (k < text.size() && is_blank((unsigned char)text[k])) k++;
		if (is_filler(k)) {
			while (is_filler(k)) {
				k += 5;
				while (k < text.size() && is_blank((unsigned char)text[k])) k++;
			}
			collapsed += ' ';
		}
		else {
			k = std::max(k, i + 1);
			collapsed.append(text, i, k - i);
		}
		i = k;
	}
	std::string out;
	bool separate = false;
	for (unsigned char c : collapsed) {
		if (is_blank(c) || c == 133 || c == 160) separate = !out.empty();
		else {
			if (separate) { out += ' '; separate = false; }
			out += (char)c;
		}
	}
	return out;
}

// ---- the receiver's line ---------------------------------------------------

void ReceivedLine::add(Frame f)
{
	std::string decoded;
	bool trailing = false, eom = false;
	if (!unpack_frame(f, decoded, trailing, eom)) return;
	if (!open) {
		// jtty_mdecode's new message: a leading "599 " gets a blank before it
		raw = decoded.compare(0, 4, "599 ") == 0 ? "~" + decoded : decoded;
		open = true;
	}
	else raw += (sep ? " " : "") + decoded;
	sep = trailing;
	if (eom) open = false;
}

std::string ReceivedLine::shown() const
{
	std::string m = raw.size() > MESSAGE_LEN ? raw.substr(0, MESSAGE_LEN) : raw;
	for (size_t i = 0; i + 5 <= m.size(); i++)
		if (m.compare(i, 5, "~~~~~") == 0) m.replace(i, 5, " ... ");
	for (char &c : m) if (c == '~') c = ' ';
	return strip_filler(m);
}

// ---- an over ---------------------------------------------------------------

namespace {
bool ends_in_filler(const std::string &raw)
{
	return raw.size() >= 5 && raw.compare(raw.size() - 5, 5, FILLER) == 0;
}
}

bool Over::fits(const std::string &text, bool final, Segment &s) const
{
	std::string msg = text;
	std::vector<Frame> frames;
	int n = pack_message(msg, frames, profile, final);
	if (n < 0 && profile != EXCHANGE_UNKNOWN) {
		msg = text;   // an exchange the profile cannot read: as plain text
		n = pack_message(msg, frames, EXCHANGE_UNKNOWN, final);
	}
	if (n <= 0) return false;
	ReceivedLine l = planned;
	int widest = 0;
	for (Frame f : frames) {
		l.add(f);   // raw is now the message this frame belongs to
		widest = std::max(widest, (int)l.raw.size() + (l.open && l.sep ? 1 : 0));
	}
	if (widest > (final ? (int)RECEIVER_COLUMNS : RECEIVER_COLUMNS - OPEN_RESERVE)) return false;
	s.frames = frames;
	s.final = final;
	s.filler = false;
	s.text = msg;
	return true;
}

Segment Over::filler()
{
	Segment s;
	if (!fits(FILLER, false, s) && !fits(FILLER, true, s)) {
		reset();   // cannot happen with the reserve kept; start afresh
		fits(FILLER, false, s);
	}
	s.filler = true;
	take(s);
	return s;
}

std::vector<Segment> Over::commit(const std::string &text, bool final, bool after_word, size_t *dropped)
{
	std::vector<Segment> out;
	size_t lost = 0;
	std::vector<std::string> lines;
	for (size_t start = 0;;) {
		const size_t end = text.find('\n', start);
		lines.push_back(text.substr(start, end == std::string::npos ? std::string::npos : end - start));
		if (end == std::string::npos) break;
		start = end + 1;
	}
	bool first_piece = true;
	for (size_t li = 0; li < lines.size(); li++) {
		const std::string &line = lines[li];
		const bool line_ends = li + 1 < lines.size() || final;
		for (int off = 0; off < (int)line.size(); ) {
			const int len = next_segment_length(line, off);
			const std::string piece = line.substr((size_t)off, (size_t)len);
			if (blank_text(piece)) { off += len; continue; }
			// the text before this one ended in five letters of TEXT5: a
			// diddle frame keeps the words apart
			if (first_piece && after_word && planned.open && !planned.sep && !planned.raw.empty()
			    && planned.raw.back() != '~' && !ends_in_filler(planned.raw) && !is_blank((unsigned char)piece[0]))
				out.push_back(filler());
			first_piece = false;
			const bool want_final = line_ends && blank_text(line.substr((size_t)(off + len)));
			Segment s;
			if (fits(piece, want_final, s)) {
				take(s);
				out.push_back(s);
				off += len;
				continue;
			}
			// too wide for the message going on (or not encodable): end the
			// message with as much as fits, cut after a word if possible
			int cut = 0;
			for (int c = len - 1; c > 0 && !cut; c--)
				if (piece[(size_t)c] == ' ' && !blank_text(piece.substr(0, (size_t)c)) && fits(piece.substr(0, (size_t)c), true, s)) cut = c;
			for (int c = len - 1; c > 0 && !cut; c--)
				if (!blank_text(piece.substr(0, (size_t)c)) && fits(piece.substr(0, (size_t)c), true, s)) cut = c;
			if (cut) {
				take(s);
				out.push_back(s);
				off += cut;
				continue;
			}
			if (planned.open) {
				// nothing of it fits after what the far end has: close that
				// message and try the piece again on a new one
				Segment f;
				if (fits(FILLER, true, f)) { f.filler = true; take(f); out.push_back(f); }
				else reset();
				continue;
			}
			lost += (size_t)len;   // does not encode even on a message of its own
			off += len;
		}
	}
	if (dropped) *dropped = lost;
	return out;
}

// ---- the waveform ------------------------------------------------------------

namespace {

// Degree-7 fits to H(s) = 0.5 erfc(2 pi sqrt(2/ln 2) s), six regions of [0, 0.4]
// (waveform_kernels.f90, gaussian_tail_coefficients, a region per row).
const float TAIL[6][8] = {
	{ 5.0000001060e-01f, -4.0143699492e-01f, 2.7879711670e-05f, 6.7525139834e-02f,
	  8.4390282254e-04f, -1.2019631203e-02f, 1.8832168991e-03f, 3.2416026847e-04f },
	{ 1.5714766810e-01f, -2.4196063061e-01f, 1.2248410863e-01f, -4.0768555284e-04f,
	  -2.0931988665e-02f, 4.9998295295e-03f, 1.3055976697e-03f, -5.5327145377e-04f },
	{ 2.2083633794e-02f, -5.2982998986e-02f, 5.3648991606e-02f, -2.7283679391e-02f,
	  4.7874692750e-03f, 2.1822789881e-03f, -1.4261730032e-03f, 2.5957854055e-04f },
	{ 1.2691003031e-03f, -4.2149261689e-03f, 6.4025699484e-03f, -5.7789798419e-03f,
	  3.3382097089e-03f, -1.2173568110e-03f, 2.5020123015e-04f, -2.0330375958e-05f },
	{ 2.8487585466e-05f, -1.2180120633e-04f, 2.4641871082e-04f, -3.1031749180e-04f,
	  2.6601979334e-04f, -1.5570536506e-04f, 5.6917427841e-05f, -9.7759014033e-06f },
	{ 2.4364111365e-07f, -1.2782691538e-06f, 3.2216653813e-06f, -5.1118894247e-06f,
	  5.5147612333e-06f, -3.9805748439e-06f, 1.7311866883e-06f, -3.3974367042e-07f },
};

const double TWOPI64 = 8.0 * atan(1.0);
const float TWOPI32 = 6.28318548202514648438f;   // 8.0_real32 * atan(1.0_real32)

// prepare_narrow_steps: the phase step of samples first+1 .. first+n of a
// symbol (steps[1..n]), with the Gaussian tails of its neighbours.
void narrow_steps(int first, int n, int nsps, int region_scale, int next_tone, int current_tone,
                  int previous_tone, double peak, double carrier, double scale, double *steps)
{
	const double inverse_nsps = 1.0 / nsps;
	const float inverse_nsps32 = 1.0f / (float)nsps;
	const double cutoff = 6.0 / region_scale;
	const double center = (double)current_tone;
	int i = 1;
	while (i <= n) {
		const int position = first + i;
		int last;
		if ((double)position > cutoff * nsps && (double)position < (1.0 - cutoff) * nsps) {
			last = std::min(n, std::max(i, (int)std::ceil((1.0 - cutoff) * nsps) - 1 - first));
			for (int j = i; j <= last; j++) steps[j] = (peak * center + carrier) * scale;
		}
		else {
			int region, origin, direction;
			double difference;
			if ((double)position >= (1.0 - cutoff) * nsps) {
				region = std::min(5, std::max(0, (int)((double)(nsps - position) * inverse_nsps * region_scale)));
				last = std::min(n, std::max(i, (int)std::floor(nsps * (1.0 - (double)region / region_scale)) - first));
				origin = nsps - first;
				direction = -1;
				difference = (double)next_tone - center;
			}
			else {
				region = std::min(5, std::max(0, (int)((double)position * inverse_nsps * region_scale)));
				last = std::min(n, std::max(i, (int)std::ceil((double)nsps * (region + 1) / region_scale) - 1 - first));
				origin = first;
				direction = 1;
				difference = (double)previous_tone - center;
			}
			const float *c = TAIL[region];
			for (int j = i; j <= last; j++) {
				const float u = (float)(origin + direction * j) * inverse_nsps32 * (float)region_scale - (float)region;
				const float tail = std::max(0.0f, c[0] + u * (c[1] + u * (c[2] + u * (c[3] + u * (c[4] + u * (c[5] + u * (c[6] + u * c[7])))))));
				steps[j] = (peak * (center + difference * (double)tail) + carrier) * scale;
			}
		}
		i = last + 1;
	}
}

// emit_real: an odd degree-9 minimax sine of each phase
float emit_real(double phase)
{
	const float pi = 3.14159265358979323846f, inverse_pi = 1.0f / pi;
	const float tau_lo = -1.748455600074495e-7f;
	const float c1 = -1.66666567325592041e-01f, c2 = 8.33301711827516556e-03f;
	const float c3 = -1.98066147277131677e-04f, c4 = 2.60005481322878040e-06f;
	float x = (float)phase;
	const float cycle = std::copysign((float)std::min(1, (int)(std::fabs(x) * inverse_pi)), x);
	x = (x - cycle * TWOPI32) - cycle * tau_lo;
	x = std::copysign(std::min(std::fabs(x), pi - std::fabs(x)), x);
	const float x2 = x * x;
	return x + (x * x2) * (c1 + x2 * (c2 + x2 * (c3 + x2 * (c4))));
}

} // namespace

void render_wave(const int *tones, int nsym, int rate, float f0, std::vector<float> &wave)
{
	const int nsps = TX_NSPS * rate / TX_RATE;
	const int nwave = nsps * nsym;
	wave.assign((size_t)std::max(nwave, 0), 0.0f);
	if (nsym <= 0 || nwave <= 0) return;
	// gen_ft8wave_samples -> render_gfsk (BT 2, h 1, the edge symbols
	// repeated, real output, every sample)
	const float fsample = (float)rate;
	const double carrier = TWOPI64 * (double)f0 / (double)fsample;
	const double constant_peak = TWOPI64 * 1.0 / (double)nsps;
	const float pulse_bound = std::fabs(TWOPI32 * 1 / (float)nsps);
	int maxtone = 0, mintone = 0;
	for (int i = 0; i < nsym; i++) { maxtone = std::max(maxtone, std::abs(tones[i])); mintone = std::min(mintone, tones[i]); }
	const double bound = std::fabs(carrier) + 3.0 * (double)pulse_bound * (double)maxtone;
	enum { GENERAL, BOUNDED, POSITIVE } wrap = GENERAL;
	if (bound <= 0.5 * TWOPI64) wrap = BOUNDED;
	if (wrap == BOUNDED && carrier >= 0 && mintone >= 0) wrap = POSITIVE;   // the pulse is positive

	double phases[257];
	double phi = 0;
	for (int first = 0; first < nwave; ) {
		const int raw = nsps + first, q = raw / nsps, r = raw % nsps;
		const int n = std::min(std::min(256, nsps - r), nwave - first);
		int t0 = 0, t1 = 0, t2 = 0;   // the previous, this and the next symbol's tone
		if (q >= 2 && q <= nsym + 1) t0 = tones[q - 2];
		if (q >= 1 && q <= nsym) t1 = tones[q - 1];
		if (q >= 0 && q < nsym) t2 = tones[q];
		if (q == 0) t1 = tones[0];
		if (q == 1) t0 = tones[0];
		if (q == nsym) t2 = tones[nsym - 1];
		if (q == nsym + 1) t1 = tones[nsym - 1];
		if (q == nsym + 2) t0 = tones[nsym - 1];
		narrow_steps(r, n, nsps, 15, t2, t1, t0, constant_peak, 0.0, 1.0, phases);
		for (int i = 1; i <= n; i++) {
			const double increment = phases[i] + carrier;
			phases[i] = phi;
			if (wrap == POSITIVE) {
				phi = phi + increment;
				if (phi >= TWOPI64) phi = phi - TWOPI64;
			}
			else if (wrap == BOUNDED) {
				const double s = phi + increment;
				phi = s >= TWOPI64 ? s - TWOPI64 : s <= -TWOPI64 ? s + TWOPI64 : s;
			}
			else phi = std::fmod(phi + increment, TWOPI64);
			wave[(size_t)(first + i - 1)] = emit_real(phases[i]);
		}
		first += n;
	}
	// apply_waveform_ramp at both ends: an eighth of a symbol
	const int nramp = (int)std::lround(nsps / 8.0);
	const float denominator = (float)(2 * nramp);
	for (int i = 0; i < nramp && i < nwave; i++) {
		float &a = wave[(size_t)i];
		a = a * (1 + -1.0f * std::cos(TWOPI32 * (float)i / denominator)) / 2;
		float &b = wave[(size_t)(nwave - nramp + i)];
		b = b * (1 + 1.0f * std::cos(TWOPI32 * (float)i / denominator)) / 2;
	}
}

void render_pcm(const int *tones, int nsym, int rate, float f0, std::vector<int16_t> &pcm)
{
	std::vector<float> wave;
	render_wave(tones, nsym, rate, f0, wave);
	pcm.resize(wave.size());
	for (size_t i = 0; i < wave.size(); i++) {
		float v = wave[i] * 32767.0f;
		if (v > 32767.0f) v = 32767.0f;
		if (v < -32768.0f) v = -32768.0f;
		// Qt 5's qRound(float)
		pcm[i] = (int16_t)(v >= 0.0f ? (int)(v + 0.5f) : (int)(v - (float)(int)(v - 1) + 0.5f) + (int)(v - 1));
	}
}

} // namespace jtty
