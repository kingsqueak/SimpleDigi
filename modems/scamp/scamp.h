// ----------------------------------------------------------------------------
// scamp.h  --  SCAMP modem
//
// Copyright (C) 2012
//		Dave Freese, W1HKJ
//		Stefan Fendt, DL1SMF
//      Daniel Marks, KW4TI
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

#ifndef _SCAMP_H
#define _SCAMP_H

#include <iostream>

#include "complex.h"
#include "modem_base.h"
#include "globals.h"
#include "filters.h"
#include "fftfilt.h"

#include "scamp_protocol.h"
#include "scamp_settings.h"

#define	SCAMP_SampleRate	8000

#define MAXPIPE			1024

#define dispwidth 100

#define SCAMP_TRANSBUFFER_MAX 1536
#define SCAMP_CIRCBUFFER_MAX 1536
#define SCAMP_SAMPLE_COUNT_CHECK_RATE 500

class scamp : public simpledigi::ModemBase {
public:

private:
    SCAMP_protocol scamp_protocol;
 
	double transbuffer[SCAMP_TRANSBUFFER_MAX];
    double transmit_phase;
 
    double symbol_freq_offset;
    double scamp_fsk_mode;
    
    double circbuffer1_ac_re;
    double circbuffer1_ac_im;
    double circbuffer1_re[SCAMP_CIRCBUFFER_MAX];
    double circbuffer1_im[SCAMP_CIRCBUFFER_MAX];
    double circbuffer2_ac_re;
    double circbuffer2_ac_im;
    double circbuffer2_re[SCAMP_CIRCBUFFER_MAX];
    double circbuffer2_im[SCAMP_CIRCBUFFER_MAX];
    int circbuffer_samples;
    double transmit_scale;
    int sample_count;
    int sample_count_check;
    double shift;
    double channel_bandwidth;
    double mode_bandwidth;
    double shift_freq;
    double circ_phase;
    double carrier_phase;
    int circbuffer_head_tail;

	double sigpwr;
	double noisepwr;

	ScampSettings cfg;
	void own_settings(const simpledigi::SettingDecl *&decls, int &n, void *&obj) override;

	char msg1[20];		// once a file static of scamp.cxx

	void Metric();

    void send_frame(uint32_t frame);

public:
	scamp(trx_mode mode, const simpledigi::ModemContext &context);
	void init() override;
	void rx_init() override;
	void tx_init() override;
	void restart() override;
	void reset_filters();
	int rx_process(const double *buf, int len) override;
	int tx_process() override;

	void searchDown() override;
	void searchUp() override;
};

#endif
