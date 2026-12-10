// ----------------------------------------------------------------------------
// psk.h  --  psk modem
//
// Copyright (C) 2006-2008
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

#ifndef _PSK_H
#define _PSK_H

#include "complex.h"
#include "modem_base.h"
#include "globals.h"
#include "psk_settings.h"
#include "viterbi.h"
#include "filters.h"
#include "pskcoeff.h"
#include "pskvaricode.h"
#include "viewpsk.h"
#include "pskeval.h"
#include "interleave.h"

//MFSK varicode instead of psk for PSKR modes
#include "mfskvaricode.h"

//=====================================================================
#define PipeLen			(64)

#define SNTHRESHOLD 6.0
#define AFCDECAYSLOW 8

#define NUM_FILTERS 4

#define MAX_CARRIERS 32

//=====================================================================

// Modernised (docs/MODERNISING.md): psk reaches the world through the
// ModemContext it is made with and through nothing else, so a host can run
// several at once. No fldigi header that declares a global may be included
// here or in the PSK sources.
class psk : public simpledigi::ModemBase {
private:
	PskSettings		cfg;

// What fldigi kept in static and file-scope variables: every psk has its own.
	char			pskmsg[80] = { 0 };
	int				waitcount = 0;				// PSKmail server: blocks until it searches again
	int				vafc_previous1 = -1;		// vestigial_afc(): the last two strongest bins
	int				vafc_previous2 = -2;
	double			averageamp = 0;				// rx_symbol()
	double			dmag_avg = 0;				// qpsk_softsymbols(): running mean of |d|
	unsigned char	qpsk_soft[2] = { 128, 128 };	// qpsk_softsymbols() for rx_qpsk()
	int				quality_counter = 0;		// rx_symbol(): calls since the phase quality was updated
	int				dcdOFFcounter = 0;			// rx_symbol()
	double			lastphasequality_8psk = 0;	// rx_symbol(), one for each constellation
	double			lastphasequality_xpsk = 0;
	double			lastphasequality_16psk = 0;
	double			e0 = 0, e1 = 0, e2 = 0, e3 = 0;	// signalquality()
	char			msg1[16] = { 0 };			// update_syncscope()
	char			msg2[16] = { 0 };
	int				syncscope_counter_xpsk = 0;	// update_syncscope(): calls since the status lines were updated
	int				syncscope_counter = 0;
	char			bitstatus[100] = { 0 };
	int				tx_bit_bitcount = 0;		// tx_bit()
	int				tx_bit_xpsk_sym = 0;
	int				tx_xpsk_bitcount = 0;		// tx_xpsk()
	unsigned int	tx_xpsk_sym = 0;
	unsigned char	ch = 0;						// tx_char(): the last character
	bool			reset_filters = false;		// initSN_IMD(), resetSN_IMD(), calcSN_IMD()

// tx & rx
	int			symbollen;
	int			symbits;
	bool			_qpsk;
	bool			_pskr;
	bool			_16psk;
	bool			_8psk;
	bool			_xpsk;
	bool			_disablefec;
	bool			_puncturing;
	int			flushlength;
	double 			separation;
	double			phaseacc[MAX_CARRIERS];
	cmplx			prevsymbol[MAX_CARRIERS];
	// Coherent BPSK (cfg.PSKcoherent, code review 2026-12-07, IQ#8): for each
	// carrier, what the last symbol would have been without noise (a running
	// average of the decided symbols).
	cmplx			cref[MAX_CARRIERS];
	double			crot[MAX_CARRIERS];		// its turn per symbol (radians)
	cmplx			crotz[MAX_CARRIERS];	// its turn per symbol, doubled, as a phasor
	double			cspow[MAX_CARRIERS];	// the mean power of the symbols
	double			cdmag[MAX_CARRIERS];	// the mean size of the symbol-to-symbol phasor
	int				cnsym[MAX_CARRIERS];	// symbols since it started
	double			cfreq[MAX_CARRIERS];	// the tuning its last symbol saw
	double			cfreq_hist[16];			// the tuning at the last 16 symbols
	unsigned		cfreq_n = 0;
	double			coherent_phase(cmplx symbol, int car);
	int				afcbits = 0;	// phaseafc(): bits from the symbol-to-symbol phase
	unsigned int		shreg;
	//FEC: 2nd stream
	unsigned int		shreg2;
	int					numinterleavers; //interleaver size (speed dependant)
	//double 			numcarriers; //Number of parallel carriers for M CAR PSK and PSKR and QPSKR
	int 			numcarriers; //Number of parallel carriers for M CAR PSK and PSKR and QPSKR
	double 			inter_carrier; // Frequency gap betweeb carriers

// rx variables & functions
	C_FIR_filter		*fir1[MAX_CARRIERS];
	C_FIR_filter		*fir2[MAX_CARRIERS];
	double			*fir1c;
	double			*fir2c;

	Cmovavg			*e0_filt;
	Cmovavg			*e1_filt;
	Cmovavg			*e2_filt;
	Cmovavg			*e3_filt;
	bool			displaysn;

	goertzel		*re_Gbin[NUM_FILTERS];
	goertzel		*im_Gbin[NUM_FILTERS];

	encoder 		*enc;
	viterbi 		*dec;
	//PSKR modes - 2nd Viterbi decoder and 2 receive de-interleaver for comparison
	viterbi 		*dec2;
	interleave		*Rxinlv;
	interleave		*Rxinlv2;
	interleave		*Txinlv;
	unsigned int 		bitshreg;
	int 			rxbitstate;
	//PSKR modes - Soft decoding
	unsigned char		symbolpair[2];
	double			fecmet;
	double			fecmet2;

	bool			vestigial;
	int				sfft_size;
	sfft			*vestigial_sfft;
	cmplx			sfft_bins[11];

	double			phase;
	double			freqerr;
	int				bits;
	double 			bitclk;
	double 			syncbuf[16];
	double 			scope_pipe[2*PipeLen];//[PipeLen];
	unsigned int 	pipeptr;
	unsigned int	dcdshreg;
	//PSKR modes - 2nd stream
	unsigned int		dcdshreg2;

	int 			dcd;
	int				dcdbits;
	cmplx			quality;
	int				acquire;
	int             idepth;

	viewpsk*		pskviewer;
	pskeval*		evalpsk;

	void			rx_symbol(cmplx symbol, int car);
	void 			rx_bit(int bit);
	void 			rx_bit2(int bit);
	void			rx_qpsk(int bits);
	void			qpsk_softsymbols(cmplx d);
	void			rx_pskr(unsigned char symbol);
	double 			scopedata[16];
// IMD & s/n variables
	double			k0, k1, k2;
	double			I11, I12, I21, I22, I31, I32;
	double			snratio, s2n, imdratio, imd;
	double			afcmetric;

//PSKR modes
	bool			firstbit;
	bool			startpreamble;

//PSKR & 8PSK modes
	bool			PSKviterbi;
	double			vphase;
	double			maxamp;


//MULTI-CARRIER
	double			sc_bw; // single carrier bandwidth


//	cmplx thirdorder;
// tx variables & functions
	int			accumulated_bits; //JD for multiple carriers
	int				txsymbols[MAX_CARRIERS];

	double			*tx_shape;
	double			*imd_shape;
	int 			preamble;

	void			transmit(double *buf, int len);
	void			tx_carriers();
	void 			tx_symbol(int sym);
	void			tx_bit(int bit);
	void			tx_xpsk(int bit);
	void			tx_char(unsigned char c);
	void			tx_flush();
	void			update_syncscope();
	void			signalquality();
	void			findsignal();
	void			phaseafc();
	void			afc();
	void			coreafc();
	void			vestigial_afc();

	void			initSN_IMD();
	void			resetSN_IMD();
	void			calcSN_IMD(cmplx z);
	//PSKR modes - for Tx interleaver priming
	void 			clearbits();

protected:
	void			s2nreport(void) override;
	void			own_settings(const simpledigi::SettingDecl *&decls, int &n, void *&obj) override;

public:
	psk(trx_mode mode, const simpledigi::ModemContext &context);
	~psk();
	void init() override;
	void rx_init() override;
	void tx_init() override;
	void restart() override;
	int rx_process(const double *buf, int len) override;
	int tx_process() override;
	void searchDown() override;
	void searchUp() override;
	void snap_to_signal() override { sigsearch = SIGSEARCH; freqerr = 0.0; }   // fldigi: modem::set_sigsearch

	bool viewer_mode();

	void clear_viewer() { 
		if (pskviewer) pskviewer->clear();
//		if ((mode >= MODE_PSK31 && mode <= MODE_PSK125) ||
//			(mode >= MODE_QPSK31 && mode <= MODE_QPSK125)) pskviewer->clear(); 
	}
	void clear_ch(int n) { pskviewer->clearch(n); }
	int  viewer_get_freq(int n) {
		if (pskviewer) pskviewer->get_freq(n);
		return 0;
	}

};

#endif
