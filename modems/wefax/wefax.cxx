// ---------------------------------------------------------------------
// wefax.cxx  --  Weather Fax modem
//
// Copyright (C) 2019
//		Remi Chateauneu, F4ECW
//		David Freese, W1HKJ
//
// This file is part of fldigi.  Adapted from code contained in HAMFAX source code
// distribution.
//  Hamfax Copyright (C) Christof Schmitt
//
// fldigi is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation; either version 2 of the License, or
// (at your option) any later version.
//
// fldigi is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.
// ---------------------------------------------------------------------

#include <config.h>

#include <unistd.h>
#include <cstdlib>
#include <sstream>
#include <iostream>
#include <fstream>
#include <iomanip>
#include <cstring>
#include <valarray>
#include <cmath>
#include <cstddef>
#include <queue>
#include <map>
#include <libgen.h>

#include <cstdarg>
#include <cassert>
#include <algorithm>

#include "gettext.h"
#include "wefax.h"

#include "misc.h"
#include "filters.h"

// SimpleDigi: fldigi's log macros (debug.h). LOG_VERBOSE and LOG_DEBUG lines
// never passed fldigi's log level (INFO): they stay where they were and do
// nothing. The others go to the modem's log with their text and function
// name, through logf(), which the modem and its implementation both have.
#define LOG_VERBOSE(...) ((void)0)
#define LOG_DEBUG(...)   ((void)0)
#define LOG_INFO(...)    logf(simpledigi::EventSink::LOG_INFO, __func__, __VA_ARGS__)
#define LOG_WARN(...)    logf(simpledigi::EventSink::LOG_WARN, __func__, __VA_ARGS__)
#define LOG_ERROR(...)   logf(simpledigi::EventSink::LOG_ERROR, __func__, __VA_ARGS__)

// fldigi's strformat (strutil.h): printf into a string.
static std::string strformat(const char *fmt, ...)
#if defined(__GNUC__)
	__attribute__((format(printf, 1, 2)))
#endif
	;
static std::string strformat(const char *fmt, ...)
{
	char buf[1024];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(buf, sizeof buf, fmt, ap);
	va_end(ap);
	return buf;
}

// The lines a minute the settings wefax_lpm_576 and wefax_lpm_288 choose
// from (fldigi: all_lpm_values, in its fax windows' file).
struct LPM_VALUES {
	int          m_value ;
	const char * m_label ;
};
static const LPM_VALUES all_lpm_values[] = {
	{ 240, "240" },
	{ 120, "120" },
	{  90,  "90" },
	{  60,  "60" },
};
// SimpleDigi: an index out of range read past the table; it is 120 now.
static int lpm_at(int index)
{
	if (index < 0 || index >= (int)(sizeof all_lpm_values / sizeof *all_lpm_values)) index = 1;
	return all_lpm_values[index].m_value;
}

// ---------------------------------------------------------------------
//
// ---------------------------------------------------------------------

// fldigi: the text went to LOG_DEBUG (put_status commented out), which its
// log level left out. SimpleDigi: it is not made at all.
#define PUT_STATUS(A) {}

// ---------------------------------------------------------------------
// Core of the code taken from Hamfax.
// ---------------------------------------------------------------------

/// No reasonable FIR filter should have more coefficients than that.
#define MAX_FILT_SIZE 256

struct fir_coeffs
{
	const char * _name ;
	int          _size ;
	const double _coefs[MAX_FILT_SIZE];
};

// Narrow, middle and wide fir low pass filter from ACfax
static const fir_coeffs input_filters[] = {
{ _("Narrow"), 65,
{
  0.000495,  0.000684,  0.000885,  0.00109,   0.00128,  
  0.00141,   0.00142,   0.00124,   0.000793,  2.94e-05,  
 -0.00108,  -0.00251,  -0.0042,   -0.00602,  -0.00778,  
 -0.00925,  -0.0101,   -0.0102,   -0.00909,  -0.00664,  
 -0.00267,   0.00289,   0.01,      0.0185,    0.0281,  
  0.0383,    0.0488,    0.059,     0.0682,    0.0761,  
  0.0821,    0.0858,    0.0871,    0.0858,    0.0821,  
  0.0761,    0.0682,    0.059,     0.0488,    0.0383,  
  0.0281,    0.0185,    0.01,      0.00289,  -0.00267,  
 -0.00664,  -0.00909,  -0.0102,   -0.0101,   -0.00925,  
 -0.00778,  -0.00602,  -0.0042,   -0.00251,  -0.00108,  
  2.94e-05,  0.000793,  0.00124,   0.00142,   0.00141,  
  0.00128,   0.00109,   0.000885,  0.000684,  0.000495
} },
{ _("Medium"), 65,
{
 -0.000795, -0.000779, -0.000698, -0.000517, -0.000195,  
  0.000303,  0.000982,  0.0018,    0.00267,   0.00343,  
  0.00389,   0.00383,   0.00306,   0.00144,  -0.00102,  
 -0.0042,   -0.0078,   -0.0114,   -0.0143,   -0.0159,  
 -0.0156,   -0.0127,   -0.00695,   0.00188,   0.0136,  
  0.0277,    0.0434,    0.0596,    0.0752,    0.0889,  
  0.0997,    0.106,     0.109,     0.106,     0.0997,  
  0.0889,    0.0752,    0.0596,    0.0434,    0.0277,  
  0.0136,    0.00188,  -0.00695,  -0.0127,   -0.0156,  
 -0.0159,   -0.0143,   -0.0114,   -0.0078,   -0.0042,  
 -0.00102,   0.00144,   0.00306,   0.00383,   0.00389,  
  0.00343,   0.00267,   0.0018,    0.000982,  0.000303,  
 -0.000195, -0.000517, -0.000698, -0.000779, -0.000795
} },
{ _("Wide"),   65,
{
  0.000716,  0.000844,  0.000845,  0.000668,  0.000259,  
 -0.000402, -0.00126,  -0.00216,  -0.00284,  -0.003,  
 -0.00234,  -0.00073,   0.00175,   0.0047,    0.00747,  
  0.00922,   0.00911,   0.00655,   0.00143,  -0.00575,  
 -0.0138,   -0.0209,   -0.025,    -0.0241,   -0.0167,  
 -0.00203,   0.0193,    0.0457,    0.0743,    0.102,  
  0.125,     0.14,      0.145,     0.14,      0.125,  
  0.102,     0.0743,    0.0457,    0.0193,   -0.00203,  
 -0.0167,   -0.0241,   -0.025,    -0.0209,   -0.0138,  
 -0.00575,   0.00143,   0.00655,   0.00911,   0.00922,  
  0.00747,   0.0047,    0.00175,  -0.00073,  -0.00234,  
 -0.003,    -0.00284,  -0.00216,  -0.00126,  -0.000402,  
  0.000259,  0.000668,  0.000845,  0.000844,  0.000716
} }
};

static const size_t nb_filters = sizeof(input_filters)/sizeof(input_filters[0]); ;

/// This contains all possible reception filters.
class fir_filter_pair_set : public std::vector< C_FIR_filter > {
	/// This, because C_FIR_filter cannot be copied.
	fir_filter_pair_set(const fir_filter_pair_set &);
	fir_filter_pair_set & operator = (const fir_filter_pair_set &);

public:
	// SimpleDigi: filters_list(), the names for fldigi's filter menu, is gone.

	fir_filter_pair_set() {
		/// Beware that C_FIR_filter cannot be copied with its content.
		resize(nb_filters);
		for(size_t ix_filt = 0 ; ix_filt < nb_filters ; ++ix_filt) {
			// Same filter for real and imaginary.
			const fir_coeffs * ptr_filt = input_filters + ix_filt ;
			// init() should take const double pointers.
			operator[](ix_filt).init(ptr_filt->_size, 1,
					const_cast< double * >(ptr_filt->_coefs),
					const_cast< double * >(ptr_filt->_coefs));
		}
	}
}; // fir_filter_pair_set

/// Speed-up of trigonometric calculations.
template <class T> class lookup_table {
	T    * m_table;
	size_t m_table_size;
	size_t m_next;
	size_t m_increment;

	/// No default constructor because it would invalidate the buffer pointer.
	lookup_table();
	lookup_table(const lookup_table &);
	lookup_table & operator = (const lookup_table &);
public:
	lookup_table(const size_t N)
	: m_table_size(N), m_next(0), m_increment(0) {
		assert(N != 0);
		/// If no more memory, an exception will be thrown.
		m_table = new T[m_table_size];
	}

	~lookup_table(void) {
		delete[] m_table;
	}

	T& operator[](size_t i) {
		return m_table[i];
	}

	void set_increment(size_t i) {
		m_increment = i;
	}

	T next_value(void) {
		m_next+=m_increment;
		if (m_next>=m_table_size) {
			m_next%=m_table_size;
		}
		return m_table[m_next];
	}

	size_t size(void) const {
		return m_table_size;
	}

	void reset(void) {
		m_next = 0;
	}
}; // lookup_table

typedef enum {
	RXAPTSTART,
	RXAPTSTOP,
	RXPHASING,
	RXIMAGE,
	TXAPTSTART,
	TXPHASING,
	ENDPHASING,
	TXIMAGE,
	TXAPTSTOP,
	TXBLACK,
	IDLE } fax_state;

static const char * state_to_str(fax_state a_state)
{
	switch(a_state) {
		case RXAPTSTART : return _("APT reception start");
		case RXAPTSTOP  : return _("APT reception stop");
		case RXPHASING  : return _("Phasing reception");
		case RXIMAGE    : return _("Receiving");
		case TXAPTSTART : return _("APT transmission start");
		case TXAPTSTOP  : return _("APT stop");
		case TXPHASING  : return _("Phasing transmission");
		case ENDPHASING : return _("End phasing");
		case TXIMAGE    : return _("Sending image");
		case TXBLACK    : return _("Sending black");
		case IDLE       : return _("Idle");
	}
	return "UNKNOWN";
};

/// TODO: This should be hidden to this class.
static const int bytes_per_pixel = 3;

#define IOC_576 576
#define IOC_288 288

/// Index of correlation to image width.
static int ioc_to_width(int ioc)
{
	return ioc * M_PI ;
};

/// Used by bandwidth. Standard shift is 800 Hz, so deviation is 400 Hz.
/// Deutsche Wetterdienst (DWD) shift is 850 Hz.
/// SimpleDigi: fm_deviation() was a file static, one for every fax modem; it
/// is the modem's now (wefax::m_fm_deviation, fm_deviation() below).

#define GARBAGE_STR "garbage"

class fax_implementation {
	wefax * m_ptr_wefax ;  // Points to the modem of which this is the implementation.
	fax_state m_rx_state ; // RXPHASING, RXIMAGE etc...
	bool  rx_state_changed;
	int m_sample_rate;     // Set at startup: 8000, 11025 etc...
	int m_current_value;   // Latest received pixel value.
	bool m_apt_high;
	int m_apt_trans;       // APT low-high transitions
	int m_apt_count;       // samples counted for m_apt_trans
	int m_apt_start_freq;  // Standard APT frequency. Set at startup.
	int m_apt_stop_freq;   // Standard APT frequency.
	bool m_phase_high;     // When state=RXPHASING
	int m_curr_phase_len;  // Counts the len of the image band used for phasing
	int m_curr_phase_high; // Counts the len of the white part of the phasing image band.
	int m_curr_phase_low;  // Counts the len of the black part of the phasing image band.
	int m_phase_lines;
	int m_num_phase_lines;
	int m_phasing_calls_nb;// Number of calls to decode_phasing for the current image.
	double m_lpm_img;      // Lines per minute.
	double m_lpm_sum_rx;   // Sum of the latest LPM values, when RXPHASING.
	int m_default_lpm;     // 120 for WEFAX_576, 60 for WEFAX_288.
	int m_img_width;       // Calculated with IOC=576 or 288.
	int m_img_sample;      // Current received samples number when in RXIMAGE.
	int m_last_col;        // Current col based on samples number, decides to set a pixel when changes.
	int m_pixel_val;       // Accumulates received samples, then averaged to set a pixel.
	int m_pix_samples_nb;  // Number of samples read for the next pixel, and current column. About 4 if 11025 Hz.
	bool m_img_color;      // Whether this is a color image or not.
	fax_state m_tx_state;  // Modem state when transmitting.
	int m_tx_phasing_lin;  // Nb of phasing lines sent when transmitting an image.
	int m_start_duration;  // Number of seconds for sending ATP start.
	int m_stop_duration;   // Number of seconds for sending APT stop.
	int m_img_tx_cols = 0; // Number of columns when transmitting. (SimpleDigi: initialised)
	int m_img_tx_rows = 0; // Number of rows when transmitting.
	int m_carrier;         // Normalised fax carrier frequency. Should be identical to modem::get_freq().
	int m_fax_pix_num;     // Index of current pixel in received image.
	const unsigned char * m_xmt_pic_buf = 0 ; // Bytes to send. Number of pixels by three.
	bool m_manual_mode ;   // Tells whether everything is read, or apt+phasing detection.

	/// The number of samples sent for one line. The LPM is given by the GUI. Typically 5512.
	double m_smpl_per_lin ;// Recalculated each time m_lpm_img is updated.

	double deviation_ratio;

	// At the moment, never found an example where it should be negated.
	static const bool m_phase_inverted = false;

	/// SimpleDigi: one set for each modem (fldigi: one for all, static; a
	/// filter keeps the samples it has seen).
	fir_filter_pair_set m_rx_filters ;

	/// These are used for transmission.
	lookup_table<double> m_dbl_sine;
	lookup_table<double> m_dbl_cosine;
	lookup_table<double> m_dbl_arc_sine;

	/// Stores a result based on the previous received sample.
	double m_i_fir_old;
	double m_q_fir_old;
	cmplx currz;
	cmplx prevz;

	void decode(const int* buf, int nb_samples);

	/// Used for transmission.
	lookup_table<short> m_short_sine;

	/// This evaluates the average and standard deviation of the current image,
	// using the histogram.
	class statistics {
		static const size_t m_sz = 256 ;
		int m_hist[m_sz];
		mutable double m_avg ;
		mutable double m_dev ;

	public:
		void add_bw(int pix_val) {
			pix_val = pix_val < 0 ? 0 : pix_val > 255 ? 255 : pix_val ;
			m_hist[ pix_val ]++;
		}
		void calc() const {
			m_avg = 0.0;
			int sum = 0 ;
			int sum_vals = 0 ;
			for(size_t i = 0; i < m_sz; ++ i) {
				int weight = m_hist[i];
				sum_vals +=  i * weight ;
				sum += weight ;
			}
			if (sum == 0) {
				m_avg = 0.0 ;
				m_dev = 0.0 ;
				return ;
			}
			m_avg = sum_vals / sum ;

			double sum_dlt_pwr2 = 0.0 ;
			for(size_t i = 0; i < m_sz; ++ i) {
				int weight = m_hist[i];
				double val = i - m_avg ;
				sum_dlt_pwr2 += val * val * weight ;
			}
			m_dev = sqrt(sum_dlt_pwr2 / sum);
		}
		double average() const { return m_avg; }
		double stddev() const { return m_dev; };
		void reset() {
			std::fill(m_hist, m_hist + m_sz, 0);
		}
	};

	statistics m_statistics ;

	// SimpleDigi: fldigi's statics, one set for each modem (they were shared
	// by every fax modem in the program). Each function names its own as it
	// did, by reference; they start as the statics did.
	mutable double m_avg_pwr_noise = 0.0 ;       // power_usb_noise ...
	mutable double m_avg_pwr_apt_start = 0.0 ;
	mutable double m_avg_pwr_phasing = 0.0 ;
	mutable double m_avg_pwr_image = 0.0 ;
	mutable double m_avg_pwr_black = 0.0 ;
	mutable double m_avg_pwr_apt_stop = 0.0 ;    // ... power_usb_apt_stop
	mutable bool   m_shift_is_init = false ;     // correlation_shift
	mutable size_t m_shift_histogram[100] = {};
	mutable size_t m_shift_nb_calls = 0 ;
	mutable fax_state m_stable_state = IDLE ;    // correlation_state
	mutable double m_last_corr_avg = 0.0 ;
	size_t m_cnt_upd = 0 ;                       // correlation_update
	mutable int    m_afc_prev_row = -1 ;         // process_afc
	mutable int    m_afc_total_img_rows = 0 ;
	mutable int    m_afc_stable_carrier = 0 ;
	mutable double m_afc_median_freqs[20] = {};
	mutable int    m_afc_nb_median_freqs = 0 ;
	mutable long long m_afc_stable_rfcarrier = 0 ;
	mutable bool   m_afc_prev_was_right = true ;
	int m_apt_curr_freq = 0 ;                    // decode_apt
	int m_apt_cr_1_freq = 0 ;
	int m_apt_cr_2_freq = 0 ;
	int m_apt_cr_3_freq = 0 ;
	size_t m_phasing_count = 0 ;                 // decode_phasing
	int    m_phasing_history[16] = {};

	// ---- the context, through the modem (fldigi: globals) -----------------
	const WefaxSettings & cfg(void) const { return m_ptr_wefax->cfg; }
	int fm_deviation(void) const { return m_ptr_wefax->m_fm_deviation; }
	double power_density(double f, double bw) const {
		const simpledigi::Spectrum * sp = m_ptr_wefax->ctx.spectrum;
		return sp ? sp->power_density(f, bw) : 0.0 ;
	}
	/// AFC: the strongest place in each band, around the carrier the host set.
	double power_density_maximum(int bw_nb, const int (*bw)[2]) const {
		const simpledigi::Spectrum * sp = m_ptr_wefax->ctx.spectrum;
		double centre = (double)lround(m_ptr_wefax->m_tuned_hz);
		return sp ? sp->peak(centre, bw_nb, bw) : centre ;
	}
	/// The width of the spectrum, Hz (fldigi: the waterfall's IMAGE_WIDTH).
	int span_hz(void) const {
		const simpledigi::Spectrum * sp = m_ptr_wefax->ctx.spectrum;
		return sp ? sp->span_hz() : 0 ;
	}
	/// The radio's dial, Hz (fldigi: the waterfall's rfcarrier()).
	long long rfcarrier(void) const {
		const simpledigi::Spectrum * sp = m_ptr_wefax->ctx.spectrum;
		return sp ? (long long)sp->dial_hz() : 0 ;
	}
	void put_Status1(const char * msg) { m_ptr_wefax->put_Status1(msg); }
	void put_Status2(const char * msg) { m_ptr_wefax->put_Status2(msg); }
	void logf(int level, const char * func, const char * fmt, ...) const
#if defined(__GNUC__)
		__attribute__((format(printf, 4, 5)))
#endif
	{
		char msg[512];
		va_list ap;
		va_start(ap, fmt);
		vsnprintf(msg, sizeof msg, fmt, ap);
		va_end(ap);
		m_ptr_wefax->log(level, func, msg);
	}

	fax_implementation();

	/// Needed when starting image reception, after phasing.
	void reset_counters(void) {
		m_last_col       = 0 ;
		m_fax_pix_num    = 0 ;
		m_img_sample     = 0;
		m_pix_samples_nb = 0;
	}

	// These counters used for phasing.
	void reset_phasing_counters() {
		m_lpm_sum_rx = 0;
		m_phasing_calls_nb = 0 ;
		m_phase_high = m_current_value >= 128 ? true : false;
		m_curr_phase_len = m_curr_phase_high = m_curr_phase_low = 0;
		m_phase_lines = m_num_phase_lines = 0;
	}

	/// Called at init time or when the carrier changes.
	void reset_increments(void) {
		/// This might happen at startup. Not a problem.
		if (m_sample_rate == 0) {
			return;
		}
		m_dbl_sine.set_increment(m_dbl_sine.size()*m_carrier/m_sample_rate);
		m_dbl_cosine.set_increment(m_dbl_cosine.size()*m_carrier/m_sample_rate);
		m_dbl_sine.reset();
		m_dbl_cosine.reset();

		m_short_sine.reset();
	}

public:

	trx_mode wefax_mode;

	fax_implementation(int fax_mode, wefax * ptr_wefax);
	void init_rx(int the_smpl_rate);
	void skip_apt_rx(void);
	void skip_phasing_to_image_save(const std::string & comment);
	void skip_phasing_to_image(bool auto_center);
	void skip_phasing_rx(bool auto_center);
	void end_rx(void);
	void rx_new_samples(const double* audio_ptr, int audio_sz);
        void init_tx(int the_smpl_rate);
	void modulate(const double* buffer, int n);
	void tx_params_set(
		int the_lpm,
		const unsigned char * xmtpic_buffer,
		bool is_color,
		int img_w,
		int img_h);
	bool trx_do_next(void);
	void tx_apt_stop(void);
	// SimpleDigi: a picture is set and may be sent; tx_clear() forgets it
	// after each transmission, so the next needs a picture of its own.
	bool tx_ready(void) const { return m_xmt_pic_buf && m_img_tx_cols > 0 && m_img_tx_rows > 0; }
	void tx_clear(void) { m_xmt_pic_buf = 0; m_img_tx_cols = m_img_tx_rows = 0; }

	double carrier(void) const {
		return m_carrier ;
	}

	/// The trigo tables have an increment which depends on the carrier frequency.
	void set_carrier(double freq) {
		m_carrier = freq ;
		reset_increments();
	}

	int fax_width(void) const {
		return m_img_width ;
	}

	/// When set, starts receiving faxes without interruption other than manual.
	void manual_mode_set(bool manual_flag) {
		m_manual_mode = manual_flag ;
	}

	/// Called by the GUI.
	bool manual_mode_get(void) const {
		return m_manual_mode ;
	}

	int lpm_to_samples(int the_lpm) const {
		return m_sample_rate * 60.0 / the_lpm ;
	}

	void set_mode( trx_mode m) { wefax_mode = m; }

	/// Called by the GUI.
	void lpm_set() {
		int index = 0;
		switch(wefax_mode) {
			case MODE_WEFAX_576:
				index = cfg().wefax_lpm_576;
				break;
			case MODE_WEFAX_288:
				index = cfg().wefax_lpm_288;
				break;
		}
		m_lpm_img = lpm_at(index);
		m_smpl_per_lin = lpm_to_samples(m_lpm_img);
//std::cout << (wefax_mode == MODE_WEFAX_576 ? "wefax 576" : "wefax 288") << ", LPM: " << m_lpm_img << ", index: " << index << std::endl;
	}

	/// This generates a filename based on the frequency, current time, internal state etc...
	std::string generate_filename(const char *extra_msg) const ;

	const char * state_rx_str(void) const {
		return state_to_str(m_rx_state);
	}

	/// Returns a string telling the state. Informational purpose.
	std::string state_string(void) const {
		std::stringstream result ;
		result	<< "tx:" << state_to_str(m_tx_state)
			<< " "
			<< "rx:" << state_to_str(m_rx_state);
		return result.str();
	};

private:
	/// Centered around the frequency.
	double power_usb_noise(void) const {
		double & avg_pwr = m_avg_pwr_noise ;
		double pwr = power_density(m_carrier, 2 * fm_deviation()) + 1e-10;
		return decayavg(avg_pwr, pwr, 25);//10);
	}

	/// This evaluates the power signal when APT start frequency. This frequency pattern
	/// can be observed on the waterfall.
	double power_usb_apt_start(void) const {
		double & avg_pwr = m_avg_pwr_apt_start ;
		/// Value approximated by watching the waterfall.
		double pwr = power_density(m_apt_start_freq, 10);
		return decayavg(avg_pwr, pwr, 10);
	}

	/// Estimates the signal power when the phasing signal is received.
	double power_usb_phasing(void) const {
		double & avg_pwr = m_avg_pwr_phasing ;
		/// Rough estimate based on waterfall observation.
		static const int bandwidth_phasing = 1 ;
		double pwr = power_density(m_carrier - fm_deviation(), bandwidth_phasing);
		return decayavg(avg_pwr, pwr, 10);
	}

	/// There is some power at m_carrier + fm_deviation() but this is neglictible.
	double power_usb_image(void) const {
		double & avg_pwr = m_avg_pwr_image ;
		/// This value is obtained by watching the waterfall.
		static const int bandwidth_image = 100 ;
		double pwr = power_density(m_carrier + fm_deviation(), bandwidth_image);
		return decayavg(avg_pwr, pwr, 10);
	}

	/// Hambourg Radio sends a constant freq which looks like an image.
	/// We eliminate it by comparing with a black signal.
	/// If this is a real image, bith powers will be close.
	/// If not, the image is very important, but not the black.
	/// TODO: Consider removing this, because it is not used.
	double power_usb_black(void) const {
		double & avg_pwr = m_avg_pwr_black ;
		/// This value is obtained by watching the waterfall.
		static const int bandwidth_black = 20 ;
		double pwr = power_density(m_carrier - fm_deviation(), bandwidth_black);
		return decayavg(avg_pwr, pwr, 10);
	}

	/// Evaluates the signal power for APT stop frequency.
	double power_usb_apt_stop(void) const {
		double & avg_pwr = m_avg_pwr_apt_stop ;
		/// This value is obtained by watching the waterfall.
		double pwr = power_density(m_apt_stop_freq, 10);
		return decayavg(avg_pwr, pwr, 10);
	}

	/// This evaluates the signal/noise ratio for some specific bandwidths.
	class fax_signal {
		const fax_implementation * _ptr_fax ;
		int                        _cnt ; /// The value can be reused a couple of times.

		double                     _apt_start ;
		double                     _phasing ;
		double                     _image ;
		double                     _black ;
		double                     _apt_stop ;

		fax_state                  _state ; /// Deduction made based on signal power.
		const char *               _text;
		const char *               _stop_code;

		/// Finer tests can be added. These are all rule-of-thumb values based
		/// on observation of real signals.
		/// TODO: Adds a learning mode using the Hamfax detector to train the signal-based one.
		void set_state(void) {
			_state = IDLE ;
			_text = _("No signal detected");
			_stop_code = "" ;

			if ((_apt_start   > 20.0) &&
				(_phasing     < 10.0) &&
				(_image       < 10.0) &&
				(_apt_stop    < 10.0)) {
				_state = RXAPTSTART ;
				_text = _("Strong APT start signal: Skip to phasing.");
			}
			if (    /// The image signal may be weak if the others signals are even weaker.
			(	(_apt_start   <  1.0) &&
				(_phasing     <  1.0) &&
				(_image       > 10.0) &&
				(_apt_stop    <  1.0)) ||
			(	(_apt_start   <  1.0) &&
				(_phasing     <  0.5) &&
				(_image       >  8.0) &&
				(_apt_stop    <  0.5)) ||
			(	(_apt_start   <  3.0) &&
				(_phasing     <  1.0) &&
				(_image       > 15.0) &&
				(_apt_stop    <  1.0))) {
				_state = RXIMAGE ;
				_text = _("Strong image signal when getting APT start: Starting phasing.");
			}
			if ((_apt_start   < 10.0) &&
				(_phasing     > 20.0) &&
				(_image       < 10.0) &&
				(_apt_stop    < 10.0)) {
				_state = RXPHASING ;
				_text = _("Strong phasing signal when getting APT start: Starting phasing.");
			}
			/// TODO: Beware that quite often, it cuts image in the middle.
			// Maybe the levels should be amended.
			if ((_apt_start   <  2.0) &
				(_phasing     <  2.0) &&
				(_image       <  2.0) &&
				(_apt_stop    >  20.0)) {
				_state = RXAPTSTOP ;
				_text = _("Strong APT stop signal: Stopping reception.");
				_stop_code = "stop";
			}

			/// Consecutive lines in a wefax image have a strong statistical correlation.
			fax_state state_corr = _ptr_fax->correlation_state(&_stop_code);
			if ((_state == RXIMAGE) || (_state == IDLE)) {
				if (state_corr == RXAPTSTOP) {
					_state = RXAPTSTOP ;
					_text = _("No significant line-to-line correlation: Reception should stop.");
				}
			}

			if ((_state == IDLE) || (_state == RXAPTSTART) || (_state == RXPHASING)) {
				if (state_corr == RXIMAGE) {
					_state = RXIMAGE ;
					_text = _("Significant line-to-line correlation: Reception should start.");
				}
			}
		}

		void recalc(void) {
			/// Adds a small value to avoid division by zero.
			double noise = _ptr_fax->power_usb_noise() + 1e-10 ;

			/// Multiplications are faster than divisions.
			double inv_noise = 1.0 / noise ;

			_apt_start = _ptr_fax->power_usb_apt_start() * inv_noise ;
			_phasing   = _ptr_fax->power_usb_phasing()   * inv_noise ;
			_image     = _ptr_fax->power_usb_image()     * inv_noise ;
			_black     = _ptr_fax->power_usb_black()     * inv_noise ;
			_apt_stop  = _ptr_fax->power_usb_apt_stop()  * inv_noise ;

			set_state();
		}

		public:
		/// This recomputes, if needed, the various signal power ratios.
		void refresh(void) {
			/// Values reevaluated every X input samples. Must be smaller
			/// than the typical audio input frames (512 samples).
			static const int validity = 1000 ;

			/// Calculated at least the first time.
			if ((_cnt % validity) == 0) {
				recalc();
			}
			/// Does not matter if wrapped beyond 2**31.
			++_cnt ;
		}

		fax_signal(const fax_implementation * ptr_fax)
		: _ptr_fax(ptr_fax)
		, _cnt(0)
		, _text(NULL) {}

		fax_state signal_state(void) const { return _state ; }
		const char * signal_text(void) const { return _text; };
		const char * signal_stop_code(void) const { return _stop_code; }

		double image_noise_ratio(void) const { return _image ; }

		/// For debugging only.
		friend std::ostream & operator<<(std::ostream & refO, const fax_signal & ref_sig) {
			refO
				<< " start=" << std::setw(10) << ref_sig._apt_start
				<< " phasing=" << std::setw(10) << ref_sig._phasing
				<< " image=" << std::setw(10) << ref_sig._image
				<< " black=" << std::setw(10) << ref_sig._black
				<< " stop=" << std::setw(10) << ref_sig._apt_stop
				<< " pwr_state=" << state_to_str(ref_sig._state);
			return refO ;
		}

		std::string to_string(void) const {
			std::stringstream tmp_strm ;
			tmp_strm << *this ;
			return tmp_strm.str();
		}
	};

	/// We tolerate a small difference between the frequencies.
	bool is_near_freq(int f1, int f2, int margin) const {
		int delta = f1 - f2 ;
		if (delta < 0) {
			delta = -delta ;
		}
		if (delta < margin) {
			return true ;
		} else {
			return false ;
		}
	}

	void save_automatic(
		const char        * extra_msg,
		const std::string & comment);

	void decode_apt(int x, const fax_signal & the_signal);
	void decode_phasing(int x, const fax_signal & the_signal);
	bool decode_image(int x);

	// SimpleDigi: fldigi's XML-RPC file queue (put_received_file,
	// get_received_file, send_file) and its transmit lock
	// (transmit_lock_acquire/release) are gone: no XML-RPC here.

	/// Maybe we could reset this buffer when we change the state so that we could
	/// use the current LPM width.
	struct corr_buffer_t : public std::vector<unsigned char> {
		unsigned char at_mod(size_t i) const {
			return operator[](i % size());
		}
		unsigned char & at_mod(size_t i) {
			return operator[](i % size());
		}
	};

	mutable corr_buffer_t m_correlation_buffer ;
	mutable double m_curr_corr_avg ; // Average line-to-line correlation for the spec'd # sampled lines.
	mutable double m_imag_corr_max ; // Max line-to-line correlation for the current image.
	mutable double m_imag_corr_min ; // Min line-to-line correlation for the current image.
	mutable int m_corr_calls_nb;

	/// Evaluates the correlation between two lines separated by line_offset pixels.
	double correlation_from_index(size_t line_length, size_t line_offset) const {
                /// This is a ring buffer.
		size_t line_length_plus_img_sample = line_length + m_img_sample ;

		int avg_pred = 0, avg_curr = 0 ;
		for(size_t i = m_img_sample ; i < line_length_plus_img_sample ; ++i) {
			int pix_pred = m_correlation_buffer.at_mod(i              );
			int pix_curr = m_correlation_buffer.at_mod(i + line_offset);
			avg_pred += pix_pred;
			avg_curr += pix_curr ;
		}
		avg_pred /= line_length;
		avg_curr /= line_length;

		/// Use integers because it is faster. Samples are chars, so no overflow possible.
		int numerator = 0, denom_pred = 0, denom_curr = 0 ;
		for(size_t i = m_img_sample ; i < line_length_plus_img_sample ; ++i) {
			int pix_pred = m_correlation_buffer.at_mod(i              );
			int pix_curr = m_correlation_buffer.at_mod(i + line_offset);
			int delta_pred = pix_pred - avg_pred ;
			int delta_curr = pix_curr - avg_curr ;
			numerator += delta_pred * delta_curr ;
			denom_pred += delta_pred * delta_pred ;
			denom_curr += delta_curr * delta_curr ;
		}
		double denominator = sqrt((double)denom_pred * (double)denom_curr);
		if (denominator == 0.0) {
			return 0.0 ;
		} else {
			return fabs(numerator / denominator);
		}
	}

	size_t correlation_shift(size_t corr_smpl_lin) const {
		bool & is_init = m_shift_is_init ;
		static const size_t max_space_echo = 100 ;

		/// Specific to the antenna and the reception, so no need to clean it up.
		size_t (& shift_histogram)[max_space_echo] = m_shift_histogram ;
		size_t & nb_calls = m_shift_nb_calls ;

		if (! is_init) {
			for(size_t i = 0; i < max_space_echo; ++i) shift_histogram[i] = 0 ;
			is_init = true ;
		}

		double tmpCorrPrev = correlation_from_index(corr_smpl_lin, 0);
		size_t local_max = 0 ;
		bool is_growing = false ;

		/// We could even start the loop later because we are not interested by small shifts.
		for(size_t i = 1 ; i < max_space_echo; i++) {
			double tmpCorr = correlation_from_index(corr_smpl_lin, i);
			bool is_growing_next = tmpCorr > tmpCorrPrev ;
			if (is_growing && (! is_growing_next )) {
				local_max = i - 1 ;
				break ;
			}
			is_growing = is_growing_next ;
			tmpCorrPrev = tmpCorr ;
		}

		if (local_max != 0) {
			++shift_histogram[local_max];
		}
		++nb_calls ;

		size_t best_shift_idx = 0 ;
		size_t biggest_shift = shift_histogram[best_shift_idx];
		if ((nb_calls > 100) && ((nb_calls % 10) == 0)) {
			for(size_t i = 0; i < max_space_echo; ++i) {
				size_t new_hist = shift_histogram[i];
				if (new_hist > biggest_shift) {
					biggest_shift = new_hist ;
					best_shift_idx = i ;
				}
			}

			LOG_VERBOSE("Shift: i = %d hist = %d", (int)best_shift_idx, (int)biggest_shift);
		}
		return best_shift_idx ;
	}

	static const int min_white_level = 128 ;

	/// Absolute value of statistical correlation between the current line and the previous one.
	/// Called once per maximum sample line.
	void correlation_calc(void) const {
		++m_corr_calls_nb;
		/// We should in fact take the smallest one, 60.
		size_t corr_smpl_lin = lpm_to_samples(m_default_lpm);
		double current_corr = correlation_from_index(corr_smpl_lin, corr_smpl_lin);

		/// This never happened, but who knows (Inaccuracy etc...)?
		if (current_corr > 1.0) {
			LOG_WARN("Inconsistent correlation:%lf", current_corr);
			current_corr = 1.0;
		}

		int crows = cfg().wefax_correlation_rows;
		if (m_corr_calls_nb < crows) {
			m_curr_corr_avg = current_corr ;
			/// The max value of the correlation must be significative (Does not take peak values).
			m_imag_corr_max = 0.0;
			m_imag_corr_min = 0.0;
		} else {
			/// Equivalent to decayavg with weight= (min_corr_lin +1)/min_corr_lin
			m_curr_corr_avg = (m_curr_corr_avg * crows + current_corr) / (crows + 1);
			m_imag_corr_max = std::max(m_curr_corr_avg, m_imag_corr_max);
			m_imag_corr_min = std::min(m_curr_corr_avg, m_imag_corr_min);
		}

		/// Debugging purpose only.
		if ((m_corr_calls_nb % 10) == 0) {
			LOG_DEBUG(
"current_corr = %lf m_curr_corr_avg = %lf m_imag_corr_max = %f m_corr_calls_nb = %d state = %s m_lpm_img = %f",
				current_corr, m_curr_corr_avg, m_imag_corr_max,
				m_corr_calls_nb, state_rx_str(), m_lpm_img);
		}
		double metric = m_curr_corr_avg * 100.0 ;
		m_ptr_wefax->display_metric(metric);
		return;
/*
static bool first = true;
if ((m_corr_calls_nb % 10) == 0) {
	if (first) {
		ofstream csv("stats.csv");
		csv << "current_corr,curr_corr_avg,imag_corr_max,corr_calls_nb,state,lpm_img,metric" << std::endl;
		first = false;
	}
	ofstream csv("stats.csv", ios::app);
	csv << 
		current_corr << "," << 
		m_curr_corr_avg << "," << 
		m_imag_corr_max << "," << 
		m_corr_calls_nb << "," << 
		state_rx_str() << "," << 
		m_lpm_img << "," << 
		metric << 
	std::endl;
	csv.close();
}
*/
	}

	/// This is called quite often. It estimates, based on the mobile
	/// average of statistical correlation between consecutive lines, whether this is a wefax
	/// signal or not.
	fax_state correlation_state(const char ** stop_code) const {
		fax_state & stable_state = m_stable_state ;

		switch(stable_state) {
			case RXAPTSTART : *stop_code = "stable_start"  ; break;
			case RXAPTSTOP  : *stop_code = "stable_stop"   ; break;
			case RXPHASING  : *stop_code = "stable_phasing"; break;
			case RXIMAGE    : *stop_code = "stable_image"  ; break;
			case IDLE       : *stop_code = "stable_idle"   ; break;
			default         : *stop_code = "unexpected"    ; break;
		}

		/// If the mobile average is not computed on enough lines, returns IDLE
		/// which means "Do not know" in this context.
		if (m_corr_calls_nb >= cfg().wefax_correlation_rows) {
			int crr_row = m_img_sample / m_smpl_per_lin ;

			/// Sometimes, we detected a Stop just after the header, and we create an image
			/// of 300 lines. This is a rule of thumb. The bad consequence is that the image
			/// would be a bit too high. This an approximate row number.
			/// On the other hand, if we read very few lines, we assume this is just noise.
			double low_corr = cfg().wefax_correlation;
			/// If high threshold, we cut images in two.
			/// If low threshold, we go on reading an image after its end if apt stop is not seen,
			/// and might read the beginning of the next image.
			if (m_curr_corr_avg < low_corr) {
				LOG_DEBUG("Setting to stop m_curr_corr_avg = %f low_corr = %f", m_curr_corr_avg, low_corr);
				*stop_code = "nocorr";
				stable_state = RXAPTSTOP ;

			/// TODO: Beware, this is sometimes triggered with cyclic parasites.
			} else if (m_curr_corr_avg > 3 * low_corr / 2) {
				stable_state = RXIMAGE ;
			} else if ((m_imag_corr_max < 0.10) && (crr_row > 200)) {
				// If the correlation was always very low for many lines,
				// this means that we started to read a wrong image, so
				// there might be a wrong tuning or the DWD constant frequency.
				// So we trash the image.
				// TODO: It is done too many times: SOMETIMES THE MESSAGE IS REPEATED HUNDREDTH.
				// crr8row continues to grow although it makes no sense.
				LOG_INFO("Flushing dummy image m_imag_corr_max = %f crr_row = %d 200 lines.",
					m_imag_corr_max, crr_row);
				static const char * const garbage_200 = GARBAGE_STR ".200";
				*stop_code = garbage_200;
				reset_afc();
				stable_state = RXAPTSTOP ;
			} else if ((m_imag_corr_max < 0.20) && (crr_row > 500)) {
				// If the max line-to-line correlation still low for a bigger image.
				LOG_INFO("Flushing dummy image m_imag_corr_max = %f crr_row = %d 500 lines.",
					m_imag_corr_max, crr_row);
				static const char * const garbage_500 = GARBAGE_STR ".500";
				*stop_code = garbage_500;
				reset_afc();
				stable_state = RXAPTSTOP ;
			} else {
				stable_state = IDLE ;
			}
		}

		/// Message for first detection.
		if ((stable_state == IDLE) && (m_corr_calls_nb == cfg().wefax_correlation_rows)) {
			double & last_corr_avg = m_last_corr_avg ;
			if (m_curr_corr_avg != last_corr_avg) {
				LOG_INFO("Correlation average %lf m_imag_corr_max = %f: Detected %s",
					m_curr_corr_avg, m_imag_corr_max, state_to_str(stable_state));
				last_corr_avg = m_curr_corr_avg ;
			}
		}

		return stable_state;
	}

	/// We compute about the same when plotting a pixel.
	void correlation_update(int the_sample) {
		size_t corr_smpl_lin = lpm_to_samples(m_default_lpm);
		size_t corr_buff_sz = 2 * corr_smpl_lin ;

		size_t & cnt_upd = m_cnt_upd ;

		if (m_correlation_buffer.size() != corr_buff_sz) {
			m_correlation_buffer.resize(corr_buff_sz, 0);
			m_curr_corr_avg = 0.0 ;
		}

		if ((cnt_upd % corr_smpl_lin) == 0) {
			correlation_calc();
		}
		++cnt_upd ;

		m_correlation_buffer.at_mod(m_img_sample) = the_sample ;

	} // correlation_update

	/// Clean trick so that we can reset internal variables of process_afc().
	void reset_afc() const {
		process_afc(true);
	}

	/// Called once for each row of input data.
	void process_afc(bool reset_afc = false) const {
		int & prev_row = m_afc_prev_row ;
		int & total_img_rows = m_afc_total_img_rows ;
		/// Audio frequency.
		int & stable_carrier = m_afc_stable_carrier ;

		static const int max_median_freqs = 20 ;
		double (& median_freqs)[ max_median_freqs ] = m_afc_median_freqs ;
		int & nb_median_freqs = m_afc_nb_median_freqs ;


		/// Rig frequency.
		long long & stable_rfcarrier = m_afc_stable_rfcarrier ;

		/// TODO: Maybe we could restrict the range of frequencies.
		if (reset_afc) {
			/// Displays the message only once.
			if (prev_row != -1) {
				LOG_DEBUG("Resetting AFC total_img_rows = %d",total_img_rows);
			}
			prev_row = -1 ;
			total_img_rows = 0 ;
			stable_carrier = 0;
			stable_rfcarrier = 0 ;
			nb_median_freqs = 0 ;
			return;
		}

		if (m_ptr_wefax->rx().afc == false) return ;

		/// The LPM might have changed, but this is very improbable.
		/// We do not know the LPM so we assume the default.
		double smpl_per_lin = lpm_to_samples(m_default_lpm);
		int crr_row = m_img_sample / smpl_per_lin ;

		if (crr_row == prev_row)
			return ;

		long long curr_rfcarr = rfcarrier() ;

		/// If the freq changed, reset the number of good lines read.
		if ((m_carrier != stable_carrier)
		||  (curr_rfcarr != stable_rfcarrier)) {
			/// Displays the messages once only.
			if (total_img_rows != 0) {
				LOG_VERBOSE("Setting m_carrier = %d curr_rfcarr = %d total_img_rows = %d",
					m_carrier, static_cast<int>(curr_rfcarr), total_img_rows);
			}
			total_img_rows = 0 ;
			stable_carrier = m_carrier ;
			stable_rfcarrier = curr_rfcarr ;
		}

		/// If we could read a big portion of an image, then no adjustment.
		if (m_rx_state == RXIMAGE) {
			/// Maybe this is a new image so last_img_rows is from the previous image.
			if (prev_row < crr_row) {
				total_img_rows += crr_row - prev_row ;
			} else {
				LOG_DEBUG("prev_crr_row = %d crr_row = %d total_img_rows = %d", prev_row, crr_row, total_img_rows);
			}
		} else {
			LOG_DEBUG("State = %s crr_row = %d", state_rx_str(), crr_row);
		}
		prev_row = crr_row ;

		/// If we could succesfully read this number of lines, it must be the right frequency.
		static const int threshold_rows = 200 ;

		/// Consider than not only we could read many lines, but also other criterias such
		/// as correlation, or if we could read apt start/stop. Otherwise, it may stabilize a useless frequency.
		if ((total_img_rows >= threshold_rows) && (m_curr_corr_avg > 0.10)) {
			if (total_img_rows == threshold_rows) {
				LOG_VERBOSE("Stable total_img_rows = %d m_curr_corr_avg = %f", total_img_rows, m_curr_corr_avg);
			}
			//If the reception is always poor for a long time restart AFC.
			stable_carrier = cfg().WEFAX_Center;
			m_ptr_wefax->own_set_freq(stable_carrier);
			return ;
		}

		/// This centers the carrier where the activity is the strongest.
		const int bw_dual[][2] = {
			{ -fm_deviation() - 50, -fm_deviation() + 50 },
			{  fm_deviation() - 50,  fm_deviation() + 50 } };
       		double max_carrier_dual = power_density_maximum(2, bw_dual);

		const int bw_right[][2] = {
			{  fm_deviation() - 50,  fm_deviation() + 50 } };
       		double max_carrier_right = power_density_maximum(1, bw_right);

		// This might have to be adjusted because DWD has all the energy on the right
		// band, but Northwood has some on the left.
		double max_carrier = 0.0 ;

		/// Maybe there is not enough room on the left.
		if (max_carrier_dual < 0.0) {
			LOG_DEBUG("Invalid AFC: Dual band = %f, right band = %f. Take right",
			max_carrier_dual, max_carrier_right);
			max_carrier = max_carrier_right - fm_deviation();
		} else
		/// Both mask detect approximately the same frequency: This is the consistent case.
		if (fabs(max_carrier_dual - max_carrier_right) < 20) {
			max_carrier = max_carrier_right - fm_deviation();
		} else
		if (max_carrier_dual < max_carrier_right) {
			LOG_DEBUG("Inconsistent AFC: Dual band = %f, right band = %f. Take right",
			max_carrier_dual, max_carrier_right);
			max_carrier = max_carrier_right - fm_deviation();
		} else
		/// Single-band mask close to the left frequency of the dual-freq mask
		if (fabs(fabs(max_carrier_dual - max_carrier_right) - 2 * fm_deviation()) < 20) {
			LOG_DEBUG("Dual band = %f instead of right band = %f. Take dual",
			max_carrier_dual, max_carrier_right);
			max_carrier = max_carrier_dual ;
		} else {
			LOG_DEBUG("Inconsistent AFC: Dual band = %f, right band = %f. Take dual.",
			max_carrier_dual, max_carrier_right);
			max_carrier = max_carrier_dual ;
		}

		/// The max power is unreachable, there might be another reason. Stay where we are.
		bool & prevWasRight = m_afc_prev_was_right ;

		/// TODO: We might find the next solution, maybe by giving to powerDensityMaximum a smaller range.
		if ((max_carrier <= fm_deviation()) || (max_carrier >= span_hz() - fm_deviation())) {
			/// Display this message once only.
			if (prevWasRight) {
				LOG_VERBOSE("Invalid max_carrier = %f", max_carrier);
			}
			prevWasRight = false ;
			return ;
		} else {
			prevWasRight = true ;
		}

		// TODO: If the correlation is below a given threshold, it might be useless to add it.
		median_freqs[ nb_median_freqs % max_median_freqs ] = max_carrier ;
		++nb_median_freqs;
		if (nb_median_freqs >= max_median_freqs) {
			std::sort(median_freqs, median_freqs + max_median_freqs);
			max_carrier = median_freqs[ max_median_freqs / 2 ];
		}

/// Do not change the frequency too quickly if an image is received.
/// Reject large excursions in carrier

		if (fabs(m_carrier - max_carrier) > 10)
			return;
		stable_carrier += 0.10*(max_carrier - stable_carrier);
		if (stable_carrier < (cfg().WEFAX_Center - 25))
			stable_carrier = cfg().WEFAX_Center;
		if (stable_carrier > (cfg().WEFAX_Center + 25))
			stable_carrier = cfg().WEFAX_Center;
		m_ptr_wefax->own_set_freq(stable_carrier);

		LOG_DEBUG("m_carrier = %f max_carrier = %f next_carr = %d", (double)m_carrier, max_carrier, stable_carrier);
	}
}; // class fax_implementation

fax_implementation::fax_implementation(int fax_mode, wefax * ptr_wefax )
	: m_ptr_wefax(ptr_wefax)
	, m_dbl_sine(8192),m_dbl_cosine(8192),m_dbl_arc_sine(256)
	, m_short_sine(8192)
{
	m_apt_stop_freq  = 450 ;
	m_img_color      = false ;
	m_tx_phasing_lin = 20 ;
	m_carrier        = cfg().WEFAX_Center ;
	m_start_duration = 5 ;
	m_stop_duration  = 5 ;
	m_manual_mode    = false ;
	m_rx_state       = IDLE ;
	m_tx_state       = IDLE ;
	m_sample_rate    = 0 ;
	reset_counters();

	int index_of_correlation ;
	/// http://en.wikipedia.org/wiki/Radiofax

	switch(fax_mode) {
		default:
		case MODE_WEFAX_576:
			m_apt_start_freq     = 300 ;
			index_of_correlation = IOC_576 ;
			m_default_lpm        = lpm_at(cfg().wefax_lpm_576);
			break;
		case MODE_WEFAX_288:
			m_apt_start_freq     = 675 ;
			index_of_correlation = IOC_288 ;
			m_default_lpm        = lpm_at(cfg().wefax_lpm_288);
			break;
	}

	m_img_width = ioc_to_width(index_of_correlation);

	for(size_t i = 0; i<m_dbl_sine.size(); i++) {
		m_dbl_sine[i] = std::sin(2.0*M_PI*i/m_dbl_sine.size());// * 32768.0;
	}
	for(size_t i = 0; i<m_dbl_cosine.size(); i++) {
		m_dbl_cosine[i] = std::cos(2.0*M_PI*i/m_dbl_cosine.size()); // * 32768.0;
	}
	for(size_t i = 0; i<m_dbl_arc_sine.size(); i++) {
		m_dbl_arc_sine[i] = std::asin(2.0*i/m_dbl_arc_sine.size()-1.0)/2.0/M_PI;
	}
	for(size_t i = 0; i<m_short_sine.size(); i++) {
		m_short_sine[i] = static_cast<short>(32767*std::sin(2.0*M_PI*i/m_short_sine.size()));
	}
};

void fax_implementation::init_rx(int the_smpl_rat)
{
	m_sample_rate = the_smpl_rat;
	m_rx_state = RXAPTSTART;
	rx_state_changed = true;
	m_apt_count = m_apt_trans = 0;
	m_apt_high = false;
	/// Centers the carriers on the GUI and reinits the trigonometric tables.
	m_ptr_wefax->own_set_freq(cfg().WEFAX_Center);

	reset_increments();
	m_i_fir_old = m_q_fir_old = 0;
	m_corr_calls_nb = 0;

	deviation_ratio = (m_sample_rate / cfg().WEFAX_Shift) / TWOPI;

	lpm_set();
}

/// Values are between zero and 255
void fax_implementation::decode(const int* buf, int nb_samples)
{
	if (nb_samples == 0) {
		LOG_WARN(_("Empty buffer."));
		end_rx();
	}
	fax_signal my_signal(this);
	process_afc();
	lpm_set();

	for(int i = 0; i<nb_samples; i++) {
		int crr_val = buf[i];
		my_signal.refresh();
		m_current_value = crr_val;

		correlation_update(crr_val);

		if (m_manual_mode) {
			m_rx_state = RXIMAGE;
			rx_state_changed = true;
			bool is_max_lines_reached = decode_image(crr_val);
			if (is_max_lines_reached) {
				skip_apt_rx();
				skip_phasing_rx(false);
				LOG_DEBUG(_("Max lines reached in manual mode: Resuming reception."));
				if (m_manual_mode == false) {
					LOG_ERROR(_("Inconsistent manual mode."));
				}
			}
		} else {
			decode_apt(crr_val,my_signal);
			if (m_rx_state == RXPHASING || m_rx_state == RXIMAGE) {
				decode_phasing(crr_val, my_signal);
			}
			if ((m_rx_state == RXIMAGE) && m_lpm_img > 0) {
				/// If the maximum number of lines is reached, we stop the reception.
				decode_image(crr_val);
			}
		}
		m_img_sample++;
	}
	if (rx_state_changed) {
		std::string str_state;
		switch(m_rx_state) {
			case RXAPTSTART : str_state = "APT start"; break;
			case RXAPTSTOP  : str_state = "APT stop"; break;
			case RXPHASING  : str_state = "Rx  Phasing"; break;
			case RXIMAGE    : str_state = "Rx  Image"; break;
			default :
			case IDLE       : str_state = "Idle"; break;
		}
		put_Status2(str_state.c_str());
		rx_state_changed = false;
	}
}

// The number of transitions between black and white is counted. After 1/2
// second, the frequency is calculated. If it matches the APT start frequency,
// the state skips to the detection of phasing lines, if it matches the apt
// stop frequency two times, the reception is ended.
void fax_implementation::decode_apt(int x, const fax_signal & the_signal)
{
	if ((m_img_sample % 10000) == 0) {
		PUT_STATUS(state_rx_str() << " apt_count = " << m_apt_count);
	}

	/// Maybe the thresholds 229 and 25 should be changed if the image is not contrasted enough.
	// if (x>229 && !m_apt_high) {
	if (x>215 && !m_apt_high) {
		m_apt_high = true;
		++m_apt_trans;
	// } else if (x<25 && m_apt_high) {
	} else if (x<40 && m_apt_high) {
		m_apt_high = false;
	}
	++m_apt_count ;

	/// This makes one line if LPM = 120: // samples_per_line = m_sample_rate * 60.0 / the_lpm ;
	 if (m_apt_count >= m_sample_rate/2) {
		int & curr_freq = m_apt_curr_freq ;
		int & cr_1_freq = m_apt_cr_1_freq ;
		int & cr_2_freq = m_apt_cr_2_freq ;
		int & cr_3_freq = m_apt_cr_3_freq ;

		// For APT start, we have several lines with freq=300 nearly exactly.
		// For APT stop, one or two lines maximum with freq=452, and this is not accurate.
		// On top of that, sometimes lines randomly have 300 or 452 black-white transitions,
		// especially if the signal is very noisy. This is why we check the transitions
		// frequency of two consecutive lines.
		cr_3_freq = cr_2_freq;
		cr_2_freq = cr_1_freq;
		cr_1_freq = curr_freq;
		curr_freq = m_sample_rate*m_apt_trans/m_apt_count;

		/// This writes the S/R level on the status bar.
		double tmp_snr = the_signal.image_noise_ratio();
		char snr_buffer[64];
        	snprintf(snr_buffer, sizeof(snr_buffer), "s/n %3.0f dB", 20.0 * log10(tmp_snr));
		put_Status1(snr_buffer);

		LOG_DEBUG("m_apt_count = %d m_apt_trans = %d curr_freq = %d cr_1_freq = %d cr_2_freq = %d",
				m_apt_count, m_apt_trans, curr_freq, cr_1_freq, cr_2_freq);

		m_apt_count = m_apt_trans = 0;

		if (m_rx_state == RXAPTSTART) {
			if (is_near_freq(curr_freq,m_apt_start_freq, 8)
			&&  is_near_freq(cr_1_freq,m_apt_start_freq, 8)) {
				LOG_VERBOSE(_("Skipping APT freq = %d State = %s"),
						curr_freq, state_rx_str());
				skip_apt_rx();
				PUT_STATUS(state_rx_str() << ", " << _("frequency") << ": "
						<< curr_freq << " Hz. " << _("Skipping."));
				return ;
			}
			if (is_near_freq(curr_freq,m_apt_stop_freq, 2)
			&&  is_near_freq(cr_1_freq,m_apt_stop_freq, 2)) {
				LOG_VERBOSE(_("Spurious APT stop frequency = %d Hz as waiting for APT start. SNR = %f State = %s"),
						curr_freq, tmp_snr, state_rx_str());
				return ;
			}

			PUT_STATUS(state_rx_str() << ", " << _("frequency") << ": " << curr_freq << " Hz.");
		}

		/// If APT start in the middle of an image, maybe the preceding APT Stop was not caught.
		if (m_rx_state == RXIMAGE) {
			/// TODO: We could enhance accuracy by taking into account the number of read lines.
			int crr_row = m_img_sample / m_smpl_per_lin ;

			const char * msg_start = NULL ;
			if (is_near_freq(curr_freq,m_apt_start_freq, 4)
			&&  is_near_freq(cr_1_freq,m_apt_start_freq, 4)
			&&  is_near_freq(cr_2_freq,m_apt_start_freq, 4)) {
				msg_start = "apt";
			} else
			if (is_near_freq(curr_freq,m_apt_start_freq, 5)
			&&  is_near_freq(cr_1_freq,m_apt_start_freq, 5)
			&&  is_near_freq(cr_2_freq,m_apt_start_freq, 5)
			&&  is_near_freq(cr_3_freq,m_apt_start_freq, 5)) {
				msg_start = "apt2";
			}

			if (msg_start != NULL) {
				std::string comment = strformat(
					"APT start: freq = %d cr_1 = %d cr_2 = %d cr_3 = %d crr_row = %d State = %s msg = %s",
					curr_freq, cr_1_freq, cr_2_freq, cr_3_freq, crr_row, state_rx_str(), msg_start);
				LOG_VERBOSE("%s",comment.c_str());
				PUT_STATUS(state_rx_str() << ", " << _("frequency") << ": "
						<< curr_freq << " Hz. " << _("Skipping."));
				save_automatic(msg_start,comment);
				skip_apt_rx();
				return ;
			}
		}

		/// TODO: Check that the correlation is not too high because there are false stops.
		const char * msg_stop = NULL ;
		if (is_near_freq(curr_freq,m_apt_stop_freq, 6)
		&&  is_near_freq(cr_1_freq,m_apt_stop_freq, 6)) {
			msg_stop = "ok" ;
		} else
		if (is_near_freq(curr_freq,m_apt_stop_freq, 7)
		&&  is_near_freq(cr_1_freq,m_apt_stop_freq, 7)
		&&  is_near_freq(cr_2_freq,m_apt_stop_freq, 7)) {
			msg_stop = "ok2" ;
		}

		if (msg_stop != NULL) {
			std::string comment = strformat(
				"APT Stop: curr_freq = %d m_img_sample = %d State = %s_ msg = %s",
				curr_freq, m_img_sample, state_rx_str(), msg_stop);
			LOG_VERBOSE("%s",comment.c_str());
			PUT_STATUS(state_rx_str() << " " << _("Apt stop frequency") << ": "
					<< curr_freq << " Hz. " << _("Stopping."));
			save_automatic(msg_stop,comment);
			return ;
		}

		switch(the_signal.signal_state()) {
		case RXAPTSTART :
			switch(m_rx_state) {
				case RXAPTSTART :
					skip_apt_rx();
					LOG_VERBOSE("Start, start: %s", the_signal.signal_text());
					break ;
				default :
					LOG_DEBUG("Start, %s: %s", state_rx_str(), the_signal.signal_text());
					break ;
			}
			break ;
		case RXPHASING :
			switch(m_rx_state) {
				case RXAPTSTART :
					skip_apt_rx();
					LOG_VERBOSE("Phasing, start: %s", the_signal.signal_text());
					break ;
				default :
					LOG_DEBUG("Phasing, %s: %s", state_rx_str(), the_signal.signal_text());
					break ;
			}
			break ;
		case RXIMAGE :
			switch(m_rx_state) {
				case RXAPTSTART :
					skip_apt_rx();
					/// The phasing step will start receiving the image later. First we try
					/// to phase the image correctly.
					LOG_VERBOSE("Image, start: %s", the_signal.signal_text());
					break ;
				default :
					LOG_DEBUG("Image, %s: %s", state_rx_str(), the_signal.signal_text());
					break ;
			}
			break ;
		case RXAPTSTOP :
			switch(m_rx_state) {
				case RXIMAGE    :
					LOG_VERBOSE("Stop, image: %s", the_signal.signal_text());
					save_automatic(the_signal.signal_stop_code(), the_signal.signal_text());
					break;
				default :
					LOG_DEBUG("Stop, %s: %s", state_rx_str(), the_signal.signal_text());
					break ;
			}
			break ;
		default :
			LOG_DEBUG("%s, %s: %s", state_to_str(the_signal.signal_state()), state_rx_str(), the_signal.signal_text());
			break ;
		}
	}
}

/// This generates a file name with the reception time and the frequency.
std::string fax_implementation::generate_filename(const char *extra_msg) const
{
	time_t tmp_time = time(NULL);
	struct tm tmp_tm ;
#ifdef _WIN32
	localtime_s(&tmp_tm, &tmp_time);
#else
	localtime_r(&tmp_time, &tmp_tm);
#endif

	char buf_fil_nam[256] ;
	unsigned long long tmp_fl = rfcarrier() ;
	snprintf(buf_fil_nam, sizeof(buf_fil_nam),
		"wefax_%04d%02d%02d_%02d%02d%02d_%llu_%s.png",
		1900 + tmp_tm.tm_year,
		1 + tmp_tm.tm_mon,
		tmp_tm.tm_mday,
		tmp_tm.tm_hour,
		tmp_tm.tm_min,
		tmp_tm.tm_sec,
		tmp_fl,
		extra_msg);

	return buf_fil_nam ;
}

/// This saves an image and adds the right comments.
void fax_implementation::save_automatic(
		const char        * extra_msg,
		const std::string & comment)
{
	std::string new_filnam ;
	std::stringstream extra_comments ;

	/// These criteria used by rules-of-thumb to eliminate blank images.
	m_statistics.calc();
	double avg = m_statistics.average();
	double stddev = m_statistics.stddev();
	int current_row = m_img_sample / m_smpl_per_lin ;

	/* Sometimes the AFC leaves the right frequency (Because no signal) and it produces
	 * images which are plain wrong (Pure periodic parasites). We might find
	 * a criteria to suppress them but maybe it's better to enhance AFC. */

	/// Minimum pixel numbers for a valid image.
	static const int max_fax_pix_num = 150000 ;
	if (m_fax_pix_num < max_fax_pix_num) {
		/// Maybe we should reset AFC ?
		LOG_VERBOSE(_("Do not save small image (%d bytes). Manual = %d"), m_fax_pix_num, m_manual_mode);
		goto cleanup_rx ;
	}

	/// If correlation was always low.
	if (0 == strncmp(extra_msg, GARBAGE_STR, strlen(GARBAGE_STR))) {
		LOG_VERBOSE(_("Do not save garbage file"));
		goto cleanup_rx ;
	}

	static const double min_max_correlation = 0.20 ;
	if (m_imag_corr_max < min_max_correlation) {
		LOG_VERBOSE(_("Do not save image with correlation < less than %f"), min_max_correlation);
		goto cleanup_rx ;
	}

	/// Intermediate blank images, low standard deviation and correlation.
	if (((avg > 220) && (m_imag_corr_max < 0.30) && (stddev < 30))
	 || ((avg > 240) && (m_imag_corr_max < 0.35) && (stddev < 30))
	 || ((avg > 230) && (m_imag_corr_max < 0.25) && (stddev < 35))
	 || ((avg > 220)                               && (stddev < 20))) {
		LOG_VERBOSE(_("Do not save non-significant image, avg = %f, m_imag_corr_max = %f stddev = %f"),
				avg, m_imag_corr_max, stddev);
		goto cleanup_rx ;
	}

	/// Dark images coming from local parasites.
	if ((avg < 100) && (m_imag_corr_max < 0.30)) {
		LOG_VERBOSE(_("Do not save dark parasite image, avg = %f, m_imag_corr_max = %f"), avg, m_imag_corr_max);
		goto cleanup_rx ;
	}

	/// Same: Dark images due to parasites.
	if ((avg < 80) && (m_imag_corr_max < 0.35)) {
		LOG_VERBOSE(_("Do not save dark parasite image (II), avg = %f, m_imag_corr_max = %f"), avg, m_imag_corr_max);
		goto cleanup_rx ;
	}

	if ((avg > 235) && (m_imag_corr_max < 0.65) && (stddev < 40) && (current_row < 100)) {
		LOG_VERBOSE(_("Do not save small white image, avg = %f, m_imag_corr_max = %f stddev = %f current_row = %d"),
				avg, m_imag_corr_max, stddev, current_row);
		goto cleanup_rx ;
	}

	/// Small image cut between APT start and phasing.
	if ((avg < 130) && (m_imag_corr_max < 0.70) && (stddev < 100) && (current_row < 100)) {
		LOG_VERBOSE(_("Do not save small white image, avg = %f, m_imag_corr_max = %f stddev = %f current_row = %d"),
				avg, m_imag_corr_max, stddev, current_row);
		goto cleanup_rx ;
	}


	new_filnam = generate_filename(extra_msg);
	LOG_VERBOSE("Saving %d bytes in %s. m_imag_corr_max = %f", m_fax_pix_num, new_filnam.c_str(), m_imag_corr_max);

	extra_comments << "ControlMode:"                      << (m_manual_mode ? "Manual" : "APT control") << "\n" ;
	extra_comments << "LPM:"                              << m_lpm_img << "\n" ;
	extra_comments << "Carrier:"                          << m_carrier << "\n" ;
	extra_comments << "Inversion:"                        << (m_phase_inverted ? "Inverted" : "Normal") << "\n" ;
	extra_comments << "Color:"                            << (m_img_color ? "Color" : "BW") << "\n" ;
	extra_comments << "SampleRate:"                       << m_sample_rate << "\n" ;
	extra_comments << "Maximum line-to-line correlation:" << m_imag_corr_max << "\n" ;
	extra_comments << "Minimum line-to-line correlation:" << m_imag_corr_min << "\n" ;
	extra_comments << "Average:"                          << avg << "\n" ;
	extra_comments << "Row number:"                       << current_row << "\n" ;
	extra_comments << "Standard deviation:"               << stddev << "\n" ;
	extra_comments << "Comment:"                          << comment << "\n" ;
	extra_comments << "PID:"                              << getpid() << "\n" ;
	m_ptr_wefax->save_image(new_filnam, extra_comments.str());

cleanup_rx:
	/// This clears the current image.
	end_rx();
};

// Phasing lines consist of 2.5% white at the beginning, 95% black and again
// 2.5% white at the end (or inverted). In normal phasing lines we try to
// count the length between the white-black transitions. If the line has
// a reasonable amount of black (4.8%--5.2%) and the length fits in the
// range of 60--360 lpm (plus some tolerance) it is considered a valid
// phasing line. Then the start of a line and the lpm is calculated.
void fax_implementation::decode_phasing(int x, const fax_signal & the_signal)
{
	static const bool filter_phasing = true ;

	if (filter_phasing) {
		// The input is filtered over X columns because the blacks bands are very wide.
		static const size_t phasing_width = 16 ;
		size_t & phasing_count = m_phasing_count ;
		int (& phasing_history)[ phasing_width ] = m_phasing_history ;

		/// Mobile average filters out parasites.
		phasing_history[ phasing_count % phasing_width ] = x ;
		++phasing_count ;
		if (phasing_count >= phasing_width) {
			x = 0 ;
			for(size_t i = 0; i < phasing_width; ++i) x += phasing_history[ i ];
			x /= phasing_width ;
		}
	}

	/// Number of samples per line.
	m_curr_phase_len++;
	++m_phasing_calls_nb ;

	/// Number of white / black pixels.
	if (x > 188) m_curr_phase_high++;
	else if (x < 68) m_curr_phase_low++;

	/* If the high level is too high (229) we miss some phasing lines.
	 * but if it is too low (200) the center is not at the right place.
	 * We should instead use an histogram and determine what is the highest level in the image. */
	// if ((!m_phase_inverted && x>229 && !m_phase_high) ||
	if ((!m_phase_inverted && x > 200 && !m_phase_high) ||
	   (m_phase_inverted && x < 25  && m_phase_high)) {
		m_phase_high = m_phase_inverted ? false : true;
	}
	else if ((!m_phase_inverted && x < 25 && m_phase_high) ||
		  (m_phase_inverted && x > 200 && !m_phase_high)) {
		m_phase_high = m_phase_inverted ? true : false;

		/// In the phasing line, there is a white segment of 5% of the total length,
		// so it is approximated with 0.048->0.052.
		if (m_curr_phase_high >= (m_phase_inverted ? 0.94 : 0.04) * m_curr_phase_len &&
			m_curr_phase_low  >= (m_phase_inverted ? 0.04 : 0.94) * m_curr_phase_len &&
			m_curr_phase_len >= 0.4 * m_sample_rate) {

			double tmp_lpm = 60.0 * m_sample_rate / m_curr_phase_len;

			m_lpm_sum_rx += tmp_lpm;
			++m_phase_lines;

			PUT_STATUS(state_rx_str()
				<< ". " << _("Decoding phasing line") << ", lpm = " << tmp_lpm
				<< " " << _("count") << "=" << m_phase_lines);

			m_num_phase_lines = 0;
			// This option was selected just once, in the middle of an image,
			// with many vertical lines.
			if (m_phase_lines >= 4 /* Was 4 */) {
				/// The precision cannot really increase because there cannot
				// be more than a couple of loops. This is used for guessing
				// whether the LPM is around 120 or 60.
				lpm_set();
				std::string comment = strformat(
"m_phase_lines = %d, m_num_phase_lines = %d, LPM = %f State = %s, \
 m_img_sample = %d, m_last_col = %d, m_lpm_img = %f, m_smpl_per_lin = %f",
					m_phase_lines, m_num_phase_lines, m_lpm_img, state_rx_str(),
				       	m_img_sample, m_last_col, m_lpm_img, m_smpl_per_lin);
				LOG_VERBOSE("%s", comment.c_str());

				skip_phasing_to_image_save(comment);

				/// reset_counters sets these to zero, so restore right values.
				// But skip_phasing_to_image normalizes the LPM if not accurate.

				/// Half of the band of the phasing line.
				m_img_sample = static_cast<int>(1.025 * m_smpl_per_lin);

				double tmp_pos = std::fmod(m_img_sample,m_smpl_per_lin) / m_smpl_per_lin;
				m_last_col = static_cast<int>(tmp_pos*m_img_width);

				/// Now the image will start at the right column offset.
				m_fax_pix_num = m_last_col * bytes_per_pixel ;

				LOG_VERBOSE("Center set: m_last_col = %d m_img_width = %d m_smpl_per_lin = %f",
					m_last_col, m_img_width, m_smpl_per_lin);

			}
			m_curr_phase_len = 0;
		} else if (m_rx_state == RXPHASING && m_phase_lines > 0 && ++m_num_phase_lines >= 5) {
			/// TODO: Compare with m_tx_phasing_lin which indicates the number of phasing
			/// lines sent when transmitting an image.
			std::string comment = strformat(
				"Missed last phasing line m_phase_lines = %d m_num_phase_lines = %d LPM = %f State = %s",
				m_phase_lines, m_num_phase_lines, m_lpm_img, state_rx_str());
			LOG_VERBOSE("%s", comment.c_str());
			/// Phasing header is finished but could not get the center.
			skip_phasing_to_image(true);
		} else if (m_curr_phase_len > 5*m_sample_rate) {
			m_curr_phase_len = 
			m_curr_phase_high = 
			m_curr_phase_low = 0;
			PUT_STATUS(state_rx_str() << ". " << _("Decoding phasing line, resetting."));
		} else {
			/// Here, if no phasing is detected. Must be very fast.
		}
		PUT_STATUS(state_rx_str() << ". " << _("Decoding phasing line, reset."));
		m_curr_phase_len = 
		m_curr_phase_high = 
		m_curr_phase_low = 0;
	}
	else if (m_rx_state == RXPHASING) {
		/// We do not know the LPM so we assume the default.
		/// TODO: We could take the one given by the GUI. Apparently; problem for Japanese faxes when lpm = 60:
		// http://forums.radioreference.com/digital-signals-decoding/228802-problems-decoding-wefax.html
		double smpl_per_lin = lpm_to_samples(m_default_lpm);
		int smpl_per_lin_int = smpl_per_lin ;
		int nb_tested_phasing_lines = m_phasing_calls_nb / smpl_per_lin ;

		/// If this is too big, we lose the beginning of the fax.
		// If this is too small, we start recording when we should not (But why not starting early ?)
		// Value was: 30
		static const int max_tested_phasing_lines = 20 ;
		if (
			(m_phase_lines == 0) &&
			(m_num_phase_lines == 0) &&
		 	(nb_tested_phasing_lines >= max_tested_phasing_lines) &&
			((m_phasing_calls_nb % smpl_per_lin_int) == 0)) {
			switch(the_signal.signal_state()) {
			case RXIMAGE :
				LOG_VERBOSE(_("Starting reception when phasing:%s"), the_signal.signal_text());
				skip_phasing_to_image(true);
				break ;
			/// If RXPHASING, we stay in phasing mode.
			case RXAPTSTOP :
				/// Do not display the same message over and over.
				LOG_DEBUG(_("Strong APT stop when phasing:%s"), the_signal.signal_text());
				end_rx();
				skip_apt_rx();
			default : break ;
			}
		}
	}
}

bool fax_implementation::decode_image(int x)
{
	double current_row_dbl = m_img_sample / m_smpl_per_lin ;
	int current_row = current_row_dbl ;
	int curr_col = m_img_width * (current_row_dbl - current_row) ;

	if (curr_col == m_last_col) {
		m_pixel_val+=x;
		m_pix_samples_nb++;
	} else {
		if (m_pix_samples_nb>0) {
			m_pixel_val /= m_pix_samples_nb;
			m_ptr_wefax->update_rx_pic_bw(m_pixel_val, m_fax_pix_num);
			m_statistics.add_bw(m_pixel_val);
			m_fax_pix_num += bytes_per_pixel ;
		}
		m_last_col = curr_col;
		m_pixel_val = x;
		m_pix_samples_nb = 1;
	}

	/// Prints the status from time to time.
	if ((m_img_sample % 10000) == 0) {
		PUT_STATUS(state_rx_str()
			<< ". " << _("Image reception")
			<< ", " << _("sample") << "=" << m_img_sample);
	}

	/// Hard-limit to the number of rows.
	if (current_row >= cfg().WEFAX_MaxRows) {
		std::string comment = strformat(_("Maximum number of rows %d reached:%d. m_last_col = %d Manual = %d"),
			cfg().WEFAX_MaxRows, current_row, m_last_col, m_manual_mode);
		LOG_VERBOSE("%s", comment.c_str());
		/// The reception might be very poor, so reset AFC.
		reset_afc();
		save_automatic("max",comment);
		return true ;
	} else {
		return false ;
	}
}

/// Called automatically or by the GUI, when clicking "Skip APT"
void fax_implementation::skip_apt_rx(void)
{
	LOG_VERBOSE("state = %s",state_rx_str());
	// fldigi: wefax_pic::skip_rx_apt, which showed the skip-phasing button
	if (m_rx_state!= RXAPTSTART) {
		LOG_ERROR(_("Should be in APT state. State = %s. Manual = %d"), state_rx_str(), m_manual_mode);
	}
	lpm_set();
	m_rx_state = RXPHASING;
	rx_state_changed = true;
	reset_phasing_counters();
	m_img_sample = 0; /// Used for correlation between consecutive lines.
	m_imag_corr_max = 0.0 ; // Used for finally deciding whether it is worth saving the image.
	m_imag_corr_min = 1.0 ; // Used for finally deciding whether it is worth saving the image.
	m_statistics.reset();
}

void fax_implementation::skip_phasing_to_image_save(const std::string & comment)
{
	switch(m_rx_state) {
		/// Maybe we were still reading an image when the phasing band was detected.
		case RXIMAGE :
			LOG_VERBOSE("Detected phasing when in image state.");
			save_automatic("phasing",comment);
			skip_apt_rx();
			break ;
		default:
			LOG_ERROR(_("Should be in phasing or image state. State = %s"), state_rx_str());
		case RXPHASING:
			break ;
	}
	/// Because we might find a phasing band when reading an image.
	reset_phasing_counters();
	/// Auto-centering by default. Beware that if an image is saved and
	/// if we lose samples, the alignment is lost.
	skip_phasing_to_image(false);
}

/// Called by the user when skipping phasing,
/// or automatically when phasing is detected.
void fax_implementation::skip_phasing_to_image(bool auto_center)
{
	m_ptr_wefax->qso_rec_init();

	// fldigi: wefax_pic::skip_rx_phasing(auto_center), the picture's controls
	m_rx_state = RXIMAGE;
	rx_state_changed = true;

	lpm_set();
}

/// Called by the user when clicking button. Never called automatically.
void fax_implementation::skip_phasing_rx(bool auto_center)
{
	if (m_rx_state!= RXPHASING) {
		LOG_ERROR(_("Should be in phasing state. State = %s"), state_rx_str());
	}
	skip_phasing_to_image(auto_center);

	m_img_sample = 0; /// The image start may not be what the phasing would have told.
}

// Here we want to remove the last detected phasing line and the following
// non phasing line from the beginning of the image and one second of apt stop
// from the end
void fax_implementation::end_rx(void)
{
	/// Synchronized otherwise there might be a crash if something tries to access the data.
	m_ptr_wefax->abort_rx_viewer();
	m_rx_state = RXAPTSTART;
	rx_state_changed = true;
	reset_counters();
}

#define CLIP 0.001
/// Receives data from the soundcard.
void fax_implementation::rx_new_samples(const double* audio_ptr, int audio_sz)
{
	int demod[audio_sz];
	int ix = 0;

	/// The reception filter may have been changed by the GUI.
	/// SimpleDigi: fldigi set the setting back to 0; a modem writes no setting.
	int filter = cfg().wefax_filter;
	if (filter > 2 || filter < 0)
		filter = 0;

	C_FIR_filter & ref_fir_filt_pair = m_rx_filters[ filter ];

	for (int i = 0; i < audio_sz; i++) {
		if (!ref_fir_filt_pair.run(
			cmplx (audio_ptr[i] * m_dbl_cosine.next_value(), audio_ptr[i] * m_dbl_sine.next_value()),
			currz)) continue;

		if (abs(currz) <= CLIP && abs(prevz) <= CLIP)
			demod[i] = 255; // white
		else {
			ix = round (255 * (0.5 - deviation_ratio * arg (conj (prevz) * currz)));
			demod[i] = std::min (std::max (0, ix), 255);
		}
		prevz = currz;

	}

	decode(demod, audio_sz);
}

// Init transmission. Called once only.
void fax_implementation::init_tx(int the_smpl_rat)
{
	m_sample_rate = the_smpl_rat;
	set_carrier(cfg().WEFAX_Center);
	/// These reset increments of trigo tables.
	m_ptr_wefax->own_set_freq(cfg().WEFAX_Center);
	m_tx_state = TXAPTSTART;
}

/// Elements of buffer are between 0.0 and 1.0
void fax_implementation::modulate(const double* buffer, int number)
{
	double *stack = new double[number];
	double tmp_freq = 0;

	for(int i = 0; i < number; i++) {
		tmp_freq = m_carrier + 2.0 * (buffer[i] - 0.5) * fm_deviation() ;

		m_dbl_sine.set_increment(m_dbl_sine.size() * tmp_freq / m_sample_rate);
		stack[i] = m_dbl_sine.next_value();

	}

	m_ptr_wefax->ModulateXmtr(stack, number);

	delete [] stack;
}

/// START  5 seconds
/// SYNC   20 lines => 10 seconds if LPM = 120
/// IMAGE
/// STOP   5 seconds
/// BLACK  10 seconds

bool fax_implementation::trx_do_next(void)
{
	LOG_DEBUG("m_lpm_img = %f", m_lpm_img);

	/// The number of samples sent for one line. The LPM is given by the GUI.
	const int smpl_per_lin = m_smpl_per_lin;

	static const int block_len = 256;//1024;
	double *buf = new double[block_len];

	bool end_of_loop = false ;
	bool tx_completed = true ;
	int curr_sample_idx = 0 , nb_samples_to_send  = 0 ;

	double phase_pos;

	const char * curr_status_msg = 0;

	for (int num_bytes_to_write = 0; ; ++num_bytes_to_write) {

		if ((num_bytes_to_write % block_len == 0) && 
			(num_bytes_to_write > 0)) {
			modulate(buf, num_bytes_to_write);

			curr_status_msg = state_to_str(m_tx_state);
			if (m_ptr_wefax->is_tx_finished(curr_sample_idx, nb_samples_to_send, curr_status_msg)) {
				end_of_loop = true ;
				tx_completed = false;
				continue ;
			}
			num_bytes_to_write = 0 ;
		}

		if (end_of_loop) {
			break ;
		}

		if (m_tx_state == TXAPTSTART) {
			nb_samples_to_send = m_sample_rate * m_start_duration ;
			if (curr_sample_idx < nb_samples_to_send) {
				buf[num_bytes_to_write] = 0.5 - (m_carrier - m_apt_start_freq) / (2.0 * fm_deviation());
				curr_sample_idx++;
			} else {
				m_tx_state = TXPHASING;
				curr_sample_idx = 0;
			}
		}
		if (m_tx_state == TXPHASING) {
			nb_samples_to_send = smpl_per_lin * m_tx_phasing_lin ;
			if (curr_sample_idx < nb_samples_to_send) {
				phase_pos = (double)(curr_sample_idx % smpl_per_lin) / (double)smpl_per_lin;
				buf[num_bytes_to_write] = (phase_pos < 0.025 || phase_pos >= 0.975)
					? (m_phase_inverted ? 0.0 : 1.0)
					: (m_phase_inverted ? 1.0 : 0.0);
				curr_sample_idx++;
			} else {
				m_tx_state = ENDPHASING;
				curr_sample_idx = 0;
			}
		}
		if (m_tx_state == ENDPHASING) {
			nb_samples_to_send = smpl_per_lin ;
			if (curr_sample_idx < nb_samples_to_send) {
				buf[num_bytes_to_write] = m_phase_inverted ? 0.0 : 1.0;
				curr_sample_idx++;
			} else {
				m_tx_state = TXIMAGE;
				curr_sample_idx = 0;
			}
		}

		if (m_tx_state == TXIMAGE) {

			/// The image must be stretched so that its width matches the fax width,
			/// which cannot change because because it depends on the LPM.
			/// Accordingly the height is stretched.
			/// For LPM = 120 and sample rate = 11025 Hz, smpl_per_lin = 5512.

			double ratio_img_to_fax = 1.0 * m_img_width / m_img_tx_cols ;
			double ratio_pow = 1.0 * smpl_per_lin / m_img_tx_cols;

			nb_samples_to_send = m_img_tx_cols * m_img_tx_rows * ratio_pow;
			if (curr_sample_idx < nb_samples_to_send) {

				int tmp_col = (double)(curr_sample_idx % smpl_per_lin) * (double)m_img_tx_cols / smpl_per_lin;
				int tmp_row = (double)(curr_sample_idx / smpl_per_lin);// * (double)m_img_tx_cols / m_img_width;

				if (tmp_row >= m_img_tx_rows) {
					LOG_ERROR("Inconsistent tmp_row = %d m_img_tx_rows = %d "
						"curr_sample_idx = %d smpl_per_lin = %d "
						"ratio_img_to_fax = %f nb_samples_to_send = %d",
							tmp_row, m_img_tx_rows,
							curr_sample_idx, smpl_per_lin,
							ratio_img_to_fax, nb_samples_to_send);
					// SimpleDigi: fldigi called exit() here; end the picture instead
					m_tx_state = TXAPTSTOP;
					curr_sample_idx = 0;
					continue;
				}
/*
				if ((curr_sample_idx % smpl_per_lin) == 0) {
printf("\
idx: %d, row: %d, spl: %d, Nsmpls: %d, %d x %d x %f, miw: %d\n",
curr_sample_idx,
tmp_row,
smpl_per_lin,
nb_samples_to_send,
m_img_tx_cols, m_img_tx_rows, ratio_pow,
m_img_width);
}
*/
				int byte_offset = bytes_per_pixel * (tmp_row * m_img_tx_cols + tmp_col);

				unsigned char temp_pix = m_xmt_pic_buf[ byte_offset ];

				curr_sample_idx++;

				// fldigi: wefax_pic::set_tx_pic, which drew the line being sent

				buf[num_bytes_to_write] = (double)temp_pix / 256.0 ;

			} else {
				m_tx_state = TXAPTSTOP;
				curr_sample_idx = 0;
			}
		}

		if (m_tx_state == TXAPTSTOP) {
			nb_samples_to_send = m_sample_rate * m_stop_duration ;
			if (curr_sample_idx < nb_samples_to_send) {
				buf[num_bytes_to_write] = 0.5 - (m_carrier - m_apt_stop_freq) / (2.0 * fm_deviation());
				curr_sample_idx++;
			} else {
				m_tx_state = TXBLACK;
				curr_sample_idx = 0;
				continue;
			}
		}

		if (m_tx_state == TXBLACK) {
			nb_samples_to_send = m_sample_rate * 10; // 10 seconds of black
			if (curr_sample_idx < nb_samples_to_send) {
				buf[num_bytes_to_write] = 0;
				curr_sample_idx++;
			} else {
				m_tx_state = IDLE;
				end_of_loop = true ;
				continue ;
			}
		}
	} // loop
	delete [] buf;
	return tx_completed ;
}

void fax_implementation::tx_params_set(
	int the_lpm,
	const unsigned char * xmtpic_buffer,
	bool is_color,
	int img_w,
	int img_h)
{
	LOG_DEBUG("img_w = %d img_h = %d the_lpm = %d is_color = %d",
			img_w, img_h, the_lpm, (int)is_color);
	m_img_tx_rows = img_h;
	m_img_tx_cols = img_w;
	m_img_color = is_color ;
	lpm_set();
	m_xmt_pic_buf = xmtpic_buffer ;

	PUT_STATUS(_("Sending wefax_map.")
			<< _(" rows = ") << m_img_tx_rows
			<< _(" cols = ") << m_img_tx_cols);
}

void fax_implementation::tx_apt_stop(void)
{
	m_tx_state = TXAPTSTOP;
}

// ---------------------------------------------------------------------
//
// ---------------------------------------------------------------------

/// Called by trx_trx_transmit_loop
void  wefax::tx_init()
{
	// SimpleDigi: fldigi sent the video ID here (videoText()); it is the host's.
	m_impl->init_tx(samplerate) ;
}

void  wefax::rx_init()
{
	// fldigi: put_MODEstatus(mode). The mode label is the host's.
	m_impl->init_rx(samplerate) ;

	resize_rx_viewer(m_impl->fax_width());
}

void wefax::init()
{
	ModemBase::init();

	/// TODO: Maybe remove, probably not necessary because called by trx_trx_loop
	rx_init();

	// fldigi: set_scope_mode(Digiscope::SCOPE). The scope is the host's.
}

void wefax::shutdown()
{
}

wefax::~wefax()
{
	stopflag = true;

	// fldigi ended a reception here (end_reception: its receive window) and
	// closed its send window and picture menu items. A host ends a picture
	// still open itself when it changes modems; the sink may be gone by now.

	delete m_impl ;

	/// Not really useful, just to help debugging.
	m_impl = 0 ;
}

void wefax::own_settings(const simpledigi::SettingDecl *&decls, int &n, void *&obj)
{
	decls = wefax_setting_decls;
	n = sizeof wefax_setting_decls / sizeof *wefax_setting_decls;
	obj = &cfg;
}

// SimpleDigi: fldigi read the shift in the constructor only (the receive
// filter's deviation ratio read it each time receiving started); it is read
// at each change of the settings too.
void wefax::settings_changed()
{
	ModemBase::settings_changed();
	set_shift();
}

void wefax::set_shift(void)
{
	int tmpShift = cfg.WEFAX_Shift ;
	if (
	          (cfg.WEFAX_Shift < 100)
	       || (cfg.WEFAX_Shift > 1000)) {
		static const int standard_shift = 800;
		LOG_WARN("Invalid weather fax shift: %d. setting standard value: %d",
		cfg.WEFAX_Shift, standard_shift);
		tmpShift = standard_shift ;
	}
	m_fm_deviation = tmpShift / 2 ;

	bandwidth = m_fm_deviation * 2 ;
}

wefax::wefax(trx_mode wefax_mode, const simpledigi::ModemContext &context)
	: ModemBase(wefax_mode, context)
{
	settings_changed();   // the settings, and the shift

	/// Beware that it is already set by modem::modem
	cap |= CAP_AFC | CAP_REV | CAP_IMG ;
	LOG_DEBUG("wefax_mode = %d", (int)wefax_mode);

	samplerate = 11025;

	for (int i = 0; i < avg_buf_size; ++i) {
		m_buf_tim[i] = 0.0;
		m_buf_len[i] = 0;
	}

	m_impl = new fax_implementation(wefax_mode, this);

	m_impl->set_mode(wefax_mode);

	m_abortxmt = false;
	stopflag = false;

	// fldigi: set_rx_manual_mode(false), which also set its receive window's
	// label. Its fax windows (wefax_pic::create_both, setwefax_map_link), the
	// picture menu items (activate_wefax_image_item) and init(), which the
	// host calls, were here too.
	m_impl->manual_mode_set(false);
}

void wefax::logf(int level, const char * func, const char * fmt, ...)
{
	char msg[512];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(msg, sizeof msg, fmt, ap);
	va_end(ap);
	log(level, func, msg);
}

const char * wefax::log_name(void) const
{
	return mode == MODE_WEFAX_288 ? "WEFAXIOC288" : "WEFAXIOC576";
}


//----------------------------------------------------------------------
// receive processing
//----------------------------------------------------------------------

/// This must return the current time in seconds with high precision.

#if defined(__WIN32__) || defined(__APPLE__)
#include <ctime>
/// This is much less accurate.
static double current_time(void)
{
	clock_t clks = clock();

	return clks * 1.0 / CLOCKS_PER_SEC;
}
#else
#if defined(HAVE_CLOCK_GETTIME)

#include <sys/time.h>

static double current_time(void)
{
//  DJV/AB3NR
// Replace call to deprecated ftime() function with call to
// clock_gettime(2).  clock_gettime(2) is POSIX.1 compliant.
// Replace ifdef __linux__ with autoconf generated guard.
// (Note __linux__ fails for *BSD, which all have better functions
// than the fallback Windows routine.  Note, clock(2) on Unix systems
// returns CPU time used so far.  It's not a "clock" in any generally
// accepted sense of the word.
//
// Check system call return codes and abort on failure.
//  DJV/AB3NR

	struct timespec ts;
	double curtime;

// Do not know if CLOCK_MONOTONIC or CLOCK_REALTIME is appropriate. DJV

	if (clock_gettime(CLOCK_REALTIME, &ts) != 0) {
                // SimpleDigi: fldigi called abort(); the time is only used to
                // notice lost samples, so carry on with a coarser clock
                return (double)time(0);
        }
	curtime = ts.tv_nsec*1e-09 + (double)ts.tv_sec;
	return curtime;
}
#else
#include <ctime>
// This is much less accurate.
// Add compile time warning  DJV/AB3NR
#warning imprecise clock() call in function current_time in wefax.cxx
static double current_time(void)
{
	clock_t clks = clock();

	return clks * 1.0 / CLOCKS_PER_SEC;
}
#endif // HAVE_CLOCK_GETTIME
#endif //__WIN32__

/// Callback continuously called by fldigi modem class.
int wefax::rx_process(const double *buf, int len)
{
	if (len == 0 || len > 512)
		return 0 ;

	// SimpleDigi: these were statics; they are the modem's (avg_buf_size too).
	int & idx = m_idx ;

	double (& buf_tim)[avg_buf_size] = m_buf_tim ;
	int    (& buf_len)[avg_buf_size] = m_buf_len ;

	int idx_mod = idx % avg_buf_size ;

	/// Here we estimate the average number of pixels per second.
	buf_tim[idx_mod] = current_time();
	buf_len[idx_mod] = len ;

	++idx ;

	/// Wait some seconds otherwise not significant.
	if (idx >= avg_buf_size) {
		if (idx == avg_buf_size) {
			LOG_VERBOSE(_("Starting samples loss control avg_buf_size = %d"), avg_buf_size);
		}
		int idx_mod_first = idx % avg_buf_size ;
		double total_tim = buf_tim[idx_mod] - buf_tim[idx_mod_first];
		int total_len = 0 ;
		for(int ix = 0 ; ix < avg_buf_size ; ++ix) {
			total_len += buf_len[ix] ;
		}

		/// Estimate the real sample rate.
		double estim_smpl_rate = (double)total_len / total_tim ;

		/// If too far from what it should be, it means that pixels were lost.
		if (estim_smpl_rate < 0.95 * samplerate) {
			int expected_samples = (int)(samplerate * total_tim + 0.5);
			int missing_samples = expected_samples - total_len ;

			LOG_VERBOSE(_("Lost %d samples idx = %d estim_smpl_rate = %f total_tim = %f total_len = %d. Auto-center."),
				missing_samples,
				idx,
				estim_smpl_rate,
				total_tim,
				total_len);

//			REQ(wefax_pic::update_auto_center, true);

			if (missing_samples <= 0) {
				/// This should practically never happen.
				LOG_WARN(_("Cannot compensate"));
			} else {
				/// Adjust the number of received pixels,
				/// so the lost frames are signaled once only.
				buf_len[idx_mod] += missing_samples ;
			}
		}
	}

	/// Back to normal processing.
	m_impl->rx_new_samples(buf, len);
	return 0;
}

//----------------------------------------------------------------------
// transmit processing
//----------------------------------------------------------------------

/// This is called by wefax-pix.cxx before entering transmission loop.
void wefax::set_tx_parameters(
	int the_lpm,
	const unsigned char * xmtpic_buffer,
	bool is_color,
	int img_w,
	int img_h)
{
	m_impl->tx_params_set(
		the_lpm,
		xmtpic_buffer,
		is_color,
		img_w,
		img_h);
}

/// Callback continuously called by fldigi modem class.
/// The whole transmission is made in this one call.
int wefax::tx_process()
{
	// SimpleDigi: with no picture set, fldigi's loop reached exit() part way
	// through the APT tones; send nothing and end the transmission at once
	if (!m_impl->tx_ready()) {
		LOG_ERROR("%s", "no picture to send");
		return -1;
	}

	bool tx_was_completed = m_impl->trx_do_next();
	m_impl->tx_clear();
	m_xmtimg.clear();
	std::string status ;
	if (!tx_was_completed) {
		status = _("Transmission cancelled");
		LOG_VERBOSE("Sending cancelled");
		m_qso_notes = status ;
	}

	// fldigi: REQ_FLUSH (waited for its window updates), restart_tx_viewer()
	// and transmit_lock_release(status), for which XML-RPC's send_file waited.
	m_abortxmt = false;
	m_impl->tx_apt_stop();
	return -1;
}

void wefax::skip_apt(void)
{
	m_impl->skip_apt_rx();
}

/// auto_center indicates whether we try to find the margin of the image
/// automatically. This is the fact when skipping to image reception
/// is triggered manually or based on the signal power.
void wefax::skip_phasing(bool auto_center)
{
	m_impl->skip_phasing_rx(auto_center);
}

void wefax::end_reception(void)
{
	m_impl->end_rx();
}

// Continuous reception or APT control.
// fldigi also set its manual button (wefax_pic::set_manual) and window label.
void wefax::set_rx_manual_mode(bool manual_flag)
{
	m_impl->manual_mode_set(manual_flag);
}

void wefax::set_lpm()
{
	return m_impl->lpm_set();
}

/// Transmission time in seconds. Factor 3 if b/w image.
int wefax::tx_time(int nb_bytes) const
{
	return (double)nb_bytes / samplerate ;
}

/// This prints a message about the progress of image sending,
/// then tells whether the user has requested the end.
bool wefax::is_tx_finished(int ix_sample, int nb_sample, const char * msg)
{
	char wefaxmsg[256];   // SimpleDigi: was static
	double fraction_done = nb_sample ? 100.0 * (double)ix_sample / nb_sample : 0.0 ;
	int tm_left = tx_time(nb_sample - ix_sample);
	snprintf(
			wefaxmsg, sizeof(wefaxmsg),
			"%s : %04.1f%%, %dm %ds remaining",
			msg,
			fraction_done,
			tm_left / 60,
			tm_left % 60);
	put_status(wefaxmsg);

	// SimpleDigi: and the host's abort (the whole transmission is one call)
	bool is_finished = stopflag || m_abortxmt || tx_aborted() ;
	if (is_finished) {
		LOG_VERBOSE("Transmit finished");
	}
	return is_finished ;
}

// SimpleDigi: rx_filters(), the names for fldigi's filter menu, is gone.

std::string wefax::suggested_filename(void) const
{
	return m_impl->generate_filename("gui");
};

/// This creates a QSO record to be written to an adif file.
/// SimpleDigi: fldigi filled a logbook record (call "Wefax", name "Weather
/// fax", power 0, date and time, frequency, mode); what a host is given of it
/// is a wefax.log message (qso_rec_save): call, mode, frequency and notes.
void wefax::qso_rec_init(void)
{
	/// This is always initialised because the flag WEFAX_AdifLog
	/// may be set in the middle of an image reception.
	double dial = ctx.spectrum ? ctx.spectrum->dial_hz() : 0.0 ;
	m_qso_freq = dial + m_impl->carrier();
}

/// Called once a QSO rec has been filled with information. Saved to adif file.
void wefax::qso_rec_save(void)
{
	if (cfg.WEFAX_AdifLog == false) {
		return ;
	}

	// SimpleDigi: fldigi added the record to its logbook and wrote the ADIF
	// file; here the record is an event and the host keeps the log.
	if (!ctx.events) return ;
	std::string freq = std::to_string((long long)m_qso_freq);
	const char * fields[] = { "call", "Wefax", "mode", log_name(), "freqHz", freq.c_str() };
	ctx.events->message("wefax.log", m_qso_notes.c_str(), fields, 3);
}

/// Called when changing the carrier in the GUI, and by class modem with 1000Hz, when initializing.
/// SimpleDigi: the host sets the carrier; the modem moves itself back to
/// WEFAX_Center each time receiving or sending starts, as in fldigi.
void wefax::set_freq(double freq)
{
	m_tuned_hz = freq;
	own_set_freq(freq);
}

/// The modem's own moves: to WEFAX_Center, and AFC's.
void wefax::own_set_freq(double freq)
{
	ModemBase::set_freq(freq);
	/// This must recompute the increments of the trigonometric tables.
	m_impl->set_carrier(freq);
}

// String telling the tx and rx internal state.
std::string wefax::state_string(void) const
{
	return m_impl->state_string();
}
