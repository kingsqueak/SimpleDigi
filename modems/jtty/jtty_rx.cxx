// jtty_rx.cxx -- JTTY receive (see jtty_rx.h).
//
// Variable names follow the Fortran so the two can be read side by side.
// Arithmetic is in single precision where WSJT-X's is, so that the same
// audio gives the same candidates; times of day are in double as there.
#include "jtty_rx.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstring>
#include "jtty_codec.h"
#include "jtty_fec.h"
#include "gfft.h"

namespace jtty {

namespace {

typedef std::complex<float> cf;

// gfortran's complex product (no NaN recovery), a*b and a*conj(b)
inline cf cmul(cf a, cf b) { return cf(a.real() * b.real() - a.imag() * b.imag(), a.real() * b.imag() + a.imag() * b.real()); }
inline cf cmulc(cf a, cf b) { return cf(a.real() * b.real() + a.imag() * b.imag(), a.imag() * b.real() - a.real() * b.imag()); }
inline float pw(cf z) { return z.real() * z.real() + z.imag() * z.imag(); }

inline int nint(float x) { return (int)lroundf(x); }
inline int nint(double x) { return (int)lround(x); }
inline float db(float x) { return x > 1.259e-10f ? 10.0f * log10f(x) : -99.0f; }

const int MAX_FRAMES_ = MAX_FRAMES;
const int MAXCAND = 100, MAXCHAN = 16;
const float CHANWIDTH = 300.0f, FSAMPLE = 6000.0f;
const int MAX_ACTIVE = 30, MAX_RECENT = MAX_ACTIVE * MAX_FRAMES_, MAX_CONTINUATION_GAP = 3;
const int MAX_RETRO_STEPS = 3, MAX_SUBTRACTED = 16;
const float FRAME_HISTORY_TIME_TOLERANCE = 0.05f, FRAME_HISTORY_FREQ_TOLERANCE = 3.0f;
const float NEAR_SIMULTANEOUS_FREQ_TOLERANCE = 12.0f, CONTINUATION_TIME_TOLERANCE = 0.1f;
const float ALIAS_FREQ_TONES = 2.5f, ALIAS_MAX_SYMBOL_FRACTION = 0.25f;
const int ALIAS_MIN_OVERLAP = 9, MAX_ALIAS_REFERENCES = 32;
const float ALIAS_MIN_AGREEMENT = 0.8f, SNR_FLOOR_DB = -17.0f;
const float TWOPI = 6.283185307179586f;

// Fortran's fixed 80-character text, kept without its trailing blanks
std::string fit80(const std::string &s)
{
	std::string t = s.size() > MESSAGE_LEN ? s.substr(0, MESSAGE_LEN) : s;
	size_t n = t.size();
	while (n > 0 && t[n - 1] == ' ') n--;
	t.resize(n);
	return t;
}

// display_message_text: '~~~~~' (missed frames) as ' ... ', '~' a space,
// one leading space dropped
std::string display_text(const std::string &decoded)
{
	std::string m = decoded;
	const int n = (int)m.size();
	for (int i = 0; i + 5 <= n; i++)
		if (m.compare(i, 5, "~~~~~") == 0) m.replace(i, 5, " ... ");
	for (char &c : m) if (c == '~') c = ' ';
	if (!m.empty() && m[0] == ' ') m.erase(0, 1);
	return fit80(m);
}

} // namespace

struct Receiver::Impl {
	struct Decode {
		float f1 = 0, xdt = 0, snrdb = 0;
		double tsync = 0;
		std::string decoded;
		bool trailing_sep = false, is_last = false;
	};
	struct Assembly {
		int64_t id = 0;
		float f1 = 0, start_snr = 0;
		double tsync = 0, start_tsync = 0;
		int k = 0;
		std::string decoded;
		bool trailing_sep = false;
	};
	struct Fingerprint { float f1; double tsync; };
	struct Pending {
		int64_t id; float f1; double start, latest; float snr; std::string decoded; bool complete; int terminal;
	};
	struct Interferer { float f1; double tsync; int payload[PAYLOAD_BITS]; };

	// geometry
	const int nsps, nss, nframe, nchunk, step, nchunk6, nana, nframe6, ntstep, ntgrid;
	const int nfft = 8192, nh2 = 4096;
	const float df2 = FSAMPLE / 8192, baud, dt = 1.0f / FSAMPLE;
	const int nfz, ntz;

	g_fft<float> fft_sync{ 8192 }, fft_ana{ 32768 }, fft_half{ 16384 }, fft_sub{ 32768 };
	FrameDecoder fec;
	std::vector<cf> csync, ctones, cw, c0, c1, work;
	std::vector<float> ref_re, ref_im;   // the payload correlator's tone references, [sample][tone]
	std::vector<float> s0, s0ch0, column_peak;
	std::vector<int> column_peak_bin;

	// receive state (the Fortran module's)
	std::vector<Assembly> active;
	std::vector<Fingerprint> recent;
	std::vector<Pending> pending;
	int64_t next_message_id = 1;
	struct AliasRef { float f1; double tsync; int tones[NSYM]; };
	std::vector<AliasRef> alias_refs;
	int next_alias_ref = 0;

	// the buffer and the windows
	std::vector<int16_t> buf;
	int64_t buf_start = 0, first_search = 0, next_search = 0;

	// one jtty_mdecode call's
	struct Subtracted { float f1; double tsync; int payload[PAYLOAD_BITS]; };
	std::vector<Subtracted> subtracted;
	double t0 = 0;                      // sample_time(istart)
	int ncand = 0, n_ch0_ok = 0, nchan = 0;
	Decode cand[MAXCAND];
	int ja_ch0_ok[16], jb_ch0_ok[16];
	float f1_ch0_ok[16];
	double tsync_ch0_ok[16];
	bool any_subtracted = false, s0_valid = false, interferer = false;
	int ichan = 0, ipass = 0, ja = 0, jb = 0, first_sync_bin = 0, last_sync_bin = 0, nstep_search = 0;
	float fc = 0, fwid = 0, pt = 0, pa = 0;
	int nsync = 0, irxsync[NSYNC], irxchan[NDATA];
	int ndecodes = 0;                   // frames decoded since begin() (rjtty's count)
	cf mixer_osc, mixer_step;
	int mixed_until = -1;
	const SearchParams *par = 0;
	std::function<void(const FrameReport &)> *on_frame = 0;

	explicit Impl(int nsps_)
		: nsps(nsps_), nss(nsps_ / 2), nframe(NSYM * nsps_), nchunk(nframe + nframe / 4), step(nframe / 4),
		  nchunk6(nchunk / 2), nana(1 << (int)lroundf(logf((float)nchunk) / logf(2.0f) + 0.5f)),
		  nframe6(NSYM * (nsps_ / 2)), ntstep(nframe6 / 4), ntgrid(ntstep / 12),
		  baud(FSAMPLE / (float)(nsps_ / 2)), nfz(nint(10.0f / (FSAMPLE / 8192))), ntz(nint(0.016f * 6000.0f / 12.0f))
	{
		// gen_syncwave
		csync.resize(NSYNC * nss);
		{
			const float twopi = 8.0f * atanf(1.0f), fsample = 6000.0f, dts = 1.0f / fsample, bd = fsample / nss;
			float phi = 0;
			int k = 0;
			for (int i = 0; i < NSYNC; i++) {
				const float dphi = twopi * bd * SYNC_TONES[i] * dts;
				for (int j = 0; j < nss; j++) { csync[k++] = cf(cosf(phi), sinf(phi)); phi = phi + dphi; }
			}
		}
		// the sync stage's tones (ctones) and the payload correlator's
		ctones.resize(4 * nss);
		ref_re.resize(4 * nss);
		ref_im.resize(4 * nss);
		for (int i = 0; i < 4; i++) {
			float phi = 0;
			const float dphi = i * TWOPI / (float)nss;
			for (int j = 0; j < nss; j++) { ctones[i * nss + j] = cf(cosf(phi), sinf(phi)); phi = phi + dphi; }
			const float TWO_PI = 6.2831853071795864769f;
			float phase = 0;
			const float phase_step = TWO_PI * (float)i / (float)nss;
			for (int j = 0; j < nss; j++) {
				ref_re[j * 4 + i] = cosf(phase);
				ref_im[j * 4 + i] = sinf(phase);
				phase = phase + phase_step;
			}
		}
		// subtract_jtty's low-pass filter: about two symbols, cos^2
		{
			const int nfilt = 2 * nss;
			const float pi = 4.0f * atanf(1.0f);
			std::vector<float> window(nfilt + 1);
			float sumw = 0;
			for (int j = -nfilt / 2; j <= nfilt / 2; j++) {
				const float c = cosf(pi * j / nfilt);
				window[j + nfilt / 2] = c * c;
				sumw = sumw + window[j + nfilt / 2];
			}
			cw.assign(nana, cf(0, 0));
			for (int lag = -nfilt / 2 - 1; lag <= nfilt / 2 - 1; lag++)   // tap at lag is window(lag+1)
				cw[(lag + nana) % nana] = cf(window[lag + 1 + nfilt / 2] / sumw, 0);
			fft_sub.ComplexFFT(cw.data());
		}
		c0.resize(nana);
		c1.resize(nchunk6);
		work.resize(nana);
		s0.assign((size_t)(ntgrid + 1) * (nh2 + 1), 0.0f);
		s0ch0.assign((size_t)(ntgrid + 1) * (nh2 + 1), 0.0f);
		column_peak.resize(ntgrid + 1);
		column_peak_bin.resize(ntgrid + 1);
	}

	float &S0(int bin, int col) { return s0[(size_t)col * (nh2 + 1) + bin]; }
	float &S0C(int bin, int col) { return s0ch0[(size_t)col * (nh2 + 1) + bin]; }

	// ---- signal processing --------------------------------------------------

	// ana64a: 12 kHz samples to the analytic signal at 6 kHz
	void ana64a(const int16_t *pcm)
	{
		const float fac = 2.0f / (32767.0f * nana);
		for (int i = 0; i < nchunk; i++) work[i] = cf(fac * pcm[i], 0);
		std::fill(work.begin() + nchunk, work.end(), cf(0, 0));
		fft_ana.ComplexFFT(work.data());
		const int nfft2 = nana / 2;
		for (int i = nfft2 / 2 + 1; i < nfft2; i++) work[i] = 0;
		work[0] *= 0.5f;
		fft_half.InverseComplexFFT(work.data());   // scaled by 1/16384; four2a is not
		for (int i = 0; i < nchunk6; i++) c0[i] = work[i] * (float)nfft2;
		std::fill(c0.begin() + nchunk6, c0.end(), cf(0, 0));
	}

	// twkfreq with a(2) = a(3) = 0: c1 = c0 mixed by f Hz
	void twkfreq(int npts, float f)
	{
		const float dphi = f * (6.283185307f / FSAMPLE);
		const cf wstep(cosf(dphi), sinf(dphi));
		cf w(1, 0);
		for (int i = 0; i < npts; i++) { w = cmul(w, wstep); c1[i] = cmul(w, c0[i]); }
	}

	void mix_candidate_symbols(int first, int symbol_count, float f1)
	{
		if (first < 0) {
			twkfreq(nchunk6, -f1);
			mixed_until = -1;
			return;
		}
		if (first >= nchunk6) return;
		const int available = std::min(symbol_count, (nchunk6 - first) / nss);
		const int last = first + available * nss;
		if (mixed_until != first) {   // jtty_mixer_start
			const float phase_step = -f1 * (6.283185307f / FSAMPLE);
			mixer_step = cf(cosf(phase_step), sinf(phase_step));
			mixer_osc = cf(1, 0);
			for (int i = 0; i < first; i++) mixer_osc = cmul(mixer_osc, mixer_step);
		}
		for (int i = first; i < last; i++) {
			mixer_osc = cmul(mixer_osc, mixer_step);
			c1[i] = cmul(mixer_osc, c0[i]);
		}
		mixed_until = last;
	}

	// the reference GFSK waveform of a frame (gen_ft8wave, BT 2), unit amplitude
	void gen_wave(const int *tones, int nsym, float f0, std::vector<cf> &out)
	{
		const int n = nsym * nss;
		static thread_local std::vector<double> pulse, dphi;
		pulse.resize(3 * nss);
		const double c = M_PI * sqrt(2.0 / log(2.0)), bt = 2.0;
		for (int i = 0; i < 3 * nss; i++) {
			const double t = (i + 1 - 1.5 * nss) / nss;
			pulse[i] = 0.5 * (erf(c * bt * (t + 0.5)) - erf(c * bt * (t - 0.5)));
		}
		dphi.assign((size_t)(nsym + 2) * nss, 0.0);
		const double peak = 2 * M_PI / nss;
		for (int j = 0; j < nsym; j++)
			for (int i = 0; i < 3 * nss; i++) dphi[(size_t)j * nss + i] += peak * pulse[i] * tones[j];
		for (int i = 0; i < 2 * nss; i++) dphi[i] += peak * tones[0] * pulse[nss + i];
		for (int i = 0; i < 2 * nss && (size_t)(nsym * nss + i) < dphi.size(); i++)
			dphi[(size_t)nsym * nss + i] += peak * tones[nsym - 1] * pulse[i];
		const double ofs = 2 * M_PI * f0 / FSAMPLE;
		out.resize(n);
		double phi = 0;
		for (int k = 0; k < n; k++) {
			out[k] = cf((float)cos(phi), (float)sin(phi));
			phi = fmod(phi + dphi[nss + k] + ofs, 2 * M_PI);
		}
		const int nramp = (int)lround(nss / 8.0);
		for (int i = 0; i < nramp; i++) {
			out[i] *= (float)((1 - cos(2 * M_PI * i / (2.0 * nramp))) / 2);
			out[n - nramp + i] *= (float)((1 + cos(2 * M_PI * i / (2.0 * nramp))) / 2);
		}
	}

	// subtract_jtty: take a decoded frame out of c0
	void subtract(const int *tones59, float f1, float xdt)
	{
		static thread_local std::vector<cf> cref;
		gen_wave(tones59, NSYM, f1, cref);
		const int nstart = nint(xdt * FSAMPLE);
		std::fill(work.begin(), work.end(), cf(0, 0));
		for (int i = 0; i < nframe6; i++) {
			const int j = nstart + i;
			if (j >= 0 && j < nchunk6) work[i] = cmulc(c0[j], cref[i]);
		}
		fft_sub.ComplexFFT(work.data());
		for (int i = 0; i < nana; i++) work[i] = cmul(work[i], cw[i]);
		fft_sub.InverseComplexFFT(work.data());   // the 1/N is the filter's
		for (int i = 0; i < nframe6; i++) {
			const int j = nstart + i;
			if (j >= 0 && j < nchunk6) c0[j] -= cmul(work[i], cref[i]);
		}
	}

	// jtty_peakup: refine a channel-0 candidate's time and frequency
	void peakup(float xdt0, float f0, float &xdt, float &f1, float &snr)
	{
		const int npsync = NSYNC * nss, hop = 4;
		cf qstep[NSYNC], zcur[NSYNC], zbest[NSYNC];
		for (int i = 0; i < NSYNC; i++) qstep[i] = cmulc(csync[i * nss + hop], csync[i * nss]);
		const float fsample = 6000.0f, dts = 1.0f / fsample;
		const int ia = std::max(0, nint((xdt0 - 0.004f) / dts));
		const int ib = std::min(nchunk6 - npsync, nint((xdt0 + 0.004f) / dts));
		float pmax = 0, fpk = 0, xdtpk = 0;
		for (int idf = -5; idf <= 5; idf++) {
			const float a1 = -f0 + 0.5f * idf;
			if (ib + npsync > 0) twkfreq(ib + npsync, a1);
			if (ia <= ib) {
				for (int i = 0; i < NSYNC; i++) {
					cf z(0, 0);
					for (int r = 0; r < nss; r++) z += cmulc(c1[ia + i * nss + r], csync[i * nss + r]);
					zcur[i] = z;
				}
			}
			for (int i0 = ia; i0 <= ib; i0 += hop) {
				float p = 0;
				for (int i = 0; i < NSYNC; i++) p = p + zcur[i].real() * zcur[i].real() + zcur[i].imag() * zcur[i].imag();
				if (p > pmax) {
					pmax = p;
					fpk = -a1;
					xdtpk = i0 * dts;
					std::copy(zcur, zcur + NSYNC, zbest);
				}
				if (i0 + hop <= ib) {
					for (int i = 0; i < NSYNC; i++) {
						const int istart = i * nss;
						cf z(0, 0);
						for (int r = 0; r < hop; r++) z += cmulc(c1[i0 + istart + r], csync[istart + r]);
						zcur[i] = cmul(qstep[i], zcur[i] - z);
						z = cf(0, 0);
						for (int r = 0; r < hop; r++) z += cmulc(c1[i0 + istart + nss + r], csync[istart + nss - hop + r]);
						zcur[i] += z;
					}
				}
			}
		}
		// stage 2: fit the phase ramp across the 13 sync symbols
		if (pmax > 0) {
			const float PI = 3.141592653589793f, tsym = nss / fsample;
			float phase[NSYNC], uw[NSYNC];
			for (int i = 0; i < NSYNC; i++) phase[i] = atan2f(zbest[i].imag(), zbest[i].real());
			uw[0] = phase[0];
			for (int i = 1; i < NSYNC; i++) {
				float dphi = phase[i] - phase[i - 1];
				while (dphi > PI) dphi = dphi - TWOPI;
				while (dphi < -PI) dphi = dphi + TWOPI;
				uw[i] = uw[i - 1] + dphi;
			}
			const float xm = 6.0f;
			float ym = 0;
			for (int i = 0; i < NSYNC; i++) ym = ym + uw[i];
			ym = ym / 13.0f;
			float sxy = 0, sxx = 0;
			for (int i = 0; i < NSYNC; i++) {
				sxy = sxy + ((float)i - xm) * (uw[i] - ym);
				sxx = sxx + ((float)i - xm) * ((float)i - xm);
			}
			const float slope = sxy / sxx, intercept = ym - slope * xm;
			float rr = 0;
			for (int i = 0; i < NSYNC; i++) {
				const float resid = uw[i] - (slope * (float)i + intercept);
				rr = rr + resid * resid;
			}
			const float resid_rms = sqrtf(rr / 13.0f), dfhz = slope / (TWOPI * tsym);
			if (resid_rms < 1.0f && fabsf(dfhz) <= 0.5f) {
				cf ztot(0, 0);
				for (int i = 0; i < NSYNC; i++) ztot += cmul(zbest[i], cf(cosf(-slope * i), sinf(-slope * i)));
				fpk = fpk + dfhz;
				pmax = pw(ztot);
			}
		}
		f1 = fpk;
		xdt = xdtpk;
		snr = pmax;
	}

	// jtty_correlate_payload_symbols
	void correlate_payload(int payload_start, Corr4 *zsym, Corr4 *zhalf)
	{
		for (int s = 0; s < NDATA; s++)
			for (int t = 0; t < 4; t++) zsym[s][t] = zhalf[s][t] = cf(0, 0);
		if (payload_start >= nchunk6) return;
		const int available = std::min((int)NDATA, (nchunk6 - payload_start) / nss), half = nss / 2;
		for (int sym = 0; sym < available; sym++) {
			const int first = payload_start + sym * nss;
			float fr[4] = { 0, 0, 0, 0 }, fi[4] = { 0, 0, 0, 0 };
			double energy[4] = { 0, 0, 0, 0 };
			for (int seg = 0; seg < 2; seg++) {
				float hr[4] = { 0, 0, 0, 0 }, hi[4] = { 0, 0, 0, 0 };
				for (int off = seg * half; off < (seg + 1) * half; off++) {
					const float sr = c1[first + off].real(), si = c1[first + off].imag();
					for (int t = 0; t < 4; t++) {
						const float rr = ref_re[off * 4 + t] * sr, ii = ref_im[off * 4 + t] * si;
						const float ri = ref_re[off * 4 + t] * si, ir = ref_im[off * 4 + t] * sr;
						fr[t] = fr[t] + rr + ii;
						fi[t] = fi[t] + ri - ir;
						hr[t] = hr[t] + rr + ii;
						hi[t] = hi[t] + ri - ir;
					}
				}
				for (int t = 0; t < 4; t++) energy[t] = energy[t] + (double)(hr[t] * hr[t] + hi[t] * hi[t]);
			}
			for (int t = 0; t < 4; t++) {
				zsym[sym][t] = cf(fr[t], fi[t]);
				zhalf[sym][t] = cf((float)sqrt(std::max(0.0, energy[t])), 0);
			}
		}
	}

	// ---- message assembly (jtty_mdec) ------------------------------------------

	double sample_time(int64_t sample) const { return (double)sample / 12000.0; }

	void queue_update(const Assembly &m, bool complete, int terminal = -1)
	{
		const int status = terminal >= 0 ? terminal : complete ? UPDATE_COMPLETE : UPDATE_GROWING;
		for (Pending &p : pending)
			if (p.id == m.id) {
				p.f1 = m.f1;
				p.decoded = m.decoded;
				p.complete = complete;
				p.latest = m.tsync;
				p.terminal = status;
				return;
			}
		pending.push_back(Pending{ m.id, m.f1, m.start_tsync, m.tsync, m.start_snr, m.decoded, complete, status });
	}

	void remove_active(int i)   // 0-based
	{
		if (i < 0 || i >= (int)active.size()) return;
		if (i < (int)active.size() - 1) active[i] = active.back();
		active.pop_back();
	}

	void remember_recent(const Decode &c)
	{
		if ((int)recent.size() >= MAX_RECENT) recent.erase(recent.begin());
		recent.push_back(Fingerprint{ c.f1, c.tsync });
	}

	bool is_recent(const Decode &c) const
	{
		for (const Fingerprint &r : recent)
			if (fabsf(c.f1 - r.f1) < NEAR_SIMULTANEOUS_FREQ_TOLERANCE && fabs(c.tsync - r.tsync) < FRAME_HISTORY_TIME_TOLERANCE)
				return true;
		return false;
	}

	static bool same_frame(float fa, double ta, float fb, double tb)
	{
		return fabsf(fa - fb) < FRAME_HISTORY_FREQ_TOLERANCE && fabs(ta - tb) < FRAME_HISTORY_TIME_TOLERANCE;
	}

	bool start_message(const Decode &c, Assembly &m)
	{
		m = Assembly();
		if (!c.is_last && (int)active.size() >= MAX_ACTIVE) return false;
		remember_recent(c);
		m.id = next_message_id++;
		m.f1 = c.f1;
		m.tsync = m.start_tsync = c.tsync;
		m.start_snr = c.snrdb;
		m.decoded = c.decoded;
		if (m.decoded.compare(0, 4, "599 ") == 0) m.decoded = fit80("~" + m.decoded);
		m.k = (int)m.decoded.size();
		m.trailing_sep = c.trailing_sep;
		queue_update(m, c.is_last);
		if (!c.is_last) active.push_back(m);
		return true;
	}

	bool append_active(int index, const Decode &c, int gap, Assembly &m)
	{
		m = Assembly();
		if (index < 0 || index >= (int)active.size()) return false;
		remember_recent(c);
		Assembly &a = active[index];
		const int k = a.k, n = (int)c.decoded.size();
		if (gap > 1) {
			const int nstart = (n >= 1 && c.decoded[0] == '~') ? 2 : 1;
			const int kz = std::min(k + 5 + (n - nstart + 1), (int)MESSAGE_LEN);
			const int nchar = std::max(kz - k - 5, 0);
			a.decoded = fit80(a.decoded + "~~~~~" + c.decoded.substr(nstart - 1, nchar));
			a.k = k + 5 + nchar;
		}
		else {
			const int kz = std::min(k + n, (int)MESSAGE_LEN);
			const std::string add = kz - k > 0 ? c.decoded.substr(0, kz - k) : "";
			a.decoded = fit80(a.decoded + (a.trailing_sep ? " " : "") + add);
			a.k = kz;
		}
		a.trailing_sep = c.trailing_sep;
		a.f1 = c.f1;
		a.tsync = c.tsync;
		queue_update(a, c.is_last);
		m = a;
		if (c.is_last) remove_active(index);
		return true;
	}

	void prune(double forward_tsync, float frame_period)
	{
		const double oldest = forward_tsync - (double)((float)MAX_RETRO_STEPS * frame_period / 4.0f);
		size_t keep = 0;
		for (size_t i = 0; i < recent.size(); i++) {
			if (recent[i].tsync < oldest - FRAME_HISTORY_TIME_TOLERANCE) continue;
			recent[keep++] = recent[i];
		}
		recent.resize(keep);
		for (size_t i = 0; i < active.size();) {
			if (oldest - active[i].tsync > (double)((float)MAX_CONTINUATION_GAP * frame_period + CONTINUATION_TIME_TOLERANCE)) {
				queue_update(active[i], false, UPDATE_EXPIRED);
				remove_active((int)i);
			}
			else i++;
		}
	}

	void classify(const Assembly &e, const Decode &c, float frame_period, bool &match, bool &window_dupe, int &gap)
	{
		const float df1 = c.f1 - e.f1;
		const double dtsync = c.tsync - e.tsync;
		match = false;
		gap = 1;
		const int nfp = nint(dtsync / frame_period);
		const double fp_resid = fabs(dtsync - (double)(frame_period * (float)nfp));
		if (nfp >= 1 && nfp <= MAX_CONTINUATION_GAP && fp_resid < CONTINUATION_TIME_TOLERANCE) {
			const float df_tol = 10.0f + 3.0f * (float)(nfp - 1);
			match = fabsf(df1) < df_tol;
			if (match) gap = nfp;
		}
		window_dupe = false;
		if (!match) {
			const double qstep = frame_period / 4.0f;
			const int nstep = nint(dtsync / qstep);
			const double resid = fabs(dtsync - qstep * nstep);
			if (abs(nstep) <= MAX_RETRO_STEPS && fabsf(df1) < 10.0f && resid < 0.003 &&
			    !(abs(nstep) % 4 == 0 && nstep != 0)) {
				match = true;
				window_dupe = true;
			}
		}
	}

	void remember_alias(float f1, double tsync, const int *tones)
	{
		for (const AliasRef &r : alias_refs)
			if (fabs(r.tsync - tsync) < 0.01 && fabsf(r.f1 - f1) < 3.0f) return;
		AliasRef r;
		r.f1 = f1;
		r.tsync = tsync;
		memcpy(r.tones, tones, sizeof r.tones);
		if ((int)alias_refs.size() < MAX_ALIAS_REFERENCES) alias_refs.push_back(r);
		else alias_refs[next_alias_ref] = r;
		next_alias_ref = (next_alias_ref + 1) % MAX_ALIAS_REFERENCES;
	}

	bool is_alias(float f1, double tsync, const int *rx, float tone_spacing, float frame_period)
	{
		for (const AliasRef &r : alias_refs) {
			const float df = f1 - r.f1;
			if (fabsf(df) >= ALIAS_FREQ_TONES * tone_spacing) continue;
			bool gone = false;
			for (const Subtracted &s : subtracted)
				if (fabs(s.tsync - r.tsync) < 0.001 && fabsf(s.f1 - r.f1) < 0.1f) gone = true;
			if (gone) continue;
			const double dts = tsync - r.tsync;
			if (fabs(dts) >= frame_period) continue;
			const double nsym = dts * tone_spacing;
			if (fabs(nsym - round(nsym)) > ALIAS_MAX_SYMBOL_FRACTION) continue;
			const int nshift = nint(nsym);
			if (nshift == 0) continue;
			const int ktone = -nint(df / tone_spacing);
			int noverlap = 0, nagree = 0;
			for (int j = 0; j < NSYM; j++) {
				const int m = j + nshift;
				if (m < 0 || m >= NSYM) continue;
				const int expected = r.tones[m] + ktone;
				if (expected < 0 || expected > 3) continue;
				noverlap++;
				if (rx[j] == expected) nagree++;
			}
			if (noverlap < ALIAS_MIN_OVERLAP) continue;
			if ((float)nagree >= ALIAS_MIN_AGREEMENT * (float)noverlap) return true;
		}
		return false;
	}

	// ---- jtty_mdecode ------------------------------------------------------------

	void search_window(float &fcx, float fw, bool constrain, int &a, int &b, bool &usable)
	{
		a = 3;
		b = nh2 - 2;
		usable = false;
		if (fw < 0.0f) return;
		if (constrain) {
			if (par->nfa > par->nfb) return;
			fcx = std::max((float)par->nfa, std::min(fcx, (float)par->nfb));
		}
		a = std::max(3, (int)((fcx - fw) / df2));
		b = std::min(nh2 - 2, (int)((fcx + fw) / df2));
		if (constrain) {
			a = std::max(a, (int)ceilf((float)par->nfa / df2));
			b = std::min(b, (int)floorf((float)par->nfb / df2));
		}
		usable = a <= b;
	}

	bool channel_window(int ch)
	{
		if (ch == 0) {
			fc = par->f0;
			fwid = par->ftol;
		}
		else {
			fwid = 0.5f * (float)(par->nfb - par->nfa) / (float)nchan;
			fc = (float)par->nfa + (float)(2 * ch - 1) * fwid;
			fwid = fwid + 10.0f;
		}
		bool usable;
		search_window(fc, fwid, ch != 0, ja, jb, usable);
		return usable;
	}

	void build_s0()
	{
		std::vector<cf> &in = work;   // the first 8192 of work
		int istep = 0;
		for (int i0 = 0; i0 <= ntstep; i0 += 12) {
			for (int k = 0; k < NSYNC * nss; k++) in[k] = cmulc(c0[i0 + k], csync[k]);
			std::fill(in.begin() + NSYNC * nss, in.begin() + nfft, cf(0, 0));
			fft_sync.ComplexFFT(in.data());
			float p0 = pw(in[first_sync_bin - 2]), p1 = pw(in[first_sync_bin - 1]);
			float p2 = pw(in[first_sync_bin]), p3 = pw(in[first_sync_bin + 1]);
			for (int j = first_sync_bin; j <= last_sync_bin; j++) {
				const float p4 = pw(in[j + 2]);
				S0(j, istep) = p0 + 2 * p1 + 3 * p2 + 2 * p3 + p4;
				p0 = p1; p1 = p2; p2 = p3; p3 = p4;
			}
			istep++;
		}
		nstep_search = istep - 1;
		s0_valid = true;
	}

	void refresh_peak_columns(int c_first, int c_last, int lo = -1, int hi = -1)
	{
		for (int col = c_first; col <= c_last; col++) {
			if (lo >= 0 && (column_peak_bin[col] < lo || column_peak_bin[col] > hi)) continue;
			int loc = ja;
			float best = ichan == 0 ? S0C(ja, col) : S0(ja, col);
			for (int j = ja + 1; j <= jb; j++) {
				const float v = ichan == 0 ? S0C(j, col) : S0(j, col);
				if (v > best) { best = v; loc = j; }
			}
			column_peak[col] = best;
			column_peak_bin[col] = loc;
		}
	}

	void record_ch0_success(const Decode &c)
	{
		if (ichan != 0 || n_ch0_ok >= 16) return;
		ja_ch0_ok[n_ch0_ok] = nint(c.f1 / df2) - nfz;
		jb_ch0_ok[n_ch0_ok] = nint(c.f1 / df2) + nfz;
		f1_ch0_ok[n_ch0_ok] = c.f1;
		tsync_ch0_ok[n_ch0_ok] = c.tsync;
		n_ch0_ok++;
	}

	void process_channel()
	{
		if (!channel_window(ichan)) return;
		int nc0 = 2;
		if (ichan == 0) nc0 = std::max(2, std::min(8, nint(fwid / ((float)nfz * df2))));
		bool channel_decoded = false;

		if (ichan != 0)
			for (int i = 0; i < n_ch0_ok; i++) {
				const int lo = std::max(ja, ja_ch0_ok[i]), hi = std::min(jb, jb_ch0_ok[i]);
				if (lo <= hi)
					for (int col = 0; col <= nstep_search; col++)
						for (int j = lo; j <= hi; j++) S0(j, col) = 0.0f;
			}
		if (ichan == 0)
			for (int col = 0; col <= nstep_search; col++)
				for (int j = ja; j <= jb; j++) S0C(j, col) = S0(j, col);
		refresh_peak_columns(0, nstep_search);

		for (int ic = 1; ic <= nc0; ic++) {
			int col = 0;
			for (int c = 1; c <= nstep_search; c++) if (column_peak[c] > column_peak[col]) col = c;
			const int nsloc1 = column_peak_bin[col] - ja + 1, nsloc2 = col + 1;
			const int blo = std::max(ja, nsloc1 - nfz + ja), bhi = std::min(jb, nsloc1 + nfz + ja);
			const int clo = std::max(0, nsloc2 - ntz), chi = std::min(nstep_search, nsloc2 + ntz);
			for (int cc = clo; cc <= chi; cc++)
				for (int j = blo; j <= bhi; j++) {
					if (ichan == 0) S0C(j, cc) = -3.4028235e38f;
					else S0(j, cc) = 0.0f;
				}
			refresh_peak_columns(clo, chi, blo, bhi);
			float fbest = (float)(nsloc1 - 1 + ja) * df2;
			float xdtbest = (float)(nsloc2 - 1) * dt * 12;
			if (ichan == 0) {
				float xdt1, f11, snr0;
				peakup(xdtbest, fbest, xdt1, f11, snr0);
				xdtbest = xdt1;
				fbest = f11;
			}
			if (ncand >= MAXCAND) break;
			Decode &c = cand[ncand++];
			c.xdt = xdtbest;
			c.f1 = fbest;
			mixed_until = -1;
			mix_candidate_symbols(nint(c.xdt / dt), NSYNC, c.f1);

			pt = pa = 0;
			float pow[4];
			for (int j = 0; j < NSYNC; j++) {
				const int i0 = nint(c.xdt / dt) + j * nss;
				if (i0 + nss > nchunk6) break;
				for (int i = 0; i < 4; i++) {
					cf z(0, 0);
					for (int k = 0; k < nss; k++) z += cmulc(c1[i0 + k], ctones[i * nss + k]);
					pow[i] = pw(z);
				}
				int loc = 0;
				for (int i = 1; i < 4; i++) if (pow[i] > pow[loc]) loc = i;
				irxsync[j] = loc;
				pt = pt + pow[SYNC_TONES[j]];
				pa = pa + (((pow[0] + pow[1]) + pow[2]) + pow[3]);
			}
			float snrdb = -99.9f;
			const float pn = (pa - pt) / 3.0f;
			if (pn > 0.0f) snrdb = db(pt / pn);
			nsync = 0;
			for (int j = 0; j < NSYNC; j++) nsync += SYNC_TONES[j] == irxsync[j];
			c.snrdb = snrdb;
			if (ichan == 0 && (nsync <= 6 || snrdb < par->smin)) continue;
			if (ichan != 0 && (nsync <= 8 || snrdb < 5.0f)) continue;
			if (decode_and_merge(ic)) {
				record_ch0_success(cand[ncand - 1]);
				channel_decoded = true;
			}
		}

		if (!channel_decoded) {
			// sticky-sync retry: an active message's next frame is due one frame on
			for (size_t ir = 0; ir < active.size(); ir++) {
				const Assembly &a = active[ir];
				if (a.f1 < fc - fwid || a.f1 > fc + fwid) continue;
				if (fabs((t0 - a.tsync) - (double)(nframe6 / 6000.0f)) > 0.1) continue;
				const float xdt_retry = (float)(a.tsync + (double)(nframe6 / 6000.0f) - t0);
				if (xdt_retry < 0.0f) continue;
				if (ncand >= MAXCAND) break;
				Decode &c = cand[ncand++];
				c = Decode();
				c.xdt = xdt_retry;
				c.f1 = a.f1;
				mixed_until = -1;
				nsync = -1;
				if (decode_and_merge(-1)) {
					record_ch0_success(cand[ncand - 1]);
					channel_decoded = true;
				}
				break;
			}
		}
	}

	bool decode_and_merge(int ic_label)
	{
		Decode &c = cand[ncand - 1];
		const int payload_start = nint(c.xdt / dt) + NSYNC * nss;
		mix_candidate_symbols(payload_start, NDATA, c.f1);
		Corr4 zsym[NDATA], zhalf[NDATA];
		correlate_payload(payload_start, zsym, zhalf);
		int payload[PAYLOAD_BITS];
		const bool success = fec.decode(zsym, zhalf, payload);
		float pow[NDATA][4];
		for (int j = 0; j < NDATA; j++) {
			int loc = 0;
			for (int t = 0; t < 4; t++) {
				const float a = std::abs(zsym[j][t]);
				pow[j][t] = a * a;
				if (pow[j][t] > pow[j][loc]) loc = t;
			}
			irxchan[j] = loc;
		}
		c.decoded.clear();
		if (!success) return false;
		bool eom;
		if (!unpack_frame(bits_to_frame(payload), c.decoded, c.trailing_sep, eom)) return false;
		c.is_last = eom;
		ndecodes++;

		int tones[NDATA];
		tbcc_encode(payload, tones);
		int nsymerrs = NSYNC - nsync;
		for (int j = 0; j < NDATA; j++) {
			const int is = tones[j];
			if (is != irxchan[j]) nsymerrs++;
			pt = pt + pow[j][is];
			pa = pa + (((pow[j][0] + pow[j][1]) + pow[j][2]) + pow[j][3]);
		}
		const float pn = (pa - pt) / 3.0f;
		if (pn > 0.0f) c.snrdb = std::max(db((pt - pn) / pn) - db(2500.0f / baud), SNR_FLOOR_DB);
		c.tsync = t0 + (double)c.xdt;
		const float frame_period = nframe6 / 6000.0f;
		if (ic_label >= 0) {
			int rx_frame[NSYM];
			memcpy(rx_frame, irxsync, sizeof irxsync);
			memcpy(rx_frame + NSYNC, irxchan, sizeof irxchan);
			if (is_alias(c.f1, c.tsync, rx_frame, baud, frame_period)) return false;
		}

		bool dupe = false;
		for (int i = 0; i < ncand - 1; i++)
			if (cand[i].decoded == c.decoded && fabs(cand[i].tsync - c.tsync) < 0.032) dupe = true;
		if (ichan != 0)
			for (int i = 0; i < n_ch0_ok; i++)
				if (same_frame(c.f1, c.tsync, f1_ch0_ok[i], tsync_ch0_ok[i])) dupe = true;
		if (dupe) return true;

		int full[NSYM];
		memcpy(full, SYNC_TONES, sizeof SYNC_TONES);
		memcpy(full + NSYNC, tones, sizeof tones);
		subtract(full, c.f1, c.xdt);
		any_subtracted = true;
		remember_alias(c.f1, c.tsync, full);
		s0_valid = false;
		if ((int)subtracted.size() < MAX_SUBTRACTED) {
			Subtracted s;
			s.f1 = c.f1;
			s.tsync = c.tsync;
			memcpy(s.payload, payload, sizeof payload);
			subtracted.push_back(s);
		}

		const Decode dec = c;
		bool match = false, pure = is_recent(dec);
		int iactive = 0, best_gap = 1;
		if (!pure && !active.empty()) {
			bool have_win = false;
			int best_cont = 0;
			float best_df = 1.0e30f;
			for (size_t i = 0; i < active.size(); i++) {
				bool m, win;
				int gap;
				classify(active[i], dec, frame_period, m, win, gap);
				if (!m) continue;
				if (win) {
					if (!have_win) iactive = (int)i + 1;
					have_win = true;
					continue;
				}
				const float dfabs = fabsf(dec.f1 - active[i].f1);
				if (dfabs < best_df) {
					best_df = dfabs;
					best_cont = (int)i + 1;
					best_gap = gap;
				}
			}
			if (have_win) { match = true; pure = true; }
			else if (best_cont > 0) { match = true; iactive = best_cont; }
		}
		std::string msg;
		Assembly accepted;
		if (!pure && match) {
			if (!append_active(iactive - 1, dec, best_gap, accepted)) return true;
			msg = accepted.decoded;
			if (dec.is_last) iactive = 0;
		}
		else if (!pure) {
			if (!start_message(dec, accepted)) return true;
			msg = accepted.decoded;
			iactive = dec.is_last ? 0 : (int)active.size();
		}
		else msg = dec.decoded;
		if (on_frame && *on_frame) {
			FrameReport r;
			r.ichan = ichan; r.ipass = ipass; r.ic = ic_label;
			r.interferer = interferer; r.pure_dupe = pure; r.match = match;
			r.iactive = iactive; r.nactive = (int)active.size();
			r.f1 = dec.f1; r.xdt = dec.xdt; r.tsync = dec.tsync; r.snr = dec.snrdb;
			r.nsync = nsync; r.nsymerrs = nsymerrs; r.ndecodes = ndecodes;
			r.text = display_text(msg);
			(*on_frame)(r);
		}
		return true;
	}

	void mdecode(const int16_t *pcm, int64_t first, const Interferer *intf)
	{
		subtracted.clear();
		interferer = intf != 0;
		nsync = 0;
		bool any = false;
		for (int i = 0; i < nchunk && !any; i++) any = pcm[i] != 0;
		if (!any) return;
		t0 = sample_time(first);
		ana64a(pcm);
		if (intf) {
			int full[NSYM];
			memcpy(full, SYNC_TONES, sizeof SYNC_TONES);
			tbcc_encode(intf->payload, full + NSYNC);
			subtract(full, intf->f1, (float)(intf->tsync - t0));
		}
		nchan = std::max(2, std::min(MAXCHAN, nint((float)(par->nfb - par->nfa) / CHANWIDTH)));
		first_sync_bin = nh2 - 2;
		last_sync_bin = 3;
		for (int ch = 0; ch <= nchan; ch++) {
			if (!channel_window(ch)) continue;
			first_sync_bin = std::min(first_sync_bin, ja);
			last_sync_bin = std::max(last_sync_bin, jb);
		}
		ncand = 0;
		for (Decode &c : cand) c = Decode();
		any_subtracted = false;
		s0_valid = false;
		n_ch0_ok = 0;
		pt = pa = 0;

		// phase A: channel 0 (the QSO frequency) first, up to two passes
		for (ipass = 1; ipass <= 2; ipass++) {
			if (ipass == 2 && !any_subtracted) break;
			if (!s0_valid) build_s0();
			ichan = 0;
			process_channel();
		}
		// phase B: the fixed channels across nfa..nfb
		any_subtracted = false;
		for (ipass = 1; ipass <= 2; ipass++) {
			if (ipass == 2 && !any_subtracted) break;
			if (!s0_valid) build_s0();
			for (ichan = 1; ichan <= nchan; ichan++) process_channel();
			s0_valid = false;
		}
	}

	// ---- the receive context ---------------------------------------------------

	const int16_t *window(int64_t first) const { return buf.data() + (first - buf_start); }

	int run(int64_t limit)
	{
		int steps = 0;
		const float fp = (float)nframe / 12000.0f;
		while (next_search + nchunk <= limit && next_search + nchunk <= buf_start + (int64_t)buf.size()) {
			prune(sample_time(next_search), fp);
			mdecode(window(next_search), next_search, 0);
			steps++;
			const std::vector<Subtracted> local = subtracted;
			for (const Subtracted &s : local)
				for (int k = 1; k <= MAX_RETRO_STEPS; k++) {
					const int64_t search = next_search - (int64_t)k * step;
					if (search < first_search) continue;
					Interferer in;
					in.f1 = s.f1;
					in.tsync = s.tsync;
					memcpy(in.payload, s.payload, sizeof in.payload);
					mdecode(window(search), search, &in);
					steps++;
				}
			next_search += step;
			const int64_t keep = std::max(first_search, next_search - (int64_t)MAX_RETRO_STEPS * step);
			if (keep - buf_start > 4 * nchunk) {
				buf.erase(buf.begin(), buf.begin() + (keep - buf_start));
				buf_start = keep;
			}
		}
		return steps;
	}

	void reset_search_state()
	{
		active.clear();
		recent.clear();
		alias_refs.clear();
		next_alias_ref = 0;
	}
};

Receiver::Receiver(int nsps) : d(new Impl(nsps)) { d->on_frame = &on_frame; }
Receiver::~Receiver() {}

void Receiver::begin(int64_t first_sample)
{
	end(UPDATE_ENDED);
	d->reset_search_state();
	d->ndecodes = 0;
	d->buf.clear();
	d->buf_start = d->first_search = d->next_search = first_sample;
}

void Receiver::push(const int16_t *pcm, int n) { d->buf.insert(d->buf.end(), pcm, pcm + n); }

int Receiver::process(const SearchParams &p)
{
	d->par = &p;
	return d->run(INT64_MAX);
}

void Receiver::finish(const SearchParams &p)
{
	d->par = &p;
	const int64_t last = d->buf_start + (int64_t)d->buf.size(), stepn = d->step;
	const int64_t final_search = d->first_search +
		stepn * ((std::max(last - d->nchunk + 1 - d->first_search, (int64_t)0) + stepn - 1) / stepn);
	int64_t window_end = final_search + d->nchunk;
	if (last - final_search < d->nframe / 2) window_end = last;
	if (window_end > last) d->buf.resize((size_t)(window_end - d->buf_start), 0);
	d->run(window_end);
	end(UPDATE_ENDED);
}

void Receiver::end(int state)
{
	for (const Impl::Assembly &a : d->active) d->queue_update(a, false, state == UPDATE_EXPIRED ? UPDATE_EXPIRED : UPDATE_ENDED);
	d->reset_search_state();
}

std::vector<Update> Receiver::take_updates()
{
	std::vector<Update> out;
	for (const Impl::Pending &p : d->pending) {
		Update u;
		u.id = p.id;
		u.f1 = p.f1;
		u.start_tsync = p.start;
		u.latest_tsync = p.latest;
		u.snr = (int)lroundf(p.snr);
		u.text = display_text(p.decoded);
		u.state = p.terminal;
		out.push_back(u);
	}
	d->pending.clear();
	return out;
}

double Receiver::frame_period() const { return d->nframe / 12000.0; }
int64_t Receiver::next_window() const { return d->next_search; }

} // namespace jtty
