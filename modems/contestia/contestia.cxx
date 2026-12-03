// ----------------------------------------------------------------------------
// contestia.cxx  --  CONTESTIA modem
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
#include "contestia.h"
#include "misc.h"

double contestia::nco(double freq)
{
    preamblephase += 2.0 * M_PI * freq / samplerate;

	if (preamblephase > TWOPI)
		preamblephase -= TWOPI;

	return cos(preamblephase);
}

void contestia::tx_init()
{
	phaseacc = 0;
	prevsymbol = cmplx (1.0, 0.0);
	preamble = 32;
	shreg = 0;

	preamblesent = 0;
	postamblesent = 0;
	txbasefreq = get_txfreq_woffset();

	rx_flush();

	if (reverse) {
		Tx->FirstCarrierMultiplier = (txbasefreq + (Tx->Bandwidth / 2)) / 500;
		Tx->Reverse = 1;
	} else {
		Tx->FirstCarrierMultiplier = (txbasefreq - (Tx->Bandwidth / 2)) / 500;
		Tx->Reverse = 0;
	}

	// fldigi: videoText(). The video ID is the host's (host/txout.h).

	Tx->Preset();
	Tx->Start();
	escape = 0;
}

void contestia::rx_flush()
{
	unsigned char c;
	Rx->Flush();
	while (Rx->GetChar(c) > 0)
		put_rx_char(c);
}

void contestia::send_tones()
{
	if (!cfg.contestia_start_tones) return;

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

void contestia::rx_init()
{
	Rx->Reset();
	escape = 0;
}

int contestia::unescape(int c)
{
	if (cfg.contestia8bit == 0)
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

int contestia::tx_process()
{
	int c = 0, len = 0;
	unsigned char ch;

	if (tones	!= wanted_tones() ||
		bw 		!= wanted_bw() ||
		smargin != cfg.contestiasmargin ||
		sinteg	!= wanted_sinteg() )
			restart();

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
			/* Replace un-representable characters with a dot */
			if (c > (cfg.contestia8bit ? 255 : 127))
				c = '.';
			if (c > 127) {
				c &= 127;
				Tx->PutChar(127);
			}
			Tx->PutChar(c);
		}
	}

	if (Tx->GetChar(ch) > 0)
		if ((c = unescape(ch)) != -1)
			put_echo_char(cfg.rx_lowercase ? tolower(c) : toupper(c));

    if ((len = Tx->Output(txfbuffer)) > 0)
		ModulateXmtr(txfbuffer, len);

	if (stopflag && Tx->DoPostambleYet() == 1 && postamblesent != 1) {
		postamblesent = 1;
		send_tones();
	}

	if (!Tx->Running()) {
		stopflag = false;
		return -1;
	}

	return 0;
}


int contestia::rx_process(const double *buf, int len)
{
	int c;
	unsigned char ch = 0;

	if (tones	!= wanted_tones() ||
		bw 		!= wanted_bw() ||
		smargin != cfg.contestiasmargin ||
		sinteg	!= wanted_sinteg() )
			restart();

	// SimpleDigi: Preset() narrows SyncMargin to fit below the first carrier
	// and keeps it narrowed; each preset for a new carrier starts again from
	// the setting. fldigi did not, so the margin was the one that fitted
	// wherever the modem stood at its first preset (in init(), before the host
	// set the carrier).
	if ((lastfreq != frequency || Rx->Reverse) && !reverse) {
		Rx->FirstCarrierMultiplier = (frequency - (Rx->Bandwidth / 2)) / 500;
		Rx->Reverse = 0;
		lastfreq = frequency;
		Rx->SyncMargin = smargin;
		Rx->Preset();
	}
	else if ((lastfreq != frequency || !Rx->Reverse) && reverse) {
		Rx->FirstCarrierMultiplier = (frequency + (Rx->Bandwidth / 2)) / 500;
		Rx->Reverse = 1;
		lastfreq = frequency;
		Rx->SyncMargin = smargin;
		Rx->Preset();
	}

	Rx->SyncThreshold = rx().squelch ?
		clamp(rx().squelch_level / 5.0 + 3.0, 3.0, 90.0) : 3.0;

    Rx->Process(buf, len);
	const simpledigi::Spectrum *spec = ctx.spectrum;
	sp = 0;
	for (int i = frequency - Rx->Bandwidth/2; i < frequency - 1 + Rx->Bandwidth/2; i++)
		if (spec && spec->power(i) > sp)
			sp = spec->power(i);
	np = spec ? spec->power(frequency + Rx->Bandwidth/2 + 2*Rx->Bandwidth/Rx->Tones) : 0;
	if (np == 0) np = sp + 1e-8;
	sigpwr = decayavg( sigpwr, sp, 10);
	noisepwr = decayavg( noisepwr, np, 50);
	snr = CLAMP(sigpwr / noisepwr, 0.001, 100000);

	metric = clamp( 5.0 * (Rx->SignalToNoiseRatio() - 3.0), 0, 100);
	display_metric(metric);

	bool gotchar = false;
	while (Rx->GetChar(ch) > 0) {
		if ((c = unescape(ch)) != -1 && c > 7) {
			put_rx_char(cfg.rx_lowercase ? tolower(c) : c);
			gotchar = true;
		}
    }
	if (gotchar) {
		snprintf(msg1, sizeof(msg1), "s/n: %4.1f dB", 10*log10(snr) - 20);
		// fldigi: put_Status1(msg1, 5, STATUS_CLEAR): 5 s, then cleared,
		// whatever StatusTimeout and StatusDim say; the same for Status2
		if (ctx.events) ctx.events->status(simpledigi::EventSink::STATUS_1, msg1, 5.0, false);
		snprintf(msg2, sizeof(msg2), "f/o %+4.1f Hz", Rx->FrequencyOffset());
		if (ctx.events) ctx.events->status(simpledigi::EventSink::STATUS_2, msg2, 5.0, false);
	}

	return 0;
}

void contestia::restart()
{
	tones	= wanted_tones();
	bw 		= wanted_bw();
	smargin = cfg.contestiasmargin;
	sinteg	= wanted_sinteg();

	samplerate = 8000;
	bandwidth = 125 * (1 << bw);

	Tx->Tones = 2 * (1 << tones);
	Tx->Bandwidth = bandwidth;
	Tx->SampleRate = samplerate;
	Tx->OutputSampleRate = samplerate;
    txbasefreq = get_txfreq_woffset();
	Tx->bContestia = true;

	if (reverse) {
		Tx->FirstCarrierMultiplier = (txbasefreq + (Tx->Bandwidth / 2)) / 500;
		Tx->Reverse = 1;
	} else {
		Tx->FirstCarrierMultiplier = (txbasefreq - (Tx->Bandwidth / 2)) / 500;
		Tx->Reverse = 0;
	}

	if (Tx->Preset() < 0) {
		log(simpledigi::EventSink::LOG_ERROR, __func__, "contestia: transmitter preset failed!");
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
	Rx->bContestia = true;

	if (reverse) {
		Rx->FirstCarrierMultiplier = (frequency + (Rx->Bandwidth / 2)) / 500;
		Rx->Reverse = 1;
	} else {
		Rx->FirstCarrierMultiplier = (frequency - (Rx->Bandwidth /2)) / 500;
		Rx->Reverse = 0;
	}

	if (Rx->Preset() < 0) {
		log(simpledigi::EventSink::LOG_ERROR, __func__, "contestia: receiver preset failed!");
		return;
	}
	fragmentsize = 1024;
	set_bandwidth(Tx->Bandwidth - Tx->Bandwidth / Tx->Tones);

	// fldigi: put_MODEstatus with the mode's name. The mode label is the host's.

	metric = 0;

	sigpwr = 1e-10; noisepwr = 1e-8;
	// fldigi: LOG_DEBUG("\nContestia Rx parameters:\n%s", Rx->PrintParameters()),
	// below the log level fldigi ran at (docs/MODERNISING.md, NAVTEX)
}

void contestia::init()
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

int contestia::wanted_sinteg() const
{
	// fldigi set the integration setting to the mode's own depth when the
	// mode was chosen with "reset FEC" on (set_contestia_tab_widgets)
	return cfg.contestia_reset_fec ? olivia_fec_depth(wanted_tones(), wanted_bw()) : cfg.contestiasinteg;
}

void contestia::own_settings(const simpledigi::SettingDecl *&decls, int &n, void *&obj)
{
	decls = contestia_setting_decls;
	n = CONTESTIA_SETTING_COUNT;
	obj = &cfg;
}

contestia::contestia(trx_mode omode, const simpledigi::ModemContext &context)
	: simpledigi::ModemBase(omode, context)
{
	settings_changed();		// reads cfg: before anything uses a setting
	cap |= CAP_REV;

	txfbuffer = 0;
	samplerate = 8000;

	switch (mode) {
		case MODE_CONTESTIA_4_125:
			tones = 1;
			bw = 0;
			break;
		case MODE_CONTESTIA_4_250:
			tones = 1;
			bw = 1;
			break;
		case MODE_CONTESTIA_4_500:
			tones = 1;
			bw = 2;
			break;
		case MODE_CONTESTIA_4_1000:
			tones = 1;
			bw = 3;
			break;
		case MODE_CONTESTIA_4_2000:
			tones = 1;
			bw = 4;
			break;
		case MODE_CONTESTIA_8_125:
			tones = 2;
			bw = 0;
			break;
		case MODE_CONTESTIA_8_250:
			tones = 2;
			bw = 1;
			break;
		case MODE_CONTESTIA_8_500:
			tones = 2;
			bw = 2;
			break;
		case MODE_CONTESTIA_8_1000:
			tones = 2;
			bw = 3;
			break;
		case MODE_CONTESTIA_8_2000:
			tones = 2;
			bw = 4;
			break;
		case MODE_CONTESTIA_16_250:
			tones = 3;
			bw = 1;
			break;
		case MODE_CONTESTIA_16_500:
			tones = 3;
			bw = 2;
			break;
		case MODE_CONTESTIA_16_1000:
			tones = 3;
			bw = 3;
			break;
		case MODE_CONTESTIA_16_2000:
			tones = 3;
			bw = 4;
			break;
		case MODE_CONTESTIA_32_1000:
			tones = 4;
			bw = 3;
			break;
		case MODE_CONTESTIA_32_2000:
			tones = 4;
			bw = 4;
			break;
		case MODE_CONTESTIA_64_500:
			tones = 5;
			bw = 2;
			break;
		case MODE_CONTESTIA_64_1000:
			tones = 5;
			bw = 3;
			break;
		case MODE_CONTESTIA_64_2000:
			tones = 5;
			bw = 4;
			break;
		case MODE_CONTESTIA:
		default:
			tones = cfg.contestiatones;
			bw    = cfg.contestiabw;
			break;
	}

	Tx = new MFSK_Transmitter< double >;
	Rx = new MFSK_Receiver< double >;

	Tx->bContestia = true;
	Rx->bContestia = true;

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
	// bandwidth (progdefaults, set_contestia_tab_widgets) and with them, with
	// "reset FEC" on, the integration setting: wanted_sinteg() now
}

contestia::~contestia()
{
	if (Tx) delete Tx;
	if (Rx) delete Rx;
	if (txfbuffer) delete [] txfbuffer;
}

