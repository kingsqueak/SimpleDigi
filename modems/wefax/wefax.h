// ----------------------------------------------------------------------------
// Copyright (C) 2014
//              David Freese, W1HKJ
//              Remi Chateauneu
//
// This file is part of fldigi
//
// fldigi is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation; either version 3 of the License, or
// (at your option) any later version.
//
// fldigi is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.
// ----------------------------------------------------------------------------

#ifndef _WEFAX_H
#define _WEFAX_H

#include <string>
#include <vector>

#include "globals.h"
#include "modem_base.h"
#include "wefax_settings.h"

class fax_implementation ;

class wefax : public simpledigi::ModemBase {
	// The demodulator and modulator; it reaches the context through this class.
	friend class fax_implementation ;
	fax_implementation * m_impl ;

	WefaxSettings cfg;

	/// Half the shift (fldigi: the file's fm_deviation, one for every fax modem).
	int m_fm_deviation = 400;
	void set_shift(void);

	// The carrier the host set with set_freq(). AFC searches around it: it
	// was the waterfall's carrier, which the modem's own moves (to
	// WEFAX_Center when receiving starts, and AFC's) left where it was.
	double m_tuned_hz = 1900;
	void own_set_freq(double);

	bool	m_abortxmt;

	// The record of a received fax (fldigi: a cQsoRec for its logbook): it is
	// a wefax.log message when WEFAX_AdifLog is on.
	std::string m_qso_notes;
	double      m_qso_freq = 0;

	// A received fax, line by line (wefax-pic.cxx).
	int m_rx_width = 0;           // pixels a line
	int m_rx_row = -1;            // line being filled; -1: no fax open
	int m_rx_rows = 0;            // lines handed on in this fax
	std::vector<unsigned char> m_rx_line;
	void fax_rx_start(void);
	void fax_rx_flush(void);
	void fax_rx_end(void);

	// The picture being sent, RGB (send_picture).
	std::vector<unsigned char> m_xmtimg;

	// rx_process: the estimate of samples lost (fldigi: statics).
	static const int avg_buf_size = 256 ;
	int    m_idx = 0 ;
	double m_buf_tim[avg_buf_size];
	int    m_buf_len[avg_buf_size];

	/// Non-copiable object.
	wefax ();
	wefax ( const wefax & );
	wefax & operator=( const wefax & );

	/// True when Abort (or anything else) ended the transmission.
	bool tx_aborted() const { return ctx.tx_audio && ctx.tx_audio->aborted(); }
	/// fldigi's log name of the mode (the registry row's).
	const char * log_name(void) const ;
	/// fldigi's LOG_INFO and the rest: a line for the modem's log.
	void logf(int level, const char * func, const char * fmt, ...)
#if defined(__GNUC__)
		__attribute__((format(printf, 4, 5)))
#endif
		;

	// fldigi's wefax_pic class (its fax windows), what is left of it (wefax-pic.cxx).
	void update_rx_pic_bw(unsigned char data, int pos);
	void resize_rx_viewer(int width_img);
	void abort_rx_viewer(void);
	void save_image(const std::string & fil_name, const std::string & extra_comments);

protected:
	void own_settings(const simpledigi::SettingDecl *&decls, int &n, void *&obj) override;

public:
	wefax (trx_mode md, const simpledigi::ModemContext &context);
	virtual ~wefax ();
	void init() override;
	void rx_init() override;
	void tx_init() override;
	void restart() override {};
	void settings_changed() override;
	int  rx_process(const double *buf, int len) override;
	int  tx_process() override;
	void shutdown() override;
	int  tx_time( int nb_bytes ) const ;
	bool is_tx_finished( int ix_sample, int nb_sample, const char * msg );

	/// A picture to send, RGB: sent in grey at the fax width, as fldigi's
	/// send window and XML-RPC did with a file (reading files is the host's).
	bool send_picture(const unsigned char *rgb, int w, int h, bool grey) override;
	/// Any size: each row is stretched over one fax line, one line a row.
	bool accepts_picture(int w, int h) const override { return w > 0 && h > 0; }

	void skip_apt(void);
	void skip_phasing(bool auto_center);
	void end_reception(void);

	void set_tx_parameters(
		int the_lpm,
		const unsigned char * xmtpic_buffer,
		bool is_color,
		int img_w,
		int img_h );

	void set_tx_abort_flag(void)
	{
		m_abortxmt = true ;
	}

	/// Whether reading without end, or apt/phasing/stop.
	void set_rx_manual_mode( bool manual_flag );

	void set_lpm();

	/// Returns a filename matching current image properties.
	std::string suggested_filename(void) const ;

	/// Called before loading/sending an image.
	void qso_rec_init(void);

	/// Called when transmitting/receiving is finished.
	void qso_rec_save(void);

	void set_freq(double) override;

	/// Helper string indicating the internal state of the wefax engine.
	std::string state_string(void) const;

	// fldigi's XML-RPC file queue (put_received_file, get_received_file,
	// send_file) and its transmit lock are gone: there is no XML-RPC here,
	// files are the host's, and the host transmits.
};

#endif
