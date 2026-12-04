// jtty_test -- JTTY's source codec and frame decoder against WSJT-X's.
//
//   jtty_test DIR      (DIR: tests/jtty)
//
// The expected results in DIR were made by WSJT-X's own Fortran (tag
// JTTY_WSJTX_TAG, lib/jtty), driven by a small program on 2026-12-04:
// - pack.txt: "profile message|frames: bits/tones ...": the message packed
//   with that exchange profile, each frame's 34 payload bits and its 46
//   data tones (jtty_source_codec, jtty_tbcc_code_profile);
// - unpack.txt: "bits OK SEP EOM|text|": a frame unpacked
//   (jtty_source_codec), a sample of 22,369 frames compared in full;
// - fec.txt: "T|F payload rank candidates pool L rungs half": the frame
//   decoder (jtty_tbcc_decoder) on noisy correlations made below from a
//   fixed seed. Only integer arithmetic, sqrtf and the four operations make
//   them, so they are the same on every machine (the target is built
//   without fused multiply-add for this).
// Also the representative vectors of WSJT-X's jtty_source_encoding.txt.
// Exit 0 when everything matches.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <regex>
#include <string>
#include <vector>
#include "jtty_codec.h"
#include "jtty_fec.h"

using namespace jtty;

static int failures = 0;
static void fail(const char *what, const std::string &want, const std::string &got)
{
	if (++failures <= 10) fprintf(stderr, "%s\n  want: %s\n  got:  %s\n", what, want.c_str(), got.c_str());
}

static std::vector<std::string> lines(const std::string &path)
{
	std::vector<std::string> v;
	std::ifstream f(path);
	for (std::string l; std::getline(f, l);) {
		while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
		if (!l.empty()) v.push_back(l);
	}
	return v;
}

// A message may hold '|': it ends at the '|' after which comes only
// "frames:" and the frames.
static size_t message_end(const std::string &l)
{
	static const std::regex rest("\\|[0-9]+:( [01]{34}/[0-3]{46})*");
	for (size_t p = l.find('|'); p != std::string::npos; p = l.find('|', p + 1))
		if (std::regex_match(l.begin() + (long)p, l.end(), rest)) return p;
	return l.find('|');
}

static int test_pack(const std::string &dir)
{
	int n = 0;
	for (const std::string &l : lines(dir + "/pack.txt")) {
		const int profile = l[0] - '0';
		const std::string want = l.substr(2);
		std::string m = want.substr(0, message_end(want));
		std::vector<Frame> frames;
		const int nf = pack_message(m, frames, profile);
		std::string got = m + "|" + std::to_string(nf < 0 ? 0 : nf) + ":";
		for (Frame f : frames) {
			int b[34], t[59];
			frame_to_bits(f, b);
			frame_tones(f, t);
			got += ' ';
			for (int i = 0; i < 34; i++) got += (char)('0' + b[i]);
			got += '/';
			for (int i = 13; i < 59; i++) got += (char)('0' + t[i]);
		}
		if (got != want) fail("pack", want, got);
		n++;
	}
	return n;
}

static int test_unpack(const std::string &dir)
{
	int n = 0;
	for (const std::string &want : lines(dir + "/unpack.txt")) {
		int b[34];
		for (int i = 0; i < 34; i++) b[i] = want[i] - '0';
		std::string d;
		bool sep = false, eom = false;
		const bool ok = unpack_frame(bits_to_frame(b), d, sep, eom);
		if (!ok) sep = false;
		std::string got = want.substr(0, 34) + " " + (ok ? "T" : "F") + (sep ? "T" : "F") + (eom ? "T" : "F") + "|" + d + "|";
		if (got != want) fail("unpack", want, got);
		n++;
	}
	return n;
}

// The "representative 34-bit vectors" of WSJT-X's lib/jtty/
// jtty_source_encoding.txt: each unpacks to its text, and the ones a
// message of one frame makes are what packing that message gives (profile:
// the exchange profile it needs, -1 for none).
static int test_golden()
{
	static const struct { const char *bits, *text; bool eom; int profile; } v[] = {
		{ "0000100110111101111000110101000001", "CQ K1ABC CQ", true, 0 },
		{ "1000000000000001111011000000001000", "599 123", false, -1 },
		{ "1000000000000001111011000000001001", "599 123", true, 2 },
		{ "1000000000000110111010000000011001", "599 CA", true, 2 },
		{ "0000001011011110010000110100101001", "599 05 NWT", true, -1 },
		{ "0010000010110001011000000000101001", "1D EMA", true, 0 },
		{ "1000000100111001000010110100111001", "599 156 1749", true, -1 },
		{ "0000000000000000000000000001001001", "AGN?", true, 0 },
		{ "0001001010000110011000000001001001", "FN42", true, 0 },
		{ "0100010011100101010101010110001101", "HELLO", true, 0 },
	};
	int n = 0;
	for (const auto &g : v) {
		int b[34];
		for (int i = 0; i < 34; i++) b[i] = g.bits[i] - '0';
		std::string d;
		bool sep = false, eom = false;
		const bool ok = unpack_frame(bits_to_frame(b), d, sep, eom);
		if (!ok || d != g.text || eom != g.eom)
			fail("WSJT-X's vector, unpacked", std::string(g.text) + (g.eom ? " (end)" : ""), d + (eom ? " (end)" : "") + (ok ? "" : " (refused)"));
		if (g.profile >= 0) {
			std::string m = g.text;
			std::vector<Frame> f;
			std::string got;
			if (pack_message(m, f, g.profile) == 1) {
				frame_to_bits(f[0], b);
				for (int i = 0; i < 34; i++) got += (char)('0' + b[i]);
			}
			if (got != g.bits) fail(("WSJT-X's vector, packed: " + std::string(g.text)).c_str(), g.bits, got);
		}
		n++;
	}
	return n;
}

// xorshift64*: the same numbers everywhere.
struct Rng {
	uint64_t s;
	explicit Rng(uint64_t seed) : s(seed ? seed : 1) {}
	uint32_t next() { s ^= s >> 12; s ^= s << 25; s ^= s >> 27; return (uint32_t)((s * 2685821657736338717ULL) >> 32); }
	float uniform() { return (float)(next() >> 8) * (1.0f / 16777216.0f); }   // [0, 1)
	float gauss()   // four uniforms: mean 0, variance 1, near enough Gaussian for this
	{
		float a = uniform(), b = uniform(), c = uniform(), d = uniform();
		float s4 = a + b;
		s4 = s4 + c;
		s4 = s4 + d;
		s4 = s4 - 2.0f;
		return s4 * 1.7320508f;
	}
};

// One frame's correlations: a random payload, tones from the code, the
// signal in a slowly turning phase, noise. Returns the payload.
static void make_case(Rng &r, Corr4 corr[NDATA], Corr4 half[NDATA])
{
	int pay[34], tones[NDATA];
	for (int i = 0; i < 34; i++) pay[i] = (int)(r.next() & 1);
	pay[RESERVED_BIT - 1] = 0;
	tbcc_encode(pay, tones);
	const float amp = 0.4f + 1.6f * r.uniform();
	float c = 1, s = 0;
	for (;;) {   // a random phase
		const float x = 2 * r.uniform() - 1, y = 2 * r.uniform() - 1;
		const float xx = x * x, yy = y * y, rr = sqrtf(xx + yy);
		if (rr > 0.1f && rr <= 1) { c = x / rr; s = y / rr; break; }
	}
	const float drift = 0.3f * r.uniform();
	for (int k = 0; k < NDATA; k++) {
		const float rs = drift * (r.uniform() - 0.5f), rs2 = rs * rs, rc = sqrtf(1 - rs2);
		const float c1 = c * rc, c2 = s * rs, s1 = s * rc, s2 = c * rs;
		c = c1 - c2;
		s = s1 + s2;
		for (int t = 0; t < 4; t++) {
			float re = r.gauss() * 0.70710678f, im = r.gauss() * 0.70710678f;
			if (t == tones[k]) {
				const float sr = amp * c, si = amp * s;
				re = re + sr;
				im = im + si;
			}
			corr[k][t] = std::complex<float>(re, im);
			const float p1 = re * re, p2 = im * im, p = p1 + p2, nz = 0.3f * r.gauss();
			half[k][t] = std::complex<float>(p + nz, 0);
		}
	}
}

static int test_fec(const std::string &dir, const char *write_corr)
{
	const std::vector<std::string> want = lines(dir + "/fec.txt");
	const int ncases = write_corr ? 600 : (int)want.size();
	FILE *fo = write_corr ? fopen(write_corr, "w") : 0;
	if (fo) fprintf(fo, "%d\n", ncases);
	Rng r(20261204);
	FrameDecoder dec;
	for (int i = 0; i < ncases; i++) {
		Corr4 corr[NDATA], half[NDATA];
		make_case(r, corr, half);
		if (fo) {   // the Fortran driver's input: real parts, imaginary parts, half-symbol energies
			for (int k = 0; k < NDATA; k++) for (int t = 0; t < 4; t++) fprintf(fo, "%.9g ", corr[k][t].real());
			fprintf(fo, "\n");
			for (int k = 0; k < NDATA; k++) for (int t = 0; t < 4; t++) fprintf(fo, "%.9g ", corr[k][t].imag());
			fprintf(fo, "\n");
			for (int k = 0; k < NDATA; k++) for (int t = 0; t < 4; t++) fprintf(fo, "%.9g ", half[k][t].real());
			fprintf(fo, "\n");
			continue;
		}
		int out[34];
		DecodeResult res;
		const bool ok = dec.decode(corr, half, out, &res);
		char b[120];
		int n = snprintf(b, sizeof b, "%c ", ok ? 'T' : 'F');
		for (int k = 0; k < 34; k++) b[n++] = (char)('0' + out[k]);
		snprintf(b + n, sizeof b - n, "%5d%5d%5d%5d%5d%5d", res.rank, res.candidates, res.pool, res.coherent_length,
		         res.rungs, res.half_symbol ? 1 : 0);
		if (want[(size_t)i] != b) fail(("frame decoder, case " + std::to_string(i)).c_str(), want[(size_t)i], b);
	}
	if (fo) fclose(fo);
	return ncases;
}

int main(int argc, char **argv)
{
	if (argc < 2) { fprintf(stderr, "usage: jtty_test DIR [--write-corr FILE]\n"); return 2; }
	const std::string dir = argv[1];
	if (argc == 4 && !strcmp(argv[2], "--write-corr")) { test_fec(dir, argv[3]); return 0; }
	const int ng = test_golden(), np = test_pack(dir), nu = test_unpack(dir), nf = test_fec(dir, 0);
	printf("WSJT-X %s: %d representative vectors, %d messages packed, %d frames unpacked, %d frames decoded; %d differ\n",
	       JTTY_WSJTX_TAG, ng, np, nu, nf, failures);
	if (np < 700 || nu < 1000 || nf < 600) { fprintf(stderr, "too few vectors in %s\n", dir.c_str()); return 1; }
	return failures ? 1 : 0;
}
