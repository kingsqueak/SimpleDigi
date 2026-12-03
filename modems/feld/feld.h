// ----------------------------------------------------------------------------
//	feld.h  --  FELDHELL modem
//
// Copyright (C) 2006-2010
//		Dave Freese, W1HKJ
//
// This file is part of fldigi.  Adapted from code contained in gmfsk source code
// distribution.
//  gmfsk Copyright (C) 2001, 2002, 2003
//  Tomi Manninen (oh2bns@sral.fi)
//  Copyright (C) 2004
//  Lawrence Glaister (ve7it@shaw.ca)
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


#ifndef _FELD_H
#define _FELD_H

#include "modem_base.h"
#include "globals.h"
#include "filters.h"
#include "fftfilt.h"
#include "mbuffer.h"
#include "feld_settings.h"

#define	FeldSampleRate	8000
#define FeldMaxSymLen	1024

#define MAXLEN 512

#define FELD_COLUMN_LEN     14
#define MAX_RX_COLUMN_LEN   42

class feld : public simpledigi::ModemBase {
enum FELD_STATE {PREAMBLE, POSTAMBLE, DATA};
protected:
	int    RxColumnLen;
	int    TxColumnLen;
//rx
	double rxphacc;
	double rxdelta;
	double rxcounter;
	double agc;
	double peakval;
	double peakhold;

	double rxpixrate;
	double txpixrate;
	double downsampleinc;
	double upsampleinc;
	double phi2freq;

	C_FIR_filter	*hilbert;
	fftfilt			*lpfilt;
	Cmovavg			*bbfilt;
	Cmovavg			*average;

//tx
	FELD_STATE	tx_state;
	double txphacc;
	double txcounter;
	double hell_bandwidth;
	double filter_bandwidth;

	int depth;
	double feldcolumnrate;
	int hardkeying = -1;		// the pulse shape OnShape/OffShape were made for (-1: none yet)

	int preamble;
	int postamble;
	int prevsymb;
	cmplx prev;

	double OnShape[MAXLEN];
	double OffShape[MAXLEN];

	mbuffer<int> col_data;
	int col_pointer;
	int fntnbr;

	FeldSettings cfg;
	void	own_settings(const simpledigi::SettingDecl *&decls, int &n, void *&obj) override;

// the received raster, as a picture of the modem's event sink
	int	img_width = 0;		// pixels in a column of the open picture (0: none open)
	long	img_row = 0;		// columns sent in it
	void	put_rx_data(int *data, int len);
	int	rx_column_len() const;

	cmplx mixer(cmplx);
	double nco(double);
	void	rx(cmplx);
	void	FSKH_rx(cmplx);
	void	send_symbol(int currsymbol, int nextsymbol);
	void	send_null_column();
	void	tx_char(char);
	void	initKeyWaveform();
public:
	feld(trx_mode mode, const simpledigi::ModemContext &context);
	~feld();
	void	init() override;
	void	rx_init() override;
	void	tx_init() override;
	void 	restart() override;
	int		rx_process(const double *buf, int len) override;
	static double mode_filter_width(trx_mode m);	// fldigi's width for the mode (Hz)
	int		tx_process() override;
	// The column bits of a character in the font the settings choose
	// (modem_decode -ocr reads the received columns back with it).
	int		get_font_data(unsigned char c, int col) const;
};


#endif
