// wefax-pic.cxx -- SimpleDigi's headless replacement for fldigi's wefax-pic.cxx.
//
// NOT a copy. fldigi's file of the same name is WEFAX's user interface: the
// receive window (scrolling picture, LPM, centring, slant, noise removal,
// binary threshold, skip-APT/phasing and abort buttons, saving PNG files)
// and the send window (load an image, choose LPM, send in colour or grey).
// wefax.cxx calls it through the static class wefax_pic (wefax-pic.h); this
// file implements that class without a toolkit:
//   receive: each fax line leaves as a grey image row of kind IMAGE_FAX
//            (hooksink.h), width = the fax width (1809 pixels for IOC 576,
//            904 for IOC 288), height open (0) until the fax ends; the end
//            of a fax (APT stop) ends the picture and is a "wefax.image"
//            message with the file name fldigi would have saved it under;
//   send:    send_picture() (modem_decode tx -image) loads a binary PPM/PGM
//            and sends it in grey at 120 lines a minute.
// Left out, all of them display work: horizontal centring, slant correction,
// noise removal, the binary threshold, and writing PNG files.
#include <config.h>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>
#include "wefax.h"
#include "wefax-pic.h"
#include "picture.h"
#include "fl_digi.h"
#include "trx.h"
#include "hooksink.h"
#include "poc.h"

LPM_VALUES all_lpm_values[4] = {
	{ 240, "240" },
	{ 120, "120" },
	{  90,  "90" },
	{  60,  "60" },
};
static const int nb_lpm_values = sizeof(all_lpm_values) / sizeof(all_lpm_values[0]);
static const int lpm_default_idx = 1 ;   // 120 lines a minute

static wefax *wefax_serviceme = 0;
static const int bytes_per_pix = 3;      // wefax.cxx counts pixel positions in RGB bytes

// ---- receive ----------------------------------------------------------------
namespace {
struct fax_rx {
	int width = 0;              // pixels a line (from resize_rx_viewer)
	int row = -1;               // line being filled; -1: no fax open
	int rows = 0;               // lines sent so far in this fax
	std::vector<unsigned char> line;
	void start()
	{
		if (simpledigi::hook_sink)
			simpledigi::hook_sink->image_start_kind(simpledigi::HookSink::IMAGE_FAX, width, 0);
		else
			put_image_start(width, 0);   // modem_decode: an open-ended picture (shim_c)
		rows = 0;
		line.assign(width, 255);
	}
	void flush()
	{
		if (row < 0 || width <= 0) return;
		if (simpledigi::hook_sink) simpledigi::hook_sink->image_row_grey(rows, width, line.data());
		else fax_row_store(rows, width, line.data());
		rows++;
		line.assign(width, 255);
	}
	void end()
	{
		if (row < 0) return;
		flush();
		if (simpledigi::hook_sink) simpledigi::hook_sink->image_end(rows, rows);
		else put_image_end(rows, rows);
		row = -1;
	}
	static void fax_row_store(int row, int width, const unsigned char *grey);
};
fax_rx rx;
}

void wefax_fax_row_store(int row, int width, const unsigned char *grey);   // compat/shim_c.cxx
void fax_rx::fax_row_store(int row, int width, const unsigned char *grey) { wefax_fax_row_store(row, width, grey); }

int wefax_pic::normalize_lpm( double the_lpm )
{
	for( int ix_lpm = 0 ; ix_lpm < nb_lpm_values ; ++ix_lpm ) {
		int curr_lpm = all_lpm_values[ ix_lpm ].m_value ;
		if( std::fabs( the_lpm - curr_lpm ) < 3.0 ) {
			return curr_lpm ;
		}
	};
	return all_lpm_values[ lpm_default_idx ].m_value ;
}

int wefax_pic::update_rx_pic_col(unsigned char data, int pix_pos)
{
	if (rx.width <= 0 || pix_pos < 0) return 0;
	int row = pix_pos / (rx.width * bytes_per_pix);
	int col = (pix_pos / bytes_per_pix) % rx.width;
	if (rx.row < 0) { rx.start(); rx.row = row; }
	while (rx.row < row) {   // a new line: hand the finished one on (and any skipped)
		rx.flush();
		rx.row++;
	}
	if (row == rx.row && pix_pos % bytes_per_pix == 0) rx.line[col] = data;
	return row + 1;
}

void wefax_pic::update_rx_pic_bw(unsigned char data, int pix_pos)
{
	update_rx_pic_col(data, (pix_pos / bytes_per_pix) * bytes_per_pix);
}

void wefax_pic::resize_rx_viewer(int width_img)
{
	rx.end();
	rx.width = width_img > 0 && width_img <= 4096 ? width_img : 0;
}

void wefax_pic::abort_rx_viewer(void) { rx.end(); }   // reception ended or reset
void wefax_pic::set_rx_label(const std::string &) {}
void wefax_pic::skip_rx_apt(void) {}         // fldigi: show the "skip phasing" button
void wefax_pic::skip_rx_phasing(bool) {}     // fldigi: show the picture controls
void wefax_pic::set_manual(bool) {}          // fldigi: the "manual" button's state
void wefax_pic::update_auto_center(bool) {}
void wefax_pic::delete_rx_viewer(void) { rx.end(); }

// A fax is complete (APT stop): fldigi saved it as a PNG file and logged it.
void wefax_pic::save_image(const std::string & fil_name, const std::string & extra_comments)
{
	int rows = rx.rows + (rx.row >= 0 ? 1 : 0);
	rx.end();
	proto_message("wefax.image", extra_comments, { "name", fil_name, "rows", std::to_string(rows) });
	if (wefax_serviceme) wefax_serviceme->qso_rec_save();
}

// ---- send -------------------------------------------------------------------
static std::vector<unsigned char> wefax_xmtimg;   // RGB, as fldigi's send buffer

void wefax_pic::set_tx_pic(unsigned char, int, int, bool) {}   // fldigi: draws the line being sent
void wefax_pic::tx_viewer_resize(int, int) {}
void wefax_pic::restart_tx_viewer(void) {}
void wefax_pic::abort_tx_viewer(void) {}
void wefax_pic::delete_tx_viewer(void) { wefax_xmtimg.clear(); }
void wefax_pic::setwefax_map_link(wefax *me) { wefax_serviceme = me; }
void wefax_pic::create_both(bool) {}
void wefax_pic::cb_mnu_pic_viewer_tx(Fl_Menu_ *, void *) {}

static bool wefax_load(const char *path, int &w, int &h)
{
	Fl_Shared_Image *img = Fl_Shared_Image::get(path);
	if (!img) return false;
	w = img->w(); h = img->h();
	const unsigned char *p = (const unsigned char *)img->data()[0];
	wefax_xmtimg.assign(p, p + (size_t)w * h * 3);
	img->release();
	return true;
}

// fldigi: load an image named by an XML-RPC client and send it in grey
void wefax_pic::send_image(const std::string & fil_nam)
{
	int w = 0, h = 0;
	if (!wefax_serviceme || wefax_serviceme != active_modem) return;
	if (!wefax_load(fil_nam.c_str(), w, h)) {
		wefax_serviceme->transmit_lock_release("cannot read " + fil_nam);
		return;
	}
	wefax_serviceme->set_tx_parameters(all_lpm_values[lpm_default_idx].m_value, wefax_xmtimg.data(), false, w, h);
	start_tx();
}

static bool wefax_send_file(const char *path, bool)
{
	if (!wefax_serviceme || wefax_serviceme != active_modem) return false;
	int w = 0, h = 0;
	if (!wefax_load(path, w, h)) return false;
	wefax_serviceme->set_tx_parameters(all_lpm_values[lpm_default_idx].m_value, wefax_xmtimg.data(), false, w, h);
	start_tx();
	return true;
}
static const picture_sender wefax_sender(wefax_send_file);
