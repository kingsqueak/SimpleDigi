// fsq-pic.cxx -- SimpleDigi's headless replacement for fldigi's fsq-pic.cxx.
//
// NOT a copy. fldigi's file of the same name holds FSQ's picture windows
// (FLTK: receive window with phase and slant controls, send window, size
// menu, image loading). fsq.cxx #includes "fsq-pic.cxx" and finds this file.
// What remains:
//   receive: the picture goes to a headless picture buffer
//            (compat/include/picture.h) that reports each complete row to
//            the image-row hooks; the manual phase/slant correction and its
//            raw-video buffer are left out;
//   send:    a binary PPM/PGM (send_picture(), modem_decode tx -image) is
//            staged at one of FSQ's sizes; the transmission's text must carry
//            the picture header ("allcall% S" for colour 160x120, "allcall% m"
//            for grey 120x150), and the picture follows the end of that line.
#include <cstring>
#include "picture.h"

static PocWidget	fsqpic_hidden;
Fl_Double_Window	*fsqpicRxWin = 0;
picture				*fsqpicRx = 0;
Fl_Double_Window	*fsqpicTxWin = &fsqpic_hidden;   // "visible" while a picture is staged

// the send window's size menu: value() is the index fsq::send_image reads
struct fsq_size_menu : PocWidget { int v = 0; int value() const { return v; } void value(int x) { v = x; } };
static fsq_size_menu fsq_size_choice;
fsq_size_menu		*selfsqpicSize = &fsq_size_choice;

static std::vector<unsigned char> fsqxmtimg;   // staged picture, RGB

// ---- receive ----------------------------------------------------------------
void fsq_showRxViewer(int W, int H, char itype)
{
	if (!fsqpicRx) {
		fsqpicRx = new picture(2, 2, W, H);
		fsqpicRx->rx_rows(true);
	}
	fsqpicRx->start(W, H);
}

void fsq_updateRxPic(unsigned char data, int pos)
{
	if (fsqpicRx) fsqpicRx->pixel(data, pos);
}

void fsq_enableshift() {}   // fldigi: picture complete, enable the correction controls
void fsq_clear_rximage() { if (fsqpicRx) fsqpicRx->clear(); }

// ---- send -------------------------------------------------------------------
void fsq_updateTxPic(unsigned char, int) {}   // fldigi: draws the picture being sent
void fsq_clear_tximage() {}

int fsqpic_TxGetPixel(int pos, int color)
{
	size_t i = 3 * (size_t)pos + color;
	return i < fsqxmtimg.size() ? fsqxmtimg[i] : 0;
}

// Size menu index, width, height, colour, as fsq::send_image reads them.
static const struct { int idx, w, h; bool colour; char code; } fsq_sizes[] = {
	{ 0, 160, 120, true, 'S' }, { 1, 320, 240, true, 'L' }, { 2, 640, 480, false, 'F' },
	{ 3, 640, 480, true, 'V' }, { 4, 240, 300, true, 'P' }, { 5, 240, 300, false, 'p' },
	{ 6, 120, 150, true, 'M' }, { 7, 120, 150, false, 'm' },
};

// Stage a picture: colour at 160x120 (header "% S"), grey at 120x150 ("% m").
static bool fsq_send_file(const char *path, bool grey)
{
	if (!active_modem || active_modem->get_mode() != MODE_FSQ) return false;
	const int k = grey ? 7 : 0;
	Fl_Shared_Image *img = Fl_Shared_Image::get(path, fsq_sizes[k].w, fsq_sizes[k].h);
	if (!img) return false;
	fsqxmtimg.assign((const unsigned char *)img->data()[0],
		(const unsigned char *)img->data()[0] + (size_t)fsq_sizes[k].w * fsq_sizes[k].h * 3);
	img->release();
	selfsqpicSize->value(fsq_sizes[k].idx);
	fsqpicTxWin->show();
	active_modem->fsq_send_image(std::string("allcall% ") + fsq_sizes[k].code);
	return true;
}
static const picture_sender fsq_sender(fsq_send_file);
