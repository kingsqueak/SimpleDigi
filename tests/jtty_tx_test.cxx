// jtty_tx_test -- JTTY transmit (S6b) against WSJT-X's, and through our receiver.
//
//   jtty_tx_test DIR      (DIR: tests/jtty)
//
// - DIR/tx.txt: what WSJT-X v3.3.0-beta11 transmits for 35 messages, made by
//   DIR/txref.f90 (genjtty_text_c and gen_jttywave, the waveform kernels
//   built without fused multiply-add): the text the frames carry, where each
//   frame starts, the frames, the tones, and a hash of the waveform's float
//   samples, which must match bit for bit.
// - WSJT-X's own test cases for the filler rule (tests/unit/jtty/
//   test_jtty_filler.cpp) and for the live-entry commit rule.
// - jtty::Over: what it does beyond WSJT-X (a diddle frame between two pieces
//   that would run together; no message past 80 columns), checked against
//   the receiver's assembly (ReceivedLine).
// - A loopback: overs rendered as the modem renders them, back to back, with
//   noise, into jtty::Receiver; it must decode what the echo says was sent.
// Exit 0 when everything matches.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "jtty_codec.h"
#include "jtty_fec.h"
#include "jtty_rx.h"
#include "jtty_tx.h"

using namespace jtty;

static int failures = 0, checks = 0;
static void check(bool ok, const std::string &what, const std::string &want = "", const std::string &got = "")
{
	checks++;
	if (ok) return;
	if (++failures <= 20) fprintf(stderr, "FAIL %s\n  want: %s\n  got:  %s\n", what.c_str(), want.c_str(), got.c_str());
}

static std::string bits(Frame f)
{
	int b[FRAME_BITS];
	frame_to_bits(f, b);
	std::string s;
	for (int x : b) s += (char)('0' + x);
	return s;
}

static uint64_t fnv(const void *p, size_t n)
{
	uint64_t h = 0xcbf29ce484222325ULL;
	for (size_t i = 0; i < n; i++) { h ^= ((const unsigned char *)p)[i]; h *= 0x100000001b3ULL; }
	return h;
}

static std::vector<int> tones_of(const std::vector<Frame> &frames)
{
	std::vector<int> t(frames.size() * NSYM);
	for (size_t i = 0; i < frames.size(); i++) frame_tones(frames[i], &t[i * NSYM]);
	return t;
}

// ---- WSJT-X's transmit, message by message ---------------------------------------

static int test_vectors(const std::string &dir)
{
	std::ifstream in(dir + "/tx.txt");
	std::string l, c;
	int n = 0;
	int profile = 0, final = 1;
	float f0 = 1500;
	std::string message, want_msg, want_starts, want_tones;
	std::vector<std::string> want_frames;
	auto finish = [&](const std::string &hash_line) {
		n++;
		std::string m = message;
		std::vector<Frame> frames;
		std::vector<int> starts;
		const int k = pack_message(m, frames, profile, final != 0, &starts);
		check(k == (int)want_frames.size(), c + ": frames", std::to_string(want_frames.size()), std::to_string(k));
		check(m == want_msg, c + ": text carried", want_msg, m);
		std::string s;
		for (int x : starts) s += (s.empty() ? "" : " ") + std::to_string(x);
		check(s == want_starts, c + ": frame starts", want_starts, s);
		for (size_t i = 0; i < frames.size() && i < want_frames.size(); i++)
			check(bits(frames[i]) == want_frames[i], c + ": frame " + std::to_string(i + 1), want_frames[i], bits(frames[i]));
		const std::vector<int> t = tones_of(frames);
		std::string ts;
		for (int x : t) ts += (char)('0' + x);
		check(ts == want_tones, c + ": tones", want_tones, ts);
		std::vector<float> w;
		render_wave(t.data(), (int)t.size(), TX_RATE, f0, w);
		char got[64];
		snprintf(got, sizeof got, "%016llx %zu", (unsigned long long)fnv(w.data(), w.size() * sizeof(float)), w.size());
		check(hash_line == got, c + ": waveform", hash_line, got);
	};
	while (std::getline(in, l)) {
		if (l.empty() || l[0] == '#') continue;
		const size_t sp = l.find(' ');
		const std::string key = l.substr(0, sp), rest = sp == std::string::npos ? "" : l.substr(sp + 1);
		if (key == "case") {
			c = rest;
			std::istringstream is(rest);
			is >> profile >> final >> f0;
			std::getline(is, message);
			if (!message.empty() && message[0] == ' ') message.erase(0, 1);
			want_frames.clear();
		}
		else if (key == "msg") want_msg = rest;
		else if (key == "starts") want_starts = rest;
		else if (key == "frame") want_frames.push_back(rest);
		else if (key == "tones") want_tones = rest;
		else if (key == "wave") finish(rest);
	}
	return n;
}

// ---- the small rules --------------------------------------------------------------

static void test_rules()
{
	// WSJT-X's test_jtty_filler cases
	const char *filler[][2] = {
		{ "", "" }, { "CQ CQ DE K1ABC", "CQ CQ DE K1ABC" }, { "OVER<<<<THE", "OVER<<<<THE" },
		{ "OVER<<<<<THE", "OVER THE" }, { "OVER<<<<<<THE", "OVER <THE" }, { "OVER<<<<<<<<<<THE", "OVER THE" },
		{ "OVER<<<<<<<<<<<<THE", "OVER <<THE" }, { "OVER <<<<< <<<<< THE", "OVER THE" },
		{ "OVER<<<<< <<<<<THE", "OVER THE" }, { "OVER  <<<<<   <<<<<\t THE", "OVER THE" },
		{ "<<<<< <<<<< OVER", "OVER" }, { "OVER <<<<< <<<<<", "OVER" }, { "OVER <<<<<", "OVER" },
		{ "<<<<< <<<<<", "" }, { "<<<<<", "" }, { "     ", "" }, { "A < B << C <<<< D", "A < B << C <<<< D" },
		{ "A <<<<<<<<< B", "A <<<< B" }, { "CQ  CQ   DE", "CQ CQ DE" }, { " CQ DE K1ABC ", "CQ DE K1ABC" },
		{ "\tCQ\nDE\rK1ABC\v\f", "CQ DE K1ABC" }, { "A<<<<<B <<<<< C", "A B C" },
		{ "HI ... THE<<<<< ... X", "HI ... THE ... X" }, { "CQ\xa0<<<<<\xa0" "DE", "CQ DE" },
		{ "\x85" "CQ\x85\x85" "DE\x85", "CQ DE" },
	};
	for (auto &f : filler) check(strip_filler(f[0]) == f[1], std::string("strip_filler \"") + f[0] + "\"", f[1], strip_filler(f[0]));

	// planIncrementalCommit with no holdback (as typed text is committed)
	struct { const char *text; bool force; size_t want; } plans[] = {
		{ "", false, 0 }, { "HEL", false, 0 }, { "HELLO ", false, 6 }, { "HELLO WOR", false, 6 },
		{ "HELLO WORLD ", false, 12 }, { "HELLO WOR", true, 9 }, { "   ", false, 0 }, { "  HI ", false, 5 },
		{ "LINE ONE\nLINE", false, 9 },
	};
	for (auto &p : plans) check(plan_commit(p.text, p.force) == p.want, std::string("plan_commit \"") + p.text + "\"",
	                            std::to_string(p.want), std::to_string(plan_commit(p.text, p.force)));

	// prepareTransmitText
	struct { const char *in, *out; } prep[] = {
		{ "cq de k1abc", "cq de k1abc" }, { "A~B", "A B" }, { "A\r\nB", "A\n\nB" }, { "A^B`C", "A#B#C" },
		{ "caf\xc3\xa9", "caf#" }, { "\xe2\x82\xac 5", "# 5" }, { "\xf0\x9f\x98\x80!", "##!" },
	};
	for (auto &p : prep) check(prepare_text(p.in) == p.out, std::string("prepare_text \"") + p.in + "\"", p.out, prepare_text(p.in));

	// nextTransmitTextSegment: 80 at most, cut after a space
	const std::string line = "AAAA BBBB CCCC DDDD EEEE FFFF GGGG HHHH IIII JJJJ KKKK LLLL MMMM NNNN OOOO PPPPPPPPPP QQQQ";
	const int len = next_segment_length(line, 0);
	check(len == 75 && line[(size_t)len - 1] == ' ', "next_segment_length", "75", std::to_string(len));
	check(next_segment_length(line, 75) == (int)line.size() - 75, "next_segment_length, the rest");
}

// ---- Over -----------------------------------------------------------------------

// The far end's view of segments: the lines it shows, a message each.
static std::vector<std::string> received(const std::vector<Segment> &segs)
{
	std::vector<std::string> out;
	ReceivedLine l;
	for (const Segment &s : segs)
		for (Frame f : s.frames) {
			l.add(f);
			check((int)l.raw.size() <= RECEIVER_COLUMNS, "a message within 80 columns", "<= 80", std::to_string(l.raw.size()) + ": " + l.raw);
			if (!l.open) out.push_back(l.shown());
		}
	if (l.open) out.push_back(l.shown() + " (open)");
	return out;
}

static std::string join(const std::vector<std::string> &v, const char *sep = " | ")
{
	std::string s;
	for (const std::string &x : v) s += (s.empty() ? "" : sep) + x;
	return s;
}

static void add(std::vector<Segment> &to, const std::vector<Segment> &from) { to.insert(to.end(), from.begin(), from.end()); }

static void test_over()
{
	{	// two pieces that would run together get a diddle frame between them
		Over o;
		std::vector<Segment> s = o.commit("HELLO ", false, true);
		add(s, o.commit("WORLD", true, true));
		check(join(received(s)) == "HELLO WORLD", "a separator between HELLO and WORLD", "HELLO WORLD", join(received(s)));
		check(s.size() == 3 && s[1].filler, "the separator is one diddle frame");
	}
	{	// a word continued after a pause runs on, as typed
		Over o;
		std::vector<Segment> s = o.commit("HELLO", false, true);
		add(s, o.commit("WORLD", true, false));
		check(join(received(s)) == "HELLOWORLD", "a word continued", "HELLOWORLD", join(received(s)));
	}
	{	// a call atom owes its separator: no diddle needed
		Over o;
		std::vector<Segment> s = o.commit("K1ABC ", false, true);
		add(s, o.commit("DE KC2RGW", true, true));
		check(join(received(s)) == "K1ABC DE KC2RGW" && s.size() == 2, "after a call", "K1ABC DE KC2RGW", join(received(s)));
	}
	{	// a long text: messages of at most 80 columns, cut at words, nothing lost
		const std::string text =
			"THE QUICK BROWN FOX JUMPS OVER THE LAZY DOG AND KEEPS ON RUNNING ACROSS THE FIELD TOWARDS "
			"THE OLD BARN WHERE THE FARMER KEEPS HIS RADIO GEAR, A KENWOOD TS590SG AND A SUNSDR2 DX, "
			"WITH A DIPOLE UP 40 FEET. 73 DE KC2RGW SK";
		Over o;
		const std::vector<Segment> s = o.commit(prepare_text(text), true, true);
		const std::vector<std::string> r = received(s);
		check(join(r, " ") == text, "a long text arrives whole", text, join(r, " "));
		check(r.size() >= 3, "a long text in several messages", ">= 3", std::to_string(r.size()));
	}
	{	// a keyed over: text, pauses filled with diddle, more text; diddle
		// closes the message before it fills, and the far end shows the text
		Over o;
		std::vector<Segment> s = o.commit("CQ CQ DE KC2RGW ", false, true);
		for (int i = 0; i < 20; i++) s.push_back(o.filler());
		add(s, o.commit("KC2RGW K", true, true));
		const std::vector<std::string> r = received(s);
		std::vector<std::string> nonempty;
		for (const std::string &x : r) if (!x.empty()) nonempty.push_back(x);
		check(join(nonempty) == "CQ CQ DE KC2RGW | KC2RGW K", "a keyed over with pauses", "CQ CQ DE KC2RGW | KC2RGW K", join(r));
	}
	{	// lines are messages
		Over o;
		const std::vector<Segment> s = o.commit(prepare_text("FIRST LINE\nSECOND LINE"), false, true);
		check(join(received(s)) == "FIRST LINE | SECOND LINE (open)", "a line break ends a message", "FIRST LINE | SECOND LINE (open)", join(received(s)));
	}
	{	// the RTTY Roundup profile packs a serial in one frame
		Over o(EXCHANGE_RTTY);
		const std::vector<Segment> s = o.commit("599 001", true, true);
		check(s.size() == 1 && s[0].frames.size() == 1, "RTTY Roundup: 599 001 in one frame");
		Over u;
		const std::vector<Segment> s2 = u.commit("599 001", true, true);
		check(s2.size() == 1 && s2[0].frames.size() == 2, "no profile: 599 001 in two frames");
	}
}

// ---- loopback through the receiver -------------------------------------------------

static void test_loopback()
{
	struct Over_ { float f0; std::vector<std::string> pieces; };   // "|" a diddle frame, "!" the end
	const Over_ overs[] = {
		{ 1500, { "CQ CQ DE KC2RGW KC2RGW K", "!" } },
		{ 1210, { "|", "K1ABC DE ", "KC2RGW ", "HELLO ", "|", "|", "NAME IS CHRIS ", "QTH DEERING NH", "!" } },
		{ 1795.5f, { "THE QUICK BROWN FOX JUMPS OVER THE LAZY DOG AND KEEPS ON RUNNING ACROSS THE FIELD TOWARDS THE OLD BARN 73", "!" } },
	};
	uint32_t seed = 12345;
	auto noise = [&]() {   // about 0.05 rms, uniform
		seed = seed * 1664525u + 1013904223u;
		return ((double)(seed >> 8) / (double)(1u << 24) - 0.5) * 0.17;
	};
	for (const Over_ &ov : overs) {
		Over o;
		std::vector<Segment> segs;
		for (const std::string &p : ov.pieces) {
			if (p == "|") segs.push_back(o.filler());
			else if (p == "!") continue;
			else {
				const bool last = &p == &ov.pieces[ov.pieces.size() - 2];   // the piece before "!"
				add(segs, o.commit(prepare_text(p), last, true));
			}
		}
		std::vector<std::string> want = received(segs), want_text;
		for (const std::string &w : want) if (!w.empty()) want_text.push_back(w);
		// the audio: a second of silence, the segments back to back, three seconds after
		std::vector<int16_t> pcm(TX_RATE, 0);
		for (const Segment &s : segs) {
			const std::vector<int> t = tones_of(s.frames);
			std::vector<float> w;
			render_wave(t.data(), (int)t.size(), TX_RATE, ov.f0, w);
			const size_t at = pcm.size();
			pcm.resize(at + w.size());
			for (size_t i = 0; i < w.size(); i++) pcm[at + i] = (int16_t)lrint(w[i] * 0.3 * 32767);
		}
		pcm.insert(pcm.end(), 3 * TX_RATE, 0);
		for (int16_t &x : pcm) x = (int16_t)std::max(-32768.0, std::min(32767.0, x + noise() * 32767 * 0.3));
		Receiver rx;
		SearchParams p;
		p.f0 = ov.f0;
		rx.begin(0);
		std::vector<std::string> got;
		auto collect = [&]() {
			for (const Update &u : rx.take_updates())
				if (u.state != UPDATE_GROWING) {
					const std::string t = strip_filler(u.text);
					if (!t.empty()) got.push_back(t);
				}
		};
		for (size_t i = 0; i < pcm.size(); i += 1500) {
			rx.push(&pcm[i], (int)std::min<size_t>(1500, pcm.size() - i));
			rx.process(p);
			collect();
		}
		rx.finish(p);
		collect();
		check(join(got) == join(want_text), "loopback at " + std::to_string(ov.f0) + " Hz", join(want_text), join(got));
	}
}

int main(int argc, char **argv)
{
	if (argc < 2) { fprintf(stderr, "usage: jtty_tx_test DIR\n"); return 2; }
	const int n = test_vectors(argv[1]);
	test_rules();
	test_over();
	test_loopback();
	printf("WSJT-X %s transmit: %d messages against WSJT-X's, %d checks; %d failed\n", JTTY_WSJTX_TAG, n, checks, failures);
	if (n < 30) { fprintf(stderr, "too few cases in %s/tx.txt\n", argv[1]); return 1; }
	return failures ? 1 : 0;
}
