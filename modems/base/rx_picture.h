// rx_picture.h -- a received picture, for a modernised modem (MFSK, THOR).
//
// What compat/picture.cxx does for fldigi's picture widget, without the
// global hooks: the modem writes bytes with pixel(data, pos) into an RGB
// buffer (3 bytes a pixel, rows top to bottom), and each row goes to the
// modem's event sink as soon as every byte of it has been written
// (EventSink::image_row). start() opens a picture (image_start), finish()
// ends it (image_end), after sending any rows the signal left part-written.
// Nothing is drawn and nothing is saved: whoever handles the events does that.
#ifndef SIMPLEDIGI_RX_PICTURE_H
#define SIMPLEDIGI_RX_PICTURE_H
#include <vector>
#include "context.h"

namespace simpledigi {

class RxPicture {
public:
	static const int depth = 3;

	// The sink is the modem's (ctx.events); it may be null.
	explicit RxPicture(EventSink *sink) : events(sink) {}

	// A new picture of w x h pixels begins; one still open ends first.
	void start(int w, int h)
	{
		if (open) finish();
		resize(w, h);
		open = true;
		if (events) events->image_start(w, h);
	}

	void pixel(unsigned char data, int pos)
	{
		if (pos < 0 || pos >= (int)buf.size()) return;
		buf[pos] = data;
		if (!open) return;
		int row = pos / (width * depth);
		if (sent[row]) return;
		if (++filled[row] >= width * depth) {
			sent[row] = true;
			rows_sent++;
			if (events) events->image_row(row, width, &buf[(size_t)row * width * depth]);
		}
	}
	unsigned char pixel(int pos) const { return pos < 0 || pos >= (int)buf.size() ? 0 : buf[pos]; }

	// The modem ends the picture (fldigi: saving it).
	void finish()
	{
		if (open) {
			for (int r = 0; r < height; r++)   // rows the signal left part-written
				if (!sent[r] && filled[r]) {
					sent[r] = true;
					rows_sent++;
					if (events) events->image_row(r, width, &buf[(size_t)r * width * depth]);
				}
			if (events) events->image_end(rows_sent, height);
		}
		open = false;
	}

	bool is_open() const { return open; }
	int  pix_width() const { return width; }
	int  pix_height() const { return height; }

private:
	void resize(int w, int h)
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

	EventSink *events;
	std::vector<unsigned char> buf;
	std::vector<int> filled;     // bytes written in each row
	std::vector<bool> sent;      // row already reported
	int width = 0, height = 0, rows_sent = 0;
	bool open = false;
};

} // namespace simpledigi
#endif
