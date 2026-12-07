// ----------------------------------------------------------------------------
// mt63.h
//
// Copyright (C) 2006-2009
//		Dave Freese, W1HKJ
//
// This file is part of fldigi.  Adapted from code contained in gmfsk source code
// distribution.
//	Copyright (C) 2005
//	Tomi Manninen (oh2bns@sral.fi)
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

#ifndef MT63_MODEM_H
#define MT63_MODEM_H

#include "dsp.h"
#include "mt63base.h"
#include "modem_base.h"
#include "mt63_settings.h"

class mt63 : public simpledigi::ModemBase {
#define TONE_AMP 0.8

private:
	int     Interleave;
	int     flush;
	static constexpr int MAX_TONE_S = 30;        // SimpleDigi: longest start tone
	static constexpr double MAX_FLUSH_S = 30.0;  // SimpleDigi: longest receive flush after a transmission
	int     escape;
    bool    long_integral;

	MT63tx  *Tx;
	MT63rx  *Rx;

	dspLevelMonitor *InpLevel;
	double_buff     *InpBuff;
	double_buff     *emptyBuff;
	bool            flushbuffer;
	double         maxval;

	Mt63Settings	cfg;
	void	own_settings(const simpledigi::SettingDecl *&decls, int &n, void *&obj) override;
// fldigi: a global and two function statics, shared by every MT63 in the program
	bool	startflag;		// the start tones and the interleaver's fill are still to send
	char	msg1[20];		// rx_process's S/N status line
	char	msg2[20];		// ... and its frequency offset line

public:
	mt63(trx_mode mode, const simpledigi::ModemContext &context);
	~mt63();
	void    init() override;
	void    rx_init() override;
	void    tx_init() override;
	void    restart() override;
	int     rx_process(const double *buf, int len) override;
	int     tx_process() override;

	void    rx_flush() override;
	void	set_freq(double) override;
};


#endif
