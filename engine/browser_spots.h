// browser_spots.h -- callsigns in the signal browser's rows (rx.channelText),
// for PSK Reporter (setting engine.pskReporterBrowser; docs/PROTOCOL.md
// "Spotted callsigns"). Each row is read by a Spotter of its own
// (engine/spotter.h), so the rule is the one for the station tuned in: a
// call after DE, CQ or QRZ that is sent again within 32 characters. A row's
// copy is rougher than a decoder's, and the repeat is what keeps a wrong
// call off the map: only the confirmed calls are given.
//
// Header only and free of the rest of the engine, so that a test can run it
// on its own.
#ifndef SIMPLEDIGI_BROWSER_SPOTS_H
#define SIMPLEDIGI_BROWSER_SPOTS_H
#include <map>
#include <string>
#include <utility>
#include <vector>
#include "spotter.h"

class BrowserSpots {
public:
	// Text (UTF-8) a scanner channel of a decoder showed. The calls it
	// confirmed are added to calls.
	void feed(int decoder, int channel, const std::string &utf8, std::vector<std::string> &calls)
	{
		Row &r = rows[std::make_pair(decoder, channel)];
		std::vector<Spot> found;
		r.spotter.feed(utf8, r.pos, false, found);
		for (unsigned char b : utf8) if ((b & 0xC0) != 0x80) r.pos++;
		for (const Spot &s : found) if (s.confirmed) calls.push_back(s.call);
	}
	// The channel went quiet: what it shows next is another signal's text.
	void clear(int decoder, int channel) { rows.erase(std::make_pair(decoder, channel)); }
	// Another mode on that decoder, or the decoder is gone.
	void clear(int decoder)
	{
		for (auto it = rows.begin(); it != rows.end();) {
			if (it->first.first == decoder) it = rows.erase(it);
			else ++it;
		}
	}
	void reset() { rows.clear(); }
	size_t size() const { return rows.size(); }

private:
	struct Row { Spotter spotter; unsigned long long pos = 0; };
	std::map<std::pair<int, int>, Row> rows;
};

#endif
