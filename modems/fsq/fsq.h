// ----------------------------------------------------------------------------
// fsq.h  -- FSQCALL compatible modem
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

#ifndef _FSQ_H
#define _FSQ_H

#include <ctime>
#include <string>
#include <vector>
#include <regex>

#include "modem_base.h"
#include "globals.h"
#include "complex.h"
#include "filters.h"
#include "gfft.h"
#include "crc8.h"
#include "rx_picture.h"
#include "heard_list.h"
#include "fsq_settings.h"


// SimpleDigi: a modernised modem (docs/MODERNISING.md). It reaches the world
// through its context only: settings in cfg (fsq_settings.h), the protocol's
// requests and the heard list as message events, received pictures through
// its RxPicture. It never transmits by itself: an answer the protocol wants
// sent is an "fsq.reply" event for the host (compat/HOOKS.md, FSQ).
class fsq : public simpledigi::ModemBase {

#define	SR			12000
#define FFTSIZE		4096
#define FSQ_SYMLEN	4096

#define NUMBINS		144 // 200 //((FFTSIZE / 4) - 2)

#define BLOCK_SIZE	FFTSIZE
#define SHIFT_SIZE	(FSQ_SYMLEN / 16)

#define MOVAVGLIMIT 15

enum STATE {TEXT, IMAGE};

public:

protected:
// Settings
	FsqSettings		cfg;
	void			own_settings(const simpledigi::SettingDecl *&decls, int &n, void *&obj) override;
	// fldigi's progdefaults.fsqbaud as this modem has it: '>' and '<' from a
	// station change it (fldigi wrote the setting); a change of the setting
	// sets it again.
	double			baud = 4.5;
	// fldigi's SELCAL button (ACTIVE: answer directed messages; ASLEEP: only
	// '*' wakes it). It starts active and nothing here puts it to sleep.
	bool			selcal_active = true;
	// fldigi's progStatus.fsq_rx_abort, set by its picture window's abort
	// button, which is not here: never set.
	bool			fsq_rx_abort = false;
	// The time now (UTC seconds): the audio clock's, else the computer's.
	time_t			now_utc() const;

// Rx
	double			rx_stream[BLOCK_SIZE + SHIFT_SIZE];
	cmplx			fft_data[2*FFTSIZE];
	double			a_blackman[BLOCK_SIZE];
	double			tones[NUMBINS];
	Cmovavg			*binfilt[NUMBINS];
	int				movavg_size;
	int 			bkptr;
	g_fft<double>	*fft;
	Cmovavg			*snfilt;
	Cmovavg			*sigfilt;
	Cmovavg			*noisefilt;
	Cmovavg			*baudfilt;
	double			val;
	double			max;
	double			noise;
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
	void			lf_check(int);
	char			lfpair[3];		// SimpleDigi: were statics in lf_check
	char			bstrng[4];
	void			process_symbol(int);
	double			s2n;
	char			szestimate[40];
	std::string		rx_text;
	std::string		toprint;
	// SimpleDigi: the call sign pattern (fldigi: one fre_t for the program,
	// which kept its last match in itself). std::regex, not POSIX regcomp: the
	// program links fldigi's own regex.c, whose regcomp takes another regex_t.
	const std::regex call_re{ "([[:alnum:]]?[[:alpha:]/]+[[:digit:]]+[[:alnum:]/]+)", std::regex::extended };
	int				valid_callsign(std::string s);
	void			parse_rx_text();
	void			parse_space(bool);
	void			parse_qmark(std::string relay = "");
	void			parse_star();
	void			parse_repeat();
	void			parse_delayed_repeat();
	void			parse_pound(std::string relay = "");
	void			parse_dollar(std::string relay = "");
	void			parse_at(std::string relay = "");
	void			parse_amp(std::string relay = "");
	void			parse_carat(std::string relay = "");
	void			parse_pcnt();
	void			parse_vline(std::string relay = "");
	void			parse_greater(std::string relay = "");
	void			parse_less(std::string relay = "");
	void			parse_plus(std::string relay = "");
	void			parse_minus();
	void			parse_relay();
	void			parse_relayed();

	bool			b_bot;
	bool			b_eol;
	bool			b_eot;

// what fldigi's FSQ panes and notifier showed (SimpleDigi: events)
	void			display_fsq_rx_text(std::string text, int style);
	void			display_fsq_mon_text(std::string text, int style);
	void			write_rx_mon_char(int ch);
	void			write_mon_tx_char(int ch);
	void			printit(double speed, int bandwidth, int symlen, int bksize, int peak_hits, int tone);
	void			post_alert(std::string s1, std::string s2 = "");
	enum { FSQ_EV_REPLY, FSQ_EV_ALERT, FSQ_EV_FILE_SAVE, FSQ_EV_FILE_REQUEST, FSQ_EV_IMAGE_SEND };
	void			fsq_event(int kind, const std::string &call, const std::string &text,
					          const std::string &a = "", const std::string &b = "");
	simpledigi::HeardList heard;

// Tx
//	C_FIR_filter	*xmtfilt;
	int				tone;
	int				prevtone;
	double			txphase;
	void			send_string(std::string);
	bool			send_bot;
	bool			send_eot;		// SimpleDigi: was a file static
	bool			fsq_tx_image;	// SimpleDigi: was a member of fldigi's modem class
	void			flush_buffer ();
	void			send_char (int);
	void			send_idle ();
	void			send_symbol(int sym);
	void			send_tone(int tone);
	void			reply(std::string);
	void			delayed_reply(std::string, int delay);
	void			send_ack(std::string relay = "");

// RxTx
	int				fsq_frequency;  // 0 / 1
	int				spacing;
	int				basetone;
	int				tx_basetone;
	double			speed;
	bool			ch_sqlch_open;
	CRC8			crc;
	std::string		station_calling;
	std::string		mycall;

	void			show_mode();
	void			adjust_for_speed();
	void			process_tones();

	void init_nibbles();

	bool			valid_char(int);

	STATE			state;

public:
	fsq (trx_mode md, const simpledigi::ModemContext &context);
	~fsq ();
	void	init () override;
	void	rx_init () override;
	void	restart () override;
	void	tx_init () override;
	int		rx_process (const double *buf, int len) override;
	void	settings_changed () override;
	void	set_freq(double) override;
	// fldigi transmits FSQ at 1500 Hz whatever the carrier (modem::get_txfreq):
	// the host's identifications go there too.
	double	get_txfreq_woffset() const override { return 1500 - base.TxOffset; }

	int		tx_process () override;

	std::string fsq_mycall() { return mycall; }

	bool	fsq_squelch_open();
	bool	fsq_is_rx() { return ch_sqlch_open; }

// support for fsq image transfers
private:
	double amplitude;
	double pixel;
	unsigned char tx_pixel;
	int tx_pixelnbr;
	int image_mode;

	// SimpleDigi: fldigi's picture windows (fsq-pic.cxx), as members
	simpledigi::RxPicture picRx;
	std::vector<unsigned char> xmtimg;	// the picture to send, RGB
	int		txpic_size = 0;				// the send window's size menu
	bool	txpic_staged = false;		// the send window is open
	void	fsq_showRxViewer(int W, int H);
	void	fsq_updateRxPic(unsigned char data, int pos);
	void	fsq_enableshift();
	void	fsq_clear_rximage();
	int		fsqpic_TxGetPixel(int pos, int color);

public:
	int		byte;
	double	picf;
	double picpeak;

	C_FIR_filter *picfilter;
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
	int		RXspp;
	int		TXspp;
	void	recvpic(double smpl);
	void	send_image();
	void	fsq_send_image(std::string s);
	bool	send_picture(const unsigned char *rgb, int w, int h, bool grey) override;
	// Any size: it is scaled to 160 x 120 (colour) or 120 x 150 (grey).
	bool	accepts_picture(int w, int h) const override { return w > 0 && h > 0; }
};

#endif
