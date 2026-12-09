// ----------------------------------------------------------------------------
// cw.cxx  --  morse code modem
//
// Copyright (C) 2006-2010
//		Dave Freese, W1HKJ
//		   (C) Mauri Niininen, AG1LE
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

#include <config.h>

#include <cstring>
#include <string>
#include <stdio.h>
#include <cstdlib>
#include <cmath>

#include "fftfilt.h"
#include "cw.h"
#include "misc.h"

#define FIR_DECIMATE    10 //16

// fldigi's file statics (the sweet spot's carrier, the filter length, the
// nanoIO speed) and its key line, keyer and GPIO threads are gone: the first
// are members of the modem, the others keyed hardware no host here has
// (cw_settings.h).

const cw::SOM_TABLE cw::som_table[] = {
	/* Prosigns */
	{"-...-",	{1.0,  0.33,  0.33,  0.33, 1.0,   0, 0} },
	{".-.-",	{ 0.33, 1.0,  0.33, 1.0,   0,   0, 0} },
	{".-...",	{ 0.33, 1.0,  0.33,  0.33,  0.33,   0, 0} },
	{".-.-.",	{ 0.33, 1.0,  0.33, 1.0,  0.33,   0, 0} },
	{"...-.-",	{ 0.33,  0.33,  0.33, 1.0,  0.33, 1.0, 0} },
	{"-.--.",	{1.0,  0.33, 1.0, 1.0,  0.33,   0, 0} },
	{"..-.-",	{ 0.33,  0.33, 1.0,  0.33, 1.0,   0, 0} },
	{"....--",	{ 0.33,  0.33,  0.33,  0.33, 1.0, 1.0, 0} },
	{"...-.",	{ 0.33,  0.33,  0.33, 1.0,  0.33,   0, 0} },
	/* ASCII 7bit letters */
	{".-",		{ 0.33, 1.0,   0,   0,   0,   0, 0}	},
	{"-...",	{1.0,  0.33,  0.33,  0.33,   0,   0, 0}	},
	{"-.-.",	{1.0,  0.33, 1.0,  0.33,   0,   0, 0}	},
	{"-..",		{1.0,  0.33,  0.33,   0,   0,   0, 0} 	},
	{".",		{ 0.33,   0,   0,   0,   0,   0, 0}	},
	{"..-.",	{ 0.33,  0.33, 1.0,  0.33,   0,   0, 0}	},
	{"--.",		{1.0, 1.0,  0.33,   0,   0,   0, 0}	},
	{"....",	{ 0.33,  0.33,  0.33,  0.33,   0,   0, 0}	},
	{"..",		{ 0.33,  0.33,   0,   0,   0,   0, 0}	},
	{".---",	{ 0.33, 1.0, 1.0, 1.0,   0,   0, 0}	},
	{"-.-",		{1.0,  0.33, 1.0,   0,   0,   0, 0}	},
	{".-..",	{ 0.33, 1.0,  0.33,  0.33,   0,   0, 0}	},
	{"--",		{1.0, 1.0,   0,   0,   0,   0, 0}	},
	{"-.",		{1.0,  0.33,   0,   0,   0,   0, 0}	},
	{"---",		{1.0, 1.0, 1.0,   0,   0,   0, 0}	},
	{".--.",	{ 0.33, 1.0, 1.0,  0.33,   0,   0, 0}	},
	{"--.-",	{1.0, 1.0,  0.33, 1.0,   0,   0, 0}	},
	{".-.",		{ 0.33, 1.0,  0.33,   0,   0,   0, 0}	},
	{"...",		{ 0.33,  0.33,  0.33,   0,   0,   0, 0}	},
	{"-",		{1.0,   0,   0,   0,   0,   0, 0}	},
	{"..-",		{ 0.33,  0.33, 1.0,   0,   0,   0, 0}	},
	{"...-",	{ 0.33,  0.33,  0.33, 1.0,   0,   0, 0}	},
	{".--",		{ 0.33, 1.0, 1.0,   0,   0,   0, 0}	},
	{"-..-",	{1.0,  0.33,  0.33, 1.0,   0,   0, 0}	},
	{"-.--",	{1.0,  0.33, 1.0, 1.0,   0,   0, 0}	},
	{"--..",	{1.0, 1.0,  0.33,  0.33,   0,   0, 0}	},
	/* Numerals */
	{"-----",	{1.0, 1.0, 1.0, 1.0, 1.0,   0, 0}	},
	{".----",	{ 0.33, 1.0, 1.0, 1.0, 1.0,   0, 0}	},
	{"..---",	{ 0.33,  0.33, 1.0, 1.0, 1.0,   0, 0}	},
	{"...--",	{ 0.33,  0.33,  0.33, 1.0, 1.0,   0, 0}	},
	{"....-",	{ 0.33,  0.33,  0.33,  0.33, 1.0,   0, 0}	},
	{".....",	{ 0.33,  0.33,  0.33,  0.33,  0.33,   0, 0}	},
	{"-....",	{1.0,  0.33,  0.33,  0.33,  0.33,   0, 0}	},
	{"--...",	{1.0, 1.0,  0.33,  0.33,  0.33,   0, 0}	},
	{"---..",	{1.0, 1.0, 1.0,  0.33,  0.33,   0, 0}	},
	{"----.",	{1.0, 1.0, 1.0, 1.0,  0.33,   0, 0}	},
	/* Punctuation */
	{".-..-.",	{ 0.33, 1.0,  0.33,  0.33, 1.0,  0.33, 0}	},
	{".----.",	{ 0.33, 1.0, 1.0, 1.0, 1.0,  0.33, 0}	},
	{"...-..-",	{ 0.33,  0.33,  0.33, 1.0,  0.33,  0.33, 1.0}	},
	{"-.---.",	{1.0,  0.33, 1.0, 1.0,  0.33,   0, 0}	},
	{"-.--.-",	{1.0,  0.33, 1.0, 1.0,  0.33, 1.0, 0}	},
	{"--..--",	{1.0, 1.0,  0.33,  0.33, 1.0, 1.0, 0}	},
	{"-....-",	{1.0,  0.33,  0.33,  0.33,  0.33, 1.0, 0}	},
	{".-.-.-",	{ 0.33, 1.0,  0.33, 1.0,  0.33, 1.0, 0}	},
	{"-..-.",	{1.0,  0.33,  0.33, 1.0,  0.33,   0, 0}	},
	{"---...",	{1.0, 1.0, 1.0,  0.33,  0.33,  0.33, 0}	},
	{"-.-.-.",	{1.0,  0.33, 1.0,  0.33, 1.0,  0.33, 0}	},
	{"..--..",	{ 0.33,  0.33, 1.0, 1.0,  0.33,  0.33, 0}	},
	{"..--.-",	{ 0.33,  0.33, 1.0, 1.0,  0.33, 1.0, 0}	},
	{".--.-.",	{ 0.33, 1.0, 1.0,  0.33, 1.0,  0.33, 0}	},
	{"-.-.--",	{1.0,  0.33, 1.0,  0.33, 1.0, 1.0, 0}	},

	{".-.-",	{0.33, 1.0, 0.33, 1.0, 0, 0 , 0}  },	// A umlaut, A aelig
	{".--.-",	{0.33, 1.0, 1.0, 0.33, 1.0, 0, 0 }  },	// A ring
	{"-.-..",	{1.0, 0.33, 1.0, 0.33, 0.33, 0, 0} },	// C cedilla
	{".-..-",	{0.33, 1.0, 0.33, 0.33, 1.0, 0, 0} },	// E grave
	{"..-..",	{0.33, 0.33, 1.0, 0.33, 0.33, 0, 0} },	// E acute
	{"---.",	{1.0, 1.0, 1.0, 0.33, 0, 0, 0} },		// O acute, O umlat, O slash
	{"--.--",	{1.0, 1.0, 0.33, 1.0, 1.0, 0, 0} },		// N tilde
	{"..--",	{0.33, 0.33, 1.0, 1.0, 0, 0, 0} },		// U umlaut, U circ

	{"", {0.0}}
};

int cw::normalize(float *v, int n, int twodots)
{
	if( n == 0 ) return 0 ;

	float max = v[0];
	float min = v[0];
	int j;

	/* find max and min values */
	for (j=1; j<n; j++) {
		float vj = v[j];
		if (vj > max)	max = vj;
		else if (vj < min)	min = vj;
	}
	/* all values 0 - no need to normalize or decode */
	if (max == 0.0) return 0;

	/* scale values between  [0,1] -- if Max longer than 2 dots it was "dah" and should be 1.0, otherwise it was "dit" and should be 0.33 */
	float ratio = (max > twodots) ? 1.0 : 0.33 ;
	ratio /= max ;
	for (j=0; j<n; j++) v[j] *= ratio;
	return (1);
}


std::string cw::find_winner (float *inbuf, int twodots)
{
	float diffsf = 999999999999.0;

	if ( normalize (inbuf, WGT_SIZE, twodots) == 0) return " ";

	int winner = -1;
	for ( int n = 0; som_table[n].rpr.length(); n++) {
		 /* Compute the distance between codebook and input entry */
		float difference = 0.0;
	   	for (int i = 0; i < WGT_SIZE; i++) {
			float diff = (inbuf[i] - som_table[n].wgt[i]);
					difference += diff * diff;
					if (difference > diffsf) break;
	  		}

	 /* If distance is smaller than previous distances */
			if (difference < diffsf) {
	  			winner = n;
	  			diffsf = difference;
			}
	}

	std::string sc;
	if (winner < 0) return sc;	// SimpleDigi: nothing compared (NaN)
	if (!som_table[winner].rpr.empty()) {
		sc = morse.rx_lookup(som_table[winner].rpr);
		if (sc.empty()) 
			sc = (cfg.CW_noise == '*' ? "*" :
				  cfg.CW_noise == '_' ? "_" :
				  cfg.CW_noise == ' ' ? " " : "");
	} else
		sc = (cfg.CW_noise == '*' ? "*" :
			  cfg.CW_noise == '_' ? "_" :
			  cfg.CW_noise == ' ' ? " " : "");
	return sc;
}

void cw::tx_init()
{
	phaseacc = 0;
	lastsym = 0;
	// the pretone is the host's (host/txout.h)

	symbols = 0;
	acc_symbols = 0;
	ovhd_symbols = 0;

	maxval = 0.0;
}

void cw::rx_init()
{
	cw_receive_state = RS_IDLE;
	smpl_ctr = 0;
	cw_rr_current = 0;
	cw_ptr = 0;
	agc_peak = 0.0;

	update_Status();
	usedefaultWPM = false;
	scope_clear = true;
}

void cw::init()
{
	ModemBase::init();   // reverse: the operator's, swapped on a lower sideband (fldigi: the waterfall's)

	trackingfilter->reset();
	two_dots = (long int)trackingfilter->run(2 * cw_send_dot_length);
	put_cwRcvWPM(cw_send_speed);

	memset(outbuf, 0, OUTBUFSIZE*sizeof(*outbuf));

	morse.init();

	if (!cwviewer) cwviewer = new view_cw(cfg, base, ctx.events, &morse);
	else cwviewer->restart();

	rx_init();

	stopflag = false;
	maxval = 0;

	reset_rx_filter();

}

cw::~cw() {
	delete cwviewer;
	if (bitfilter) delete bitfilter;
	if (trackingfilter) delete trackingfilter;
}

// The Morse table reads the settings when it is built: build it again when
// they change (fldigi: when CW_table_changed or the prosigns changed).
void cw::settings_changed()
{
	ModemBase::settings_changed();
	morse.init();
}

cw::cw(trx_mode mode, const simpledigi::ModemContext &context)
	: ModemBase(mode, context), morse(&cfg)
{
	settings_changed();
	cap |= CAP_BW;

	freqlock = false;
	usedefaultWPM = false;   // only fldigi's speed keys set it

	risetime = cfg.CWrisetime;
	QSKshape = cfg.QSKshape;

	cw_ptr = 0;
	clrcount = CLRCOUNT;

	samplerate = CW_SAMPLERATE;
	fragmentsize = CWMaxSymLen;

	wpm = cw_speed  = cfg.CWspeed;
	bandwidth = cfg.CWbandwidth;

	cw_send_speed = cw_speed;
	cw_receive_speed = cw_speed;
	two_dots = 2 * KWPM / cw_speed;
	cw_noise_spike_threshold = two_dots / 4;
	cw_send_dot_length = KWPM / cw_send_speed;
	cw_send_dash_length = 3 * cw_send_dot_length;
	symbollen = (int)round(samplerate * 1.2 / cfg.CWspeed);  // transmit char rate
	fsymlen = (int)round(samplerate * 1.2 / cfg.CWfarnsworth); // transmit word rate

	rx_rep_buf.clear();

// block of variables that get updated each time speed changes
	pipesize = (22 * samplerate * 12) / (cfg.CWspeed * 160);
	if (pipesize < 0) pipesize = 512;
	if (pipesize > MAX_PIPE_SIZE) pipesize = MAX_PIPE_SIZE;

	cwTrack = true;
	phaseacc = 0.0;
	FFTphase = 0.0;
	FFTvalue = 0.0;
	pipeptr = 0;
	clrcount = 0;

	cw_upper = 0.6;   // CWupper's and CWlower's defaults; overwritten before they are read
	cw_lower = 0.4;
	for (int i = 0; i < MAX_PIPE_SIZE; clearpipe[i++] = 0.0);

	agc_peak = 0.0;
	in_replay = 0;

	bandwidth = cfg.CWbandwidth;

	switch (cfg.CW_fillen) {
		case 0: FIR_FILTER_LEN = 128; break;
		case 1: FIR_FILTER_LEN = 256; break;
		case 2: default: FIR_FILTER_LEN = 512; break;
		case 3: FIR_FILTER_LEN = 1024; break;
	}
	filnbr = cfg.CW_fillen;

	wide_bw = bandwidth;
	rxf.init(wide_bw, FIR_FILTER_LEN);


	int bfv = (symbollen / FIR_DECIMATE ) / 3;
	if (bfv < 1) bfv = 1;

	bitfilter = new Cmovavg(bfv);

	trackingfilter = new Cmovavg(TRACKING_FILTER_SIZE);

	create_edges();

	sync_parameters();

	set_bandwidth(bandwidth);   // fldigi: the waterfall's filter marker and two settings-tab counters

	update_Status();

	synchscope = 50;
	noise_floor = 1.0;
	sig_avg = 0.5;

}

void cw::reset_rx_filter()
{
	// The carrier is not here: the front end mixes it to 0 Hz as it goes, so
	// a new one (the operator's, or the decoder following the station) needs
	// no new filter.
	if (first_time ||
		filnbr != cfg.CW_fillen ||
		wide_bw != cfg.CWbandwidth) {

		cw_speed = cfg.CWspeed;

		// The host set the carrier (set_freq()); fldigi set it here from the
		// waterfall's, or at first from the sweet spot or the saved carrier.
		cw_freq = frequency;

		bandwidth = cfg.CWbandwidth;

		filnbr = cfg.CW_fillen;
		switch (cfg.CW_fillen) {
			case 0: FIR_FILTER_LEN = 128; break;
			case 1: FIR_FILTER_LEN = 256; break;
			case 2: default: FIR_FILTER_LEN = 512; break;
			case 3: FIR_FILTER_LEN = 1024; break;
		}

		wide_bw = bandwidth;
		rxf.init(wide_bw, FIR_FILTER_LEN);
		base_freq = reported_freq = frequency;
		rx_hunt();

		FFTphase = 0;

		pipesize = (22 * samplerate * 12) / (cfg.CWspeed * 160);
		if (pipesize < 0) pipesize = 512;
		if (pipesize > MAX_PIPE_SIZE) pipesize = MAX_PIPE_SIZE;

		two_dots = 2 * KWPM / cw_speed;
		cw_noise_spike_threshold = two_dots / 4;
		cw_send_dot_length = KWPM / cw_send_speed;
		cw_send_dash_length = 3 * cw_send_dot_length;

		symbollen = (int)round(samplerate * 1.2 / cfg.CWspeed);
		fsymlen = (int)round(samplerate * 1.2 / cfg.CWfarnsworth);

		set_rx_bitfilter();

		phaseacc = 0.0;
		FFTphase = 0.0;
		FFTvalue = 0.0;
		pipeptr = 0;
		clrcount = 0;
		smpl_ctr = 0;

		rx_rep_buf.clear();

		siglevel = 0;

	}
	first_time = false;
}

// sync_parameters()
// Synchronize the dot, dash, end of element, end of character, and end
// of word timings and ranges to new values of Morse speed, or receive tolerance.

void cw::sync_transmit_parameters()
{
//	wpm = usedefaultWPM ? (the default speed) : cfg.CWspeed;
	fwpm = cfg.CWfarnsworth;

	cw_send_dot_length = KWPM / cfg.CWspeed;
	cw_send_dash_length = 3 * cw_send_dot_length;

	nusymbollen = (int)round(samplerate * 1.2 / cfg.CWspeed);
	nufsymlen = (int)round(samplerate * 1.2 / fwpm);

	if (symbollen != nusymbollen ||
		nufsymlen != fsymlen ||
		risetime  != cfg.CWrisetime ||
		QSKshape  != cfg.QSKshape) {
		risetime = cfg.CWrisetime;
		QSKshape = cfg.QSKshape;
		symbollen = nusymbollen;
		fsymlen = nufsymlen;
		create_edges();
	}
}

void cw::sync_parameters()
{
	sync_transmit_parameters();

// check if user changed the tracking or the cw default speed
	if ((cwTrack != cfg.CWtrack) ||
		(cw_send_speed != cfg.CWspeed)) {
		trackingfilter->reset();
		two_dots = 2 * cw_send_dot_length;
		put_cwRcvWPM(cw_send_speed);
	}
	cwTrack = cfg.CWtrack;
	cw_send_speed = cfg.CWspeed;

// Receive parameters. (fldigi also worked out a speed range here from
// CWrange, CWlowerlimit and CWupperlimit, for its speed slider; nothing read
// it, and S4h took them out. Speed tracking keeps to 5 to 200 WPM by itself.)
	if (cwTrack)
		cw_receive_speed = KWPM / (two_dots / 2);
	else {
		cw_receive_speed = (int)cw_send_speed;
		two_dots = 2 * cw_send_dot_length;
	}

	if (cw_receive_speed > 0)
		cw_receive_dot_length = KWPM / cw_receive_speed;
	else
		cw_receive_dot_length = KWPM / 5;

	cw_receive_dash_length = 3 * cw_receive_dot_length;

	cw_noise_spike_threshold = cw_receive_dot_length / 2;

}


//=======================================================================
// cw_update_tracking()
//=======================================================================

inline void cw::update_tracking(int dur_1, int dur_2)
{
	const int min_dot = KWPM / 200;
	const int max_dash = 3 * KWPM / 5;
	if ((dur_1 > dur_2) && (dur_1 > 4 * dur_2)) return;
	if ((dur_2 > dur_1) && (dur_2 > 4 * dur_1)) return;
	if (dur_1 < min_dot || dur_2 < min_dot) return;
	if (dur_1 > max_dash || dur_2 > max_dash) return;

	// Locked, from the difference: a dash less a dot is two dots, whatever
	// the narrow filter added to both (their mean would read the station
	// slower, and a longer filter for it slower still).
	if (rxstate == RX_LOCKED)
		two_dots = trackingfilter->run(dur_2 - dur_1);
	else
		two_dots = trackingfilter->run((dur_1 + dur_2) / 2);

	sync_parameters();

	if (rxstate == RX_LOCKED) pairs++;   // the narrow filter follows the speed (rx_control)
}

void cw::update_Status()
{
	char msg[40];
	snprintf(msg, sizeof msg, "CW %s Rx %d", usedefaultWPM ? "*" : " ", cw_receive_speed);
	put_MODEstatus(msg);
}

//=======================================================================
//update_syncscope()
//Routine called to update the display on the sync scope display.
//For CW this is an o scope pattern that shows the cw data streacwTrackm.
//=======================================================================
//

void cw::update_syncscope()
{
	if (pipesize < 0 || pipesize > MAX_PIPE_SIZE)
		return;

	for (int i = 0; i < pipesize; i++)
		scopedata[i] = 0.96*pipe[i]+0.02;

	// fldigi also drew the detector's threshold (siglevel) on its scope

	set_scope(scopedata, pipesize, true);
	scopedata.next(); // change buffers

	clrcount = CLRCOUNT;
	put_cwRcvWPM(cw_receive_speed);
	update_Status();
}

void cw::clear_syncscope()
{
	set_scope(clearpipe, pipesize, false);
	clrcount = CLRCOUNT;
}

cmplx cw::mixer(cmplx in)
{
	cmplx z (cos(phaseacc), sin(phaseacc));
	z = z * in;

	phaseacc += TWOPI * frequency / samplerate;
	if (phaseacc > TWOPI) phaseacc -= TWOPI;

	return z;
}

/*
bool header = false;
bool keydown = false;
int  data_num = 0;
*/

void cw::decode_stream(double value)
{
	std::string sc;
	std::string somc;
	int attack = 0;
	int decay = 0;

	sc.clear();

	switch (cfg.cwrx_attack) {
		case 0: attack = 400; break;//100; break;
		case 1: default: attack = 200; break;//50; break;
		case 2: attack = 100;//25;
	}
	switch (cfg.cwrx_decay) {
		case 0: decay = 2000; break;//1000; break;
		case 1: default : decay = 1000; break;//500; break;
		case 2: decay = 500;//250;
	}

	sig_avg = decayavg(sig_avg, 0.5 * value, (value > sig_avg ? attack : decay ));

	if (value < sig_avg) {
		if (value < noise_floor)
			noise_floor = decayavg(noise_floor, value, attack);
		else 
			noise_floor = decayavg(noise_floor, value, decay);
	}
	if (value > sig_avg)  {
		if (value > agc_peak)
			agc_peak = decayavg(agc_peak, value, attack);
		else
			agc_peak = decayavg(agc_peak, value, decay); 
	}

	float norm_noise;
	float norm_sig;
	float norm_value;

	if (agc_peak) {
		norm_value = value / agc_peak;
		norm_noise = noise_floor / agc_peak;
		norm_sig = sig_avg / agc_peak;
	} 	else {
		norm_value = noise_floor;
		norm_noise = noise_floor;
		norm_sig = noise_floor;
	}
	siglevel = norm_sig;
	cw_upper = 1.05 * norm_sig;
	cw_lower = 0.95 * norm_sig;

	metric = 0.8 * metric;
	// (fldigi: noise_floor > 1e-4, an absolute level that a quiet sound card
	// or the narrow filter's lower noise could fall under: the metric stopped)
	if ((noise_floor > 1e-12) && (noise_floor < sig_avg))
		metric += 0.2 * clamp(2.5 * (20*log10(norm_sig / norm_noise)) , 0, 100);

	pipe[pipeptr] = norm_value;
	if (++pipeptr == pipesize) pipeptr = 0;

	if (!rx().squelch || metric > rx().squelch_level ) {
// Power detection using hysterisis detector
// upward trend means tone starting
		if ((norm_value > cw_upper) && (cw_receive_state != RS_IN_TONE)) {
			handle_event(CW_KEYDOWN_EVENT, sc);
//			keydown = true;
		}
// downward trend means tone stopping
		else if ((norm_value < cw_lower) && (cw_receive_state == RS_IN_TONE)) {
			handle_event(CW_KEYUP_EVENT, sc);
//			keydown = false;
		}
	}

/*
FILE *data;
if (!header) {
	data = fopen("data.txt", "w");
	fprintf(data,"N, Noise, Norm, Signal, Key\n");
	header = true;
	data_num = 0;
	fclose(data);
}
if (data_num >= 1024) {
	data = fopen("data.txt", "a");
	fprintf(data, "%d,%f,%f,%f,%d\n", data_num - 1024, norm_noise, norm_sig, norm_value, keydown);
	fclose(data);
}
++data_num;
*/

//	if (handle_event(CW_QUERY_EVENT, sc) == SC_VALID) {
	handle_event(CW_QUERY_EVENT, sc);
	if (!sc.empty()) {
		update_syncscope();
		synchscope = 100;
		if (cfg.CWuseSOMdecoding) {
			somc = find_winner(cw_buffer, two_dots);
			if (!somc.empty())
				for (size_t n = 0; n < somc.length(); n++)
					put_rx_char(
						somc[n],
						somc[0] == '<' ? simpledigi::EventSink::STYLE_CTRL : simpledigi::EventSink::STYLE_RECV);
			cw_ptr = 0;
			memset(cw_buffer, 0, sizeof(cw_buffer));
		} else {
			for (size_t n = 0; n < sc.length(); n++)
				put_rx_char(
					sc[n],
					sc[0] == '<' ? simpledigi::EventSink::STYLE_CTRL : simpledigi::EventSink::STYLE_RECV);
		}
	} else {
		if (--synchscope == 0) {
			synchscope = 25;
			update_syncscope();
		}
	}

}

void cw::rx_FFTprocess(const double *buf, int len)
{
	if (len <= 0) return;

	cmplx wide, narrow;
	for (int i = 0; i < len; i++) {
		smpl_ctr++;
		if (!rxf.run(buf[i], frequency, wide, narrow)) continue;
		const double v = rxstate == RX_LOCKED ? abs(narrow) : abs(wide);
		decode_stream(bitfilter->run(v));
		rx_control();
	}
}

// ---- finding the station and staying on it (cw_rx.h) ----------------------

// Hunting, a keyed tone this far over the window's quiet frames is a station
// (two searches running must agree on it); locked, the station is still
// there while it stands this far over them.
static const double CW_FIND_DB = 15.0;
static const double CW_FIND_S = 1.5;       // seconds of spectra the first find needs
static const double CW_KEEP_DB = 10.0;
static const double CW_REACH_HZ = 100.0;   // how far from the carrier the decoder looks
static const int    CW_ABSENT = 8;         // searches (0.5 s apart) without it: hunt again

bool cw::narrow_ok() const
{
	return cfg.CWnarrow;
}

// The narrow filter's length at 800 Hz: three quarters of a dot at the
// station's speed. Until the speed tracking has taken a few dot-dash pairs
// from the station, at 30 WPM or faster, so a fast station is not smeared
// out of reach.
//
// Not a whole dot, which measured 0.5 to 0.9 dB better in white noise: an
// average as long as a dot bridges the one-dot spaces inside a character, so
// a few wrong pairs (a fade, another station) read the station slower, the
// filter grows longer and reads it slower still. On an off-air contest
// recording a 30 WPM station ran down to 11 WPM in 40 s and printed nothing
// but M's from there (2026-12-09, tests/sweep/cw-narrow.md).
static const double CW_NARROW_DOTS = 0.75;

int cw::narrow_len_now() const
{
	double wpm = cw_receive_speed > 0 ? cw_receive_speed : cfg.CWspeed;
	if (pairs < 6 && wpm < 30) wpm = 30;
	const double dot = (double)CwRx::OUT_RATE * 1.2 / wpm;
	int n = (int)lround(CW_NARROW_DOTS * dot);
	return n < 1 ? 1 : n;
}

void cw::set_rx_bitfilter()
{
	int bfv;
	if (rxstate == RX_LOCKED) {
		double wpm = cw_receive_speed > 0 ? cw_receive_speed : cfg.CWspeed;
		if (pairs < 6 && wpm < 30) wpm = 30;
		bfv = (int)lround(CwRx::OUT_RATE * 1.2 / wpm / 3);   // a third of a dot
	} else
		bfv = (symbollen / FIR_DECIMATE) / 3;   // fldigi's: a third of a dot at the transmit speed
	if (bfv < 1) bfv = 1;
	bitfilter->setLength(bfv);
}

void cw::rx_hunt()
{
	rxstate = RX_HUNT;
	// back where the operator tuned: the station nearest there is the one
	// wanted (from where the decoder last was, a stronger neighbour could be
	// nearer, 2026-12-09)
	if (fabs(frequency - base_freq) > 2) rx_move(base_freq, true);
	cand_agree = 0;
	absent = 0;
	set_rx_bitfilter();
	set_bandwidth(wide_bw);
}

void cw::rx_lock()
{
	rxstate = RX_LOCKED;
	absent = 0;
	pairs = 0;
	rxf.set_narrow(narrow_len_now());
	set_rx_bitfilter();
	set_bandwidth(std::max(10.0, round((double)CwRx::OUT_RATE / rxf.narrow_len())));
}

// The decoder moves its own carrier: within reach of where the operator
// tuned. The host hears of it when it has moved a hertz.
void cw::rx_move(double hz, bool far)
{
	const double lo = base_freq - CW_REACH_HZ - 10, hi = base_freq + CW_REACH_HZ + 10;
	if (hz < lo) hz = lo;
	if (hz > hi) hz = hi;
	frequency = hz;
	if (!freqlocked()) tx_frequency = frequency;
	if (fabs(frequency - reported_freq) >= 1.0) {
		ModemBase::set_freq(frequency);
		reported_freq = frequency;
	}
	if (far) rxf.clear_history();
}

void cw::rx_control()
{
	if (!narrow_ok()) {   // (turned off while locked: back to the width setting)
		if (rxstate == RX_LOCKED) rx_hunt();
		return;
	}

	// Locked, the narrow filter follows the speed: in a word space, where
	// a new length (and the detector's smoothing starting again) cannot
	// break a character. Between the elements of one it did (2026-12-09:
	// "QUICA" for "QUICK" on a clean signal).
	if (rxstate == RX_LOCKED && cw_receive_state == RS_IDLE && space_sent) {
		const int len = narrow_len_now();
		if (abs(len - rxf.narrow_len()) * 10 > rxf.narrow_len()) {
			rxf.set_narrow(len);
			set_rx_bitfilter();
			set_bandwidth(std::max(10.0, round((double)CwRx::OUT_RATE / len)));
		}
	}

	if (++search_tick < CwRx::OUT_RATE / 2) return;   // the search, every 0.5 s
	search_tick = 0;

	double off = 0, db = 0;
	if (rxstate == RX_HUNT) {
		if (!rxf.search(CW_REACH_HZ, CW_FIND_DB, CW_FIND_S, off, db)) { cand_agree = 0; return; }
		if (cand_agree && fabs(off - cand_prev) < 5) {
			if (rx().afc) {
				if (fabs(off) > 0.5) rx_move(frequency + off, fabs(off) > 3);
				rx_lock();
			} else if (fabs(off) <= 4)
				rx_lock();   // no following: narrow only on a station tuned well
			cand_agree = 0;
			return;
		}
		cand_prev = off;
		cand_agree = 1;
		return;
	}
	if (!rxf.ready(1.0)) return;
	if (rxf.search(8, CW_KEEP_DB, 1.0, off, db)) {
		absent = 0;
		if (rx().afc) {   // following: a part of the way each time (the spectra lag 2 s behind)
			double step = 0.3 * off;
			if (step > 2) step = 2;
			if (step < -2) step = -2;
			rx_move(frequency + step, false);
		}
	}
	else if (++absent >= CW_ABSENT)
		rx_hunt();
}

// The operator tuned (or the host moved the carrier, as for a
// transmission): hunt again from there.
void cw::set_freq(double hz)
{
	const bool moved = fabs(hz - frequency) > 0.5;
	ModemBase::set_freq(hz);
	base_freq = reported_freq = frequency;
	if (moved) {
		rxf.clear_history();
		rx_hunt();
	}
}

void cw::snap_to_signal()
{
	rxf.clear_history();
	rx_hunt();
}

int cw::rx_process(const double *buf, int len)
{
	if (first_time) return 0; // wait for initialization to complete

	if (cwviewer) cwviewer->rx_process(buf, len);

	if (cwprocessing)
		return 0;

	cwprocessing = true;

	reset_rx_filter();

	rx_FFTprocess(buf, len);

	if (!clrcount--) clear_syncscope();

	display_metric(metric);

	cwprocessing = false;

	return 0;
}

// ----------------------------------------------------------------------

// Compare two timestamps, and return the difference between them in usecs.

inline int cw::usec_diff(unsigned int earlier, unsigned int later)
{
	return (earlier >= later) ? 0 : (later - earlier);
}


//=======================================================================
// handle_event()
//	high level cw decoder... gets called with keyup, keydown, reset and
//	query commands.
//   Keyup/down influences decoding logic.
//	Reset starts everything out fresh.
//	The query command returns SC_VALID and the character that has
//	been decoded (may be '*',' ' or [a-z,0-9] or a few others)
//	returns decoded chaacer string, or an empty string if decode
//	is not valid.
//=======================================================================

void cw::handle_event(int cw_event, std::string &sc)
{
	int element_usec;		// Time difference in usecs (space_sent, last_element: members)		// Time difference in usecs

	sc.clear();

	switch (cw_event) {
// ---------
		case CW_RESET_EVENT:
			sync_parameters();
			cw_receive_state = RS_IDLE;
			cw_rr_current = 0;			// reset decoding pointer
			cw_ptr = 0;
			memset(cw_buffer, 0, sizeof(cw_buffer));
			smpl_ctr = 0;					// reset audio sample counter
			rx_rep_buf.clear();
			return;

// ---------
		case CW_KEYDOWN_EVENT:
// A receive tone start can only happen while we
// are idle, or in the middle of a character.
			if (cw_receive_state == RS_IN_TONE)
				return;
// first tone in idle state reset audio sample counter
			if (cw_receive_state == RS_IDLE) {
				smpl_ctr = 0;
				rx_rep_buf.clear();
				cw_rr_current = 0;
				cw_ptr = 0;
			}
// save the timestamp
			cw_rr_start_timestamp = smpl_ctr;
// Set state to indicate we are inside a tone.
			old_cw_receive_state = cw_receive_state;
			cw_receive_state = RS_IN_TONE;
			return;

// ---------
		case CW_KEYUP_EVENT:
// The receive state is expected to be inside a tone.
			if (cw_receive_state != RS_IN_TONE)
				return;
// Save the current timestamp
			cw_rr_end_timestamp = smpl_ctr;
			element_usec = usec_diff(cw_rr_start_timestamp, cw_rr_end_timestamp);

// make sure our timing values are up to date
			sync_parameters();
// If the tone length is shorter than any noise cancelling
// threshold that has been set, then ignore this tone.
			if (element_usec
				&& (cw_noise_spike_threshold > 0)
				&& (element_usec < cw_noise_spike_threshold)) {
				cw_receive_state = RS_IDLE;
//if (CW_DEBUG) printf("NOISE(%d): %f / %f\n", cw_receive_state, 1.0*element_usec, 1.0*cw_noise_spike_threshold);
				return;
			}
// Set up to track speed on dot-dash or dash-dot pairs for this test to work, we need a dot dash pair or a
// dash dot pair to validate timing from and force the speed tracking in the right direction. This method
// is fundamentally different than the method in the unix cw project. Great ideas come from staring at the
// screen long enough!. Its kind of simple really ... when you have no idea how fast or slow the cw is...
// the only way to get a threshold is by having both code elements and setting the threshold between them
// knowing that one is supposed to be 3 times longer than the other. with straight key code... this gets
// quite variable, but with most faster cw sent with electronic keyers, this is one relationship that is
// quite reliable. Lawrence Glaister (ve7it@shaw.ca)
			if (last_element > 0) {
// check for dot dash sequence (current should be 3 x last)
				if ((element_usec > 2 * last_element) &&
					(element_usec < 4 * last_element)) {
					update_tracking(last_element, element_usec);
				}
// check for dash dot sequence (last should be 3 x current)
				if ((last_element > 2 * element_usec) &&
					(last_element < 4 * element_usec)) {
					update_tracking(element_usec, last_element);
				}
			}
			last_element = element_usec;
// ok... do we have a dit or a dah?
// a dot is anything shorter than 2 dot times
			if (element_usec <= two_dots) {
				rx_rep_buf += CW_DOT_REPRESENTATION;
//if (CW_DEBUG) printf("dot length: %d\n", last_element);
				cw_buffer[cw_ptr++] = (float)last_element;
			} else {
// a dash is anything longer than 2 dot times
//if (CW_DEBUG) printf("dash length: %d\n", last_element);
				rx_rep_buf += CW_DASH_REPRESENTATION;
				cw_buffer[cw_ptr++] = (float)last_element;
			}
// We just added a representation to the receive buffer.
// If it's full, then reset everything as it probably noise
			if (rx_rep_buf.length() > MAX_MORSE_ELEMENTS) {
				cw_receive_state = RS_IDLE;
				cw_rr_current = 0;	// reset decoding pointer
				cw_ptr = 0;
				smpl_ctr = 0;		// reset audio sample counter
				return;
			} else {
// zero terminate representation
//			rx_rep_buf.clear();
				cw_buffer[cw_ptr] = 0.0;
			}

// All is well.  Move to the more normal after-tone state.
			cw_receive_state = RS_AFTER_TONE;
			return;

// ---------
		case CW_QUERY_EVENT:
// this should be called quite often (faster than inter-character gap) It looks after timing
// key up intervals and determining when a character, a word space, or an error char '*' should be returned.
// SC_VALID is returned when there is a printable character. Nothing to do if we are in a tone
			if (cw_receive_state == RS_IN_TONE)
				return;
// compute length of silence so far
			sync_parameters();
			element_usec = usec_diff(cw_rr_end_timestamp, smpl_ctr);
// SHORT time since keyup... nothing to do yet
			if (element_usec < (2 * cw_receive_dot_length))
				return;
// MEDIUM time since keyup... check for character space
// one shot through this code via receive state logic
// FARNSWOTH MOD HERE -->
			if (element_usec >= (2 * cw_receive_dot_length) &&
				element_usec <= (4 * cw_receive_dot_length) &&
				cw_receive_state == RS_AFTER_TONE) {
// Look up the representation
//if (CW_DEBUG) printf("Decode buffer: %s [", rx_rep_buf.c_str());
				sc = morse.rx_lookup(rx_rep_buf);
				if (sc.empty()) {
// invalid decode... let user see error
					sc = (cfg.CW_noise == '*' ? "*" :
					cfg.CW_noise == '_' ? "_" :
					cfg.CW_noise == ' ' ? " " : "");
				}
				rx_rep_buf.clear();
				cw_receive_state = RS_IDLE;
				cw_rr_current = 0;	// reset decoding pointer
				space_sent = false;
				cw_ptr = 0;
//if (CW_DEBUG) printf("%s]\n", sc.c_str());
				return;;
			}
// LONG time since keyup... check for a word space
// FARNSWOTH MOD HERE -->
			if ((element_usec > (4 * cw_receive_dot_length)) && !space_sent) {
				sc = " ";
				space_sent = true;
//if (CW_DEBUG) printf("<SP>\n");
				return;;
			}
			return;

	}

	return;
}

//===========================================================================
// cw transmit routines
// Define the amplitude envelop for key down events (32 samples long)
// this is 1/2 cycle of a raised cosine
//===========================================================================

void cw::create_edges()
{
	for (int i = 0; i < CWKNUM; i++) keyshape[i] = 1.0;

	switch (QSKshape) {
		case 1: // blackman
			knum = (int)(risetime * CW_SAMPLERATE / 1000);
			if (knum >= symbollen) knum = symbollen;
			for (int i = 0; i < knum; i++)
				keyshape[i] = (0.42 - 0.50 * cos(M_PI * i/ knum) + 0.08 * cos(2 * M_PI * i / knum));
			break;
		case 0: // hanning
		default:
			knum = (int)(risetime * CW_SAMPLERATE / 1000);
			if (knum >= symbollen) knum = symbollen;
			for (int i = 0; i < knum; i++)
				keyshape[i] = 0.5 * (1.0 - cos (M_PI * i / knum));
	}

	// (fldigi built the QSK signal's edges here too: no QSK channel)
}

inline double cw::nco(double freq)
{
	phaseacc += 2.0 * M_PI * freq / samplerate;
	if (phaseacc > TWOPI) phaseacc -= TWOPI;
	return sin(phaseacc);
}

//=====================================================================
// send_symbol()
// Sends a part of a morse character (one dot duration) of either
// sound at the correct freq or silence. Rise and fall time is controlled
// with a raised cosine shape.
//
// fldigi also wrote a QSK switching signal on the right audio channel;
// a host here sends one channel, so state (where in the character the
// symbol is) no longer changes anything.
//=======================================================================

enum {START, FIRST, MID, LAST, SPACE};

void cw::send_symbol(int bit, int len, int state)
{
	double xmt_freq = get_txfreq_woffset();

	sync_transmit_parameters();
	acc_symbols += len;

	memset(outbuf, 0, OUTBUFSIZE*sizeof(*outbuf));

	if (bit == 1) { // keydown
		for (int n = 0; n < len; n++) {
			outbuf[n] = nco(xmt_freq);
			if (n < knum) outbuf[n] *= keyshape[n];
			if (len - n < knum) outbuf[n] *= keyshape[len - n];
		}
	}

	ModulateXmtr(outbuf, len);

}

//=====================================================================
// send_ch()
// sends a morse character and the space afterwards
//=======================================================================
void cw::send_ch(int ch)
{
	std::string code;

	float kfactor = CW_SAMPLERATE / 1000.0;
	float tc = 1200.0 / cfg.CWspeed;
	float ta = 0.0;
	float tch = 3 * tc, twd = 4 * tc;
	double stdwpm = cfg.CWspeed;   // fldigi: an int, so 15.5 WPM with Farnsworth at 15 was not slowed

	if (cfg.CWusefarnsworth && (stdwpm > cfg.CWfarnsworth)) {
		ta = 60000.0 / cfg.CWfarnsworth - 37200.0 / cfg.CWspeed;
		tch = 3 * ta / 19;
		twd = 4 * ta / 19;
		stdwpm = cfg.CWfarnsworth;
	}
	if (cfg.CWusewordsworth && (stdwpm > cfg.CWwordsworth)) {
		twd += (50.0 * 1200.0 / cfg.CWwordsworth - 50.0 * 1200.0 / stdwpm);
	}

	tc *= kfactor;
	tch *= kfactor;
	twd *= kfactor;

	sync_parameters();

	if (cfg.CWpre < cfg.QSKrisetime)
		kpre = cfg.QSKrisetime * kfactor;
	else
		kpre = cfg.CWpre * kfactor;

	if ((ch == ' ') || (ch == '\n')) {
		while (twd > 0) {
			send_symbol(0, (twd < 4096 ? twd : 4096), SPACE);
			twd -= 4096;
		}
		put_echo_char(cfg.rx_lowercase ? tolower(ch) : ch);
		return;
	}

	code = morse.tx_lookup(ch);

	if (!code.length()) {
		return;
	}

	float w = (cfg.CWdash2dot + 1) / (cfg.CWdash2dot -1);
	float weight = cfg.CWweight;

	int elements = code.length();

	// The pause before a character comes out of the letter gap before it, so
	// the gap stays tch whatever CWpre is. (fldigi took CWpost into account
	// here too: with the two together at 3 dots or more, the letter gaps
	// doubled. CWpost is the silence at the end of the transmission now,
	// send_tail(); for the defaults, a few ms each, nothing changes.)
	const float kmid = kpre < tch ? kpre : tch;
	if (kpre)
		send_symbol(
			0,
			(first_char ? kpre : kmid),
			(first_char ? START : FIRST));

	for (int n = 0; n < elements; n++) {
		send_symbol(1, 
					(code[n] == '-' ? (w + 1) : (w - 1)) * (1 + weight) * symbollen,
					MID);
		send_symbol(0,
					((n < elements - 1) ? tc : tch - kmid) * (1 - weight),
					(n < elements - 1 ? MID : LAST) );
	}

	if (ch != -1) {
		std::string prtstr = morse.tx_print();
		for (size_t n = 0; n < prtstr.length(); n++)
			put_echo_char(
				prtstr[n],
				prtstr[0] == '<' ? simpledigi::EventSink::STYLE_CTRL : simpledigi::EventSink::STYLE_XMIT);
	}
}

// CWpost: silence at the end of the transmission, before the host's closing
// IDs and the unkey, so a transmitter or amplifier that is slow to switch
// back does not cut off the last dot or dash. At least the key's rise time,
// as fldigi's QSK timing had it. (fldigi used it only around a QSK keying
// signal, which this program does not send, so it sent nothing.)
void cw::send_tail()
{
	const double ms = cfg.CWpost < cfg.QSKrisetime ? cfg.QSKrisetime : cfg.CWpost;
	const int n = (int)(ms * CW_SAMPLERATE / 1000.0);
	if (n > 0) send_symbol(0, n, LAST);
}

//=====================================================================
// cw_txprocess()
// Read characters from screen and send them out the sound card.
// This is called repeatedly from a thread during tx.
//=======================================================================
int cw::tx_process()
{
	int c = get_tx_char();
	if (c == simpledigi::TxText::NODATA) {
		if (stopflag) {
			stopflag = false;
			send_tail();
			put_echo_char('\n');
			first_char = true;
			return -1;
		}
		return 0;   // fldigi slept 50 ms here; a host waits for itself
	}

	// fldigi could send the text through a keyer or key a line instead
	// (cw_settings.h): no host here has one.

	if (c == simpledigi::TxText::ETX || stopflag) {
		stopflag = false;
		send_tail();
		put_echo_char('\n');
		first_char = true;
		return -1;
	}

	acc_symbols = 0;

	send_ch(c);

	first_char = false;

	char_samples = acc_symbols;

	return 0;
}
