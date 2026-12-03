// ----------------------------------------------------------------------------
// olivia.h
//
// Copyright (C) 2006-2010
//		Dave Freese, W1HKJ
//
// This file is part of fldigi.  Adapted from code contained in gmfsk source code 
// distribution.
//	Copyright (C) 2005
//	Tomi Manninen (oh2bns@sral.fi)
//
// This file is part of fldigi.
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

#ifndef _OLIVIA_H
#define _OLIVIA_H

#include "complex.h"
#include "modem_base.h"
#include "jalocha/pj_mfsk.h"
#include "olivia_settings.h"

#ifndef SCBLOCKSIZE
#define SCBLOCKSIZE 512		// fldigi's sound card block (sound.h)
#endif
#define TONE_DURATION (SCBLOCKSIZE * 16)
#define SR4 ((TONE_DURATION) / 4)

class olivia : public simpledigi::ModemBase {
private:

	MFSK_Transmitter < double >*Tx;
	MFSK_Receiver < double >*Rx;

	double		*txfbuffer;
	int 		txbufferlen;

	double		phaseacc;
	cmplx		prevsymbol;
	int			preamble;
	unsigned int	shreg;

	double		np;
	double		sp;
	double		sigpwr;
	double		noisepwr;
	
	int			escape;
	int			smargin;
	int			sinteg;
	int			tones;
	int			bw;
	double		tone_bw;

	int			preamblesent;
	int			postamblesent;
	double		preamblephase;

	double		txbasefreq;
	double		tone_midfreq;
	double		lastfreq;

	double		ampshape[SR4];
	double		tonebuff[TONE_DURATION];

	OliviaSettings	cfg;
	void	own_settings(const simpledigi::SettingDecl *&decls, int &n, void *&obj) override;
	int		wanted_tones() const { return mode == MODE_OLIVIA ? cfg.oliviatones : tones; }
	int		wanted_bw() const { return mode == MODE_OLIVIA ? cfg.oliviabw : bw; }
	int		wanted_sinteg() const;

// fldigi: function statics of rx_process, shared by every Olivia in the program
	double		snr;
	char		msg1[20];
	char		msg2[20];

	double		nco(double freq);
	void		send_tones();
	
public:
	olivia(trx_mode omode, const simpledigi::ModemContext &context);
	~olivia();
	void init();
	void rx_init();
	void rx_flush();
	void tx_init();
	void restart();
	int rx_process(const double *buf, int len);
	int tx_process();
	int unescape(int c);
};


#endif
