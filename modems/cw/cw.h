// ----------------------------------------------------------------------------
// cw.h  --  morse code modem
//
// Copyright (C) 2006-2009
//		Dave Freese, W1HKJ
//
// This file is part of fldigi.  Adapted in part from code contained in 
// gmfsk source code distribution.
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

#ifndef _CW_H
#define _CW_H

#include <cstring>
#include <string>

#include <config.h>

#include "modem_base.h"
#include "globals.h"
#include "complex.h"
#include "filters.h"
#include "fftfilt.h"
#include "mbuffer.h"

#include "morse.h"
#include "cw_settings.h"
#include "view_cw.h"
#include "cw_rx.h"

#define	CW_SAMPLERATE	8000

#define	CWMaxSymLen		4096		// AG1LE: - was 4096 

#define MAX_MORSE_ELEMENTS 6 // maximum of 6 elements in a Morse character 256

#define	ASC_NUL		'\0'	// End of string 
#define	ASC_SPACE	' '	// ASCII space char 

// Tone and timing magic numbers. 
#define	KWPM		(12 * CW_SAMPLERATE/10)		// # samples in dot = KWPM / WPM
#define CWKNUM 		((KWPM) / 10)				// 640, 1/2 dot length at 5 wpm

#define	TONE_SILENT	0	// 0Hz = silent 'tone' 
#define	USECS_PER_SEC	1000000	// Microseconds in a second 

#define	INITIAL_SEND_SPEED		18	// Initial send speed in WPM 
#define	INITIAL_RECEIVE_SPEED	18	// Initial receive speed in WPM 

// Initial adaptive speed threshold 
#define	INITIAL_THRESHOLD	(((KWPM) / INITIAL_RECEIVE_SPEED) * 2)

// Initial noise filter threshold 
#define	INITIAL_NOISE_THRESHOLD	(((KWPM) / CW_MAX_SPEED) / 2)

#define TRACKING_FILTER_SIZE 16

#define MAX_PIPE_SIZE (22 * CW_SAMPLERATE * 12 / 800)

enum CW_RX_STATE {
	RS_IDLE = 0,
	RS_IN_TONE,
	RS_AFTER_TONE
};

enum CW_EVENT {
	CW_RESET_EVENT,
	CW_KEYDOWN_EVENT,
	CW_KEYUP_EVENT,
	CW_QUERY_EVENT
};

// cw is modernised (docs/MODERNISING.md): it reaches the world only through
// the context it was made with, and a host may run several at once.
class cw : public simpledigi::ModemBase {

#define CLRCOUNT 16
#define	DEC_RATIO	16
// Maximum number of signs (dit or dah) in a Morse char.
#define WGT_SIZE 7

struct SOM_TABLE {
	std::string		rpr;			// The printable representation of the character
	float			wgt[WGT_SIZE];	// Dot-dash weight vector
};

protected:
	CwSettings	cfg;
	void own_settings(const simpledigi::SettingDecl *&decls, int &n, void *&obj) override
	{ decls = cw_setting_decls; n = CW_SETTING_COUNT; obj = &cfg; }

	cMorse		morse;			// fldigi: the base class's, one table for the program
	view_cw		*cwviewer = 0;	// every other Morse signal in the passband, for the signal browser
	bool		cwTrack;		// fldigi: the base class's

	// fldigi's file and function statics, one set per modem
	bool		first_time = true;	// init() has not built the receive filter yet
	double		cw_freq = 1500;		// the carrier the receive filter was built for
	int			FIR_FILTER_LEN = 512;
	int			filnbr = -1;		// the filter length setting it was built with
	bool		cwprocessing = false;
	int			space_sent = true;	// handle_event(): word space logic
	int			last_element = 0;	// handle_event(): length of the last dot or dash
	bool		first_char = true;	// the next character is the first of the transmission
	double		cw_upper = 0;		// the detector's thresholds (fldigi wrote them into
	double		cw_lower = 0;		// the settings CWupper and CWlower)
	double		keyshape[CWKNUM];

	// the measured receive speed (fldigi: put_cwRcvWPM)
	void put_cwRcvWPM(double wpm) { if (ctx.events) ctx.events->cw_speed(wpm); }

	int			symbollen;		// length of a dot in sound samples (tx)
	int			fsymlen;        	// length of extra interelement space (farnsworth)
	double		phaseacc;		// used by NCO for rx/tx tones
	double		FFTphase;
	double		FFTvalue;
	unsigned int	smpl_ctr;		// sample counter for timing cw rx
	double		agc_peak;		// threshold for tone detection 



	// The receive front end (cw_rx.h; code review 2026-12-07, stage 9 item 4):
	// the wide filter (the width setting) while the decoder hunts for the
	// station, a narrow one matched to its dots once it has found it.
	CwRx		rxf;
	enum { RX_HUNT, RX_LOCKED } rxstate = RX_HUNT;
	double		wide_bw = 150;		// the wide filter's width, as built
	double		base_freq = 1500;	// where the operator tuned: the search keeps near it
	double		reported_freq = 1500;	// the carrier the host was last told of
	int			search_tick = 0;	// 800 Hz samples since the last search
	double		cand_prev = 0;		// hunting: the last search's find
	int			cand_agree = 0;		// how many searches running found it there
	int			absent = 0;			// locked: searches running that did not find the station
	int			pairs = 0;			// locked: dot-dash pairs the speed tracking has taken
	bool		narrow_ok() const;
	int			narrow_len_now() const;
	void		rx_control();
	void		rx_hunt();
	void		rx_lock();
	void		rx_move(double hz, bool far);
	void		set_rx_bitfilter();

	Cmovavg		*bitfilter;
	Cmovavg		*trackingfilter;

	int bitfilterlen;

	CW_RX_STATE		cw_receive_state;	// Indicates receive state 
	CW_RX_STATE		old_cw_receive_state;
	CW_EVENT		cw_event;			// functions used by cw process routine 
	 
	double pipe[MAX_PIPE_SIZE+1] = {0};			// storage for sync scope data
	double clearpipe[MAX_PIPE_SIZE+1];
	mbuffer<double, MAX_PIPE_SIZE + 1, 4> scopedata;
	int pipeptr;
	int pipesize;
	bool scope_clear;
	
// user configurable data - local copy passed in from gui
	double cw_speed;				// CWspeed as last seen: a double, as the setting (it was an int,
					// so 18.5 WPM never matched: the filters were rebuilt and the speed
					// tracking reset at every block)
	int cw_bandwidth;
	int cw_squelch;
	double cw_send_speed;				// Initially 18 WPM 
	int cw_receive_speed;				// Initially 18 WPM 
	bool usedefaultWPM;				// use default WPM
	
	
	long int cw_noise_spike_threshold;		// Initially ignore any tone < 10mS 
	int cw_in_sync;					// Synchronization flag 

// Sending parameters: 
	long int cw_send_dot_length;			// Length of a send Dot, in Usec 
	long int cw_send_dash_length;			// Length of a send Dash, in Usec
	int lastsym;					// last symbol sent
	double risetime;			    	// leading/trailing edge rise time (msec)
	int knum;					// number of samples on edges
	int QSKshape;                   		// leading/trailing edge shape factor
	bool firstelement;
	bool lastelement;
	double maxval;

//	double *keyshape;				// array defining leading edge
	
// Receiving parameters: 
	long int cw_receive_dot_length;		// Length of a receive Dot, in Usec 
	long int cw_receive_dash_length;		// Length of a receive Dash, in Usec 

// Receive buffering
	std::string rx_rep_buf;
	int cw_rr_current;				// Receive buffer current location 
	unsigned int cw_rr_start_timestamp;		// Tone start timestamp 
	unsigned int cw_rr_end_timestamp = 0;		// Tone end timestamp 

	long int two_dots;		// 2-dot threshold for adaptive speed 
	int in_replay; 					//AG1LE: if we have replay even, set to 1 otherwise = 0 ; 

// Receive adaptive speed tracking.
	double dot_tracking;
	double dash_tracking;
	
	inline double nco(double freq);
	void	update_syncscope();
	void  clear_syncscope();
	void	update_Status();
	void	sync_parameters();
	void	reset_rx_filter();
	void	handle_event(int cw_event, std::string &sc);
	inline	int usec_diff(unsigned int earlier, unsigned int later);
	void	send_symbol(int symbol, int len, int state);
	void	send_ch(int c);
	void	update_tracking(int dot, int dash);

	static const SOM_TABLE som_table[];
	float cw_buffer[512] = {0};
	int cw_ptr;
	int clrcount;


	int synchscope;
	double noise_floor;
	double sig_avg;
	double siglevel;

	cmplx mixer(cmplx in);

// transmit wave shaping
	int		nusymbollen;
	int		nufsymlen;
	int		kpre;
	void	send_tail();

	double	wpm;
	double	fwpm;

	void	create_edges();
	void	sync_transmit_parameters();

public:
	cw(trx_mode mode, const simpledigi::ModemContext &context);
	~cw();
	void	init() override;
	void	rx_init() override;
	void	tx_init() override;
	void	restart() override {};
	void	set_freq(double hz) override;
	void	snap_to_signal() override;
	void	settings_changed() override;

	int		rx_process(const double *buf, int len) override;
	void	rx_FFTprocess(const double *buf, int len);
	void	decode_stream(double);

	int		tx_process() override;

	int normalize(float *v, int n, int twodots);
	std::string	find_winner (float *inbuf, int twodots);

};

#endif
