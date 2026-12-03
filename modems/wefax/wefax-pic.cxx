// wefax-pic.cxx -- SimpleDigi's headless replacement for fldigi's wefax-pic.cxx.
//
// NOT a copy. fldigi's file of the same name is WEFAX's user interface: the
// receive window (scrolling picture, LPM, centring, slant, noise removal,
// binary threshold, skip-APT/phasing and abort buttons, saving PNG files)
// and the send window (load an image, choose LPM, send in colour or grey).
// wefax.cxx called it through the static class wefax_pic; what is left of it
// is members of the modem (fldigi kept one picture state for the program):
//   receive: each fax line leaves as a grey image row of kind IMAGE_FAX
//            through the modem's event sink, width = the fax width (1809
//            pixels for IOC 576, 904 for IOC 288), height open (0) until the
//            fax ends; the end of a fax (APT stop) ends the picture and is a
//            "wefax.image" message with the file name fldigi would have saved
//            it under;
//   send:    send_picture() takes an RGB picture and sends it in grey at the
//            fax width (fldigi's send window, and XML-RPC with a file).
// Left out, all of them display work: horizontal centring, slant correction,
// noise removal, the binary threshold, and writing PNG files.
#include <config.h>
#include <string>
#include <vector>
#include "wefax.h"

static const int bytes_per_pix = 3;      // wefax.cxx counts pixel positions in RGB bytes
static const int lpm_send = 120;         // fldigi's default (and its send window's): 120 lines a minute

// ---- receive ----------------------------------------------------------------
void wefax::fax_rx_start(void)
{
	if (ctx.events) ctx.events->image_start_kind(simpledigi::EventSink::IMAGE_FAX, m_rx_width, 0);
	m_rx_rows = 0;
	m_rx_line.assign(m_rx_width, 255);
}

void wefax::fax_rx_flush(void)
{
	if (m_rx_row < 0 || m_rx_width <= 0) return;
	if (ctx.events) ctx.events->image_row_grey(m_rx_rows, m_rx_width, m_rx_line.data());
	m_rx_rows++;
	m_rx_line.assign(m_rx_width, 255);
}

void wefax::fax_rx_end(void)
{
	if (m_rx_row < 0) return;
	fax_rx_flush();
	if (ctx.events) ctx.events->image_end(m_rx_rows, m_rx_rows);
	m_rx_row = -1;
}

// A grey pixel at byte position pos (3 bytes a pixel, as fldigi's RGB picture).
void wefax::update_rx_pic_bw(unsigned char data, int pix_pos)
{
	pix_pos = (pix_pos / bytes_per_pix) * bytes_per_pix;
	if (m_rx_width <= 0 || pix_pos < 0) return;
	int row = pix_pos / (m_rx_width * bytes_per_pix);
	int col = (pix_pos / bytes_per_pix) % m_rx_width;
	if (m_rx_row < 0) { fax_rx_start(); m_rx_row = row; }
	while (m_rx_row < row) {   // a new line: hand the finished one on (and any skipped)
		fax_rx_flush();
		m_rx_row++;
	}
	if (row == m_rx_row) m_rx_line[col] = data;
}

void wefax::resize_rx_viewer(int width_img)
{
	fax_rx_end();
	m_rx_width = width_img > 0 && width_img <= 4096 ? width_img : 0;
}

void wefax::abort_rx_viewer(void) { fax_rx_end(); }   // reception ended or reset

// A fax is complete (APT stop): fldigi saved it as a PNG file and logged it.
void wefax::save_image(const std::string & fil_name, const std::string & extra_comments)
{
	int rows = m_rx_rows + (m_rx_row >= 0 ? 1 : 0);
	fax_rx_end();
	if (ctx.events) {
		std::string r = std::to_string(rows);
		const char *fields[] = { "name", fil_name.c_str(), "rows", r.c_str() };
		ctx.events->message("wefax.image", extra_comments.c_str(), fields, 2);
	}
	qso_rec_save();
}

// ---- send -------------------------------------------------------------------
// fldigi sent a picture loaded from a file, in grey (the red byte of each
// pixel) when sent from XML-RPC; grey makes no difference here either.
bool wefax::send_picture(const unsigned char *rgb, int w, int h, bool)
{
	if (!rgb || w <= 0 || h <= 0) return false;
	m_xmtimg.assign(rgb, rgb + (size_t)w * h * bytes_per_pix);
	set_tx_parameters(lpm_send, m_xmtimg.data(), false, w, h);
	return true;
}
