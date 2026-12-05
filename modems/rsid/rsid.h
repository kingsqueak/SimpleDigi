// ----------------------------------------------------------------------------
//
//	rsid.h
//
// Copyright (C) 2008, 2009
//		Dave Freese, W1HKJ
// Copyright (C) 2009
//		Stelios Bounanos, M0GLD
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

// ----------------------------------------------------------------------------
// Tone separation: 10.766Hz
// Integer tone separator (x 16): 172
// Error on 16 tones: 0.25Hz

// Tone duration: 0.093 sec
// Tone duration, #samples at 8ksps: 743
// Error on 15 tones: negligible

// 1024 samples -> 512 tones
// 2048 samples, second half zeros

// each 512 samples new FFT
// ----------------------------------------------------------------------------

#ifndef RSID_H
#define RSID_H

#include <bitset>
#include <string>

#include <samplerate.h>

#include "globals.h"
#include "gfft.h"
#include "settings_store.h"
#include <functional>
#include "listener.h"

#define RSID_SAMPLE_RATE 11025.0

#define RSID_FFT_SAMPLES 	512
#define RSID_FFT_SIZE		1024
#define RSID_ARRAY_SIZE	 	(RSID_FFT_SIZE * 2)
#define RSID_BUFFER_SIZE	(RSID_ARRAY_SIZE * 2)

#define RSID_NSYMBOLS    15
#define RSID_NTIMES      (RSID_NSYMBOLS * 2)
#define RSID_PRECISION   2.7 // detected frequency precision in Hz

// each rsid symbol has a duration equal to 1024 samples at 11025 Hz smpl rate
#define RSID_SYMLEN		(1024.0 / RSID_SAMPLE_RATE) // 0.09288 // duration of each rsid symbol

enum {
	RSID_BANDWIDTH_500 = 0,
	RSID_BANDWIDTH_1K,
	RSID_BANDWIDTH_WIDE,
};

typedef double rs_fft_type;
typedef std::complex<rs_fft_type> rs_cpx_type;

struct RSIDs { unsigned short rs; trx_mode mode; const char* name; };

class cRsId {

protected:
enum { INITIAL, EXTENDED, WAIT };

private:
	// Table of precalculated Reed Solomon symbols
	unsigned char   *pCodes1;
	unsigned char   *pCodes2;

	bool found1;
	bool found2;

	static const RSIDs  rsid_ids_1[];
	static const int rsid_ids_size1;
	static const int Squares[];
	static const int indices[];

	static const RSIDs  rsid_ids_2[];
	static const int rsid_ids_size2;

	double rsid_secondary_time_out;

	int hamming_resolution;

// Span of FFT bins, in which the RSID will be searched for
	int		nBinLow;
	int		nBinHigh;

	float			aInputSamples[RSID_ARRAY_SIZE * 2];
	rs_fft_type		fftwindow[RSID_ARRAY_SIZE];
	rs_cpx_type		aFFTcmplx[RSID_ARRAY_SIZE];
	rs_fft_type		aFFTAmpl[RSID_FFT_SIZE];

	g_fft<rs_fft_type>		*rsfft;

	bool	bPrevTimeSliceValid;
	int		iPrevDistance;
	int		iPrevBin;
	int		iPrevSymbol;

	int		fft_buckets[RSID_NTIMES][RSID_FFT_SIZE];

	bool	bPrevTimeSliceValid2;
	int		iPrevDistance2;
	int		iPrevBin2;
	int		iPrevSymbol2;

// resample
	SRC_STATE* 	src_state;
	SRC_DATA	src_data;
	int			inptr;
	static long	src_callback(void* cb_data, float** data);

// transmit
	double	*outbuf;
	size_t  symlen;
	unsigned short rmode;
	unsigned short rmode2;

private:
	void	Encode(int code, unsigned char *rsid);
	void	search(void);
	void	setup_mode(int m);
	void	set_setting(const char *name, int value);
	void	set_setting(const char *name, bool value);

	// The host's settings: read, and written when an RSID names an RTTY,
	// DominoEX, Olivia or Contestia variant (as fldigi's progdefaults was).
	simpledigi::SettingsStore &cfg;
	// The modem RSID listens beside, where what it hears is reported, and
	// where its tones go: the host's (host/listener.h).
	const simpledigi::ListenerContext &lc;
	void	heard(int mode, int freq, bool eot, bool switch_requested);
	// Set by standalone(): this detector listens beside no modem.
	double	alone_rate = 0;
	std::function<void(int, int, bool, bool)> alone_heard;
	void	tx_write(double *buf, size_t n);
	void	log_line(int level, const char *func, const char *fmt, ...)
#ifdef __GNUC__
		__attribute__((format(printf, 4, 5)))
#endif
		;

	void	CalculateBuckets(const rs_fft_type *pSpectrum, int iBegin, int iEnd);
	inline int		HammingDistance(int iBucket, unsigned char *p2);
	bool	search_amp( int &bin_out, int &symbol_out, unsigned char *pcode_table );
	void	apply ( int iBin, int iSymbol, int extended );

public:
	// Both must outlive it. The host sets listener.modem before the first
	// receive() or send().
	cRsId(simpledigi::SettingsStore &settings, const simpledigi::ListenerContext &listener);
	~cRsId();
	// The modes that send an RSID: fldigi's default, every mode but CW,
	// BPSK31 and RTTY (fldigi's setting rsid_tx_modes, not in the engine's
	// settings).
	std::bitset<NUM_MODES> tx_modes;
	// A detector beside no modem: the host's extra channels of an IQ window,
	// which hear the parts of the window the decoder's channel does not.
	// Audio comes at `samplerate`, the whole of it is searched whatever
	// rsidWideSearch says, nothing is reversed, no setting is changed, and
	// what is heard goes to `fn` (mode, audio frequency, end of
	// transmission, switch requested) in place of the listener's sink.
	void	standalone(double samplerate, std::function<void(int, int, bool, bool)> fn);
	void	reset();
	void	receive(const float* buf, size_t len);
	void	send(bool postidle);
	void	send_eot();
	bool	assigned(trx_mode mode);

};

#endif
