// ----------------------------------------------------------------------------
//    mt63.cxx  --  MT63 modem for fldigi
//
// Copyright (C) 1999-2004 Pawel Jalocha, SP9VRC
// Copyright (c) 2007-2011 Dave Freese, W1HKJ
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

#include "mt63.h"

// fldigi held a mutex (mt63_mutex, one for every MT63 in the program) around
// the DSP, because its UI thread called set_freq() and restart() while the
// receive thread ran. A host calls a modem from one thread only
// (docs/INTERFACE.md), so it is gone. fldigi's global startflag and
// rx_process's two static status lines are members.

void mt63::tx_init()
{
	Tx->Preset(get_txfreq_woffset(), (int)bandwidth, Interleave == 64 ? 1 : 0);
	flush = Tx->DataInterleave;
	// fldigi: videoText(). The video ID is the host's (host/txout.h).
	startflag = true;
}

void mt63::rx_init()
{
	Rx->Preset( frequency,
				(int)bandwidth,
				Interleave == 64 ? 1 : 0,
				long_integral ? 32 : 16 );
	InpLevel->Preset(64.0, 0.75);
	escape = 0;
}

int mt63::tx_process()
{
	rx_flush();
// do not put above rx_flush()

	// fldigi: modem::tx_process(), which sent a video ID asked for by a
	// macro. The video ID is the host's.

	int c;

	if (startflag == true) {
		startflag = false;
		maxval = 0.0;
		if (cfg.mt63_usetones) {
			double w1 = 2.0 * M_PI * (get_txfreq_woffset() - bandwidth / 2.0) / samplerate;
			double w2 = 2.0 * M_PI * (get_txfreq_woffset() + 31.0 * bandwidth / 64.0) / samplerate;
			double phi1 = 0.0;
			double phi2 = 0.0;
			double buff[512];
			// SimpleDigi: at most MAX_TONE_S (the setting had no upper limit:
			// a large value overflowed numsmpls), and a stop or an abort ends
			// the tone at the next block, not when it has run its course.
			const int secs = cfg.mt63_tone_duration < 1 ? 1 : cfg.mt63_tone_duration > MAX_TONE_S ? MAX_TONE_S : cfg.mt63_tone_duration;
			int numsmpls = samplerate * secs / 512;
			for (int i = 0; i < numsmpls && !stopflag; i++) {
				for (int j = 0; j < 512; j++) {
					buff[j] = TONE_AMP * (cfg.mt63_twotones ? 0.5 : 1.0) * cos(phi1) +
							  TONE_AMP * (cfg.mt63_twotones ? 0.5 : 0.0) * cos(phi2);
					phi1 += w1;
					phi2 += w2;
					if (i == 0) buff[j] *= (1.0 - exp(-1.0 * j / 40.0));
					// The fade out, in the last block. fldigi compared the
					// block number with the duration in seconds (block 3 of
					// 62 for 4 s) and faded over the sample rate, not the
					// block: no fade at all, so the tone stopped with a click.
					if (i == numsmpls - 1)
						buff[j] *= (1.0 - exp(-1.0 * (512 - j) / 40.0));
				}
				ModulateXmtr(buff, 512);
			}
		}
		for (int i = 0; i < Tx->DataInterleave; i++) {
			Tx->SendChar(0);
		}
	}

	c = get_tx_char();
	if (c == simpledigi::TxText::ETX)  {
		stopflag = true;
		flush = Tx->DataInterleave;
	}

	if (c == simpledigi::TxText::NODATA || stopflag == true) c = 0;

	if (stopflag) {
		stopflag = false;
		// SimpleDigi: the whole interleaver is flushed. fldigi's
		// while (--flush) sent one symbol too few, and the end of the text
		// could be lost; and a stop that came without ETX (flush still 0)
		// would have counted down from -1.
		flush = Tx->DataInterleave;
		while (flush-- > 0) {
			Tx->SendChar(0);
			double buff[Tx->Comb.Output.Len];
			for (int i = 0; i < Tx->Comb.Output.Len; i++)
				if (fabs(Tx->Comb.Output.Data[i]) > maxval)
					maxval = fabs(Tx->Comb.Output.Data[i]);
			for (int i = 0; i < Tx->Comb.Output.Len; i++)
				buff[i] = Tx->Comb.Output.Data[i] /= maxval;
			ModulateXmtr(buff,Tx->Comb.Output.Len);
		}
		Tx->SendJam();
		maxval = 0.0;
		double buff[Tx->Comb.Output.Len];
		for (int i = 0; i < Tx->Comb.Output.Len; i++)
			if (fabs(Tx->Comb.Output.Data[i]) > maxval)
				maxval = fabs(Tx->Comb.Output.Data[i]);
		for (int i = 0; i < Tx->Comb.Output.Len; i++)
			buff[i] = Tx->Comb.Output.Data[i] * 1.0 / maxval;
		ModulateXmtr(buff,Tx->Comb.Output.Len);
		return -1;	/* we're done */
	}

	if (c > 255 || (!cfg.mt63_8bit && c > 127))
		c = '.';
	
	int sendc = c;
	
	if (sendc > 127) {
		sendc &= 127;
		Tx->SendChar(127);
		double buff[Tx->Comb.Output.Len];
		for (int i = 0; i < Tx->Comb.Output.Len; i++)
			if (fabs(Tx->Comb.Output.Data[i]) > maxval)
				maxval = fabs(Tx->Comb.Output.Data[i]);
		for (int i = 0; i < Tx->Comb.Output.Len; i++)
			buff[i] = Tx->Comb.Output.Data[i] * 1.0 / maxval;
		ModulateXmtr(buff,Tx->Comb.Output.Len);
	}

	Tx->SendChar(sendc);
	double buff[Tx->Comb.Output.Len];
	int len = Tx->Comb.Output.Len;
	for (int i = 0; i < len; i++) {
		buff[i] = Tx->Comb.Output.Data[i];
		if (maxval < fabs(buff[i])) maxval = fabs(buff[i]);
	}
	for (int i = 0; i < len; i++) {
		buff[i] *= 1.0 / maxval;
	}
	ModulateXmtr(buff,len);

	put_echo_char(c);

	return 0;
}

int mt63::rx_process(const double *buf, int len)
{
	double snr;
	unsigned int c;
	int i;
	double f_offset;

	if (long_integral != cfg.mt63_rx_integration) {
		long_integral = cfg.mt63_rx_integration;
		restart();
	}

	if (InpBuff->EnsureSpace(len) == -1) {
		log(simpledigi::EventSink::LOG_ERROR, __func__, "mt63_rxprocess: buffer error");
		return -1;
	}

	for (i = 0; i < len; i++)
		InpBuff->Data[i] = buf[i];

	{ // fldigi: critical section
		InpBuff->Len = len;
		InpLevel->Process(InpBuff);

		Rx->Process(InpBuff);

		snr = Rx->FEC_SNR();
		if (rx().squelch && snr < rx().squelch_level) {
			put_Status1("");
			put_Status2("");
			display_metric(0);
			return 0;
		}

		for (i = 0; i < Rx->Output.Len; i++) {
			c = Rx->Output.Data[i];
			if (!cfg.mt63_8bit) {
				put_rx_char(c);
				continue;
			}
			if ((c < 8) && (escape == 0))
				continue;
			if (c == 127) {
				escape = 1;
				continue;
			}
			if (escape) {
				c += 128;
				escape = 0;
			}
			put_rx_char(c);
		}

		f_offset = Rx->TotalFreqOffset();

	} // fldigi: end critical section

	if (snr > 99.9) snr = 99.9;

	display_metric(snr);

	double s2n = 10.0*log10( snr == 0 ? 0.001 : snr);
	snprintf(msg1, sizeof(msg1), "s/n %2d dB", (int)(floor(s2n)));
	put_Status1(msg1);

	snprintf(msg2, sizeof(msg2), "f/o %+4.1f Hz", f_offset);
	// fldigi: put_Status2(msg2, 5, STATUS_CLEAR): 5 s, then cleared,
	// whatever StatusTimeout and StatusDim say
	if (ctx.events) ctx.events->status(simpledigi::EventSink::STATUS_2, msg2, 5.0, false);

	flushbuffer = true;

	return 0;
}

void mt63::rx_flush()
{
	unsigned int c;
	int len = 512;
	int dlen = 0;

	if (!flushbuffer) return;

	if (emptyBuff->EnsureSpace(len) == -1) {
		flushbuffer = false;
		return;
	}

	for (int j = 0; j < len; j++)
		emptyBuff->Data[j] = 0.0;
	emptyBuff->Len = len;
	InpLevel->Process(emptyBuff);
	Rx->Process(emptyBuff);
	dlen = Rx->Output.Len;

	// SimpleDigi: bounded. Silence ends the lock well within the longest
	// interleave (MT63-500 long: 12.8 s); a lock that does not end (noise
	// left in a filter, a NaN) would otherwise hold the modem thread here
	// after every transmission.
	int blocks = (int)(MAX_FLUSH_S * samplerate / len);
	while (Rx->SYNC_LockStatus() && blocks-- > 0) {
		for (int i = 0; i < dlen; i++) {
			c = Rx->Output.Data[i];
			if (!cfg.mt63_8bit) {
				put_rx_char(c);
				continue;
			}
			if ((c < 8) && (escape == 0))
				continue;
			if (c == 127) {
				escape = 1;
				continue;
			}
			if (escape) {
				c += 128;
				escape = 0;
			}
			put_rx_char(c);
		}
		for (int j = 0; j < len; j++)
			emptyBuff->Data[j] = 0.0;
		emptyBuff->Len = len;
		InpLevel->Process(emptyBuff);
		Rx->Process(emptyBuff);
		dlen = Rx->Output.Len;
	}
	flushbuffer = false;

	return;
}

void mt63::restart()
{
	int err;

	// fldigi: put_MODEstatus(mode). The mode label is the host's.
	// fldigi: set_scope_mode(Digiscope::BLANK). Drawing only.

	{ // fldigi: critical section
		err = Tx->Preset(get_txfreq_woffset(), (int)bandwidth, Interleave == 64 ? 1 : 0);
		if (err)
			log(simpledigi::EventSink::LOG_ERROR, __func__, "mt63_txinit: init failed");
		flush = Tx->DataInterleave;

		err = Rx->Preset( frequency, (int)bandwidth,
					  Interleave == 64 ? 1 : 0,
					  long_integral ? 32 : 16);
	} // fldigi: end critical section
	if (err)
		log(simpledigi::EventSink::LOG_ERROR, __func__, "mt63_rxinit: init failed");
	InpLevel->Preset(64.0, 0.75);
	stopflag = false;
}

void mt63::init()
{
	// the operator's reverse, on the sideband received (fldigi: the
	// waterfall's Reverse() and USB()), and stopflag = false
	ModemBase::init();
	restart();
	flushbuffer = false;
	maxval = 0.0;

	if (cfg.mt63_at500) {
		frequency = 500 + bandwidth / 2;
		ModemBase::set_freq(frequency);
	}
	else if (cfg.mt63_centered) {
		frequency = 1500;
		ModemBase::set_freq(frequency);
	}
	// fldigi chose where to start here otherwise (the carrier saved in
	// progStatus, else the waterfall's): a host always sets the carrier with
	// set_freq() right after init().
}

void mt63::own_settings(const simpledigi::SettingDecl *&decls, int &n, void *&obj)
{
	decls = mt63_setting_decls;
	n = MT63_SETTING_COUNT;
	obj = &cfg;
}

mt63::mt63 (trx_mode mt63_mode, const simpledigi::ModemContext &context)
	: simpledigi::ModemBase(mt63_mode, context)
{
	settings_changed();		// reads cfg: before anything uses a setting

	switch (mode) {
	case MODE_MT63_500S:
		Interleave = 32;
		bandwidth = 500;
		break;
	case MODE_MT63_500L:
		Interleave = 64;
		bandwidth = 500;
		break;
	case MODE_MT63_1000S:
		Interleave = 32;
		bandwidth = 1000;
		break;
	case MODE_MT63_1000L:
		Interleave = 64;
		bandwidth = 1000;
		break;
	case MODE_MT63_2000S:
		Interleave = 32;
		bandwidth = 2000;
		break;
	case MODE_MT63_2000L:
		Interleave = 64;
		bandwidth = 2000;
		break;
	}

	long_integral = cfg.mt63_rx_integration;

	Tx = new MT63tx;
	Rx = new MT63rx;

	InpLevel = new dspLevelMonitor;
	InpBuff = new double_buff;
	emptyBuff = new double_buff;

	samplerate = 8000;
	fragmentsize = 1024;

	startflag = true;		// fldigi: a global, true at the start of the program
	msg1[0] = msg2[0] = 0;
	flushbuffer = false;	// fldigi: first set in init()
	maxval = 0.0;
	escape = 0;
}

mt63::~mt63()
{
	if (Tx) delete Tx;
	if (Rx) delete Rx;

	if (InpLevel) delete InpLevel;
	if (InpBuff) delete InpBuff;
	delete emptyBuff;		// fldigi: never deleted
}

// W1HKJ
// user can select manual or fixed positioning of the MT63 encoder/decoder
// mt63_at500 TRUE ==> fixed position
void mt63::set_freq(double f)
{
	if (cfg.mt63_at500)
		frequency = 500 + bandwidth / 2;
	else if (cfg.mt63_centered)
		frequency = 1500;
	else
		frequency = f;

	ModemBase::set_freq(frequency);
	rx_init();
}
