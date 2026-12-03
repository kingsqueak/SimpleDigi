// ----------------------------------------------------------------------------
// olivia.cxx  --  OLIVIA modem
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

#include <config.h>

#include "olivia.h"
#include "misc.h"

// fldigi held a mutex (olivia_mutex, one for every Olivia in the program)
// around the DSP, because its UI thread called restart() while the receive
// thread ran. A host calls a modem from one thread only (docs/INTERFACE.md),
// so it is gone; the "critical section" comments mark where it was.

double olivia::nco(double freq)
{
    preamblephase += 2.0 * M_PI * freq / samplerate;

	if (preamblephase > M_PI)
		preamblephase -= 2.0 * M_PI;

	return cos(preamblephase);
}

void olivia::tx_init()
{
	phaseacc = 0;
	prevsymbol = cmplx (1.0, 0.0);
	preamble = 32;
	shreg = 0;

	preamblesent = 0;
	postamblesent = 0;
	txbasefreq = get_txfreq_woffset();

	rx_flush();

{ // fldigi: critical section
	double fc_offset = Tx->Bandwidth*(1.0 - 0.5/Tx->Tones)/2.0;
	if (reverse) { 
		Tx->FirstCarrierMultiplier = (txbasefreq + fc_offset)/500.0; 
		Tx->Reverse = 1; 
	} else {
		Tx->FirstCarrierMultiplier = (txbasefreq - fc_offset)/500.0;
		Tx->Reverse = 0; 
	}
	Tx->Preset();
	Tx->Start();
} // fldigi: end critical section

	// fldigi: videoText(). The video ID is the host's (host/txout.h).

	escape = 0;
}

void olivia::rx_flush()
{
	unsigned char c;
	Rx->Flush();
	while (Rx->GetChar(c) > 0)
		put_rx_char(c);
}

void olivia::send_tones()
{
	if (!cfg.olivia_start_tones) return;

	double freqa, freqb;
	tone_bw = bandwidth;
	tone_midfreq = txbasefreq;

	if (reverse) { 
		freqa = tone_midfreq + (tone_bw / 2.0); 
		freqb = tone_midfreq - (tone_bw / 2.0); 
	} else { 
		freqa = tone_midfreq - (tone_bw / 2.0); 
		freqb = tone_midfreq + (tone_bw / 2.0); 
	}

	preamblephase = 0;
	for (int i = 0; i < SR4; i++)
		tonebuff[2*SR4 + i] = tonebuff[i] = nco(freqa) * ampshape[i];

	preamblephase = 0;
	for (int i = 0; i < SR4; i++)
		tonebuff[3*SR4 + i] = tonebuff[SR4 + i] = nco(freqb) * ampshape[i];

	for (int j = 0; j < TONE_DURATION; j += SCBLOCKSIZE)
		ModulateXmtr(&tonebuff[j], SCBLOCKSIZE);

}

void olivia::rx_init()
{
	Rx->Reset();
	escape = 0;
}

int olivia::unescape(int c)
{
	if (cfg.olivia8bit == 0)
		return c;

	if (escape) {
		escape = 0;
		return c + 128;
	}

	if (c == 127) {
		escape = 1;
		return -1;
	}

	return c;
}

int olivia::tx_process()
{
	// fldigi: modem::tx_process(), which sent a video ID asked for by a
	// macro. The video ID is the host's.

	int c = 0, len = 0;

	if (tones	!= wanted_tones() ||
		bw 		!= wanted_bw() ||
		smargin != cfg.oliviasmargin ||
		sinteg	!= wanted_sinteg() )
			restart();

{ // fldigi: critical section
	if (preamblesent != 1) { 
		send_tones(); 
		preamblesent = 1;
		// Olivia Transmitter class requires at least character
		Tx->PutChar(0);
	}

// The encoder works with BitsPerSymbol length blocks. If the
// modem already has that many characters buffered, don't try
// to read any more. If stopflag is set, we will always read 
// whatever there is.
	if (stopflag || (Tx->GetReadReady() < Tx->BitsPerSymbol)) {
		if (!stopflag && (c = get_tx_char()) == simpledigi::TxText::ETX)
			stopflag = true;
		if (stopflag)
			Tx->Stop();
		else {
			if (c == simpledigi::TxText::NODATA)
		                c = 0;
			if (c > 127) {
				if (cfg.olivia8bit && c <= 255) {
					Tx->PutChar(127);
					Tx->PutChar(c & 127);
				}
				else {
					c = '.';
					Tx->PutChar(c);
				}
			}
			else
				Tx->PutChar(c);
		}
	}

	if (c > 0)
		put_echo_char(c);

	if ((len = Tx->Output(txfbuffer)) > 0)
		ModulateXmtr(txfbuffer, len);

	if (stopflag && Tx->DoPostambleYet() == 1 && postamblesent != 1) {
		postamblesent = 1; 
		send_tones();
		memset(tonebuff, 0, sizeof(*tonebuff) * SCBLOCKSIZE);
		ModulateXmtr(tonebuff, SCBLOCKSIZE);
	}

	if (!Tx->Running()) {
		stopflag = false;
		return -1;
	}
} // fldigi: end critical section
	return 0;
}


int olivia::rx_process(const double *buf, int len)
{
	int c;
	unsigned char ch = 0;
	double rxf_offset = 0;
	double rx_bw = 0;
	double rx_tones = 0;
	double rx_snr = 0;
	int fc_offset = 0;
	bool gotchar = false;

	if (tones	!= wanted_tones() ||
		bw 		!= wanted_bw() ||
		smargin != cfg.oliviasmargin ||
		sinteg	!= wanted_sinteg() )
			restart();

{ // fldigi: critical section
	fc_offset = Tx->Bandwidth*(1.0 - 0.5/Tx->Tones)/2.0;

	// SimpleDigi: Preset() narrows SyncMargin to fit below the first carrier
	// and keeps it narrowed; each preset for a new carrier starts again from
	// the setting. fldigi did not, so the margin was the one that fitted
	// wherever the modem stood at its first preset (in init(), before the host
	// set the carrier).
	if ((lastfreq != frequency || Rx->Reverse) && !reverse) {
		Rx->FirstCarrierMultiplier = (frequency - fc_offset)/500.0; 
		Rx->Reverse = 0;
		lastfreq = frequency;
		Rx->SyncMargin = smargin;
		Rx->Preset();
	}
	else if ((lastfreq != frequency || !Rx->Reverse) && reverse) {
		Rx->FirstCarrierMultiplier = (frequency + fc_offset)/500.0; 
		Rx->Reverse = 1;
		lastfreq = frequency;
		Rx->SyncMargin = smargin;
		Rx->Preset();
	}

	Rx->SyncThreshold = rx().squelch ? 
		clamp(rx().squelch_level / 5.0 + 3.0, 0, 90.0) : 0.0;

	Rx->Process(buf, len);

	while (Rx->GetChar(ch) > 0) {
		if ((c = unescape(ch)) != -1 && c > 7) {
			put_rx_char(c);
			gotchar = true;
		}
    }

	rxf_offset = Rx->FrequencyOffset();
	rx_bw = Rx->Bandwidth;
	rx_tones = Rx->Tones;
	rx_snr = Rx->SignalToNoiseRatio();
} // fldigi: end critical section

	const simpledigi::Spectrum *spec = ctx.spectrum;
	sp = 0;
	for (int i = frequency - fc_offset; i < frequency + fc_offset; i++)
		if (spec && spec->power(i) > sp)
			sp = spec->power(i);

	np = spec ? spec->power(static_cast<int>(frequency + rx_bw/2 + 2*rx_bw/rx_tones)) : 0;

	if (np == 0) np = sp + 1e-8;

	sigpwr = decayavg( sigpwr, sp, 10);
	noisepwr = decayavg( noisepwr, np, 50);
	snr = CLAMP(sigpwr / noisepwr, 0.001, 100000);

	metric = clamp( 5.0 * (rx_snr - 3.0), 0, 100);
	display_metric(metric);

	if (gotchar) {
		snprintf(msg1, sizeof(msg1), "s/n: %4.1f dB", 10*log10(snr) - 20);
		// fldigi: put_Status1(msg1, 5, STATUS_CLEAR): 5 s, then cleared,
		// whatever StatusTimeout and StatusDim say; the same for Status2
		if (ctx.events) ctx.events->status(simpledigi::EventSink::STATUS_1, msg1, 5.0, false);
		snprintf(msg2, sizeof(msg2), "f/o %+4.1f Hz", rxf_offset);
		if (ctx.events) ctx.events->status(simpledigi::EventSink::STATUS_2, msg2, 5.0, false);
	}

	return 0;
}

void olivia::restart()
{
	tones	= wanted_tones();
	bw 		= wanted_bw();
	smargin = cfg.oliviasmargin;
	sinteg	= wanted_sinteg();
	
	samplerate = 8000;
	bandwidth = 125 * (1 << bw);

	Tx->Tones = 2 * (1 << tones);
	Tx->Bandwidth = bandwidth;
	Tx->SampleRate = samplerate;
	Tx->OutputSampleRate = samplerate;
	txbasefreq = get_txfreq_woffset();

{ // fldigi: critical section
	int fc_offset = Tx->Bandwidth * (1.0 - 0.5/Tx->Tones) / 2.0;
	if (reverse) { 
		Tx->FirstCarrierMultiplier = (txbasefreq + fc_offset)/500.0; 
		Tx->Reverse = 1; 
	} else { 
		Tx->FirstCarrierMultiplier = (txbasefreq - fc_offset)/500.0; 
		Tx->Reverse = 0; 
	}

	if (Tx->Preset() < 0) {
		log(simpledigi::EventSink::LOG_ERROR, __func__, "olivia: transmitter preset failed!");
		return;
	}
		
	txbufferlen = Tx->MaxOutputLen;
	
	if (txfbuffer) delete [] txfbuffer;
	txfbuffer = new double[txbufferlen];

	Rx->Tones = Tx->Tones;
	Rx->Bandwidth = bandwidth;
	Rx->SyncMargin = smargin;
	Rx->SyncIntegLen = sinteg;
	Rx->SyncThreshold = rx().squelch ? 
		clamp(rx().squelch_level / 5.0 + 3.0, 0, 90.0) : 0.0;

	Rx->SampleRate = samplerate;
	Rx->InputSampleRate = samplerate;

	fc_offset = Rx->Bandwidth * (1.0 - 0.5/Rx->Tones) / 2.0;
	if (reverse) { 
		Rx->FirstCarrierMultiplier = (frequency + fc_offset)/500.0; 
		Rx->Reverse = 1; 
	} else { 
		Rx->FirstCarrierMultiplier = (frequency - fc_offset)/500.0; 
		Rx->Reverse = 0; 
	}

	if (Rx->Preset() < 0) {
		log(simpledigi::EventSink::LOG_ERROR, __func__, "olivia: receiver preset failed!");
		return;
	}
	fragmentsize = 1024;
	set_bandwidth(Tx->Bandwidth - Tx->Bandwidth / Tx->Tones);

	// fldigi: put_MODEstatus with the mode's name. The mode label is the host's.

	metric = 0;

	sigpwr = 1e-10; noisepwr = 1e-8;
	// fldigi: LOG_DEBUG("\nOlivia Rx parameters:\n%s", Rx->PrintParameters()),
	// below the log level fldigi ran at (docs/MODERNISING.md, NAVTEX)
} // fldigi: end critical section
}

void olivia::init()
{
	restart();
	// the operator's reverse, on the sideband received (fldigi: the
	// waterfall's Reverse() and USB()), and stopflag = false
	ModemBase::init();
	// fldigi: set_scope_mode(Digiscope::BLANK). Drawing only.

	// fldigi chose where to start here (the sweet spot, the carrier saved in
	// progStatus, else the waterfall's): a host always sets the carrier with
	// set_freq() right after init().
}

int olivia::wanted_sinteg() const
{
	// fldigi set the integration setting to the mode's own depth when the
	// mode was chosen with "reset FEC" on (set_olivia_tab_widgets)
	return cfg.olivia_reset_fec ? olivia_fec_depth(wanted_tones(), wanted_bw()) : cfg.oliviasinteg;
}

void olivia::own_settings(const simpledigi::SettingDecl *&decls, int &n, void *&obj)
{
	decls = olivia_setting_decls;
	n = OLIVIA_SETTING_COUNT;
	obj = &cfg;
}

olivia::olivia(trx_mode omode, const simpledigi::ModemContext &context)
	: simpledigi::ModemBase(omode, context)
{
	settings_changed();		// reads cfg: before anything uses a setting
	cap |= CAP_REV;

	txfbuffer = 0;
	samplerate = 8000;

	switch (mode) {
		case MODE_OLIVIA_4_125:
			tones = 1;
			bw = 0;
			break;
		case MODE_OLIVIA_4_250:
			tones = 1;
			bw = 1;
			break;
		case MODE_OLIVIA_4_500:
			tones = 1;
			bw = 2;
			break;
		case MODE_OLIVIA_4_1000:
			tones = 1;
			bw = 3;
			break;
		case MODE_OLIVIA_4_2000:
			tones = 1;
			bw = 4;
			break;
		case MODE_OLIVIA_8_125:
			tones = 2;
			bw = 0;
			break;
		case MODE_OLIVIA_8_250:
			tones = 2;
			bw = 1;
			break;
		case MODE_OLIVIA_8_500:
			tones = 2;
			bw = 2;
			break;
		case MODE_OLIVIA_8_1000:
			tones = 2;
			bw = 3;
			break;
		case MODE_OLIVIA_8_2000:
			tones = 2;
			bw = 4;
			break;
		case MODE_OLIVIA_16_500:
			tones = 3;
			bw = 2;
			break;
		case MODE_OLIVIA_16_1000:
			tones = 3;
			bw = 3;
			break;
		case MODE_OLIVIA_16_2000:
			tones = 3;
			bw = 4;
			break;
		case MODE_OLIVIA_32_1000:
			tones = 4;
			bw = 3;
			break;
		case MODE_OLIVIA_32_2000:
			tones = 4;
			bw = 4;
			break;
		case MODE_OLIVIA_64_500:
			tones = 5;
			bw = 2;
			break;
		case MODE_OLIVIA_64_1000:
			tones = 5;
			bw = 3;
			break;
		case MODE_OLIVIA_64_2000:
			tones = 5;
			bw = 4;
			break;
		case MODE_OLIVIA:
		default:
			tones = cfg.oliviatones;
			bw    = cfg.oliviabw;
			break;
	}

	Tx = new MFSK_Transmitter< double >;
	Rx = new MFSK_Receiver< double >;

	lastfreq = 0;

	for (int i = 0; i < SR4; i++) ampshape[i] = 1.0;
	for (int i = 0; i < SR4 / 8; i++)
		ampshape[i] = ampshape[SR4 - 1 - i] = 0.5 * (1.0 - cos(M_PI * i / (SR4/8)));

	for (int i = 0; i < TONE_DURATION; i++) tonebuff[i] = 0;

	tone_bw = -1;
	tone_midfreq = -1;

	// fldigi: the function statics of rx_process, and members first set
	// later (or never); a host that makes and deletes modems must not hand a
	// new one an old one's memory (docs/MODERNISING.md, Statics)
	snr = 1e-3;
	msg1[0] = msg2[0] = 0;
	txbufferlen = 0;
	phaseacc = 0;
	preamble = 0;
	shreg = 0;
	np = sp = 0;
	sigpwr = noisepwr = 0;
	escape = 0;
	smargin = sinteg = 0;
	preamblesent = postamblesent = 0;
	preamblephase = 0;
	txbasefreq = 0;
	// fldigi: the switch above also set the settings tab's tones and
	// bandwidth (progdefaults, set_olivia_tab_widgets) and with them, with
	// "reset FEC" on, the integration setting: wanted_sinteg() now
}

olivia::~olivia()
{
	if (Tx) delete Tx;
	if (Rx) delete Rx;
	if (txfbuffer) delete [] txfbuffer;
}

