// spotter.h -- callsigns spotted in received text (docs/PROTOCOL.md "Spotted
// callsigns"), found as fldigi's spot.cxx and pskrep.cxx find them: a call
// right after DE, CQ or QRZ (on the same line) is "introduced"; the same
// call again within 32 characters of the keyword (fldigi's SEARCHLEN) makes
// the spot "confirmed", which is what fldigi reports to PSK Reporter
// (PSKREP_RE: "(de|cq|qrz) CALL ... CALL"). A spot is made for each of the
// two, with where the call is in the text, so a client can mark both.
//
// Header only and free of the rest of the engine, so that a test can run it
// on its own. One Spotter for each decoder's receive text.
#ifndef SIMPLEDIGI_SPOTTER_H
#define SIMPLEDIGI_SPOTTER_H
#include <cctype>
#include <deque>
#include <regex>
#include <string>
#include <vector>

struct Spot {
	std::string call;               // upper case, as "K2ABC" or "PA/K2ABC/P"
	std::string after;              // "de", "cq" or "qrz": the keyword that introduced it
	unsigned long long start = 0;   // character offsets in the stream; end not included
	unsigned long long end = 0;
	bool confirmed = false;         // the call was seen twice: the rule for PSK Reporter
};

class Spotter {
public:
	enum { WINDOW = 32, MAX_WORD = 20 };

	// Text (UTF-8) whose first character is at stream offset at. delim:
	// characters that only separate words (control characters the decoder
	// printed as text, a note of the engine's). Spots found are added to out.
	void feed(const std::string &utf8, unsigned long long at, bool delim, std::vector<Spot> &out)
	{
		if (at != pos) reset_words();   // text was left out: nothing spans the gap
		pos = at;
		for (size_t i = 0; i < utf8.size(); i++) {
			unsigned char b = (unsigned char)utf8[i];
			if ((b & 0xC0) == 0x80) continue;           // inside a character: counted once, at its first byte
			const bool word_char = !delim && b < 0x80 && (isalnum(b) || b == '/');
			if (word_char) {
				if (!in_word) { in_word = true; word.clear(); word_start = pos; }
				if (word.size() <= MAX_WORD) word += (char)toupper(b);
			} else {
				if (in_word) finish(pos, out);
				if (b == '\n' || b == '\r' || delim) newline = true;   // DE at the end of a line introduces nothing
			}
			pos++;
		}
	}
	// Another mode, or the decoder was cleared.
	void reset() { reset_words(); intros.clear(); }

	// Looks like an amateur call, with or without a /prefix or /suffix: the
	// same rule as the UI's (ui/src/SimpleDigi.Logbook/Callsign.cs).
	static bool looks_like_call(const std::string &s)
	{
		if (s.size() < 3 || s.size() > 15) return false;
		static const std::regex re("^(?:[A-Z]{1,2}|[0-9][A-Z]{1,2}|[A-Z][0-9])[0-9]{1,4}[A-Z0-9]{0,3}[A-Z]$");
		size_t from = 0;
		std::string best;
		while (from <= s.size()) {
			size_t slash = s.find('/', from);
			std::string part = s.substr(from, slash == std::string::npos ? std::string::npos : slash - from);
			if (part.size() > best.size() && std::regex_match(part, re)) best = part;
			if (slash == std::string::npos) break;
			from = slash + 1;
		}
		return !best.empty();
	}

private:
	struct Intro { std::string call, after; unsigned long long start; bool confirmed; };
	std::deque<Intro> intros;            // calls introduced in the last WINDOW characters
	std::string word, prev;
	unsigned long long word_start = 0, prev_start = 0, pos = 0;
	bool in_word = false, newline = false;

	void reset_words() { in_word = false; word.clear(); prev.clear(); newline = false; }

	void finish(unsigned long long end, std::vector<Spot> &out)
	{
		in_word = false;
		std::string w = word;
		while (!w.empty() && w.front() == '/') w.erase(0, 1);
		while (!w.empty() && w.back() == '/') w.pop_back();
		// fldigi's whole match ("DE CALL ... CALL" and the character after it) fits in its last 32 characters
		while (!intros.empty() && end + 1 > intros.front().start + WINDOW) intros.pop_front();
		if (word.size() <= MAX_WORD && looks_like_call(w)) {
			const bool keyword = !newline && (prev == "DE" || prev == "CQ" || prev == "QRZ");
			Intro *seen = 0;
			for (Intro &in : intros) if (in.call == w && !in.confirmed) { seen = &in; break; }
			if (seen) {
				seen->confirmed = true;
				out.push_back(Spot{ w, seen->after, word_start, end, true });
			} else if (keyword) {
				std::string after = prev;
				for (char &c : after) c = (char)tolower((unsigned char)c);
				intros.push_back(Intro{ w, after, prev_start, false });
				out.push_back(Spot{ w, after, word_start, end, false });
			}
		}
		prev = word.size() <= MAX_WORD ? w : std::string();
		prev_start = word_start;
		newline = false;
	}
};

#endif
