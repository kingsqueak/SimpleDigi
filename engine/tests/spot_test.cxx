// spot_test.cxx -- the callsign spotter (engine/spotter.h) and PSK Reporter's
// datagrams (engine/pskreporter.h), with no engine and no network.
#include "../net.h"
#include "../pskreporter.h"
#include "../spotter.h"
#include "../browser_spots.h"
#include <cstdio>
#include <cstdlib>
#include <string>

static int failures = 0;
#define CHECK(c, ...) do { if (!(c)) { failures++; fprintf(stderr, "FAIL line %d: ", __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)

static std::vector<Spot> spots(const std::string &text, bool by_char = false)
{
	Spotter s;
	std::vector<Spot> out;
	if (!by_char) s.feed(text, 0, false, out);
	else for (size_t i = 0; i < text.size(); i++) s.feed(text.substr(i, 1), i, false, out);   // ASCII only
	return out;
}

static unsigned u16(const std::string &d, size_t at) { return ((unsigned char)d[at] << 8) | (unsigned char)d[at + 1]; }
static uint32_t u32(const std::string &d, size_t at) { return ((uint32_t)u16(d, at) << 16) | u16(d, at + 2); }

int main()
{
	// ---- the spotter
	{
		auto v = spots("CQ CQ CQ de K1ABC K1ABC K1ABC pse k\n");
		CHECK(v.size() == 2, "CQ: %zu spots", v.size());
		if (v.size() == 2) {
			CHECK(v[0].call == "K1ABC" && !v[0].confirmed && v[0].after == "de", "first: %s", v[0].call.c_str());
			CHECK(v[0].start == 12 && v[0].end == 17, "first at %llu-%llu", v[0].start, v[0].end);
			CHECK(v[1].confirmed && v[1].start == 18 && v[1].end == 23, "second at %llu-%llu", v[1].start, v[1].end);
		}
		auto w = spots("CQ CQ CQ de K1ABC K1ABC K1ABC pse k\n", true);
		CHECK(w.size() == 2 && w[1].start == 18, "one character at a time: the same spots");
	}
	{
		auto v = spots("kc2rgw de k1abc pse kn ");
		CHECK(v.size() == 1 && v[0].call == "K1ABC" && !v[0].confirmed, "de once: one spot, not confirmed");
	}
	{
		auto v = spots("qrz? qrz K1ABC/P k1abc/p ");
		CHECK(v.size() == 2 && v[0].call == "K1ABC/P" && v[0].after == "qrz" && v[1].confirmed, "qrz and a /P call: %zu", v.size());
	}
	CHECK(spots("de\nK1ABC K1ABC ").empty(), "DE at the end of a line introduces nothing");
	CHECK(spots("de 599 599 tnx ").empty(), "599 is no call");
	CHECK(spots("de TNX TNX ").empty(), "TNX is no call");
	CHECK(spots("de K1ABC is the call and much later the same K1ABC ").size() == 1, "a repeat beyond 32 characters does not confirm");
	{
		Spotter s;
		std::vector<Spot> out;
		s.feed("de K1A", 0, false, out);
		s.feed("BC K1ABC ", 100, false, out);   // text was lost between: nothing spans the gap
		CHECK(out.empty(), "a gap in the stream breaks words: %zu", out.size());
	}
	{
		// UTF-8 counts characters, not bytes
		auto v = spots("\xc3\xa9\xc3\xa9 de K1ABC ");
		CHECK(v.size() == 1 && v[0].start == 6 && v[0].end == 11, "offsets in characters: %llu", v.empty() ? 0ULL : v[0].start);
	}
	// ---- the signal browser's rows (engine/browser_spots.h)
	{
		BrowserSpots b;
		std::vector<std::string> calls;
		// two rows, their text arriving in pieces, mixed
		b.feed(0, 3, "cq cq de K1A", calls);
		b.feed(0, 1004, "W1AW de N1XYZ pse k ", calls);
		b.feed(0, 3, "BC K1ABC", calls);
		CHECK(calls.empty(), "a row's call is not confirmed before the repeat has ended: %zu", calls.size());
		b.feed(0, 3, " k ", calls);
		CHECK(calls.size() == 1 && calls[0] == "K1ABC", "a row confirms a call sent twice, across pieces");
		calls.clear();
		b.feed(0, 1004, "N1XYZ ", calls);
		CHECK(calls.size() == 1 && calls[0] == "N1XYZ", "the other row confirms its own call: %zu", calls.size());
		calls.clear();
		// one row's DE does not introduce a call in another row
		b.feed(0, 5, "de ", calls);
		b.feed(0, 6, "K2ABC K2ABC ", calls);
		CHECK(calls.empty(), "rows are read apart");
		// a channel that went quiet starts anew
		b.feed(1, 7, "de K3ABC ", calls);
		b.clear(1, 7);
		b.feed(1, 7, "K3ABC ", calls);
		CHECK(calls.empty(), "nothing spans a channel's clear");
		b.feed(1, 8, "de K4ABC ", calls);
		b.clear(1);
		b.feed(1, 8, "K4ABC ", calls);
		CHECK(calls.empty(), "nothing spans a decoder's change of mode");
		CHECK(b.size() == 5, "rows kept: %zu", b.size());
		b.reset();
		CHECK(b.size() == 0, "reset forgets every row");
		// noise: no keyword, no call
		b.feed(0, 9, "tie e K1ABC K1ABC ee t5n 599 599 ", calls);
		CHECK(calls.empty(), "a call twice without DE, CQ or QRZ is not reported");
	}
	for (const char *c : { "K1ABC", "KC2RGW", "9A1AA", "3DA0RU", "4X4XX", "W1AW/P", "PA/K2ABC", "2E0ABC", "A71AB" })
		CHECK(Spotter::looks_like_call(c), "%s is a call", c);
	for (const char *c : { "599", "TNX", "CQ", "K1", "QSO73", "ABCDEF", "1234" })
		CHECK(!Spotter::looks_like_call(c), "%s is not a call", c);

	// ---- PSK Reporter's datagrams
	PskReporter::Station st{ "KC2RGW", "FN42hn", "Dipole", "ANAN-7000", "SimpleDigi 0.1.0", "AbCdEfGh" };
	PskReporter::Encoder enc;
	enc.domain = 0x01020304;
	std::deque<PskReporter::Report> q;
	PskReporter::Report a; a.call = "K1ABC"; a.mode = "PSK31"; a.rf_hz = 14070567; a.time = 1764547215;
	PskReporter::Report b = a; b.call = "W1AW"; b.snr = 12;
	PskReporter::Report c = a; c.call = "DL1XYZ"; c.snr = 20; c.imd = -25; c.locator = "JO62"; c.rf_hz = 10368100000ULL;   // 10 GHz: 5 bytes
	q = { a, b, c };
	std::string d = enc.next(st, q, 1764547300);
	CHECK(q.empty(), "all three reports taken");
	CHECK(u16(d, 0) == 10 && u16(d, 2) == d.size(), "header: version 10, length %u of %zu", u16(d, 2), d.size());
	CHECK(u32(d, 4) == 1764547300 && u32(d, 8) == 0 && u32(d, 12) == 0x01020304, "header: time, sequence 0, domain");
	CHECK(enc.sequence == 3, "the sequence counts records: %u", enc.sequence);
	// walk the sets
	size_t at = 16;
	int sets = 0, templates = 0, receivers = 0, records[3] = { 0, 0, 0 };
	while (at + 4 <= d.size()) {
		unsigned id = u16(d, at), len = u16(d, at + 2);
		CHECK(len >= 4 && len % 4 == 0 && at + len <= d.size(), "set %u length %u", id, len);
		if (len < 4) break;
		if (id == 2 || id == 3) templates++;
		else if (id == PskReporter::Encoder::RECEIVER_ID) {
			receivers++;
			size_t p = at + 4;
			std::string fields[6];
			for (int i = 0; i < 6; i++) { unsigned n = (unsigned char)d[p++]; fields[i] = d.substr(p, n); p += n; }
			CHECK(fields[0] == "KC2RGW" && fields[1] == "FN42hn" && fields[2] == "SimpleDigi 0.1.0" && fields[3] == "Dipole"
			      && fields[4] == "ANAN-7000" && fields[5] == "AbCdEfGh", "receiver record");
		} else if (id >= PskReporter::Encoder::SENDER_ID && id < PskReporter::Encoder::SENDER_ID + 3) {
			int v = (int)(id - PskReporter::Encoder::SENDER_ID);
			size_t p = at + 4;
			while (p < at + len && d[p] != 0) {
				unsigned n = (unsigned char)d[p++]; std::string call = d.substr(p, n); p += n;
				unsigned long long f = ((unsigned long long)(unsigned char)d[p] << 32) | u32(d, p + 1); p += 5;
				int snr = 999, imd = 999;
				if (v >= 1) snr = (signed char)d[p++];
				if (v == 2) imd = (signed char)d[p++];
				n = (unsigned char)d[p++]; std::string mode = d.substr(p, n); p += n;
				n = (unsigned char)d[p++]; std::string loc = d.substr(p, n); p += n;
				unsigned src = (unsigned char)d[p++];
				uint32_t t = u32(d, p); p += 4;
				records[v]++;
				CHECK(mode == "PSK31" && src == 1 && t == 1764547215, "%s: mode, source, time", call.c_str());
				if (call == "K1ABC") CHECK(v == 0 && f == 14070567 && loc.empty(), "K1ABC");
				if (call == "W1AW") CHECK(v == 1 && snr == 12, "W1AW snr %d", snr);
				if (call == "DL1XYZ") CHECK(v == 2 && snr == 20 && imd == -25 && loc == "JO62" && f == 10368100000ULL, "DL1XYZ f %llu", f);
			}
		}
		at += len; sets++;
	}
	CHECK(at == d.size(), "the sets fill the datagram exactly");
	CHECK(templates == 2 && receivers == 1 && records[0] == 1 && records[1] == 1 && records[2] == 1, "sets: %d templates, %d receivers, records %d %d %d",
	      templates, receivers, records[0], records[1], records[2]);
	// the formats go in the first three datagrams only, then again after 30 minutes
	for (int i = 0; i < 3; i++) { q = { a }; d = enc.next(st, q, 1764547300 + i); }
	CHECK(u16(d, 16) == PskReporter::Encoder::RECEIVER_ID, "the fourth datagram has no templates");
	q = { a }; d = enc.next(st, q, 1764547302 + 1800);
	CHECK(u16(d, 16) == 3, "templates again after 30 minutes");
	// a full datagram leaves the rest for the next
	q.clear();
	for (int i = 0; i < 200; i++) { PskReporter::Report r = a; r.call = "K" + std::to_string(i % 10) + "AB" + (char)('A' + i % 26); q.push_back(r); }
	d = enc.next(st, q, 1764549200);
	CHECK(d.size() <= PskReporter::Encoder::MAX_DATAGRAM && !q.empty() && q.size() < 200, "full: %zu bytes, %zu left", d.size(), q.size());

	CHECK(PskReporter::valid_locator("FN42") && PskReporter::valid_locator("fn42HN") && !PskReporter::valid_locator("FN4") && !PskReporter::valid_locator("ZZ42"), "locators");
	CHECK(PskReporter::band(14070000) == PskReporter::band(14100000) && PskReporter::band(14070000) != PskReporter::band(7070000), "bands");

	if (failures) { fprintf(stderr, "%d check(s) failed\n", failures); return 1; }
	printf("spot_test: all checks passed\n");
	return 0;
}
