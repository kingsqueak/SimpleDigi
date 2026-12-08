// ----------------------------------------------------------------------------
// ifkp.cxx  --  ifkp modem
//
// Copyright (C) 2015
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

#include <config.h>

#include <stdlib.h>
#include <iostream>
#include <fstream>
#include <string>
#include <sstream>
#include <iomanip>
#include <cmath>
#include <cstring>
#include <string_view>

#include "ifkp.h"
#include "complex.h"
#include "misc.h"

#include "ifkp_varicode.cxx"

#define IFKP_SR 16000

#include "ifkp-pic.cxx"

static constexpr std::string_view allowed = " 0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ/";

// SimpleDigi: the time a station was heard: the audio's, when the host keeps
// a clock (fldigi: the computer's).
time_t ifkp::now_utc() const
{
	double ms = ctx.clock ? ctx.clock->block_ms() : 0;
	return ms > 0 ? (time_t)(ms / 1000) : time(0);
}

std::string ifkp::valid_callsign(char ch)
{
	if (allowed.find(ch) == std::string::npos) ch = ' ';
	teststr += tolower(ch);
	if (teststr.length() > 20) teststr.erase(0,1);
	// wait for ' de '
	size_t p1;
	if ((p1 = teststr.find(" de ")) != std::string::npos) { // test for callsign
		p1 += 4;
		if (p1 >= teststr.length()) return "";
		while (p1 < teststr.length() && teststr[p1] == ' ') p1++;
		if (p1 == teststr.length()) return "";
		size_t p2 = teststr.rfind(' ');
		if ((p2 > p1) && (p2 - p1 < 21)) { // found a word, test for callsign
			memset(sz, 0, 21);
			strcpy(sz, teststr.substr(p1, p2-p1).c_str());
			teststr.erase(0, p2);
			if (std::regex_search(sz, call_re)) {
				return sz;
			}
			return "";
		}
	}
	return "";
}

// nibbles table used for fast conversion from tone difference to symbol

void ifkp::init_nibbles()
{
	int nibble = 0;
	for (int i = 0; i < 199; i++) {
		nibble = floor(0.5 + (i - 99.0)/IFKP_SPACING);
		// allow for wrap-around (33 tones for 32 tone differences)
		if (nibble < 0) nibble += 33;
		if (nibble > 32) nibble -= 33;
		// adjust for +1 symbol at the transmitter
		nibble--;
		nibbles[i] = nibble;
	}
}

void ifkp::own_settings(const simpledigi::SettingDecl *&decls, int &n, void *&obj)
{
	decls = ifkp_setting_decls;
	n = sizeof ifkp_setting_decls / sizeof ifkp_setting_decls[0];
	obj = &cfg;
}

ifkp::ifkp(trx_mode md, const simpledigi::ModemContext &context)
	: simpledigi::ModemBase(md, context), heard(context.events, "IFKP"),
	  picRx(context.events), avatarRx(context.events)
{
	settings_changed();		// reads cfg: before anything uses a setting

	samplerate = IFKP_SR;
	symlen = IFKP_SYMLEN;

	cap |= CAP_IMG;

	// SimpleDigi: fldigi started at the sweet spot or the waterfall's carrier
	// and reported it; the host sets the carrier after init().

	// SimpleDigi: read before anything set them in fldigi, on its zeroed heap
	bandwidth = 0;
	prev_peak = prev_symbol = symbol = 0;
	ch_sqlch_open = false;
	no_signal = 0;
	tone = prevtone = 0;
	send_bot = false;
	image_mode = 0; b_ava = false; send_color = true;
	picW = picH = row = col = rgb = pixelnbr = 0;
	byte = 0; picf = picpeak = 0;
	tx_pixel = 0; tx_pixelnbr = 0;
	pixel = sync = 0;
	image_counter = 0;
	TXspp = 0;
	val = noise = noisepower = 0;
	memset(sz, 0, sizeof sz);
	memset(szestimate, 0, sizeof szestimate);
	memset(fft_data, 0, sizeof fft_data);
	memset(tones, 0, sizeof tones);
	memset(avatar, 0, sizeof avatar);
	prevz = currz = cmplx(0, 0);

	fft = new g_fft<double>(IFKP_FFTSIZE);
	snfilt = new Cmovavg(32);
	movavg_size = 4;
	for (int i = 0; i < IFKP_NUMBINS; i++) binfilt[i] = new Cmovavg(movavg_size);
	txphase = 0;
	basetone = 197;

	float lo = frequency - 0.75 * bandwidth;
	float hi = frequency + 0.75 * bandwidth;

	rxfilter = new C_FIR_filter();
	rxfilter->init_bandpass(129, 1, lo/samplerate, hi/samplerate);

	picfilter = new C_FIR_filter();
	picfilter->init_lowpass(129, 1, 2.0 * bandwidth / samplerate);

	phase = 0;
	phidiff = 2.0 * M_PI * frequency / samplerate;

	IMAGEspp = IMAGESPP;
	pixfilter = new Cmovavg(IMAGEspp / 2);
	ampfilter = new Cmovavg(IMAGEspp);
	syncfilter = new Cmovavg(IMAGEspp / 2);

	bkptr = 0;
	peak_counter = 0;
	peak = last_peak = 0;
	max = 0;
	curr_nibble = prev_nibble = 0;
	s2n = 0;

	memset(rx_stream, 0, sizeof(rx_stream));
	rx_text.clear();

	for (int i = 0; i < IFKP_BLOCK_SIZE; i++)
		a_blackman[i] = blackman(1.0 * i / IFKP_BLOCK_SIZE);

	state = TEXT;

	init_nibbles();

	TX_IMAGE = TX_AVATAR = false;

	restart();
}

ifkp::~ifkp()
{
	delete fft;
	delete snfilt;
	delete rxfilter;
	delete picfilter;
	for (int i = 0; i < IFKP_NUMBINS; i++)
		delete binfilt[i];
	delete pixfilter;		// SimpleDigi: fldigi made one modem and never deleted these
	delete ampfilter;
	delete syncfilter;
}

void  ifkp::tx_init()
{
	tone = prevtone = 0;
	txphase = 0;
	send_bot = true;
	// SimpleDigi: a picture or avatar staged for an earlier transmission that
	// was aborted before it went out is not sent with this one. The host
	// hands this transmission's picture over after tx_init().
	TX_IMAGE = false;
	TX_AVATAR = false;
	txpic_staged = false;
	img_str.clear();
	// SimpleDigi: the video ID is the host's (host/txout.h); fldigi's copy of
	// the station's call here was never read.
}

void  ifkp::rx_init()
{
	bkptr = 0;
	peak_counter = 0;
	peak = last_peak = 0;
	max = 0;
	curr_nibble = prev_nibble = 0;
	s2n = 0;

	memset(rx_stream, 0, sizeof(rx_stream));

	prevz = cmplx(0,0);
	image_counter = 0;
	state = TEXT;
	// SimpleDigi: a picture cut off here is ended
	picRx.finish();
	avatarRx.finish();

	rx_text.clear();
	for (int i = 0; i < IFKP_NUMBINS; i++) {
		tones[i] = 0.0;
		binfilt[i]->reset();
	}
	pixel = 0;
	pic_str = "     ";
}

void ifkp::rx_reset()
{
	prevz = cmplx(0,0);
	image_counter = 0;
	pixel = 0;
	pic_str = "     ";
	snfilt->reset();
	state = TEXT;
}

void ifkp::init()
{
	peak_hits = 4;

	movavg_size = 3;

	for (int i = 0; i < IFKP_NUMBINS; i++) binfilt[i]->setLength(movavg_size);

	rx_init();
}

void ifkp::set_freq(double f)
{
	if (cfg.ifkp_freqlock)
		frequency = 1500;
	else
		frequency = f;

	if (frequency < 100 + 0.5 * bandwidth) frequency = 100 + 0.5 * bandwidth;
	if (frequency > 3900 - 0.5 * bandwidth) frequency = 3900 - 0.5 * bandwidth;

	tx_frequency = frequency;

	if (ctx.events) ctx.events->frequency(frequency);

	set_bandwidth(33 * IFKP_SPACING * samplerate / symlen);

	basetone = ceil((frequency - bandwidth / 2.0) * symlen / samplerate);

	float lo = frequency - 0.75 * bandwidth;
	float hi = frequency + 0.75 * bandwidth;

	rxfilter->init_bandpass(129, 1, lo/samplerate, hi/samplerate);
	picfilter->init_lowpass(129, 1, 2.0 * bandwidth / samplerate);

	phase = 0;
	phidiff = 2.0 * M_PI * frequency / samplerate;

	std::ostringstream it;
	it << "\nSamplerate..... " << samplerate;
	it << "\nBandwidth...... " << bandwidth;
	it << "\nlower cutoff... " << lo;
	it << "\nupper cutoff... " << hi;
	it << "\ncenter ........ " << frequency;
	it << "\nSymbol length.. " << symlen    << "\nBlock size..... " << IFKP_SHIFT_SIZE;
	it << "\nMinimum Hits... " << peak_hits << "\nBasetone....... " << basetone << "\n";

	// SimpleDigi: LOG_VERBOSE, which never reached the log at fldigi's level
	// (as NAVTEX's LOG_DEBUG lines)
}

void ifkp::show_mode()
{
	if (cfg.ifkp_baud == 0)
		put_MODEstatus("IFKP 0.5");
	else if (cfg.ifkp_baud == 1)
		put_MODEstatus("IFKP 1.0");
	else
		put_MODEstatus("IFKP 2.0");
	return;
}

// SimpleDigi: fldigi's toggle_logs() opened a heard log and an audit log in
// its temp folder (ifkp_settings.h says why they are gone).

void ifkp::restart()
{
	set_freq(frequency);	// SimpleDigi: fldigi's was the waterfall's carrier; the host sets it after

	peak_hits = 4;

	movavg_size = cfg.ifkp_baud == 2 ? 3 : 4;

	for (int i = 0; i < IFKP_NUMBINS; i++) binfilt[i]->setLength(movavg_size);

	show_mode();

}

// valid printable character

bool ifkp::valid_char(int ch)
{
	if ( ! (ch ==  10 || ch == 163 || ch == 176 ||
		ch == 177 || ch == 215 || ch == 247 ||
		(ch > 31 && ch < 128)))
		return false;
	return true;
}

//=====================================================================
// receive processing
//=====================================================================

void ifkp::parse_pic(int ch)
{
	b_ava = false;
	image_mode = 0;

	pic_str.erase(0,1);
	pic_str += ch;

	if (pic_str.find("pic%") == 0) {
		switch (pic_str[4]) {
			case 'A':	picW = 59; picH = 74; b_ava = true; break;
			case 'T':	picW = 59; picH = 74; break;
			case 't':	picW = 59; picH = 74; image_mode = 1; break;
			case 'S':	picW = 160; picH = 120; break;
			case 's':	picW = 160; picH = 120; image_mode = 1; break;
			case 'L':	picW = 320; picH = 240; break;
			case 'l':	picW = 320; picH = 240; image_mode = 1; break;
			case 'V':	picW = 640; picH = 480; break;
			case 'v':	picW = 640; picH = 480; image_mode = 1; break;
			case 'F':	picW = 640; picH = 480; image_mode = 1; break;
			case 'P':	picW = 240; picH = 300; break;
			case 'p':	picW = 240; picH = 300; image_mode = 1; break;
			case 'M':	picW = 120; picH = 150; break;
			case 'm':	picW = 120; picH = 150; image_mode = 1; break;
			default: 
				syncfilter->reset();
				pixfilter->reset();
				ampfilter->reset();
				return;
		}
	} else
		return;

	if (!b_ava)
		ifkp_showRxViewer(pic_str[4]);
	else
		ifkp_clear_avatar();

	image_counter = -symlen / 2;
	col = row = rgb = 0;
	syncfilter->reset();
	pixfilter->reset();
//	ampfilter->reset();
	state = IMAGE_START;
}

void ifkp::process_symbol(int sym)
{
	int nibble = 0;
	int curr_ch = -1	;

	symbol = sym;

	nibble = symbol - prev_symbol;
	if (nibble < -99 || nibble > 99) {
		prev_symbol = symbol;
		return;
	}
	nibble = nibbles[nibble + 99];

	if (nibble >= 0) { // process nibble
		curr_nibble = nibble;

// single-nibble characters
		if ((prev_nibble < 29) & (curr_nibble < 29)) {
			curr_ch = ifkp_varidecode[prev_nibble];

// double-nibble characters
		} else if ( (prev_nibble < 29) &&
					 (curr_nibble > 28) &&
					 (curr_nibble < 32)) {
			curr_ch = ifkp_varidecode[prev_nibble * 32 + curr_nibble];
		}
		if (curr_ch > 0) {
			if (ch_sqlch_open || metric >= rx().squelch_level) {
				put_rx_char(curr_ch);
				parse_pic(curr_ch);
				if (state != IMAGE_START) {
				station_calling = valid_callsign(curr_ch);
				if (!station_calling.empty()) {
					snprintf(szestimate, sizeof(szestimate), "%.0f db", s2n );
					heard.add(station_calling, szestimate, now_utc());
				}
			}
			}
		}
		prev_nibble = curr_nibble;
	}

	prev_symbol = symbol;
}

void ifkp::process_tones()
{
	max = 0;
	peak = 0;

	max = 0;
	peak = IFKP_NUMBINS / 2;

	int firstbin = frequency * IFKP_SYMLEN / samplerate - IFKP_NUMBINS / 2;
	// SimpleDigi: keep the window inside the FFT at the edges of the band
	firstbin = CLAMP(firstbin, 0, IFKP_FFTSIZE - IFKP_NUMBINS);
	double sigval = 0;
	double min = 3.0e8;

	for (int i = 0; i < IFKP_NUMBINS; ++i) {
		val = norm(fft_data[i + firstbin]);
// search for minimum and maximum signalx
		tones[i] = binfilt[i]->run(val);
		if (tones[i] > max) {
			max = tones[i];
			peak = i;
		}
		if (tones[i] < min) {
			min = tones[i];
		}
	}

	if (peak == prev_peak) {
		peak_counter++;
	} else {
		peak_counter = 0;
	}

	if ((peak_counter >= peak_hits) &&
		(peak != last_peak)) {
		// SimpleDigi: a peak in the first or last bin wraps (fldigi read past)
		sigval = (tones[(peak + IFKP_NUMBINS - 1) % IFKP_NUMBINS] + tones[peak] +
				  tones[(peak + 1) % IFKP_NUMBINS]);
		if (min == 0) min = max / 1000;
		if (min > 0 && max > 0) {
			s2n = 20 * log10( snfilt->run(sigval/min));
			s2n -= 64;
			s2n *= 40;
			s2n /= 75;
			s2n -= 20;
		} else
			s2n = -25;

//scale to -25 to +45 db range
// -25 -> 0 linear
// 0 - > 45 compressed by 2

		if (s2n <= 0) metric = 2 * (25 + s2n);
		if (s2n > 0) metric = 50 * ( 1 + s2n / 45);
			metric = clamp(metric, 0, 100);

		display_metric(metric);

		// No signal_heard() (code review 2026-12-07, IQ#5): IFKP copies at
		// -9.5 dB S/N in its band, too low for that test, which cost it 1.8 dB.
		if (metric >= rx().squelch_level ||
			rx().squelch == false) { //) {
			process_symbol(peak);
		}
		peak_counter = 0;
		last_peak = peak;
		no_signal = 0;
	} else if (++no_signal > 128) { // reset the filter and zero the s/n display
		snfilt->reset();
		display_metric(0);
	}

	prev_peak = peak;
}

void ifkp::recvpic(double smpl)
{
	phidiff = 2.0 * M_PI * frequency / samplerate;
	phase -= phidiff;
	if (phase < 0) phase += 2.0 * M_PI;

	cmplx z = smpl * cmplx( cos(phase), sin(phase ) );
	picfilter->run( z, currz);
	pixel = (samplerate / TWOPI) * pixfilter->run(arg(conj(prevz) * currz));
	sync = (samplerate / TWOPI) * syncfilter->run(arg(conj(prevz) * currz));

	prevz = currz;

	image_counter++;

	if (image_counter < 0) return;

	if (state == IMAGE_START) {
		if (sync < -0.59 * bandwidth) {
			state = IMAGE_SYNC;
				}
		return;
	}
	if (state == IMAGE_SYNC) {
		if (sync > -0.51 * bandwidth) {
			state = IMAGE;
		}
		return;
	}

	if ((image_counter % IMAGEspp) == 0) {
		byte = pixel * 256.0 / bandwidth + 128;
		byte = (int)CLAMP( byte, 0.0, 255.0);

		if (image_mode == 1) { // bw transmission
			pixelnbr = 3 * (col + row * picW);
			if (b_ava) {
				ifkp_update_avatar(byte, pixelnbr);
				ifkp_update_avatar(byte, pixelnbr + 1);
				ifkp_update_avatar(byte, pixelnbr + 2);
			} else {
				ifkp_updateRxPic(byte, pixelnbr);
				ifkp_updateRxPic(byte, pixelnbr + 1);
				ifkp_updateRxPic(byte, pixelnbr + 2);
			}
			if (++ col == picW) {
				col = 0;
				row++;
				if (row >= picH) {
					ifkp_enableshift();	// SimpleDigi: before rx_reset (fldigi queued it to the UI thread)
					rx_reset();
				}
			}
		} else { // color transmission
			pixelnbr = rgb + 3 * (col + row * picW);
			if (b_ava)
				ifkp_update_avatar(byte, pixelnbr);
			else
				ifkp_updateRxPic(byte, pixelnbr);
			if (++col == picW) {
				col = 0;
				if (++rgb == 3) {
					rgb = 0;
					++row;
				}
			}
			if (row >= picH) {
				ifkp_enableshift();
				rx_reset();
			}
		}
	}
}

int ifkp::rx_process(const double *buf, int len)
{
	double val;
	cmplx zin, z;

	if (bkptr < 0) bkptr = 0;
	if (bkptr >= IFKP_SHIFT_SIZE) bkptr = 0;

	if (ifkp_rx_abort) {
		state = TEXT;
		ifkp_rx_abort = false;
		ifkp_clear_rximage();
	}

	while (len) {
		if (state == TEXT) {
			rxfilter->Irun(*buf, val);
			rx_stream[IFKP_BLOCK_SIZE + bkptr] = val;
			bkptr++;

			if (bkptr == IFKP_SHIFT_SIZE) {
				bkptr = 0;
				memmove(rx_stream,								// to
						&rx_stream[IFKP_SHIFT_SIZE],			// from
						IFKP_BLOCK_SIZE*sizeof(*rx_stream));	// # bytes

				for (int n = 0; n < 2*IFKP_FFTSIZE; n++)
					fft_data[n] = cmplx(0,0);

				for (int i = 0; i < IFKP_BLOCK_SIZE; i++) {
					double d = rx_stream[i] * a_blackman[i];
					fft_data[i] = cmplx(d,d);
				}
				fft->ComplexFFT(fft_data);
				process_tones();
			}
		} else
			recvpic(*buf);

		len--;
		buf++;
	}
	return 0;
}

//=====================================================================
// transmit processing
//=====================================================================

void ifkp::transmit(double *buf, int len)
{
//	if (xmtfilt && <the transmit filter setting>)
//		for (int i = 0; i < len; i++) xmtfilt->Irun(buf[i], buf[i]);
	ModulateXmtr(buf, len);
}

void ifkp::send_tone(int tone)
{
	double phaseincr;
	double frequency;

	frequency = (basetone + tone * IFKP_SPACING) * samplerate / symlen;
	// SimpleDigi: fldigi added its test-signal window's offset here when that
	// window was open: there is none.

	phaseincr = 2.0 * M_PI * frequency / samplerate;
	prevtone = tone;

	int send_symlen = symlen * (
			cfg.ifkp_baud == 2 ? 0.5 :
			cfg.ifkp_baud == 0 ? 2.0 : 1.0);

	for (int i = 0; i < send_symlen; i++) {
		outbuf[i] = cos(txphase);
		txphase -= phaseincr;
		if (txphase < 0) txphase += TWOPI;
	}
	transmit(outbuf, send_symlen);
}

void ifkp::send_symbol(int sym)
{
	tone = (prevtone + sym + IFKP_OFFSET) % 33;
	send_tone(tone);
}

void ifkp::send_idle()
{
	send_symbol(0);
}

void ifkp::send_char(int ch)
{
	if (ch <= 0) return send_idle();

	ch &= 0xFF;	// SimpleDigi: a char above 127 arrives negative
	int sym1 = ifkp_varicode[ch][0];
	int sym2 = ifkp_varicode[ch][1];

	send_symbol(sym1);
	if (sym2 > 28)
		send_symbol(sym2);
	put_echo_char(ch);
}

void ifkp::send_avatar()
{
	int W = 59, H = 74;  // grey scale transfer (FAX)
	float freq, phaseincr;
	float radians = 2.0 * M_PI / samplerate;

	freq = frequency - 0.6 * bandwidth;
	#define PHASE_CORR  (3 * symlen / 2)
	phaseincr = radians * freq;
	for (int n = 0; n < PHASE_CORR; n++) {
		outbuf[n] = cos(txphase);
		txphase -= phaseincr;
		if (txphase < 0) txphase += TWOPI;
	}
	transmit(outbuf, PHASE_CORR);

	for (int row = 0; row < H; row++) {
		for (int color = 0; color < 3; color++) {
			memset(outbuf, 0, IMAGEspp * sizeof(*outbuf));
			for (int col = 0; col < W; col++) {
				if (stopflag) return;
				tx_pixelnbr = col + row * W;
				tx_pixel = ifkp_get_avatar_pixel(tx_pixelnbr, color);
				freq = frequency + (tx_pixel - 128) * bandwidth / 256.0;
				phaseincr = radians * freq;
				for (int n = 0; n < IMAGEspp; n++) {
					outbuf[n] = cos(txphase);
					txphase -= phaseincr;
					if (txphase < 0) txphase += TWOPI;
				}
				transmit(outbuf, IMAGEspp);
			}
		}
	}
}

void ifkp::send_image()
{
	int W = 640, H = 480;  // grey scale transfer (FAX)
	float freq, phaseincr;
	float radians = 2.0 * M_PI / samplerate;

	if (!txpic_staged) {
		return;
	}

	switch (txpic_size) {
		case 0 : W = 59; H = 74; break;
		case 1 : W = 120; H = 150; break;
		case 2 : W = 240; H = 300; break;
		case 3 : W = 160; H = 120; break;
		case 4 : W = 320; H = 240; break;
		case 5 : W = 640; H = 480; break;
	}

	for (size_t n = 0; n < imageheader.length(); n++)
		send_char(imageheader[n]);
	send_char(0); // needed to flush the header at the Rx decoder

	freq = frequency - 0.6 * bandwidth; // black-black
	phaseincr = radians * freq;

	for (int j = 0; j < 7; j++) {
		for (int i = 0; i < symlen/2; i++) {
			outbuf[i] = cos(txphase);
			txphase -= phaseincr;
			if (txphase < 0) txphase += TWOPI;
		}
		transmit(outbuf, symlen/2);
	}

	if (send_color == false) {  // grey scale image
		for (int row = 0; row < H; row++) {
			memset(outbuf, 0, IMAGEspp * sizeof(*outbuf));
			for (int col = 0; col < W; col++) {
				if (stopflag)
					goto end_image;
				tx_pixelnbr = col + row * W;
				tx_pixel =	0.3 * ifkppic_TxGetPixel(tx_pixelnbr, 0) +   // red
							0.6 * ifkppic_TxGetPixel(tx_pixelnbr, 1) +   // green
							0.1 * ifkppic_TxGetPixel(tx_pixelnbr, 2);    // blue
				freq = frequency + (tx_pixel - 128) * bandwidth / 256.0;
				phaseincr = radians * freq;
				for (int n = 0; n < IMAGEspp; n++) {
					outbuf[n] = cos(txphase);
					txphase -= phaseincr;
					if (txphase < 0) txphase += TWOPI;
				}
				transmit(outbuf, IMAGEspp);
			}
		}
	} else {
		for (int row = 0; row < H; row++) {
			for (int color = 0; color < 3; color++) {
				memset(outbuf, 0, IMAGEspp * sizeof(*outbuf));
				for (int col = 0; col < W; col++) {
					if (stopflag)
						goto end_image;
					tx_pixelnbr = col + row * W;
					tx_pixel = ifkppic_TxGetPixel(tx_pixelnbr, color);
					freq = frequency + (tx_pixel - 128) * bandwidth / 256.0;
					phaseincr = radians * freq;
					for (int n = 0; n < IMAGEspp; n++) {
						outbuf[n] = cos(txphase);
						txphase -= phaseincr;
						if (txphase < 0) txphase += TWOPI;
					}
					transmit(outbuf, IMAGEspp);
				}
				if (stopflag) goto end_image;
			}
		}
	}
end_image:
	;
}

// SimpleDigi: fldigi's two also started a transmission (start_tx); here they
// are called after tx_init(), from send_picture() and send_avatar().
void ifkp::ifkp_send_image(std::string image_str, bool gray) {
	send_color = !gray;
	imageheader = image_str;
	TX_IMAGE = true;
}

void ifkp::ifkp_send_avatar() {
	img_str = "\npic%A";
	TX_AVATAR = true;
}

// SimpleDigi: the avatar picker (load_default_ifkp_image, select_ifkp_avatar,
// init_def_ifkp_avatar: an FLTK picture with a file dialog) is not brought in,
// and neither is m_ifkp_send_avatar(), which loaded the avatar from the file
// of the avatar setting, else <avatar folder><call>.png: a host hands the
// picture to send_avatar() (ifkp-pic.cxx).

int ifkp::tx_process()
{
	if (send_bot) {
		send_bot = false;
		send_char(0);
		send_char(0);
	}

	// SimpleDigi: a picture or avatar waiting goes first, before a character
	// is taken from the text. fldigi took one and dropped it, and with it the
	// end of the text (ETX): a host that ends the transmission when the text
	// runs out then never did.
//	if (c == GET_TX_CHAR_ETX || enable_image) {
	// SimpleDigi: fldigi cleared stopflag here, before the picture, so a
	// tx.stop that came first was lost and the whole picture went out. Told
	// to stop, a picture not begun is dropped and the transmission ends.
	if (stopflag && (TX_IMAGE || TX_AVATAR)) {
		TX_IMAGE = false;
		TX_AVATAR = false;
		txpic_staged = false;
		img_str.clear();
	}
	if (TX_IMAGE || TX_AVATAR) {
		if (img_str.length()) {
			for (size_t n = 0; n < img_str.length(); n++)
				send_char(img_str[n]);
		}
		img_str.clear();

		if (TX_IMAGE) {
			send_image();
			txpic_staged = false;	// fldigi: hid the send window
		}
		if (TX_AVATAR && !stopflag) {
			send_avatar();
		}

		send_char(0);

		TX_IMAGE = false;
		TX_AVATAR = false;
		txpic_staged = false;

		return 0;

	}
	int c = get_tx_char();
	if ( stopflag || c == simpledigi::TxText::ETX) { // aborts transmission
		send_char(0);
//		TX_IMAGE = false;
//		TX_AVATAR = false;
		stopflag = false;
		return -1;
	}
	send_char(c);
	return 0;
}

