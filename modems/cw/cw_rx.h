// ----------------------------------------------------------------------------
// cw_rx.h  --  the CW decoder's receive front end: a wide filter to find the
// station, a narrow one matched to its dots, and the search that keeps it in
// the narrow one
//
// This file is part of SimpleDigi. It is new code (code review 2026-12-07,
// stage 9 item 4, IQ#11), not fldigi's.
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
// Why: in white noise a filter about 30 Hz wide copies CW some 5 dB weaker
// than fldigi's 150 Hz (tests/sweep/cw-narrow.md), at every speed from 12
// to 35 WPM, but only with the station within a few hertz of its middle:
// 20 Hz off a 30 Hz filter is worse than 150 Hz, 40 Hz off it hears nothing.
// So the narrow filter is used only once the decoder has found the station,
// and the decoder then stays on it.
//
// How:
// 1. The audio is mixed so the carrier is at 0 Hz and filtered to 800
//    complex samples a second, about ±125 Hz around the carrier (more when
//    the width setting is wider).
// 2. The wide filter is the width setting (CWbandwidth), as fldigi's was:
//    what the decoder reads while it hunts.
// 3. The narrow filter averages the complex signal over three quarters of a
//    dot at the station's speed: near the filter matched to a keyed tone.
// 4. A 64-point spectrum of the 800 Hz signal every 20 ms, at 3.125 Hz steps
//    across ±109 Hz, kept for 2 s. A keyed tone shows as a step whose loud
//    frames stand well above the window's quiet ones and above its own quiet
//    frames (a steady carrier has no quiet frames: it is not keyed).
// 5. Following: the same search, every half second near the station, says
//    how far off it is (to a hertz or two, plenty for the narrow filter).
//    Not the phase turn of the narrow signal from sample to sample, which is
//    finer but hears a steady carrier near the station through the filter's
//    sidelobes: one 60 to 100 Hz away pulled the decoder 15 to 22 Hz off the
//    station (2026-12-09).
#ifndef CW_RX_H
#define CW_RX_H

#include <vector>

#include "complex.h"
#include "filters.h"

class CwRx {
public:
	enum {
		RATE = 8000,
		DEC = 10,
		OUT_RATE = RATE / DEC,      // 800
		FRAME = 64,                 // 80 ms
		HOP = 16,                   // a frame every 20 ms
		FRAMES = 100,               // 2 s kept
		STEPS = 35,                 // ±35 steps of 3.125 Hz: ±109 Hz
		GRID = 2 * STEPS + 1
	};
	static constexpr double STEP_HZ = 3.125;

	CwRx();
	~CwRx();

	// wide_hz: the width setting; fir_len: its sharpness at 8 kHz (128 to 1024)
	void init(double wide_hz, int fir_len);
	// The narrow filter: averages over len samples at 800 Hz (1 to 400).
	void set_narrow(int len);
	int  narrow_len() const { return nlen; }
	// What it was mixed with changed by more than the search can follow: the
	// spectra kept are of another place.
	void clear_history();

	// One 8 kHz sample; carrier in Hz. True when there is a new 800 Hz output.
	bool run(double in, double carrier, cmplx &wide, cmplx &narrow);

	// The search. The keyed tone nearest the carrier, offset in Hz, whose
	// loud frames are min_db over the window's quiet ones; within ±reach Hz.
	// False if none, or less than min_s seconds of spectra are kept.
	bool search(double reach, double min_db, double min_s, double &offset_hz, double &db) const;
	// At least min_s seconds of spectra kept.
	bool ready(double min_s) const { return pwcount >= min_s * OUT_RATE / HOP; }

private:
	C_FIR_filter *lp1 = nullptr;   // 8 kHz -> 800 Hz
	C_FIR_filter *lp2 = nullptr;   // 800 Hz: the width setting (null: lp1 is it)
	double phase = 0;
	int    dec = 0;

	// the narrow filter, a running complex sum over the last nlen samples of
	// a history long enough for any length (a new length keeps the history)
	enum { NHIST = 512 };
	cmplx  nbuf[NHIST];
	int    nlen = 1, npos = 0;
	cmplx  nsum = cmplx(0, 0);
	int    nfresh = 0;             // samples since the sum was last added up afresh
	void   nresum();


	// the search's spectra
	cmplx  frame[FRAME];
	int    fpos = 0, fhop = 0;
	cmplx  twiddle[GRID][FRAME];   // window * e^-j2πft, one row per step
	std::vector<float> pw;         // FRAMES x GRID, a ring
	int    pwhead = 0, pwcount = 0;
	void   spectrum();
};

#endif
