// thor-pic.cxx -- THOR's pictures and avatars, headless (SimpleDigi).
//
// NOT a copy. fldigi's file of the same name holds THOR's picture windows
// (FLTK: receive and send windows, the avatar box, phase and slant controls,
// image file loading and scaling). thor.cxx #includes "thor-pic.cxx" and
// finds this file instead. What remains, as members of the modem (fldigi
// kept one picture state for the program):
//   receive: pictures and avatars go to the modem's RxPicture buffers
//            (modems/base/rx_picture.h), which hand each row to the modem's
//            event sink; the end of a picture is thor_enableshift();
//   send:    send_picture() takes a picture of one of THOR's sizes and starts
//            it as the send window's button did; send_avatar() takes the
//            59 x 74 avatar.
// Left out: the manual phase and slant correction of a received picture
// (thor_correct_video, the raw video buffer), saving pictures to files,
// and scaling an image to the chosen size.

// ---- receive ------------------------------------------------------------------
// THOR's picture sizes: header character, width, height
static const struct { char c; int w, h; } thor_sizes[] = {
	{ 'T', 59, 74 }, { 't', 59, 74 },
	{ 'M', 120, 150 }, { 'm', 120, 150 },
	{ 'P', 240, 300 }, { 'p', 240, 300 },
	{ 'S', 160, 120 }, { 's', 160, 120 },
	{ 'L', 320, 240 }, { 'l', 320, 240 },
	{ 'V', 640, 480 }, { 'v', 640, 480 }, { 'F', 640, 480 },
};

void thor::thor_showRxViewer(char itype)
{
	for (auto &s : thor_sizes)
		if (s.c == itype) {
			picRx.start(s.w, s.h);
			return;
		}
}

void thor::thor_updateRxPic(unsigned char data, int pos)
{
	picRx.pixel(data, pos);
}

// thor.cxx calls this when a picture or avatar has been received
void thor::thor_enableshift()
{
	picRx.finish();       // fldigi: saved it, and enabled the correction controls
	avatarRx.finish();
}

void thor::thor_clear_avatar()   // an avatar (59 x 74) begins
{
	avatarRx.start(59, 74);
}

void thor::thor_update_avatar(unsigned char data, int pos)
{
	avatarRx.pixel(data, pos);
}

// ---- send -----------------------------------------------------------------------
int thor::thorpic_TxGetPixel(int pos, int color)
{
	if (3 * pos + color >= (int)thor_txrgb.size()) return 0;
	return thor_txrgb[3 * pos + color];
}

int thor::thor_get_avatar_pixel(int pos, int color)
{
	return (int)avatar[3 * pos + color];
}

// the size index the send window offers (same order as its choice box)
static const struct { int w, h; char colour, mono; } thor_send_sizes[] = {
	{ 59, 74, 'T', 't' }, { 120, 150, 'M', 'm' }, { 240, 300, 'P', 'p' },
	{ 160, 120, 'S', 's' }, { 320, 240, 'L', 'l' }, { 640, 480, 'V', 'F' },
};

bool thor::accepts_picture(int w, int h) const
{
	if (!(cap & CAP_IMG)) return false;
	for (const auto &s : thor_send_sizes)
		if (s.w == w && s.h == h) return true;
	return false;
}

bool thor::send_picture(const unsigned char *img, int w, int h, bool grey)
{
	if (!img) return false;
	const auto *choice = thor_send_sizes;
	for (int i = 0; i < 6; i++)
		if (choice[i].w == w && choice[i].h == h) {
			thor_tx_size = i;
			thor_txrgb.assign(img, img + (size_t)w * h * 3);
			std::string header = "pic% ";
			header[4] = grey ? choice[i].mono : choice[i].colour;
			thor_send_image(header, grey);
			return true;
		}
	return false;
}

void thor::send_avatar(const unsigned char *img)
{
	if (!img) return;
	memcpy(avatar, img, sizeof avatar);
	avatarheader = "\npic%A";
	// fldigi: thor_send_avatar(), which started a transmission if none was running
}
