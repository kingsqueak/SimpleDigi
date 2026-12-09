// ----------------------------------------------------------------------------
//
//	trials.cxx -- SigID's trial decoders
//
// Copyright (C) 2026
//		Chris, KC2RGW
//
// This file is part of fldigi.
//
// Fldigi is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// Fldigi is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with fldigi.  If not, see <http://www.gnu.org/licenses/>.
// ----------------------------------------------------------------------------

#include <config.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cctype>
#include <cstring>
#include <map>
#include <set>

#include <samplerate.h>

#include "context.h"
#include "modem_api.h"
#include "sigid.h"
#include "sigid_internal.h"
#include "sigid_signatures.h"
#include "trials.h"

using namespace sigid;

namespace {

// Decoders running at once in the whole program. A signal's trials start
// only when all its decoders fit. The Olivia receiver is the costly one.
const int MAX_DECODERS = 6;
std::atomic<int> running_total(0);
// Winners kept running on their signals, in the whole program: beyond this
// a winner names its signal and stops.
const int MAX_KEPT = 4;
std::atomic<int> kept_total(0);
// The kept decoders' numbers (station::serial), in the whole program.
std::atomic<int> kept_serial(0);
// A kept decoder stops once SigID has not had its signal, where it was and
// as its mode, for this long.
const double KEPT_LOST_S = 20.0;
// Its text is kept to this many characters (the oldest half goes).
const size_t KEPT_TEXT = 8192;

// A signal SigID has left undecided this long (it has had a few tries of
// its own by then) gets trials.
const double START_AGE_S = 6.0;
// Trials outlast SigID losing the signal (or seeing it moved, or named
// otherwise) for this long.
const double LOST_S = 10.0;
// ... and the same look-alikes for this many calls running.
const int HOLD_CALLS = 3;
// The audio SigID already holds, up to this much, goes to new decoders at
// once, so they need not wait for the signal's next minute.
const double PRIME_S = 15.0;
// A signal whose trials found no winner is tried again after this long.
const double RETRY_S = 120.0;
// Trials end once the signal moves this far (or a tenth of its width, for
// wide ones: SigID's middle of a 2 kHz signal wanders), or after this many seconds of
// audio (from the characters a decoder of the slowest mode makes).
const double MOVE_HZ = 25.0;
const double LIMIT_MIN_S = 20.0;
const double LIMIT_MAX_S = 90.0;
// At the time limit a trial whose leading decoder reads well but has not
// yet shown enough (a callsign once, 30 characters of German) runs half as
// long again, once, to at most this: the slow modes take a minute and more
// to send a callsign twice.
const double LIMIT_EXTEND = 1.5;
const double LIMIT_EXTENDED_MAX_S = 135.0;
const double PROMISING_SHARE = 0.6;
const int PROMISING_CHARS = 8;
// (Olivia 64/500 makes about two thirds of the characters its numbers
// promise: 0.47 a second.)
const double LIMIT_CHARS = 45.0;

// The text is judged on at least this many characters (spaces aside).
const int MIN_CHARS = 12;

const signature *find_row(trx_mode mode)
{
	for (int i = 0; i < signature_count; i++)
		if (signatures[i].mode == mode)
			return &signatures[i];
	return 0;
}

// The three families trials are for (code review 2026-12-07, stage 9 item 2:
// the other look-alike pairs are told apart well enough, or are rare).
bool in_scope(const signature &s)
{
	return s.fam == FAM_OLIVIA || s.fam == FAM_MFSK || s.fam == FAM_IFK;
}

// Characters a second a decoder of the mode makes, roughly: what it takes
// to judge it.
double chars_per_s(const signature &s)
{
	double bits = log2((double)std::max(2, s.tones));
	switch (s.fam) {
	case FAM_OLIVIA:
		// A block of 64 symbols (Contestia 32) carries one character per bit
		// of a symbol.
		return s.baud * bits / (s.name[0] == 'C' ? 32.0 : 64.0);
	case FAM_MFSK:
		// Rate 1/2 FEC, about 8 varicode bits a character with its gap.
		return s.baud * bits / 2 / 8;
	case FAM_IFK:
		// Four bits a symbol: DominoEX about 8 to a character, THOR twice that.
		return s.baud * 4 / (s.name[0] == 'T' ? 16.0 : 8.0);
	default:
		return 1;
	}
}

// Judging a decoder's text. The right decoder prints the station's text; a
// wrong one, or any decoder on noise, prints junk. Two measures:
//
// Share: how much of the text is in words shaped as an operator types
// them. Letters in one case (or capitalised), or a callsign, locator or
// number in capitals and digits, 1 to 12 long, with a vowel once it has 4
// letters and no more than 4 consonants in a row, perhaps ending in
// punctuation. The share of the characters (spaces and line ends aside)
// in such words. A varicode decoder's junk is mostly common letters, so
// counting letters is not enough (THOR Micro read as DominoEX scores 0.98
// that way, 0.04 by word shape). Control characters (but tab and line
// ends) and characters past 126 are junk: an operator hardly sends them, and
// an Olivia decoder on noise prints many, which used to part its junk
// into short clean "words".
//
// With evidence, the share is taken with words parted at control
// characters (each counted as junk): an Olivia decoder's junk before it
// locks is glued to the first word. Without evidence it is not: parted
// there, junk reads as words too often.
//
// Evidence: what a station sends and junk hardly ever makes. A callsign
// seen twice (2 points; once, half a point), CQ, DE, PSE, QTH, 73 and the
// like, an RST or a locator (1 point), a common English or radio word of 4
// letters or more (1 point; 3 letters half a point: junk makes "see"). Each
// counted once, however often it comes.
//
// On step 2's noise (30 recordings, 300 trials, every decoder) evidence never
// passed 1.5, and the share never passed 0.17 over 40 characters, 0.27 over
// 24; over 12 it reached 0.62. Right decoders mostly score 2.5 or
// more once the first CQ and callsign are through. A winner (pick) needs one
// of these:
//   evidence 2 and share 0.6 (most signals, as soon as a callsign repeats);
//   evidence 3.5 and share 0.35 (a weak signal: real words in garbled text,
//     "+(NACKC2RGW PSE K. THE");
//   share 0.8 over 40 characters and 8 words, evidence or not (an operator
//     who writes in another language: the word list is English).
// Code review 2026-12-07, stage 9 item 2 (IQ#6) step 3.
struct judged {
	int chars = 0;          // characters other than spaces and line ends
	int good = 0;           // those in words that look like words
	int words = 0;          // such words of two characters or more
	double evidence = 0;    // points, as above
	// The same with words parted at control characters (see judge_text):
	// the share the evidence tests use.
	int chars_parted = 0, good_parted = 0;
	double share() const { return chars ? (double)good / chars : 0; }
	double share_parted() const { return chars_parted ? (double)good_parted / chars_parted : 0; }
};

const double EV_FAST = 2.0, SHARE_FAST = 0.6;
const double EV_WEAK = 3.5, SHARE_WEAK = 0.35;
const double SHARE_PLAIN = 0.8;
const int PLAIN_CHARS = 40, PLAIN_WORDS = 8;
// Another decoder is too close to the best when its share is within this
// of the best's and its evidence within EV_LEAD.
const double WIN_LEAD = 0.3, EV_LEAD = 1.5;


bool is_vowel(char c)
{
	return strchr("aeiouyAEIOUY", c) != 0;
}

bool up(char c) { return c >= 'A' && c <= 'Z'; }
bool dg(char c) { return c >= '0' && c <= '9'; }

// KC2RGW, G4ABC, 9A1AA, VK2/G4ABC, KC2RGW/P: a prefix of up to three
// capitals and digits, a digit, then one to four capitals; perhaps more
// such parts joined by '/'.
bool callsign_like(const std::string &w)
{
	bool any = false;
	size_t at = 0;
	while (at <= w.size()) {
		size_t slash = w.find('/', at);
		std::string part = w.substr(at, slash == std::string::npos ? std::string::npos : slash - at);
		size_t k = part.size();
		while (k > 0 && up(part[k - 1]))
			k--;
		size_t suffix = part.size() - k;
		bool call = suffix >= 1 && suffix <= 4 && k >= 2 && k <= 4 && dg(part[k - 1]);
		for (size_t i = 0; call && i + 1 < k; i++)
			call = up(part[i]) || dg(part[i]);
		bool plain = !part.empty() && part.size() <= 3;   // the P of /P, the VK2 of VK2/
		for (size_t i = 0; plain && i < part.size(); i++)
			plain = up(part[i]) || dg(part[i]);
		if (!call && !plain)
			return false;
		any = any || call;
		if (slash == std::string::npos)
			break;
		at = slash + 1;
	}
	return any;
}

// FN30, FN30as: a Maidenhead locator.
bool locator_like(const std::string &w)
{
	if (w.size() != 4 && w.size() != 6)
		return false;
	bool ok = up(w[0]) && up(w[1]) && w[0] <= 'R' && w[1] <= 'R' && dg(w[2]) && dg(w[3]);
	if (ok && w.size() == 6)
		ok = ((w[4] >= 'a' && w[4] <= 'x') || (w[4] >= 'A' && w[4] <= 'X'))
		     && ((w[5] >= 'a' && w[5] <= 'x') || (w[5] >= 'A' && w[5] <= 'X'));
	return ok;
}

// 50W, 15C, 100w, 7MHz: digits, then at most three letters.
bool number_with_unit(const std::string &w)
{
	size_t k = 0;
	while (k < w.size() && dg(w[k]))
		k++;
	if (k == 0 || w.size() - k > 3)
		return false;
	for (size_t i = k; i < w.size(); i++)
		if (!((w[i] >= 'a' && w[i] <= 'z') || up(w[i])))
			return false;
	return true;
}

bool lower_abbreviation(const std::string &w)
{
	static const char *const list[] = {
		"tnx", "thx", "hw", "pwr", "rst", "qth", "wx", "cw", "gm", "gn", "fb", "hr", "nr",
		"sk", "kn", "bk", "dx", "tx", "rx", "ssb", "qrz", "qsl", "qso", "qrm", "qrn", "qsb",
		"qsy", "qrp", "mr", "ms", "mrs", "dr", "st", "nd", "rd", "th", "km", "hz", "khz", "mhz",
		"w", "ft", "cq", "pls", "msg", "wkd", "cfm", "vy", "gl", "hpy", "frm", "bcnu", "cl", 0 };
	std::string lw;
	for (size_t i = 0; i < w.size(); i++)
		lw += (char)tolower((unsigned char)w[i]);
	for (int i = 0; list[i]; i++)
		if (lw == list[i])
			return true;
	return false;
}

bool word_like(const std::string &w0)
{
	std::string w = w0;
	while (!w.empty() && strchr(".,?!:;", w[w.size() - 1]))
		w.erase(w.size() - 1);
	if (w.empty() || w.size() > 12)
		return false;
	int upper = 0, lower = 0, digit = 0, vowels = 0, run = 0, longest = 0;
	for (size_t i = 0; i < w.size(); i++) {
		char c = w[i];
		bool up = c >= 'A' && c <= 'Z', lo = c >= 'a' && c <= 'z', dg = c >= '0' && c <= '9';
		if (!up && !lo && !dg && c != '/' && c != '-' && c != '\'')
			return false;
		upper += up;
		lower += lo;
		digit += dg;
		if (up || lo) {
			if (is_vowel(c))
				vowels++, run = 0;
			else
				longest = std::max(longest, ++run);
		} else
			run = 0;
	}
	// One case, or a capital and then lower case.
	bool capitalised = upper == 1 && w[0] >= 'A' && w[0] <= 'Z';
	if (upper && lower && !capitalised)
		return false;
	// A letter alone: only the words a, I and k (over). Junk is full of them.
	if (w.size() == 1 && !digit)
		return strchr("aAIkK", w[0]) != 0;
	// Letters and no vowel: an abbreviation in capitals (QTH, RST, CQ) or one
	// operators type in lower case. Junk is full of "gtm", "rn".
	if (!digit && !vowels && (lower || capitalised) && !lower_abbreviation(w))
		return false;
	// Letters with digits: a callsign, a locator, or a number with a unit.
	if (digit && (upper || lower) && !callsign_like(w) && !locator_like(w) && !number_with_unit(w))
		return false;
	if (!digit && upper + lower >= 4 && !vowels)
		return false;
	return longest <= 4;
}

// A character an operator hardly sends: control characters but tab and line
// ends, and those past 126.
bool junk_char(char c)
{
	unsigned char u = (unsigned char)c;
	return (u < 32 && c != '\t' && c != '\r' && c != '\n') || u >= 127;
}

const char *const known_words[] = {
#include "trial_words.inc"
};

bool known_word(const std::string &w)
{
	std::string lw;
	for (size_t i = 0; i < w.size(); i++)
		lw += (char)tolower((unsigned char)w[i]);
	const char *const *end = known_words + sizeof(known_words) / sizeof(known_words[0]);
	const char *const *at = std::lower_bound(known_words, end, lw,
		[](const char *a, const std::string &b) { return strcmp(a, b.c_str()) < 0; });
	return at != end && lw == *at;
}

// A callsign as stations send it, stricter than callsign_like: a prefix of
// one or two capitals, or a digit and a capital, or a capital and a digit;
// a digit; one to three capitals; perhaps /P, /M, /QRP or the like. Junk
// makes "11ATE" and "FOD3ENEA", not these (K9TO, rarely, and only once).
bool callsign_strict(const std::string &w)
{
	size_t slash = w.find('/');
	std::string m = w.substr(0, slash);
	if (slash != std::string::npos) {
		std::string sfx = w.substr(slash + 1);
		if (sfx.empty() || sfx.size() > 3)
			return false;
		for (size_t i = 0; i < sfx.size(); i++)
			if (!up(sfx[i]) && !dg(sfx[i]))
				return false;
	}
	for (size_t p = 1; p <= 2; p++) {
		if (m.size() < p + 2 || m.size() > p + 4)
			continue;
		bool pre = p == 1 ? up(m[0])
			: (up(m[0]) && up(m[1])) || (dg(m[0]) && up(m[1])) || (up(m[0]) && dg(m[1]));
		if (!pre || !dg(m[p]))
			continue;
		bool rest = true;
		for (size_t i = p + 1; i < m.size() && rest; i++)
			rest = up(m[i]);
		if (rest)
			return true;
	}
	return false;
}

// What a station sends: CQ, DE, RST and the like, in capitals (some in lower
// case too: "pse", "tnx"; "de" only half, junk makes it).
double key_points(const std::string &w)
{
	static const char *const caps[] = { "CQ", "DE", "73", "QTH", "QSL", "QRZ", "RST", "PSE",
		"TNX", "QSO", "BTU", "KN", "SK", "5NN", 0 };
	for (int i = 0; caps[i]; i++)
		if (w == caps[i])
			return 1;
	if (w == "pse" || w == "tnx" || w == "qth")
		return 1;
	if (w == "de")
		return 0.5;
	// 599, 579: an RST.
	if (w.size() == 3 && w[0] == '5' && w[1] >= '1' && w[1] <= '9' && w[2] >= '1' && w[2] <= '9')
		return 1;
	return 0;
}

// One word's evidence (see judged): callsigns are counted at the end, by how
// often each came.
void add_evidence(const std::string &s, judged &j, std::map<std::string, int> &calls,
                  std::set<std::string> &seen)
{
	double key = key_points(s);
	if (callsign_strict(s))
		calls[s]++;
	else if (key > 0 || locator_like(s)) {
		if (seen.insert("k" + s).second)
			j.evidence += key > 0 ? key : 1;
	} else if (s.size() >= 3 && known_word(s)) {
		std::string lw;
		for (size_t k = 0; k < s.size(); k++)
			lw += (char)tolower((unsigned char)s[k]);
		if (seen.insert("w" + lw).second)
			j.evidence += s.size() >= 4 ? 1 : 0.5;
	}
}

std::string without_end_punctuation(const std::string &w)
{
	std::string s = w;
	while (!s.empty() && strchr(".,?!:;", s[s.size() - 1]))
		s.erase(s.size() - 1);
	return s;
}

judged judge_text(const std::string &t)
{
	judged j;
	std::map<std::string, int> calls;
	std::set<std::string> seen;   // evidence counted once each
	std::string w;
	for (size_t i = 0; i <= t.size(); i++) {
		char c = i < t.size() ? t[i] : ' ';
		// Spaces, tabs and line ends part words; only what lies between them
		// is counted.
		if (c != ' ' && c != '\t' && c != '\r' && c != '\n') {
			w += c;
			continue;
		}
		if (w.empty())
			continue;
		j.chars += (int)w.size();
		bool junk = false;
		for (size_t k = 0; k < w.size() && !junk; k++)
			junk = junk_char(w[k]);
		if (!junk && word_like(w)) {
			j.good += (int)w.size();
			j.words += without_end_punctuation(w).size() >= 2;
		}
		// The same word parted at control characters, each of which counts
		// as one character of junk: an Olivia decoder prints a few before it
		// locks, glued to the first word ("\x08FHB\x18CQ CQ de").
		size_t from = 0;
		for (size_t k = 0; k <= w.size(); k++) {
			bool ctl = k < w.size() && (unsigned char)w[k] < 32;
			if (k < w.size() && !ctl)
				continue;
			std::string piece = w.substr(from, k - from);
			from = k + 1;
			j.chars_parted += (int)piece.size() + ctl;
			bool pjunk = false;
			for (size_t q = 0; q < piece.size() && !pjunk; q++)
				pjunk = junk_char(piece[q]);
			if (piece.empty() || pjunk || !word_like(piece))
				continue;
			j.good_parted += (int)piece.size();
			add_evidence(without_end_punctuation(piece), j, calls, seen);
		}
		w.clear();
	}
	for (std::map<std::string, int>::const_iterator c = calls.begin(); c != calls.end(); ++c)
		j.evidence += c->second >= 2 ? 2 : 0.5;
	return j;
}

// Whether a decoder's text is good enough to win (see judged).
bool reads_as_text(const judged &j)
{
	double s = j.share(), sp = j.share_parted();
	if (j.chars < MIN_CHARS)
		return false;
	return (j.evidence >= EV_FAST && sp >= SHARE_FAST)
	       || (j.evidence >= EV_WEAK && sp >= SHARE_WEAK)
	       || (s >= SHARE_PLAIN && j.chars >= PLAIN_CHARS && j.words >= PLAIN_WORDS);
}

} // namespace

// One decoder of a trial: a modem of one mode, fed SigID's 8 kHz audio
// (through a converter when the modem runs at another rate), whose text is
// kept.
struct SigIdTrials::decoder : simpledigi::EventSink {
	trx_mode mode;
	const signature *row;
	simpledigi::RxControls rx;
	simpledigi::ModemContext ctx;
	simpledigi::Modem *modem = 0;
	SRC_STATE *src = 0;
	double ratio = 1.0;
	std::atomic<int> *count = &running_total;   // which total it counts in
	std::string got;        // its text
	unsigned long total = 0;   // characters it has made, got's and those cut from it
	double freq = 0;        // where it listens
	std::vector<float> conv;
	std::vector<double> dbl;

	decoder(trx_mode m, const signature *r) : mode(m), row(r) {}
	~decoder()
	{
		if (modem) {
			modem->shutdown();
			delete modem;
			(*count)--;
		}
		if (src)
			src_delete(src);
	}
	bool make(SigIdTrials::maker mk, const simpledigi::SettingsSource *settings, double freq,
	          bool squelch, double level)
	{
		rx.afc = true;
		rx.squelch = squelch;
		rx.squelch_level = level;
		ctx.settings = settings;
		ctx.rx = &rx;
		ctx.events = this;
		modem = mk((int)mode, ctx);
		if (!modem)
			return false;
		running_total++;
		modem->settings_changed();
		modem->init();
		modem->set_freq(freq);
		modem->rx_init();
		this->freq = freq;
		int rate = modem->get_samplerate();
		if (rate != SigId::analysis_rate) {
			int err = 0;
			src = src_new(SRC_SINC_FASTEST, 1, &err);
			if (!src)
				return false;
			ratio = (double)rate / SigId::analysis_rate;
		}
		return true;
	}
	void feed(const float *x, size_t n)
	{
		if (!n)
			return;
		if (!src) {
			dbl.assign(x, x + n);
		} else {
			conv.resize((size_t)(n * ratio) + 256);
			SRC_DATA d;
			memset(&d, 0, sizeof d);
			d.data_in = x;
			d.input_frames = (long)n;
			d.data_out = &conv[0];
			d.output_frames = (long)conv.size();
			d.src_ratio = ratio;
			if (src_process(src, &d) != 0)
				return;
			dbl.assign(conv.begin(), conv.begin() + d.output_frames_gen);
		}
		for (size_t at = 0; at < dbl.size(); at += 512)
			modem->rx_process(&dbl[at], (int)std::min<size_t>(512, dbl.size() - at));
	}
	void text(int channel, unsigned int c, int style) override
	{
		if (channel == TEXT_RX && style == STYLE_RECV && c < 256) {
			got += (char)c;
			total++;
			if (count == &kept_total && got.size() > KEPT_TEXT)
				got.erase(0, KEPT_TEXT / 2);
		}
	}
};

struct SigIdTrials::trial_set {
	int id;
	double freq;
	double heard_s = 0;     // audio the decoders have had
	double limit_s;
	bool extended = false;  // the limit has been put back once
	double move_hz;         // it has moved once its middle is this far off
	double lost_s = 0;      // how long SigID has not shown it where it was
	bool forced;
	std::string key;        // the look-alikes it was started for (holding's key)
	std::vector<std::unique_ptr<decoder> > decoders;
};

struct SigIdTrials::kept {
	int serial;
	int id;
	double freq;            // the decoder's frequency when it won
	double move_hz;         // as trial_set's
	double heard_s;
	double lost_s = 0;
	bool forced;
	std::unique_ptr<decoder> dec;
};

// Where the middle of an MFSK, THOR or DominoEX signal's tones is, from
// the audio x heard of it, near SigID's f0. SigID's middle is the middle of
// the energy it sees, which on a weak signal can be 10 Hz off; MFSK16's
// tones are 15.6 Hz apart and its decoder copies nothing that far off. The
// power at each frequency near f0 (in frames of one symbol, added up) is
// laid against the mode's comb of tones, moved by up to 1.5 tones either
// way: the place where the comb takes the most power is the signal's. Other
// families (Olivia and Contestia search for their tones themselves), or too
// little audio: f0.
static double tone_centre(const std::vector<float> &x, double f0, const signature &row)
{
	if ((row.fam != FAM_MFSK && row.fam != FAM_IFK) || x.size() < (size_t)(2 * SigId::analysis_rate))
		return f0;
	const double sp = row.spacing;
	const int tones = row.tones;
	const double search = 1.5 * sp;
	const double half = (tones - 1) / 2.0 * sp + search + sp;
	// The last 8 s at most.
	size_t use = std::min(x.size(), (size_t)(8 * SigId::analysis_rate));
	std::vector<std::complex<double> > z;
	double fz = zoom(&x[x.size() - use], use, f0, half / 0.6, z);
	int len = std::max(4, (int)floor(fz / row.baud + 0.5));
	if (z.size() < (size_t)(4 * len))
		return f0;
	const double step = std::max(0.25, sp / 16);
	const int k_half = (int)ceil(half / step);
	std::vector<double> power(2 * k_half + 1, 0.0);
	std::vector<std::complex<double> > rot(power.size());
	for (size_t g = 0; g < power.size(); g++) {
		double w = -2 * M_PI * ((int)g - k_half) * step / fz;
		rot[g] = std::complex<double>(cos(w), sin(w));
	}
	for (size_t at = 0; at + len <= z.size(); at += len)
		for (size_t g = 0; g < power.size(); g++) {
			std::complex<double> acc(0, 0), ph(1, 0);
			for (int i = 0; i < len; i++) {
				acc += z[at + i] * ph;
				ph *= rot[g];
			}
			power[g] += std::norm(acc);
		}
	// The power at f Hz from f0, between grid points.
	auto at_hz = [&](double f) {
		double p = f / step + k_half;
		int i = (int)floor(p);
		if (i < 0 || i + 1 >= (int)power.size())
			return 0.0;
		return power[i] + (p - i) * (power[i + 1] - power[i]);
	};
	double best = 0, best_off = 0;
	for (double off = -search; off <= search + 1e-9; off += step) {
		double sum = 0;
		for (int k = 0; k < tones; k++)
			sum += at_hz(off + (k - (tones - 1) / 2.0) * sp);
		if (sum > best) {
			best = sum;
			best_off = off;
		}
	}
	return f0 + best_off;
}

// The decoder whose text reads as text, alone, and clearly better than
// every other: no other's share within WIN_LEAD of it with evidence within
// EV_LEAD. Or -1.
static int pick(const SigIdTrials::trial_set &set)
{
	std::vector<judged> j(set.decoders.size());
	int best = -1;
	for (size_t k = 0; k < j.size(); k++) {
		j[k] = judge_text(set.decoders[k]->got);
		if (reads_as_text(j[k])) {
			if (best >= 0)
				return -1;
			best = (int)k;
		}
	}
	if (best < 0)
		return -1;
	for (size_t k = 0; k < j.size(); k++)
		if ((int)k != best
		    && std::max(j[k].share(), j[k].share_parted())
		       > std::max(j[best].share(), j[best].share_parted()) - WIN_LEAD
		    && j[k].evidence > j[best].evidence - EV_LEAD)
			return -1;
	return best;
}

// One decoder reads as text so far and clearly better than every other, but
// has not shown enough to win: worth more time.
static bool promising(const SigIdTrials::trial_set &set)
{
	int best = -1;
	double best_s = 0, second = 0;
	for (size_t k = 0; k < set.decoders.size(); k++) {
		judged j = judge_text(set.decoders[k]->got);
		double sh = std::max(j.share(), j.share_parted());
		if (j.chars < PROMISING_CHARS)
			sh = 0;
		if (sh > best_s) {
			second = best_s;
			best_s = sh;
			best = (int)k;
		} else
			second = std::max(second, sh);
	}
	return best >= 0 && best_s >= PROMISING_SHARE && best_s - second >= WIN_LEAD;
}

SigIdTrials::SigIdTrials(maker mk, const simpledigi::SettingsSource *st, outcome_callback cb, void *arg)
	: make(mk), settings(st), callback(cb), callback_arg(arg)
{
}

SigIdTrials::~SigIdTrials()
{
}

void SigIdTrials::reset()
{
	sets.clear();
	keep.clear();
	retry_at.clear();
	holding.clear();
	last_seen = 0;
}

int SigIdTrials::running() const
{
	int n = 0;
	for (size_t i = 0; i < sets.size(); i++)
		n += (int)sets[i]->decoders.size();
	return n;
}

int SigIdTrials::running_everywhere()
{
	return running_total;
}

bool SigIdTrials::start(int id, double freq, const trx_mode *modes, int n, SigId &sid)
{
	if (last_seen == 0)
		last_seen = sid.samples_seen();
	return begin(id, freq, modes, n, 0, true, sid);
}

bool SigIdTrials::begin(int id, double freq, const trx_mode *modes, int n, double prime_s, bool forced, SigId &sid)
{
	if (!make || n < 1)
		return false;
	std::unique_ptr<trial_set> set(new trial_set);
	set->id = id;
	set->freq = freq;
	set->forced = forced;
	double slowest = 1e9;
	set->move_hz = MOVE_HZ;
	// What SigID has already heard of the signal: where its tones are, and
	// a start for the decoders.
	std::vector<float> past;
	if (prime_s > 0)
		sid.recent_audio((size_t)(prime_s * SigId::analysis_rate), past);
	for (int i = 0; i < n; i++) {
		const signature *row = find_row(modes[i]);
		if (!row)
			return false;
		slowest = std::min(slowest, chars_per_s(*row));
		set->move_hz = std::max(set->move_hz, row->bandwidth / 10);
		std::unique_ptr<decoder> d(new decoder(modes[i], row));
		if (!d->make(make, settings, tone_centre(past, freq, *row), squelch, squelch_level))
			return false;
		set->decoders.push_back(std::move(d));
	}
	set->limit_s = std::min(LIMIT_MAX_S, std::max(LIMIT_MIN_S, LIMIT_CHARS / slowest + 10));
	for (size_t i = 0; i < set->decoders.size(); i++)
		set->decoders[i]->feed(past.empty() ? 0 : &past[0], past.size());
	set->heard_s = (double)past.size() / SigId::analysis_rate;
	sets.push_back(std::move(set));
	return true;
}

void SigIdTrials::finish(size_t i, const char *stopped, SigId &sid)
{
	trial_set &set = *sets[i];
	outcome o;
	o.id = set.id;
	o.freq = set.freq;
	o.winner = NUM_MODES;
	o.winner_name = "";
	o.stopped = stopped ? stopped : "";
	o.seconds = set.heard_s;
	o.tried = (int)set.decoders.size();
	if (!stopped) {
		char one[160];
		for (size_t k = 0; k < set.decoders.size(); k++) {
			const decoder &d = *set.decoders[k];
			judged j = judge_text(d.got);
			snprintf(one, sizeof(one), "%s%s %.2f of %d, evidence %.1f (%.2f)", k ? ", " : "",
			         d.row->name, j.share(), j.chars, j.evidence, j.share_parted());
			o.detail += one;
			o.texts.push_back(std::make_pair(d.row->name, d.got));
		}
		int best = pick(set);
		if (best >= 0) {
			const decoder &d = *set.decoders[best];
			o.winner = d.mode;
			o.winner_name = d.row->name;
			o.text = d.got;
			if (!set.forced)
				sid.settle(set.id, d.mode);
		} else if (!set.forced) {
			retry_at[set.id] = (double)sid.samples_seen() / SigId::analysis_rate + RETRY_S;
		}
	}
	if (callback)
		callback(o, callback_arg);
	// The winner keeps decoding its signal, if there is room.
	if (o.winner != NUM_MODES && kept_total < MAX_KEPT) {
		for (size_t k = 0; k < set.decoders.size(); k++) {
			if (set.decoders[k]->mode != o.winner)
				continue;
			std::unique_ptr<kept> kp(new kept);
			kp->serial = new_serial();
			kp->id = set.id;
			kp->freq = set.decoders[k]->freq;
			kp->move_hz = set.move_hz;
			kp->heard_s = set.heard_s;
			kp->forced = set.forced;
			kp->dec = std::move(set.decoders[k]);
			running_total--;
			kept_total++;
			kp->dec->count = &kept_total;
			keep.push_back(std::move(kp));
			break;
		}
	}
	sets.erase(sets.begin() + (long)i);
}

void SigIdTrials::end_kept(size_t i)
{
	kept &kp = *keep[i];
	if (callback) {
		outcome o;
		o.id = kp.id;
		o.freq = kp.freq;
		o.winner = kp.dec->mode;
		o.winner_name = kp.dec->row->name;
		o.stopped = "ended";
		o.seconds = kp.heard_s;
		o.tried = 1;
		o.text = kp.dec->got;
		callback(o, callback_arg);
	}
	keep.erase(keep.begin() + (long)i);
}

void SigIdTrials::follow(const float *fresh, size_t n, double step_s, const sigid_candidate *c,
                         size_t nc, SigId &sid)
{
	for (size_t i = keep.size(); i-- > 0;) {
		kept &kp = *keep[i];
		kp.dec->feed(fresh, n);
		kp.heard_s += (double)n / SigId::analysis_rate;
		if (kp.forced)
			continue;
		// SigID's track of it, or (renumbered) a track where it listens that
		// SigID names as its mode or as a group that holds it.
		const sigid_candidate *cand = 0;
		for (size_t k = 0; k < nc && !cand; k++)
			if (c[k].id == kp.id)
				cand = &c[k];
		for (size_t k = 0; k < nc && !cand; k++) {
			if (kp.freq < c[k].lo - kp.move_hz || kp.freq > c[k].hi + kp.move_hz)
				continue;
			bool taken = false;
			for (size_t j = 0; j < keep.size() && !taken; j++)
				taken = j != i && keep[j]->id == c[k].id;
			if (!taken)
				cand = &c[k];
		}
		bool ours = false;
		if (cand) {
			double moved = std::max(kp.move_hz, (cand->hi - cand->lo) / 2);
			if (fabs(cand->center - kp.freq) <= moved) {
				trx_mode m[16];
				size_t nm = cand->ambiguous ? sid.lookalikes(cand->id, m, 16) : 0;
				ours = !cand->ambiguous && cand->mode == kp.dec->mode;
				for (size_t j = 0; j < nm && !ours; j++)
					ours = m[j] == kp.dec->mode;
			}
		}
		if (ours) {
			kp.id = cand->id;
			kp.lost_s = 0;
		} else if ((kp.lost_s += step_s) > KEPT_LOST_S)
			end_kept(i);
	}
}

void SigIdTrials::stations(std::vector<station> &out) const
{
	out.clear();
	for (size_t i = 0; i < keep.size(); i++) {
		station st;
		st.serial = keep[i]->serial;
		st.id = keep[i]->id;
		st.freq = keep[i]->dec->modem->get_freq();
		st.mode = keep[i]->dec->mode;
		st.name = keep[i]->dec->row->name;
		st.seconds = keep[i]->heard_s;
		st.text = keep[i]->dec->got;
		st.total = keep[i]->dec->total;
		out.push_back(st);
	}
}

int SigIdTrials::kept_everywhere()
{
	return kept_total;
}

int SigIdTrials::new_serial()
{
	return ++kept_serial;
}

bool SigIdTrials::judge(const std::string &text, double *share, double *evidence, int *chars)
{
	judged j = judge_text(text);
	if (share)
		*share = j.share();
	if (evidence)
		*evidence = j.evidence;
	if (chars)
		*chars = j.chars;
	return reads_as_text(j);
}

void SigIdTrials::judge_all(SigId &sid)
{
	while (!sets.empty())
		finish(sets.size() - 1, 0, sid);
}

void SigIdTrials::update(SigId &sid)
{
	const unsigned long long seen = sid.samples_seen();
	const double now = (double)seen / SigId::analysis_rate;

	// What SigID heard since the last call (it keeps 20 s; this runs every second).
	const double step_s = (double)(seen - last_seen) / SigId::analysis_rate;
	std::vector<float> fresh;
	if ((!sets.empty() || !keep.empty()) && seen > last_seen)
		sid.recent_audio((size_t)(seen - last_seen), fresh);
	if (!fresh.empty()) {
		for (size_t i = 0; i < sets.size(); i++) {
			for (size_t k = 0; k < sets[i]->decoders.size(); k++)
				sets[i]->decoders[k]->feed(fresh.empty() ? 0 : &fresh[0], fresh.size());
			sets[i]->heard_s += (double)fresh.size() / SigId::analysis_rate;
		}
	}
	last_seen = seen;

	sigid_candidate c[32];
	size_t n = std::min(sid.candidates(c, 32), (size_t)32);

	// The winners kept running.
	follow(fresh.empty() ? 0 : &fresh[0], fresh.size(), step_s, c, n, sid);

	// Trials end with a winner, at their time limit, or (unjudged) when the
	// signal goes, moves, or SigID settles it on its own.
	for (size_t i = sets.size(); i-- > 0;) {
		trial_set &set = *sets[i];
		if (!set.forced) {
			const sigid_candidate *cand = 0;
			for (size_t k = 0; k < n; k++)
				if (c[k].id == set.id)
					cand = &c[k];
			// SigID sees a wide, slow signal (Olivia 64/500) in pieces now and
			// then, and its track comes back under a new number: the same
			// look-alikes where the decoders listen are the same signal.
			for (size_t k = 0; k < n && !cand; k++) {
				if (!c[k].ambiguous || set.freq < c[k].lo - set.move_hz || set.freq > c[k].hi + set.move_hz)
					continue;
				bool taken = false;
				for (size_t j = 0; j < sets.size() && !taken; j++)
					taken = sets[j]->id == c[k].id;
				trx_mode other[16];
				size_t m = sid.lookalikes(c[k].id, other, 16);
				if (!taken && std::string((const char *)other, m * sizeof(trx_mode)) == set.key) {
					set.id = c[k].id;
					cand = &c[k];
				}
			}
			trx_mode now_modes[16];
			size_t m = cand && cand->ambiguous ? sid.lookalikes(cand->id, now_modes, 16) : 0;
			// Its middle wanders too: moved means by more than half its width.
			double moved = cand ? std::max(set.move_hz, (cand->hi - cand->lo) / 2) : 0;
			const char *why = !cand ? "gone" : !cand->ambiguous ? "settled by SigID"
				: fabs(cand->center - set.freq) > moved ? "moved"
				: std::string((const char *)now_modes, m * sizeof(trx_mode)) != set.key ? "named anew" : 0;
			// SigID settling it ends the trials at once. Losing it, or seeing
			// it elsewhere or named otherwise, only when that lasts: SigID's
			// track of a weak, wide signal breaks up every few seconds.
			if (why && cand && cand->ambiguous == 0) {
				finish(i, why, sid);
				continue;
			}
			set.lost_s = why ? set.lost_s + step_s : 0;
			if (set.lost_s > LOST_S) {
				finish(i, why, sid);
				continue;
			}
		}
		// Judged at the time limit, or sooner once one is clearly right and
		// every decoder has said enough (or the right one has said plenty:
		// a wrong one may print nothing at all).
		bool enough = true;
		int most = 0;
		for (size_t k = 0; k < set.decoders.size(); k++) {
			int chars = judge_text(set.decoders[k]->got).chars;
			enough = enough && chars >= MIN_CHARS;
			most = std::max(most, chars);
		}
		enough = enough || most >= 3 * MIN_CHARS;
		bool at_limit = set.heard_s >= set.limit_s;
		if ((enough || at_limit || set.extended) && pick(set) >= 0)
			finish(i, 0, sid);
		else if (at_limit) {
			if (!set.extended && promising(set)) {
				set.extended = true;
				set.limit_s = std::min(LIMIT_EXTENDED_MAX_S, set.limit_s * LIMIT_EXTEND);
			} else
				finish(i, 0, sid);
		}
	}

	// New trials for signals SigID has left undecided: the same look-alikes
	// for a few calls running. (Not SigID's "stable": that wants the same
	// member each pass, and MFSK16 against Contestia 16/250 swaps
	// members on every pass while the group holds.)
	std::map<int, held> now_held;
	for (size_t k = 0; k < n; k++) {
		const sigid_candidate &cand = c[k];
		trx_mode modes[16];
		size_t m = cand.ambiguous ? sid.lookalikes(cand.id, modes, 16) : 0;
		if (m < 2)
			continue;
		std::string key((const char *)modes, m * sizeof(trx_mode));
		std::map<int, held>::const_iterator h = holding.find(cand.id);
		held &hn = now_held[cand.id];
		hn.key = key;
		hn.calls = h != holding.end() && h->second.key == key ? h->second.calls + 1 : 1;
		if (hn.calls < HOLD_CALLS || cand.age < START_AGE_S)
			continue;
		bool busy = false;
		for (size_t i = 0; i < sets.size() && !busy; i++)
			busy = sets[i]->id == cand.id;
		for (size_t i = 0; i < keep.size() && !busy; i++)
			busy = keep[i]->id == cand.id;
		if (busy)
			continue;
		std::map<int, double>::iterator r = retry_at.find(cand.id);
		if (r != retry_at.end() && now < r->second)
			continue;
		bool ok = true;
		for (size_t j = 0; j < m && ok; j++) {
			const signature *row = find_row(modes[j]);
			ok = row && in_scope(*row);
		}
		if (!ok || running_total + (int)m > MAX_DECODERS)
			continue;
		if (begin(cand.id, cand.center, modes, (int)m, std::min(PRIME_S, cand.age), false, sid))
			sets.back()->key = key;
	}
	holding.swap(now_held);
	// Forget retry times of signals long gone.
	for (std::map<int, double>::iterator r = retry_at.begin(); r != retry_at.end();) {
		bool here = false;
		for (size_t k = 0; k < n && !here; k++)
			here = c[k].id == r->first;
		if (!here && now >= r->second)
			retry_at.erase(r++);
		else
			++r;
	}
}
