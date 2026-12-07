// jtty_decode -- decode JTTY in 12 kHz WAV files, as WSJT-X's rjtty does.
//
//   jtty_decode [--final] [--updates] smin ndebug nsps f0 ftol file.wav ...
//
// Same arguments and, with ndebug 0 or 1, the same lines as rjtty
// (lib/jtty/rjtty.f90; nfa 200 and nfb 2800 as there): with ndebug 0 one
// line per frame decoded that is not a dupe, "f1  message so far"; with
// ndebug 1 the file name and then every frame with its detail. Like rjtty it
// decodes only whole windows; --final adds the last, padded window as live
// receive does. --updates prints the message updates the modem would send
// (id, state, Hz, S/N, text) instead.
//
// Used by tests/jtty_check.py to check SimpleDigi's JTTY decoder against
// WSJT-X's on the corpus in ~/src/sigid-corpus/jtty.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include "jtty_codec.h"
#include "jtty_rx.h"

static bool read_wav(const char *path, std::vector<int16_t> &pcm, std::string &err)
{
	FILE *f = fopen(path, "rb");
	if (!f) { err = "cannot open"; return false; }
	unsigned char h[12];
	if (fread(h, 1, 12, f) != 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4)) { fclose(f); err = "not a WAV file"; return false; }
	int channels = 0, rate = 0, bits = 0;
	for (;;) {
		unsigned char c[8];
		if (fread(c, 1, 8, f) != 8) { fclose(f); err = "no data chunk"; return false; }
		const uint32_t n = c[4] | c[5] << 8 | c[6] << 16 | (uint32_t)c[7] << 24;
		if (!memcmp(c, "fmt ", 4)) {
			std::vector<unsigned char> b(n);
			if (fread(b.data(), 1, n, f) != n || n < 16) { fclose(f); err = "bad fmt chunk"; return false; }
			channels = b[2] | b[3] << 8;
			rate = b[4] | b[5] << 8 | b[6] << 16 | b[7] << 24;
			bits = b[14] | b[15] << 8;
			if (n & 1) fgetc(f);
		}
		else if (!memcmp(c, "data", 4)) {
			if (channels != 1 || bits != 16 || rate != 12000) { fclose(f); err = "not 12 kHz 16-bit mono"; return false; }
			pcm.resize(n / 2);
			const size_t got = fread(pcm.data(), 2, pcm.size(), f);
			pcm.resize(got);
			fclose(f);
			return true;
		}
		else fseek(f, n + (n & 1), SEEK_CUR);
	}
}

static const char *state_name(int s)
{
	static const char *const n[] = { "growing", "complete", "expired", "ended" };
	return s >= 0 && s < 4 ? n[s] : "?";
}

int main(int argc, char **argv)
{
	bool final = false, updates = false;
	int a = 1;
	for (; a < argc && argv[a][0] == '-' && argv[a][1] == '-'; a++) {
		if (!strcmp(argv[a], "--final")) final = true;
		else if (!strcmp(argv[a], "--updates")) updates = true;
		else { fprintf(stderr, "unknown option %s\n", argv[a]); return 2; }
	}
	if (argc - a < 6) {
		fprintf(stderr, "Usage: jtty_decode [--final] [--updates] smin ndebug nsps f0 ftol file.wav ...\n"
		                "       (WSJT-X %s)\n", JTTY_WSJTX_TAG);
		return 2;
	}
	jtty::SearchParams p;
	p.smin = (float)atof(argv[a]);
	const int ndebug = atoi(argv[a + 1]), nsps = atoi(argv[a + 2]);
	p.f0 = (float)atof(argv[a + 3]);
	p.ftol = (float)atof(argv[a + 4]);
	// not 480: it needs longer FFTs than the receiver has
	if (nsps != 240 && nsps != 320 && nsps != 384) {
		fprintf(stderr, "nsps choices are: 240, 320, 384 samples/symbol\n");
		return 2;
	}
	jtty::Receiver rx(nsps);
	rx.on_frame = [&](const jtty::FrameReport &r) {
		if (updates) return;
		if (ndebug == 0) {
			if (!r.pure_dupe) printf("%4d  %s\n", (int)lroundf(r.f1), r.text.c_str());
		}
		else
			printf("%4d%4d%4d%4d%4d%4d%3s%3s%7.1f%7.3f%9.3f%5d%4d%4d  %s\n", r.ichan, r.ipass, r.ic, r.ndecodes,
			       r.iactive, r.nactive, r.match ? "T" : "F", r.interferer ? "T" : "F", r.f1, r.xdt, r.tsync,
			       (int)lroundf(r.snr - 20.0f), r.nsync, r.nsymerrs, r.text.c_str());
	};
	int status = 0;
	for (int i = a + 5; i < argc; i++) {
		std::vector<int16_t> pcm;
		std::string err;
		if (!read_wav(argv[i], pcm, err)) {
			fprintf(stderr, "%s: %s\n", argv[i], err.c_str());
			status = 1;
			continue;
		}
		if (ndebug > 0 && !updates) {
			const size_t n = strlen(argv[i]);
			printf("%s\n", argv[i] + (n > 17 ? n - 17 : 0));
		}
		rx.begin(0);
		rx.push(pcm.data(), (int)pcm.size());
		auto flush = [&]() {
			for (const jtty::Update &u : rx.take_updates())
				if (updates)
					printf("%lld %-8s %7.1f %4d %8.3f %8.3f  %s\n", (long long)u.id, state_name(u.state), u.f1, u.snr,
					       u.start_tsync, u.latest_tsync, u.text.c_str());
		};
		rx.process(p);
		flush();
		if (final) rx.finish(p);
		else rx.end();
		flush();
	}
	return status;
}
