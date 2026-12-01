// picture.cxx -- the headless picture buffer (see compat/include/picture.h).
#include <config.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include "picture.h"

picture::picture(int, int, int w, int h, int)
	: width(0), height(0), rows_sent(0), emit(false), open(false)
{
	resize(0, 0, w, h);
}

void picture::resize(int, int, int w, int h)
{
	if (w < 0) w = 0;
	if (h < 0) h = 0;
	width = w;
	height = h;
	buf.assign((size_t)w * h * depth, 0);
	filled.assign(h, 0);
	sent.assign(h, false);
	rows_sent = 0;
}

void picture::resize_height(int new_height, bool clear_img)
{
	int w = width;
	std::vector<unsigned char> old = buf;
	resize(0, 0, w, new_height);
	if (!clear_img) memcpy(buf.data(), old.data(), std::min(old.size(), buf.size()));
}

void picture::clear()
{
	std::fill(buf.begin(), buf.end(), 0);
	std::fill(filled.begin(), filled.end(), 0);
	std::fill(sent.begin(), sent.end(), false);
	rows_sent = 0;
}

void picture::start(int w, int h)
{
	if (open) finish();
	resize(0, 0, w, h);
	open = true;
	if (emit) put_image_start(w, h);
}

void picture::pixel(unsigned char data, int pos)
{
	if (pos < 0 || pos >= (int)buf.size()) return;
	buf[pos] = data;
	if (!emit || !open) return;
	int row = pos / (width * depth);
	if (sent[row]) return;
	if (++filled[row] >= width * depth) {
		sent[row] = true;
		rows_sent++;
		put_image_row(row, width, &buf[(size_t)row * width * depth]);
	}
}

unsigned char picture::pixel(int pos)
{
	if (pos < 0 || pos >= (int)buf.size()) return 0;
	return buf[pos];
}

void picture::video(unsigned char const *data, int len)
{
	if (len > (int)buf.size()) len = buf.size();
	for (int i = 0; i < len; i++) pixel(data[i], i);
}

void picture::finish()
{
	if (emit && open) {
		for (int r = 0; r < height; r++)   // rows the signal left part-written
			if (!sent[r] && filled[r]) {
				sent[r] = true;
				rows_sent++;
				put_image_row(r, width, &buf[(size_t)r * width * depth]);
			}
		put_image_end(rows_sent, height);
	}
	open = false;
}

// fldigi saves each received picture to its pictures folder here. Headless:
// the picture is finished; whoever handles the image-row events stores it.
int picture::save_png(const char *, bool, const char *)
{
	finish();
	return 0;
}

static int pnm_int(FILE *f)
{
	int c = fgetc(f);
	while (c == '#' || c == ' ' || c == '\t' || c == '\n' || c == '\r') {
		if (c == '#') while (c != '\n' && c != EOF) c = fgetc(f);
		c = fgetc(f);
	}
	int v = -1;
	while (c >= '0' && c <= '9') { v = (v < 0 ? 0 : v * 10) + (c - '0'); c = fgetc(f); }
	return v;   // the one white-space byte after the number is consumed
}

bool read_pnm(const char *path, std::vector<unsigned char> &rgb, int &w, int &h)
{
	FILE *f = fopen(path, "rb");
	if (!f) return false;
	bool ok = false;
	if (fgetc(f) == 'P') {
		int kind = fgetc(f);
		w = pnm_int(f); h = pnm_int(f);
		int maxval = pnm_int(f);
		if ((kind == '5' || kind == '6') && w > 0 && h > 0 && w <= 4095 && h <= 4095 && maxval == 255) {
			size_t n = (size_t)w * h, depth = kind == '6' ? 3 : 1;
			std::vector<unsigned char> raw(n * depth);
			if (fread(raw.data(), 1, raw.size(), f) == raw.size()) {
				rgb.resize(n * 3);
				for (size_t i = 0; i < n; i++)
					for (int c = 0; c < 3; c++) rgb[i * 3 + c] = raw[i * depth + (depth == 3 ? c : 0)];
				ok = true;
			}
		}
	}
	fclose(f);
	return ok;
}

static std::vector<bool (*)(const char *, bool)> &senders()
{
	static std::vector<bool (*)(const char *, bool)> v;
	return v;
}

picture_sender::picture_sender(bool (*send)(const char *, bool)) { senders().push_back(send); }

bool send_picture(const char *path, bool grey)
{
	for (auto s : senders()) if (s(path, grey)) return true;
	return false;
}

void Fl_Shared_Image::release()
{
	delete [] pixels_;
	delete this;
}

Fl_Shared_Image *Fl_Shared_Image::get(const char *name, int W, int H)
{
	std::vector<unsigned char> rgb;
	int w = 0, h = 0;
	if (!read_pnm(name, rgb, w, h)) return 0;
	if (W <= 0 || H <= 0) { W = w; H = h; }
	Fl_Shared_Image *im = new Fl_Shared_Image;
	im->w_ = W; im->h_ = H;
	im->pixels_ = new char[(size_t)W * H * 3];
	for (int y = 0; y < H; y++)
		for (int x = 0; x < W; x++)
			for (int c = 0; c < 3; c++)
				im->pixels_[((size_t)y * W + x) * 3 + c] = rgb[((size_t)(y * h / H) * w + x * w / W) * 3 + c];
	im->data_[0] = im->pixels_;
	return im;
}
