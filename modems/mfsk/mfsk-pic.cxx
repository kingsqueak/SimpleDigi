// mfsk-pic.cxx -- SimpleDigi's headless replacement for fldigi's mfsk-pic.cxx.
//
// NOT a copy. fldigi's file of the same name holds MFSK's picture windows
// (FLTK: receive and send windows, buttons, image file loading). mfsk.cxx
// #includes "mfsk-pic.cxx", and finds this file instead, so mfsk.cxx itself
// stays unmodified. What remains here:
//   receive: the received picture goes to a headless picture buffer
//            (compat/include/picture.h) that reports each complete row to
//            the image-row hooks;
//   send:    mfsk_stage_picture() takes an RGB picture in place of an image
//            file, then pic_TxSendColor() / pic_TxSendGrey() start it as
//            the send window's buttons did.
// The widget globals mfsk.h declares exist as invisible stand-ins.
#include <cstdio>
#include <cstring>
#include <vector>
#include "mfsk_picture.h"

Fl_Double_Window	*picRxWin = 0;
picture			*picRx = 0;
Fl_Double_Window	*picTxWin = 0;
picture			*picTx = 0;
static PocWidget	pic_hidden;
Fl_Button	*btnpicTxSPP = &pic_hidden;
Fl_Button	*btnpicTxSendColor = &pic_hidden;
Fl_Button	*btnpicTxSendGrey = &pic_hidden;
Fl_Button	*btnpicTxSendAbort = &pic_hidden;
Fl_Button	*btnpicTxLoad = &pic_hidden;
Fl_Button	*btnpicTxClose = &pic_hidden;

Fl_Shared_Image	*TxImg = 0;
unsigned char *xmtimg = 0;      // staged picture, RGB
unsigned char *xmtpicbuff = 0;  // what the modem sends
static int xmtW = 0, xmtH = 0;

mfsk *serviceme = 0;
int	txSPP = 8;

// ---- receive ----------------------------------------------------------------
void updateRxPic(unsigned char data, int pos)
{
	picRx->pixel(data, pos);
}

void createRxViewer()
{
	picRxWin = &pic_hidden;
	picRx = new picture(2, 2, 136, 104);
	picRx->rx_rows(true);
}

void showRxViewer(int W, int H)
{
	if (!picRx) createRxViewer();
	picRx->start(W, H);
}

void deleteRxViewer()
{
	delete picRx;
	picRx = 0;
	picRxWin = 0;
	serviceme = 0;
}

// ---- send -------------------------------------------------------------------
void updateTxPic(unsigned char) {}   // the send window's preview: nothing to draw

void createTxViewer() { picTxWin = &pic_hidden; }
void TxViewerResize(int, int) {}
void showTxViewer(int, int) {}
void deleteTxViewer() { picTxWin = 0; }

bool mfsk_stage_picture(const unsigned char *rgb, int w, int h)
{
	if (!rgb || w <= 0 || h <= 0 || w > 4095 || h > 4095) return false;
	delete [] xmtimg;
	xmtimg = new unsigned char[(size_t)w * h * 3];
	memcpy(xmtimg, rgb, (size_t)w * h * 3);
	xmtW = w;
	xmtH = h;
	return true;
}

void mfsk_set_tx_speed(int spp)   // 8 (normal), 4 (X2) or 2 (X4) samples a pixel
{
	txSPP = (spp == 4 || spp == 2) ? spp : 8;
}

// mfsk::send_color_image / send_Grey_image (macros) load a picture file here.
// Headless: a binary PPM or PGM file (compat/picture.cxx read_pnm).
int load_image(const char *n)
{
	if (serviceme != active_modem) return 0;
	std::vector<unsigned char> rgb;
	int w = 0, h = 0;
	if (!read_pnm(n, rgb, w, h)) return 0;
	return mfsk_stage_picture(rgb.data(), w, h) ? 1 : 0;
}

void pic_TxSendColor()
{
	if (!serviceme || !xmtimg) return;
	serviceme->TXspp = txSPP;
	int W = xmtW, H = xmtH;
	delete [] xmtpicbuff;
	xmtpicbuff = new unsigned char [W*H*3];
	unsigned char *outbuf = xmtpicbuff;
	unsigned char *inbuf = xmtimg;
	for (int iy = 0; iy < H; iy++) {   // each row is sent as its red, then green, then blue line
		int rowstart = iy * W * 3;
		for (int rgb = 0; rgb < 3; rgb++)
			for (int ix = 0; ix < W; ix++)
				outbuf[rowstart + rgb*W + ix] = inbuf[rowstart + rgb + ix*3];
	}
	if (serviceme->TXspp == 8)
		snprintf(serviceme->picheader, PICHEADER, "\nSending Pic:%dx%dC;", W, H);
	else
		snprintf(serviceme->picheader, PICHEADER, "\nSending Pic:%dx%dCp%d;", W, H, serviceme->TXspp);
	serviceme->xmtbytes = W * H * 3;
	serviceme->color = true;
	serviceme->rgb = 0;
	serviceme->col = 0;
	serviceme->row = 0;
	serviceme->pixelnbr = 0;
	start_tx();
	serviceme->startpic = true;
}

void pic_TxSendGrey()
{
	if (!serviceme || !xmtimg) return;
	serviceme->TXspp = txSPP;
	int W = xmtW, H = xmtH;
	delete [] xmtpicbuff;
	xmtpicbuff = new unsigned char [W*H];
	for (int i = 0; i < W*H; i++)
		xmtpicbuff[i] = (31 * xmtimg[i*3] + 61 * xmtimg[i*3 + 1] + 8 * xmtimg[i*3 + 2]) / 100;
	if (serviceme->TXspp == 8)
		snprintf(serviceme->picheader, PICHEADER, "\nSending Pic:%dx%d;", W, H);
	else
		snprintf(serviceme->picheader, PICHEADER, "\nSending Pic:%dx%dp%d;", W, H, serviceme->TXspp);
	serviceme->xmtbytes = W * H;
	serviceme->color = false;
	serviceme->col = 0;
	serviceme->row = 0;
	serviceme->pixelnbr = 0;
	start_tx();
	serviceme->startpic = true;
}

static bool mfsk_send_file(const char *path, bool grey)
{
	if (!serviceme || serviceme != active_modem) return false;
	if (!load_image(path)) return false;
	if (grey) pic_TxSendGrey(); else pic_TxSendColor();
	return true;
}
static const picture_sender mfsk_sender(mfsk_send_file);

// ---- unchanged helpers --------------------------------------------------------
int print_time_left(float time_sec, char *str, size_t len,
			  const char *prefix, const char *suffix)
{
	int time_min = (int)(time_sec / 60);
	time_sec -= time_min * 60;

	if (time_min)
		return snprintf(str, len, "%s %02dm %2.1fs%s",
				prefix, time_min, time_sec, suffix);
	else
		return snprintf(str, len, "%s %2.1fs%s", prefix, time_sec, suffix);
}

void setpicture_link(mfsk *me)
{
	serviceme = me;
}
