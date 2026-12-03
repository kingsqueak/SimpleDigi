// ----------------------------------------------------------------------------
//    thor.h  --  thor modem
//
// Copyright (C) 2008-2012
//     David Freese <w1hkj25@gmail.com>
//     John Douyere <vk2eta@gmail.com>
//     John Phelps  <kl4yfd@gmail.com>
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

#ifndef _thor_H
#define _thor_H

#include <string>
#include <vector>

#include "complex.h"
#include "modem_base.h"
#include "globals.h"
#include "filters.h"
#include "fftfilt.h"
#include "dominovar.h"
#include "mbuffer.h"

#include "rx_picture.h"
#include "thor_settings.h"

// NASA coefficients for viterbi encode/decode algorithms
// Voyager codes
#define	THOR_K	7
#define	THOR_POLY1	0x6d  // 109
#define	THOR_POLY2	0x4f  //  79

//VK2ETA high speed modes
// IEEE coefficients for viterbi encode/decode algorithms
#define	THOR_K15	15
#define	K15_POLY1	044735  // 18909
#define	K15_POLY2	063057  // 26139

//#include "mfskvaricode.h"
#include "interleave.h"

#include "viterbi.h"


#define THORNUMTONES 18
#define THORMAXFFTS  8
#define THORBASEFREQ 1500.0
#define THORFIRSTIF  2000.0

#define THORSCOPESIZE 64

#define THORSLOWPATHS 3
#define THORFASTPATHS 5

#define THOR_IMAGESPP			10

// the following constant changes if a mode with more tones than 25x4 is
// created
#define MAXPATHS (8 * THORFASTPATHS * THORNUMTONES )

struct THORrxpipe {
	cmplx vector[THORMAXFFTS * THORNUMTONES * 6];
};

class thor : public simpledigi::ModemBase {
public:
	enum {
		TX_STATE_PREAMBLE,
		TX_STATE_START,
		TX_STATE_DATA,
		TX_STATE_END,
		TX_STATE_IMAGE,
		TX_STATE_AVATAR,
		TX_STATE_FLUSH,
		TX_STATE_RECEIVE
	};
	enum THOR_STATE {
		TEXT,
		IMAGE_START,
		IMAGE_SYNC,
		IMAGE
	};
protected:
// common variables
	double	phase[THORMAXFFTS + 1] = {0};
	double	txphase = 0;
	int		doublespaced = 0;
	double	tonespacing = 0;
	int		counter = 0;
	unsigned int	twosym = 0;
	int		paths = 0;
	int		numbins = 0;
	bool	slowcpu = 0;
	int		basetone = 0;
	int		lotone = 0;
	int		hitone = 0;
	int		extones = 0;
	
// rx variables
	C_FIR_filter	*hilbert;
	sfft			*binsfft[THORMAXFFTS];
	fftfilt			*fft;
	Cmovavg			*vidfilter[THORSCOPESIZE];
	Cmovavg			*syncfilter;
	
	THORrxpipe		*pipe;
	unsigned int	pipeptr = 0;
	unsigned int	datashreg = 0;
	mbuffer<double, 0, 2>	scopedata;
	mbuffer<double, 0, 2>	videodata;

	cmplx currvector;

	int currsymbol = 0;
	int prev1symbol = 0;
	int prev2symbol = 0;
	
	double currmag = 0;
	double prev1mag = 0;
	double prev2mag = 0;

	double met1 = 0;
	double met2 = 0;
	double sig = 0;
	double noise = 0;
	double s2n = 0;
	double max = 0;
	double min = 0;

	int synccounter = 0;

	unsigned char symbolbuf[MAX_VARICODE_LEN] = {0};
	int symcounter = 0;

	int symbolbit = 0;
	
	bool filter_reset = 0;
	bool staticburst = 0;
	
	int fec_confidence = 0;

// tx variables
	int txstate = 0;
	int txprevtone = 0;
	unsigned int bitshreg = 0;
	std::string strSecXmtText;
	unsigned int cptr = 0;
	
	viterbi		*Dec;
	interleave	*Rxinlv;
	encoder		*Enc;
	interleave	*Txinlv;
	int			bitstate = 0;
	unsigned char symbolpair[2] = {0};
	
	int flushlength = 0;

// what fldigi kept in file statics and function statics (thor.cxx,
// thor-pic.cxx), now each modem's own; the names are the statics'
	ThorSettings cfg;
	char	thormsg[80] = {0};
	char	confidence[80] = {0};
	double	s2nvals[500] = {0};
	double	quavals[500] = {0};
	int		s2nptr = 0;
	int		lastc = 0, lastmag = 0, nowmag = 0, prev1rawdoppler = 0;   // softdecodesymbol()
	double	lastdoppler = 0, nowdoppler = 0;
	bool	cwi[MAXPATHS] = {false};                                  // harddecode()
	bool	lastCWI[MAXPATHS] = {false};                              // softdecode()
	bool	nextCWI[MAXPATHS] = {false};
	int		preamblecheck = 0, twocount = 0;                          // preambledetect()
	bool	neg16seen = false;
	bool	send_gray = false;                                        // the picture being sent
	int		thor_tx_size = 0;          // its size: the send window's choice (0 to 5)
	std::vector<unsigned char> thor_txrgb;
	unsigned char avatar[59 * 74 * 3] = {0};                         // the avatar being sent
	simpledigi::RxPicture picRx{ctx.events};                         // the picture being received
	simpledigi::RxPicture avatarRx{ctx.events};                      // the avatar being received

	void own_settings(const simpledigi::SettingDecl *&d, int &n, void *&o) override
	{ d = thor_setting_decls; n = THOR_SETTING_COUNT; o = &cfg; }
	// fldigi's LOG_INFO and LOG_DEBUG, for the lines of THOR's debug log (off)
	void	debug_log(const char *func, const char *fmt, ...);
	// the picture windows' functions (thor-pic.cxx)
	void	thor_showRxViewer(char itype);
	void	thor_updateRxPic(unsigned char data, int pos);
	void	thor_clear_avatar();
	void	thor_update_avatar(unsigned char data, int pos);
	void	thor_enableshift();
	int		thorpic_TxGetPixel(int pos, int color);
	int		thor_get_avatar_pixel(int pos, int color);

private:
	cmplx	mixer(int n, const cmplx& in);

// Rx
	void	recvchar(int c);
	void	decodesymbol();
	void	softdecodesymbol();
	int		harddecode();
	int		softdecode();
	void	update_syncscope();
	void	synchronize();
	void	reset_afc();
	void	eval_s2n();
	int		get_secondary_char();
	void	reset_filters();
	void	decodePairs(unsigned char symbol);
	bool	preambledetect(int c);
	void	softflushrx();

	void	parse_pic(int);

// Tx
	void	sendtone(int tone, int duration);
	void	sendsymbol(int sym);
	void	sendchar(unsigned char c, int secondary);
	void	sendidle();
	void	sendsecondary();
	void	flushtx();
	void	Clearbits();

protected:
	void	s2nreport(void);

public:
	thor (trx_mode md, const simpledigi::ModemContext &context);
	~thor ();
	void	init() override;
	void	rx_init() override;
	void	tx_init() override;
	void	restart() override;
	int		rx_process(const double *buf, int len) override;
	int		tx_process() override;
	// A picture to send: only THOR's sizes, 59x74, 120x150, 240x300,
	// 160x120, 320x240 and 640x480 (fldigi's send window scaled the picture
	// to one of them). fldigi: the send window's buttons.
	bool	send_picture(const unsigned char *rgb, int w, int h, bool grey) override;
	bool	accepts_picture(int w, int h) const override;
	// The 59 x 74 avatar to send (RGB): THOR stations send it to identify
	// themselves. fldigi loaded it from a file (a macro, m_thor_send_avatar).
	void	send_avatar(const unsigned char *rgb);

// support for thor image transfers
private:
	double amplitude = 0;
	double pixel = 0;
	double sync = 0;
	double img_phase = 0;
	unsigned char tx_pixel = 0;
	int tx_pixelnbr = 0;
	int image_mode = 0;
public:
	int				byte = 0;
	double			picf = 0;
	double			picpeak = 0;
	C_FIR_filter	*picfilter;
	Cmovavg 		*pixfilter;
	Cmovavg			*pixsyncfilter;
	double			phidiff = 0;
	double			pic_phase = 0;
	cmplx			prevz;
	cmplx			currz;
	double			image_freq[10] = {0};
	int				image_counter = 0;
	int				picW = 0;
	int				picH = 0;
	int				row = 0;
	int				col = 0;
	int				rgb = 0;
	int				pixelnbr = 0;
	int				IMAGEspp = THOR_IMAGESPP;   // static members in fldigi
	int				TXspp = 0;
	std::string		imageheader;
	std::string		avatarheader;
	std::string		pic_str;
	THOR_STATE		state = TEXT;
	bool			b_ava = 0;

	void			recvpic(double smpl);
	void			send_image();
	void			send_avatar();
	void			thor_send_image(std::string s = "", bool gray = false);

};

#endif
