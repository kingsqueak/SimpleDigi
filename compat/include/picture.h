// Stand-in for fldigi's picture widget (picture.h / picture.cxx, an FLTK
// widget that draws received and transmitted pictures). Nothing is drawn.
//
// A picture holds an RGB buffer (3 bytes a pixel, rows top to bottom) that
// the modem writes with pixel(data, pos). A picture switched to receive
// (rx_rows(true)) hands each row to the image-row hook as soon as all its
// bytes have been written, and the end of the picture to put_image_end:
// these hooks are the engine's future `image-row` event (compat/shim.cxx).
#ifndef picture_H
#define picture_H

#include <vector>
#include "fltk_stub.h"

// image-row hooks (defined in compat/shim.cxx)
void put_image_start(int width, int height);
void put_image_row(int row, int width, const unsigned char *rgb);
void put_image_end(int rows_received, int height);

// Reads a binary PPM (P6) or PGM (P5) file with maxval 255 into RGB, 3 bytes
// a pixel. Headless stand-in for loading a picture file to send (fldigi
// loads PNG, JPEG, ... through FLTK). False if the file is not one of those.
bool read_pnm(const char *path, std::vector<unsigned char> &rgb, int &w, int &h);

// Headless picture sending. Each modem that sends pictures (MFSK, THOR) has
// one static picture_sender; send_picture() offers the file to each, and the
// one whose modem is the active modem sends it. False if none did.
struct picture_sender { explicit picture_sender(bool (*send)(const char *path, bool grey)); };
bool send_picture(const char *path, bool grey);

class picture : public PocWidget {
public:
	picture(int x, int y, int w, int h, int bg_col = 0);
	static const int depth = 3;

	void rx_rows(bool on) { emit = on; }   // receive picture: report rows to the hooks
	void start(int w, int h);              // a new picture of w x h begins (resize + clear)

	void pixel(unsigned char data, int pos);
	unsigned char pixel(int pos);
	void video(unsigned char const *data, int len);
	void clear();
	void resize(int x, int y, int w, int h);
	void resize_height(int new_height, bool clear_img);
	int  save_png(const char *filename, bool monochrome = false, const char *extra_comments = 0);
	int  pix_width() const { return width; }
	int  pix_height() const { return height; }
	const unsigned char *buffer() const { return buf.data(); }
	void set_binary(bool) {}
	void slant(int) {}
	void shift_center(int) {}
	void shift_horizontal_center(int) {}
	void stretch(double) {}
	void set_zoom(int) {}

private:
	void finish();                         // flush rows not yet reported, then put_image_end
	std::vector<unsigned char> buf;
	std::vector<int> filled;               // bytes written in each row
	std::vector<bool> sent;                // row already reported
	int width, height, rows_sent;
	bool emit, open;
};

#endif
