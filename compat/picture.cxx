// picture.cxx -- reading a picture file to send (see compat/include/picture.h).
#include <config.h>
#include <cstdio>
#include "picture.h"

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
