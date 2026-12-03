// ifkp-pic.cxx -- SimpleDigi's headless replacement for fldigi's ifkp-pic.cxx.
//
// NOT a copy. fldigi's file of the same name holds IFKP's picture windows
// (FLTK: receive window with phase and slant controls, send window with a
// size menu, the received-avatar panel). ifkp.cxx #includes "ifkp-pic.cxx"
// and finds this file. What remains, as members of the modem (fldigi kept one
// picture state for the program):
//   receive: pictures and avatars (59x74, the sending station's portrait) go
//            to the modem's two RxPictures (modems/base/rx_picture.h), which
//            hand each complete row to the modem's event sink, and the end of
//            the picture when its last row is in; the manual phase/slant
//            correction and its raw-video buffer are left out;
//   send:    send_picture() takes an RGB picture: a 59x74 one is sent as this
//            station's avatar ("pic%A"), any other is staged at 160x120,
//            colour ("pic%S") or grey ("pic%s"), as the send window did with
//            a loaded file; the header goes out with the picture.
//            send_avatar() takes the avatar, or sends Tux (tux.cxx).

extern const unsigned char tux_img[59 * 74 * 3];   // tux.cxx: the default avatar

// ---- receive ----------------------------------------------------------------
void ifkp::ifkp_showRxViewer(char itype)
{
	int W = 320, H = 240;
	switch (itype) {
		case 'L' : case 'l' : W = 320; H = 240; break;
		case 'S' : case 's' : W = 160; H = 120; break;
		case 'V' : case 'F' : case 'v' : W = 640; H = 480; break;
		case 'P' : case 'p' : W = 240; H = 300; break;
		case 'M' : case 'm' : W = 120; H = 150; break;
		case 'T' : case 't' : W = 59; H = 74; break;
	}
	picRx.start(W, H);
}

void ifkp::ifkp_updateRxPic(unsigned char data, int pos) { picRx.pixel(data, pos); }

// fldigi: the picture is complete, enable the correction controls. Here the
// picture (or the avatar) ends (image_end).
void ifkp::ifkp_enableshift()
{
	if (b_ava) avatarRx.finish();
	else picRx.finish();
}

// fldigi: the receive window's abort button cleared the picture.
void ifkp::ifkp_clear_rximage() { picRx.finish(); }

// a station's avatar is about to arrive
void ifkp::ifkp_clear_avatar() { avatarRx.start(59, 74); }

void ifkp::ifkp_update_avatar(unsigned char data, int pos) { avatarRx.pixel(data, pos); }

// ---- send -------------------------------------------------------------------
int ifkp::ifkppic_TxGetPixel(int pos, int color)
{
	size_t i = 3 * (size_t)pos + color;
	return i < xmtimg.size() ? xmtimg[i] : 0;
}

int ifkp::ifkp_get_avatar_pixel(int pos, int color)
{
	return (pos >= 0 && pos < 59 * 74) ? avatar[3 * pos + color] : 0;
}

void ifkp::send_avatar(const unsigned char *img)
{
	memcpy(avatar, img ? img : tux_img, sizeof avatar);
	ifkp_send_avatar();
}

// A 59x74 picture is sent as this station's avatar (grey or not: an avatar is
// always colour); any other is scaled to 160x120 (size menu entry 3) by taking
// the nearest pixel, as the shim's picture loader did for fldigi's send window.
bool ifkp::send_picture(const unsigned char *img, int w, int h, bool grey)
{
	if (!img || w <= 0 || h <= 0) return false;
	if (w == 59 && h == 74) {
		send_avatar(img);
		return true;
	}
	const int W = 160, H = 120;
	xmtimg.assign((size_t)W * H * 3, 0);
	for (int y = 0; y < H; y++)
		for (int x = 0; x < W; x++)
			for (int c = 0; c < 3; c++)
				xmtimg[((size_t)y * W + x) * 3 + c] = img[((size_t)(y * h / H) * w + x * w / W) * 3 + c];
	txpic_size = 3;
	txpic_staged = true;
	ifkp_send_image(grey ? " pic%s" : " pic%S", grey);
	return true;
}
