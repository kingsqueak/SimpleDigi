// ----------------------------------------------------------------------------
// mfsk.h  --  mfsk modem
//
// Copyright (C) 2006
//		Dave Freese, W1HKJ
//
// This file is part of fldigi.  Adapted from code contained in gmfsk source code 
// distribution.
//  gmfsk Copyright (C) 2001, 2002, 2003
//  Tomi Manninen (oh2bns@sral.fi)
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

#ifndef _MFSK_H
#define _MFSK_H

#include <vector>

#include "globals.h"
#include "modem_base.h"
#include "filters.h"
#include "interleave.h"
#include "viterbi.h"
#include "complex.h"
#include "mfskvaricode.h"
#include "mbuffer.h"
#include "rx_picture.h"
#include "mfsk_settings.h"
#include "mfsk_search.h"


#define	MFSKSampleRate		8000

// 1 ms per pixel
#define	SAMPLES_PER_PIXEL	8
#define MAX_SYMBOLS			32
#define PICHEADER			64

// NASA coefficients for viterbi encode/decode algorithms

#define	NASA_K	7
#define	POLY1	0x6d
#define	POLY2	0x4f

struct rxpipe {
	cmplx vector[MAX_SYMBOLS];	//numtones <= 32
};

struct history {
	cmplx val;
	int symnbr;
};
	
class mfsk : public simpledigi::ModemBase {

#define SCOPESIZE 64

public:
enum {
	TX_STATE_PREAMBLE,
	TX_STATE_START,
	TX_STATE_DATA,
	TX_STATE_END,
	TX_STATE_FLUSH,
	TX_STATE_FINISH,
	TX_STATE_TUNE,
	TX_STATE_PICTURE_START,
	TX_STATE_PICTURE
};

enum {
	RX_STATE_DATA,
	RX_STATE_PICTURE_START,
//	RX_STATE_PICTURE_START_1,
//	RX_STATE_PICTURE_START_2,
	RX_STATE_PICTURE
};

protected:
// general
	double phaseacc = 0;
	int symbits = 0;
	int numtones = 0;
	int basetone = 0;
	double tonespacing = 0;
	double basefreq = 0;
	int counter = 0;
	int depth = 0;
// receive
	int				rxstate = 0;
	C_FIR_filter	*hbfilt;
	sfft			*binsfft;
	C_FIR_filter	*bpfilt;
	C_FIR_filter	*xmtfilt;
	Cmovavg			*vidfilter[SCOPESIZE];
	Cmovavg			*syncfilter;

	viterbi		*dec1;
	viterbi		*dec2;
	interleave	*rxinlv;

	rxpipe		*pipe;
	unsigned int pipeptr = 0;

	unsigned int datashreg = 0;

	//VK2ETA high speed modes
	int	preamble = 0;

	cmplx currvector;
	cmplx prev1vector;
	cmplx prev2vector;

	int currsymbol = 0;
	int prev1symbol = 0;
	int prev2symbol = 0;
	double maxval = 0;
	double prevmaxval = 0;

	double met1 = 0;
	double met2 = 0;
	mbuffer<double, 0, 2> scopedata;
	double s2n = 0;
	double sig = 0;
	double noise = 0;
	double afcmetric = 0;
	bool	staticburst = 0;
	
	double currfreq = 0;

	int synccounter = 0;
	int AFC_COUNT = 0;

	unsigned char symbolpair[2] = {0, 0};
	int symcounter = 0;
	
	int RXspp = 0; // samples per pixel
	int TXspp = 0;

	int symbolbit = 0;

// transmit
	int txstate = 0;
	encoder		*enc;
	interleave	*txinlv;
	unsigned int bitshreg = 0;
	int bitstate = 0;
	
// Picutre data and methods
	int picturesize = 0;
	char picheader[PICHEADER] = {0};
	cmplx prevz;
	double picf = 0;
	unsigned char prepost[128] = {0};
	
	int		row = 0;
	int		col = 0;
	int		rgb = 0;
	int		pixelnbr = 0;
	
	int		picW = 0;
	int		picH = 0;
	bool	color = 0;
	
	unsigned char picprologue[176] = {0};
	int			xmtbytes = 0;
	bool		startpic = 0;
	bool		abortxmt = 0;

// what fldigi kept in globals and statics (mfsk.cxx, mfsk-pic.cxx), now each modem's own
	MfskSettings cfg;
	double	freqerr = 0;                    // fldigi's modem class had it
	char	mfskmsg[80] = {0};
	double	s2nvals[100] = {0};
	int		s2nptr = 0;
	int		CWIcounter[MAX_SYMBOLS] = {0};
	simpledigi::RxPicture picRx{ctx.events}; // the picture being received
	std::vector<unsigned char> xmtpicbuff;  // the picture being sent, in the order it is sent
	int		tx_spp = SAMPLES_PER_PIXEL;     // the speed the next picture is sent at

	// The search for the station's tones (code review 2026-12-07, IQ#13;
	// mfsk_search.h): with AFC on, the decoder moves onto them within its
	// reach of where the operator tuned (anchor_freq).
	MfskSearch	search;
	double	anchor_freq = 0;
	int		search_tick = 0;
	bool	search_on = false;
	bool	cand_have = false;
	double	cand_off = 0;
	double	leash = 0;          // where the search last had the station
	int		leash_age = -1;     // checks since then; -1: AFC is free
	void	search_step();
	void	move_freq(double hz);

	void own_settings(const simpledigi::SettingDecl *&d, int &n, void *&o) override
	{ d = mfsk_setting_decls; n = MFSK_SETTING_COUNT; o = &cfg; }
	void	showRxViewer(int W, int H);
	void	updateRxPic(unsigned char data, int pos);

	void	recvpic(cmplx z);
	void	recvchar(int c);
	void	recvbit(int bit);

// internal processes
	void	decodesymbol(unsigned char symbol);
	void	softdecode(cmplx *bins);
	cmplx	mixer(cmplx in, double f);
	int		harddecode(cmplx *in);
	void	update_syncscope();
	void	synchronize();
	void	afc();
	void	reset_afc();
	void	eval_s2n();
	void	transmit(double *, int);
	void 	sendsymbol(int sym);
	void	sendbit(int bit);
	void	sendchar(unsigned char c);
	void	sendidle();
	void	flush_xmt_filter(int);
	void	send_prologue();
	void	send_epilogue();
	void	flushtx(int nbits);
	void	clearbits();
	void	sendpic(unsigned char *data, int len);
	bool	check_picture_header(char c);

	void	s2nreport(void);

public:
	mfsk (trx_mode md, const simpledigi::ModemContext &context);
	~mfsk ();
	void	init() override;
	void	rx_init() override;
	void	tx_init() override;
	void	restart() override {};
	int		rx_process(const double *buf, int len) override;
	int		tx_process() override;
	void	shutdown() override;
	// The operator tuned (or the host moved the carrier): the search's
	// anchor. The decoder's own moves (AFC, the search) go round it.
	void	set_freq(double hz) override;
	// A picture to send (fldigi: the send window's "send colour" and "send
	// grey" buttons, or the macros that load a file).
	bool	send_picture(const unsigned char *rgb, int w, int h, bool grey) override;
	// The modes with pictures (CAP_IMG), up to 4095 x 4095 (the header's numbers).
	bool	accepts_picture(int w, int h) const override { return (cap & CAP_IMG) && w > 0 && h > 0 && w <= 4095 && h <= 4095; }
	// The speed of the pictures sent from now on: 8 samples a pixel (normal),
	// 4 (X2) or 2 (X4). fldigi: the send window's speed button.
	void	set_picture_speed(int samples_per_pixel);
};

#endif
