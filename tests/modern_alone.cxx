// modern_alone.cxx -- the proof that a modernised modem stands by itself
// (docs/MODERNISING.md). This program is linked with the modernised modems,
// their base class and the DSP library, and with nothing else: no shim, no
// fldigi modem base class, no settings, no waterfall. If a modernised modem
// reached for one of fldigi's globals, it would not link.
//
// It then does what those globals made impossible: two modems of one kind in
// one process, each with its own context. A BPSK31 signal at 1000 Hz and a
// BPSK63 signal at 1800 Hz are made by two modems, added together, and
// decoded by two more, both fed the same audio.
#include <config.h>
#include <cstdio>
#include <string>
#include <vector>
#include "psk.h"

namespace {

struct Sink : simpledigi::EventSink {
	std::string rx;
	void text(int channel, unsigned int c, int) override { if (channel == TEXT_RX) rx += (c >= 32 && c < 127) ? (char)c : '.'; }
};
// A host with no spectrum to offer: every band is empty.
struct NoSpectrum : simpledigi::Spectrum {
	int span_hz() const override { return 4000; }
	double power(int) const override { return 0; }
	double power_density(double, double) const override { return 0; }
	double peak(double centre, int, const int (*)[2]) const override { return centre; }
	bool usb() const override { return true; }
	double dial_hz() const override { return 0; }
};
struct Text : simpledigi::TxText {
	std::string s;
	size_t at = 0;
	bool ended = false;
	int next() override
	{
		if (at < s.size()) return (unsigned char)s[at++];
		if (ended) return NODATA;
		ended = true;
		return ETX;
	}
};
struct Audio : simpledigi::TxAudio {
	std::vector<double> out;
	void write(const double *s, int n) override { out.insert(out.end(), s, s + n); }
};

std::vector<double> transmit(trx_mode mode, double hz, const std::string &text)
{
	NoSpectrum spectrum;
	simpledigi::RxControls rxc;
	Sink sink;
	Text src;
	Audio audio;
	src.s = text;
	simpledigi::ModemContext c;
	c.rx = &rxc; c.spectrum = &spectrum; c.events = &sink; c.tx_text = &src; c.tx_audio = &audio;
	psk m(mode, c);
	m.init();
	m.set_freq(hz);
	m.tx_init();
	for (long k = 0; k < 2000000 && m.tx_process() >= 0; k++) ;
	return audio.out;
}

} // namespace

int main()
{
	const std::string text1 = "first signal: alpha bravo charlie delta echo 11111";
	const std::string text2 = "second signal: zulu yankee xray whiskey victor uniform tango 22222";
	std::vector<double> a = transmit(MODE_PSK31, 1000, text1), b = transmit(MODE_PSK63, 1800, text2);
	if (a.empty() || b.empty()) { fprintf(stderr, "a modem transmitted nothing\n"); return 1; }
	// both in one stream of audio, each at half scale, a second of silence after
	std::vector<double> mix((std::max(a.size(), b.size()) + 8000 + 511) / 512 * 512, 0.0);
	for (size_t i = 0; i < a.size(); i++) mix[i] += 0.5 * a[i];
	for (size_t i = 0; i < b.size(); i++) mix[i] += 0.5 * b[i];

	NoSpectrum spectrum;
	simpledigi::RxControls rxc;
	Sink sink1, sink2;
	simpledigi::ModemContext c1, c2;
	c1.rx = c2.rx = &rxc;
	c1.spectrum = c2.spectrum = &spectrum;
	c1.events = &sink1;
	c2.events = &sink2;
	psk m1(MODE_PSK31, c1), m2(MODE_PSK63, c2);
	m1.init(); m1.set_freq(1000); m1.rx_init();
	m2.init(); m2.set_freq(1800); m2.rx_init();
	for (size_t i = 0; i < mix.size(); i += 512) {
		m1.rx_process(&mix[i], 512);
		m2.rx_process(&mix[i], 512);
	}
	printf("decoder 1, BPSK31 at 1000 Hz: [%s]\n", sink1.rx.c_str());
	printf("decoder 2, BPSK63 at 1800 Hz: [%s]\n", sink2.rx.c_str());
	bool ok = sink1.rx.find(text1) != std::string::npos && sink2.rx.find(text2) != std::string::npos
		&& sink1.rx.find("zulu") == std::string::npos && sink2.rx.find("alpha") == std::string::npos;

	// A host with no spectrum service at all (the pointer is null): the modem
	// runs, and the operator's reverse is kept (upper sideband is assumed).
	{
		simpledigi::RxControls rev;
		rev.reverse = true;
		Sink sink3;
		simpledigi::ModemContext c3;
		c3.rx = &rev;
		c3.events = &sink3;
		psk m3(MODE_QPSK31, c3);
		m3.init(); m3.set_freq(1000); m3.rx_init();
		for (size_t i = 0; i < mix.size() && i < 16 * 512; i += 512) m3.rx_process(&mix[i], 512);
		if (!m3.get_reverse()) { fprintf(stderr, "reverse was lost without a spectrum service\n"); ok = false; }
		m3.set_reverse(false);
		if (m3.get_reverse()) { fprintf(stderr, "reverse stayed on without a spectrum service\n"); ok = false; }
	}
	puts(ok ? "PASS: two PSK modems in one process, each decoding its own signal" : "FAIL");
	return ok ? 0 : 1;
}
