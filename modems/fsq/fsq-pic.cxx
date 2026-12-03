// fsq-pic.cxx -- SimpleDigi's headless replacement for fldigi's fsq-pic.cxx.
//
// NOT a copy. fldigi's file of the same name holds FSQ's picture windows
// (FLTK: receive window with phase and slant controls, send window, size
// menu, image loading). fsq.cxx #includes "fsq-pic.cxx" and finds this file.
// What remains, as members of the modem (fldigi kept one picture state for
// the program):
//   receive: the picture goes to the modem's RxPicture
//            (modems/base/rx_picture.h), which hands each complete row to the
//            modem's event sink, and the end of the picture when its last
//            row is in; the manual phase/slant correction and its raw-video
//            buffer are left out;
//   send:    send_picture() takes an RGB picture and stages it at one of
//            FSQ's sizes, as the send window did with a loaded file; the
//            transmission's text must carry the picture header ("allcall% S"
//            for colour 160x120, "allcall% m" for grey 120x150), and the
//            picture follows the end of that line.

// ---- receive ----------------------------------------------------------------
void fsq::fsq_showRxViewer(int W, int H)
{
	picRx.start(W, H);
}

void fsq::fsq_updateRxPic(unsigned char data, int pos)
{
	picRx.pixel(data, pos);
}

// fldigi: the picture is complete, enable the correction controls. Here the
// picture ends (image_end).
void fsq::fsq_enableshift() { picRx.finish(); }

// fldigi: the receive window's abort button cleared the picture.
void fsq::fsq_clear_rximage() { picRx.finish(); }

// ---- send -------------------------------------------------------------------
int fsq::fsqpic_TxGetPixel(int pos, int color)
{
	size_t i = 3 * (size_t)pos + color;
	return i < xmtimg.size() ? xmtimg[i] : 0;
}

// Size menu index, width, height, colour, as fsq::send_image reads them.
static const struct { int idx, w, h; bool colour; char code; } fsq_sizes[] = {
	{ 0, 160, 120, true, 'S' }, { 1, 320, 240, true, 'L' }, { 2, 640, 480, false, 'F' },
	{ 3, 640, 480, true, 'V' }, { 4, 240, 300, true, 'P' }, { 5, 240, 300, false, 'p' },
	{ 6, 120, 150, true, 'M' }, { 7, 120, 150, false, 'm' },
};

// Stage a picture: colour at 160x120 (header "% S"), grey at 120x150 ("% m").
// It is scaled to that size by taking the nearest pixel, as the shim's
// picture loader did for fldigi's send window.
bool fsq::send_picture(const unsigned char *img, int w, int h, bool grey)
{
	if (!img || w <= 0 || h <= 0) return false;
	const int k = grey ? 7 : 0;
	const int W = fsq_sizes[k].w, H = fsq_sizes[k].h;
	xmtimg.assign((size_t)W * H * 3, 0);
	for (int y = 0; y < H; y++)
		for (int x = 0; x < W; x++)
			for (int c = 0; c < 3; c++)
				xmtimg[((size_t)y * W + x) * 3 + c] = img[((size_t)(y * h / H) * w + x * w / W) * 3 + c];
	txpic_size = fsq_sizes[k].idx;
	txpic_staged = true;
	fsq_send_image(std::string("allcall% ") + fsq_sizes[k].code);
	return true;
}
