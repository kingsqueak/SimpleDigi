// ----------------------------------------------------------------------------
// pskeval.cxx  --  psk signal evaluator
//
// Copyright (C) 2008
//		Dave Freese, W1HKJ
//
// This file is part of fldigi.  Adapted from code contained in gmfsk source code 
// distribution.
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

#ifndef _PSKEVAL_H
#define _PSKEVAL_H

#include "complex.h"
#include "filters.h"
#include "modem_base.h"

#define FLOWER 200
#define FUPPER 4000

// One value of signal power for each hertz up to here (fldigi: WF_FFTLEN,
// the waterfall's transform length).
#define PSKEVAL_FFTLEN 8192

// Modernised (docs/MODERNISING.md): it is handed the carrier limits and the
// spectrum service of the psk modem it belongs to, and uses no global.
class pskeval {
private:
	const simpledigi::BaseSettings &base;
	simpledigi::Spectrum *spectrum;

	double	sigpwr[PSKEVAL_FFTLEN];
	double	sigmin;
	double	bw;
	// were file-scope variables in fldigi (neither is used)
	int		countdown = 8;
	int		rows = 0;

	// fldigi: wf->Pwr(i)
	double	Pwr(int i) const { return spectrum ? spectrum->power(i) : 0.0; }
public:
	pskeval(const simpledigi::BaseSettings &base_settings, simpledigi::Spectrum *spectrum_service);
	~pskeval();
	void	clear();
	void	setbw(double w) { bw = w;}
	void	sigdensity();
	double	sigpeak(int &f, int f1, int f2);
	double	peak(int &f, int f1, int f2, double level);
	double	power(int f1, int f2);
	// The signal power around f Hz (one bandwidth of it, smoothed), as
	// sigdensity() last left it: where a station's middle is, it is highest.
	double	power_at(int f) const { return f >= 0 && f < PSKEVAL_FFTLEN ? sigpwr[f] : 0.0; }
};

#endif
