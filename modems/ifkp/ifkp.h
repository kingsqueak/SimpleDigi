// ----------------------------------------------------------------------------
// ifkp.h  --  BASIS FOR ALL MODEMS
//
// Copyright (C) 2006
//		Dave Freese, W1HKJ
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

#ifndef _IFKP_H
#define _IFKP_H

#include <ctime>
#include <string>
#include <vector>
#include <regex>

#include "modem_base.h"
#include "globals.h"
#include "complex.h"
#include "filters.h"
#include "gfft.h"
#include "rx_picture.h"
#include "heard_list.h"
#include "ifkp_settings.h"

// SimpleDigi: a modernised modem (docs/MODERNISING.md). It reaches the world
// through its context only: settings in cfg (ifkp_settings.h), the heard list
// as message events, received pictures and avatars through its RxPictures.
// A picture or an avatar to send comes through send_picture() or
// send_avatar() after tx_init() (compat/HOOKS.md, IFKP).
class ifkp : public simpledigi::ModemBase {

#define IFKP_FFTSIZE		4096
#define IFKP_SYMLEN			4096

#define IFKP_BLOCK_SIZE		IFKP_FFTSIZE
#define IFKP_SHIFT_SIZE		(IFKP_SYMLEN / 16)

//#define	IFKP_SR				8000 //16000

#define IFKP_SPACING		3
#define IFKP_OFFSET			1
#define IFKP_NUMBINS		151 // 3 bin spacing
#define IMAGESPP			8 //16 , 12, 8

enum IFKP_STATE {TEXT, IMAGE_START, IMAGE_SYNC, IMAGE};

protected:
// Settings
	IfkpSettings	cfg;
	void			own_settings(const simpledigi::SettingDecl *&decls, int &n, void *&obj) override;
	// fldigi's progStatus.ifkp_rx_abort, set by its picture window's abort
	// button, which is not here: never set.
	bool			ifkp_rx_abort = false;
	// The time now (UTC seconds): the audio clock's, else the computer's.
	time_t			now_utc() const;

// Rx
	double			rx_stream[IFKP_BLOCK_SIZE + IFKP_SHIFT_SIZE];
	cmplx			fft_data[2*IFKP_FFTSIZE];
	double			a_blackman[IFKP_BLOCK_SIZE];
	C_FIR_filter	*rxfilter;
	double			tones[IFKP_NUMBINS];
	Cmovavg			*binfilt[IFKP_NUMBINS];
	int				movavg_size;
	int 			bkptr;
	g_fft<double>	*fft;
	Cmovavg			*snfilt;
	double			val;
	double			max;
	double			noise;
	double			noisepower;
	int				peak;
	int				prev_peak;
	int				last_peak;
	int				peak_counter;
	int				peak_hits;
	int				symbol;
	int				prev_symbol;
	int				curr_nibble;
	int				prev_nibble;
	int				nibbles[199];
	void			process_symbol(int);
	void			parse_pic(int);
	double			s2n;
	char			szestimate[40];
	int				no_signal;		// SimpleDigi: was a global
	// SimpleDigi: the call sign search (fldigi: file statics, and one fre_t
	// for the program). std::regex, not POSIX regcomp: the program links
	// fldigi's own regex.c, whose regcomp takes another regex_t (FSQ).
	const std::regex call_re{ "([[:alnum:]]?[[:alpha:]/]+[[:digit:]]+[[:alnum:]/]+)", std::regex::extended };
	std::string		teststr;
	char			sz[21];
	std::string		valid_callsign(char ch);
	simpledigi::HeardList heard;
	std::string		station_calling;
	std::string		rx_text;
	std::string		toprint;
	std::string		pic_str;

	IFKP_STATE		state;

// Tx
//	C_FIR_filter	*xmtfilt;
	double			baud;
	int				tone;
	int				prevtone;
	double			txphase;
	bool			send_bot;
	void			transmit(double *buf, int len);
	void			send_char (int);
	void			send_idle ();
	void			send_symbol(int sym);
	void			send_tone(int tone);
	std::string		xmt_string;
	double			xmtdelay();

// RxTx
	int				basetone;
	bool			ch_sqlch_open;	// never set: fldigi's was false (its zeroed heap)

	void			show_mode();
	void			process_tones();

	bool			valid_char(int);

	std::string		imageheader;	// SimpleDigi: were static members
	std::string		img_str;		// SimpleDigi: was a global

public:
	ifkp (trx_mode md, const simpledigi::ModemContext &context);
	~ifkp ();
	void	init () override;
	void	rx_init () override;
	void	rx_reset ();
	void	restart () override;
	void	tx_init () override;
	int		rx_process (const double *buf, int len) override;
	int		tx_process () override;

	void	set_freq(double) override;

	void	init_nibbles();

// support for ifkp image transfers
private:
	double pixel;
	double sync;
	bool    TX_IMAGE;
	bool    TX_AVATAR;
	unsigned char tx_pixel;
	int tx_pixelnbr;
	int image_mode;
	bool b_ava;
	bool send_color;	// SimpleDigi: was a file static

	// SimpleDigi: fldigi's picture windows (ifkp-pic.cxx), as members
	simpledigi::RxPicture picRx;		// a received picture
	simpledigi::RxPicture avatarRx;		// a received avatar
	std::vector<unsigned char> xmtimg;	// the picture to send, RGB
	unsigned char avatar[59 * 74 * 3];	// the avatar to send, RGB
	int		txpic_size = 3;				// the send window's size menu
	bool	txpic_staged = false;		// the send window is open
	void	ifkp_showRxViewer(char itype);
	void	ifkp_updateRxPic(unsigned char data, int pos);
	void	ifkp_enableshift();
	void	ifkp_clear_rximage();
	void	ifkp_clear_avatar();
	void	ifkp_update_avatar(unsigned char data, int pos);
	int		ifkppic_TxGetPixel(int pos, int color);
	int		ifkp_get_avatar_pixel(int pos, int color);
public:
	int		byte;
	double	picf;
	double picpeak;
	C_FIR_filter *picfilter;
	Cmovavg *pixfilter;
	Cmovavg *ampfilter;
	Cmovavg *syncfilter;
	double phidiff;
	double phase;
	cmplx	prevz;
	cmplx	currz;
	double image_freq[10];
	int		image_counter;
	int		picW;
	int		picH;
	int		row;
	int		col;
	int		rgb;
	int		pixelnbr;
	int		IMAGEspp;	// SimpleDigi: was a static member
	int		TXspp;
	void	recvpic(double smpl);
	void	send_image();
	void	send_avatar();
	void	ifkp_send_avatar();
	void	ifkp_send_image(std::string s = "", bool grey = false);

	// A picture to send, after tx_init(): 59 x 74 goes as this station's
	// avatar, any other size is scaled to 160 x 120 and sent as a picture.
	bool	send_picture(const unsigned char *rgb, int w, int h, bool grey) override;
	bool	accepts_picture(int w, int h) const override { return w > 0 && h > 0; }
	// The 59 x 74 avatar (RGB) to send; null sends Tux, fldigi's default.
	// fldigi loaded it from a file (a macro, m_ifkp_send_avatar).
	void	send_avatar(const unsigned char *rgb);
};

#endif
