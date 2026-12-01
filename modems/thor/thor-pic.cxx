// thor-pic.cxx -- SimpleDigi's headless replacement for fldigi's thor-pic.cxx.
//
// NOT a copy. fldigi's file of the same name holds THOR's picture windows
// (FLTK: receive and send windows, the avatar box, phase and slant controls,
// image file loading and scaling). thor.cxx #includes "thor-pic.cxx" and
// finds this file instead, so thor.cxx itself stays unmodified. What remains:
//   receive: pictures and avatars go to headless picture buffers
//            (compat/include/picture.h) that report each row to the
//            image-row hooks; the end of a picture is thor_enableshift();
//   send:    thor_send_picture_file() loads a PPM/PGM of one of THOR's
//            picture sizes and starts it as the send window's button did;
//            thor_stage_avatar() sets the 59 x 74 avatar.
// Left out: the manual phase and slant correction of a received picture
// (thor_correct_video, the raw video buffer), saving pictures to files,
// and scaling an image to the chosen size.
#include <cstdio>
#include <cstring>
#include <vector>
#include "thor_picture.h"

// static members of class thor that fldigi defines in its thor-pic.cxx
std::string thor::imageheader;
std::string thor::avatarheader;
int thor::IMAGEspp = THOR_IMAGESPP;

static PocWidget	thor_hidden;
Fl_Double_Window	*thorpicRxWin = &thor_hidden;
picture				*thorpicRx = 0;
Fl_Double_Window	*thorpicTxWin = 0;
picture				*thorpicTx = 0;
picture				*thor_avatar = 0;

static int thor_tx_size = 0;      // index into the size table, as the send window's choice
static char thor_image_type = 'S';
static std::vector<unsigned char> thor_txrgb;
static unsigned char avatar[59 * 74 * 3];
static Fl_Shared_Image *my_avatar_img = 0;   // thor::m_thor_send_avatar loads the avatar file into it

// fldigi's send window: a choice box whose value() is the size index
struct thor_size_choice { int value() const { return thor_tx_size; } };
static thor_size_choice selthorpicSize_obj;
static thor_size_choice *selthorpicSize = &selthorpicSize_obj;

// THOR's picture sizes: header character, width, height, grey
static const struct { char c; int w, h; bool grey; } thor_sizes[] = {
	{ 'T', 59, 74, false }, { 't', 59, 74, true },
	{ 'M', 120, 150, false }, { 'm', 120, 150, true },
	{ 'P', 240, 300, false }, { 'p', 240, 300, true },
	{ 'S', 160, 120, false }, { 's', 160, 120, true },
	{ 'L', 320, 240, false }, { 'l', 320, 240, true },
	{ 'V', 640, 480, false }, { 'v', 640, 480, true }, { 'F', 640, 480, true },
};

// ---- receive ------------------------------------------------------------------
static picture *rx_picture()
{
	if (!thorpicRx) { thorpicRx = new picture(0, 0, 160, 120); thorpicRx->rx_rows(true); }
	return thorpicRx;
}

void thor_showRxViewer(char itype)
{
	for (auto &s : thor_sizes)
		if (s.c == itype) {
			thor_image_type = itype;
			rx_picture()->start(s.w, s.h);
			return;
		}
}

void thor_updateRxPic(unsigned char data, int pos)
{
	rx_picture()->pixel(data, pos);
}

void thor_clear_rximage() { if (thorpicRx) thorpicRx->clear(); }
void thor_disableshift() {}

// thor.cxx calls this when a picture or avatar has been received
void thor_enableshift()
{
	if (thorpicRx) thorpicRx->save_png(0);     // ends the picture: put_image_end
	if (thor_avatar) thor_avatar->save_png(0);
}

void thor_clear_avatar()   // an avatar (59 x 74) begins
{
	if (!thor_avatar) { thor_avatar = new picture(0, 0, 59, 74); thor_avatar->rx_rows(true); }
	thor_avatar->start(59, 74);
}

void thor_update_avatar(unsigned char data, int pos)
{
	if (thor_avatar) thor_avatar->pixel(data, pos);
}

// ---- send -----------------------------------------------------------------------
void thor_updateTxPic(unsigned char, int) {}   // the send window's preview
void thor_clear_tximage() {}
void thor_createTxViewer() { thorpicTxWin = &thor_hidden; }
void thor_showTxViewer(char) {}
void thor_deleteTxViewer() { thorpicTxWin = 0; }
void thor_deleteRxViewer() { delete thorpicRx; thorpicRx = 0; }

int thorpic_TxGetPixel(int pos, int color)
{
	if (3 * pos + color >= (int)thor_txrgb.size()) return 0;
	return thor_txrgb[3 * pos + color];
}

int thor_get_avatar_pixel(int pos, int color)
{
	return (int)avatar[3 * pos + color];
}

void thor_stage_avatar(const unsigned char *rgb)
{
	memcpy(avatar, rgb, sizeof avatar);
}

bool thor_send_picture(const unsigned char *rgb, int w, int h, bool grey)
{
	thor *t = dynamic_cast<thor *>(active_modem);
	if (!t || !rgb) return false;
	// the size index the send window offers (same order as its choice box)
	static const struct { int w, h; char colour, mono; } choice[] = {
		{ 59, 74, 'T', 't' }, { 120, 150, 'M', 'm' }, { 240, 300, 'P', 'p' },
		{ 160, 120, 'S', 's' }, { 320, 240, 'L', 'l' }, { 640, 480, 'V', 'F' },
	};
	for (int i = 0; i < 6; i++)
		if (choice[i].w == w && choice[i].h == h) {
			thor_tx_size = i;
			thor_txrgb.assign(rgb, rgb + (size_t)w * h * 3);
			thorpicTxWin = &thor_hidden;
			thorpicTxWin->show();   // send_image() sends only while the send window is open
			std::string header = "pic% ";
			header[4] = grey ? choice[i].mono : choice[i].colour;
			t->thor_send_image(header, grey);
			return true;
		}
	return false;
}

int thor_load_image(const char *n)
{
	std::vector<unsigned char> rgb;
	int w = 0, h = 0;
	if (!read_pnm(n, rgb, w, h)) return 0;
	thor_txrgb.swap(rgb);
	return 1;
}

static bool thor_send_file(const char *path, bool grey)
{
	if (!dynamic_cast<thor *>(active_modem)) return false;
	std::vector<unsigned char> rgb;
	int w = 0, h = 0;
	if (!read_pnm(path, rgb, w, h)) return false;
	return thor_send_picture(rgb.data(), w, h, grey);
}
static const picture_sender thor_sender(thor_send_file);

int thor_print_time_left(float time_sec, char *str, size_t len,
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
