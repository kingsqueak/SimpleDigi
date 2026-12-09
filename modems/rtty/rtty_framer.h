// rtty_framer.h -- RTTY characters found by their whole frame (SimpleDigi,
// code review 2026-12-07, stage 9 item 4, IQ#9)
//
// fldigi's receiver (rtty::rx) decides each sample mark or space, waits for a
// clean mark-to-space edge, and reads each bit from one hard sample at its
// middle. A weak signal loses characters to that: a noise spike on the edge
// starts a character in the wrong place, the next characters are read out of
// step until a clean edge comes, and the soft levels say nothing.
//
// This one keeps the soft level (mark positive) at eight points a bit and
// finds the most likely run of frames through it, a Viterbi search whose
// states are the places within a frame (start bit, each data bit as mark or
// as space, the stop bit) and an idle state for steady mark between
// characters. A frame scores its start bit as space, its stop bit as mark and
// each data bit as whichever it looks more like; a station sending without
// pause keeps the rhythm from one character to the next; idle mark of any
// length may come between. The stop bit may be shorter than set (down to
// 7/8 of a bit), so a station a little faster than its nominal speed, or
// sending one stop bit where 1.5 are set, stays in step.
//
// A character is decided half a frame after its stop bit begins, from the
// best path then; each point in time is looked at once, so no character
// comes out twice.
#ifndef RTTY_FRAMER_H
#define RTTY_FRAMER_H

#include <complex>
#include <vector>

class RttyFramer {
public:
	typedef std::complex<double> cmplx;

	// sr: the sample rate the soft levels come at; databits: the data bits
	// and the parity bit if there is one; stopbits: 1, 1.5 or 2.
	void setup(double sr, double baud, int databits, double stopbits);
	void reset();

	// One sample's soft level (positive: mark) and, for AFC, its one-sample
	// phase change of the mark and the space tone (conj(now) * before).
	// True when a character has been decided: then data(), afc_mark() and afc_space().
	bool push(double soft, cmplx dmark, cmplx dspace);

	unsigned data() const { return data_; }          // bit 0 first sent
	// The mark and space tones' phase change summed over the middle half
	// of the decided character's stop bit.
	cmplx afc_mark() const { return afc_mark_; }
	cmplx afc_space() const { return afc_space_; }
	// Steps from a stop bit's start to its character being decided.
	int delay_steps() const { return D; }
	static const int K = 8;                          // steps a bit

private:
	void step(double x, cmplx dm, cmplx ds);

	double h = 22;          // samples a step
	int nd = 5;             // data bits (with parity)
	int S = 12, Smin = 7;   // stop steps, the fewest before a new start
	int N = 0;              // states
	int iStart = 0, iData = 0, iStop = 0, iIdle = 0;
	int D = 0;              // decision delay in steps
	int R = 0;              // ring length in steps

	double pos = 0, next = 0;         // sample count, the next step's place
	double prevx = 0;
	long long t = 0;                   // steps done

	std::vector<double> metric, nmetric;
	std::vector<short> from;           // R x N: each state's predecessor
	std::vector<cmplx> dms, dss;       // R: the tones' phase change
	double w[K];

	unsigned data_ = 0;
	cmplx afc_mark_, afc_space_;
	bool have_ = false;
};

#endif
