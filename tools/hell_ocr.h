// hell_ocr.h -- read received Hellschreiber columns back as text (hell_ocr.cxx).
#ifndef SIMPLEDIGI_HELL_OCR_H
#define SIMPLEDIGI_HELL_OCR_H
#include <string>
#include <vector>

namespace simpledigi { class Modem; }

// Received Hell columns, as a Hell modem sends them (the rows of an
// open-ended grey picture, EventSink::IMAGE_HELL): each the new column only,
// first-received pixel first, len pixels long.
struct hell_rx {
	int len = 0;
	std::vector<std::vector<unsigned char> > columns;
};

// The columns read back as text with the font the modem m sends
// (feld::get_font_data); empty when m is not a Hell modem.
std::string hell_ocr(const hell_rx &h, const simpledigi::Modem *m);

#endif
