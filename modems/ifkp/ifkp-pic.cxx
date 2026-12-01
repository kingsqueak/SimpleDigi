// ifkp-pic.cxx -- SimpleDigi's headless replacement for fldigi's ifkp-pic.cxx.
//
// NOT a copy. fldigi's file of the same name holds IFKP's picture windows
// (FLTK: receive window with phase and slant controls, send window with a
// size menu, the received-avatar panel). ifkp.cxx #includes "ifkp-pic.cxx"
// and finds this file. What remains:
//   receive: pictures and avatars (59x74, the sending station's portrait) go
//            to headless picture buffers (compat/include/picture.h) that
//            report each complete row to the image-row hooks; the manual
//            phase/slant correction and its raw-video buffer are left out;
//   send:    a binary PPM/PGM (send_picture(), modem_decode tx -image) is
//            staged at 160x120, colour ("pic%S") or grey ("pic%s"); the
//            header goes out with the picture. A 59x74 one is sent as this
//            station's avatar ("pic%A").
#include <cstring>
#include <vector>
#include "picture.h"

extern unsigned char tux_img[59 * 74 * 3];   // tux.cxx: the default avatar

static PocWidget	ifkppic_hidden;
Fl_Double_Window	*ifkppicRxWin = 0;
picture				*ifkppicRx = 0;
Fl_Double_Window	*ifkppicTxWin = &ifkppic_hidden;   // "visible" while a picture is staged
static picture		*ifkp_avatar = 0;                  // received avatars

struct ifkp_size_menu : PocWidget { int v = 0; int value() const { return v; } void value(int x) { v = x; } };
static ifkp_size_menu ifkp_size_choice;
ifkp_size_menu		*selifkppicSize = &ifkp_size_choice;

static std::vector<unsigned char> ifkpxmtimg;   // staged picture, RGB
static Fl_Shared_Image	*my_avatar_img = 0;
static unsigned char avatar[59 * 74 * 3];        // the avatar this station sends

std::string ifkp::imageheader;
std::string ifkp::avatarheader;

// ---- receive ----------------------------------------------------------------
void ifkp_showRxViewer(char itype)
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
	if (!ifkppicRx) {
		ifkppicRx = new picture(2, 2, W, H);
		ifkppicRx->rx_rows(true);
	}
	ifkppicRx->start(W, H);
}

void ifkp_updateRxPic(unsigned char data, int pos) { if (ifkppicRx) ifkppicRx->pixel(data, pos); }
void ifkp_enableshift() {}   // fldigi: picture complete, enable the correction controls
void ifkp_clear_rximage() { if (ifkppicRx) ifkppicRx->clear(); }

// a station's avatar is about to arrive
void ifkp_clear_avatar()
{
	if (!ifkp_avatar) {
		ifkp_avatar = new picture(0, 0, 59, 74);
		ifkp_avatar->rx_rows(true);
	}
	ifkp_avatar->start(59, 74);
}

void ifkp_update_avatar(unsigned char data, int pos) { if (ifkp_avatar) ifkp_avatar->pixel(data, pos); }

void ifkp_deleteRxViewer() { delete ifkppicRx; ifkppicRx = 0; delete ifkp_avatar; ifkp_avatar = 0; }
void ifkp_deleteTxViewer() { ifkpxmtimg.clear(); }

// ---- send -------------------------------------------------------------------
void ifkp_updateTxPic(unsigned char, int) {}   // fldigi: draws the picture being sent
void ifkp_clear_tximage() {}

int ifkppic_TxGetPixel(int pos, int color)
{
	size_t i = 3 * (size_t)pos + color;
	return i < ifkpxmtimg.size() ? ifkpxmtimg[i] : 0;
}

int ifkp_get_avatar_pixel(int pos, int color)
{
	return (pos >= 0 && pos < 59 * 74) ? avatar[3 * pos + color] : 0;
}

// A 59x74 picture is sent as this station's avatar; any other is staged at
// 160x120 (size menu entry 3) and sent as a picture.
static bool ifkp_send_file(const char *path, bool grey)
{
	if (!active_modem || active_modem->get_mode() != MODE_IFKP) return false;
	if (Fl_Shared_Image *a = Fl_Shared_Image::get(path)) {
		bool is_avatar = a->w() == 59 && a->h() == 74;
		if (is_avatar) memcpy(avatar, a->data()[0], sizeof(avatar));
		a->release();
		if (is_avatar) { active_modem->ifkp_send_avatar(); return true; }
	}
	Fl_Shared_Image *img = Fl_Shared_Image::get(path, 160, 120);
	if (!img) return false;
	const unsigned char *p = (const unsigned char *)img->data()[0];
	ifkpxmtimg.assign(p, p + 160 * 120 * 3);
	img->release();
	selifkppicSize->value(3);
	ifkppicTxWin->show();
	active_modem->ifkp_send_image(grey ? " pic%s" : " pic%S", grey);
	return true;
}
static const picture_sender ifkp_sender(ifkp_send_file);
