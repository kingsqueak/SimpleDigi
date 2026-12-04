// jtty.cxx -- the JTTY modem (see jtty.h).
#include "jtty.h"

#include <cmath>
#include <cstdio>

namespace {
const char *const STATE_NAMES[] = { "growing", "complete", "expired", "ended" };
const int MAX_LANES = 128;                  // the host's scanner channels
const int64_t LANE_IDLE = 300LL * jtty::RX_RATE;   // a quiet row goes after 5 minutes
}

void jtty_modem::own_settings(const simpledigi::SettingDecl *&decls, int &n, void *&obj)
{
	decls = jtty_setting_decls;
	n = (int)(sizeof jtty_setting_decls / sizeof jtty_setting_decls[0]);
	obj = &cfg;
}

jtty_modem::jtty_modem(trx_mode md, const simpledigi::ModemContext &context)
	: ModemBase(md, context), rx(384)
{
	settings_changed();   // reads cfg
	samplerate = jtty::RX_RATE;
	cap = CAP_RX;         // no CAP_TX until S6b
	symlen = 384;
	frequency = tx_frequency = 1500;
	set_bandwidth(4 * 31.25);
	rx.begin(0);
}

void jtty_modem::init()
{
	ModemBase::init();
	set_bandwidth(4 * 31.25);
	rx_init();
}

void jtty_modem::rx_init()
{
	// a new reception (after a transmission, or the modem chosen again):
	// what was growing ends, as WSJT-X's jtty_rx_begin does
	rx.begin(samples);
	deliver();
	qso_line = 0;
}

jtty::SearchParams jtty_modem::params() const
{
	jtty::SearchParams p;
	p.nfa = std::max(0, std::min(cfg.jtty_low_hz, 3800));
	p.nfb = std::max(p.nfa + 100, std::min(cfg.jtty_high_hz, 3900));
	p.f0 = (float)frequency;
	p.ftol = (float)std::max(1, std::min(cfg.jtty_ftol_hz, 1000));
	return p;
}

int jtty_modem::rx_process(const double *buf, int len)
{
	if (len <= 0) return 0;
	pcm.resize((size_t)len);
	for (int i = 0; i < len; i++) {
		const double v = std::round(buf[i] * 32767.0);
		pcm[(size_t)i] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
	}
	samples += len;
	rx.push(pcm.data(), len);
	if (rx.process(params()) > 0) deliver();
	return 0;
}

void jtty_modem::rx_flush()
{
	// the end of a recording: the last, padded window, and every message ends
	rx.finish(params());
	deliver();
	rx.begin(samples);
}

void jtty_modem::deliver()
{
	for (const jtty::Update &u : rx.take_updates()) {
		if (ctx.events) {
			char line[24], hz[24], snr[16];
			snprintf(line, sizeof line, "%lld", (long long)u.id);
			snprintf(hz, sizeof hz, "%.1f", u.f1);
			snprintf(snr, sizeof snr, "%d", u.snr);
			const char *f[] = { "_line", line, "_audioHz", hz, "_snrDb", snr,
			                    "state", STATE_NAMES[u.state & 3] };
			ctx.events->message("text", u.text.c_str(), f, 4);
		}
		to_browser(u);
		to_rx_text(u);
	}
	// rows nobody has sent on for a while
	for (size_t i = 0; i < lanes.size();) {
		if (samples - lanes[i].last > LANE_IDLE) {
			if (ctx.events) ctx.events->channel_clear(lanes[i].channel);
			lanes.erase(lanes.begin() + (long)i);
		}
		else i++;
	}
}

// The QSO frequency's messages as receive text: each its own line, written
// as it grows. A message that interleaves with another starts a new line
// and is written again from its start.
void jtty_modem::to_rx_text(const jtty::Update &u)
{
	auto it = qso_shown.find(u.id);
	if (it == qso_shown.end()) {
		// new here; its first update may already be its last (decoded and
		// ended in one go, as at the end of a recording)
		if (u.text.empty() || fabs(u.f1 - frequency) > std::max(1, cfg.jtty_ftol_hz)) return;
		it = qso_shown.emplace(u.id, 0).first;
	}
	if (qso_line != u.id) {
		if (qso_line != 0) put_rx_char('\n');
		qso_line = u.id;
		it->second = 0;
	}
	for (size_t i = it->second; i < u.text.size(); i++) put_rx_char((unsigned char)u.text[i]);
	if (u.text.size() > it->second) it->second = u.text.size();
	if (u.state != jtty::UPDATE_GROWING) {
		put_rx_char('\n');
		qso_line = 0;
		qso_shown.erase(it);
	}
}

// The signal browser: a row per signal. A new message near the frequency
// of a row whose message has ended continues that row after two spaces;
// two messages going on at once get a row each.
void jtty_modem::to_browser(const jtty::Update &u)
{
	if (!ctx.events) return;
	Lane *lane = 0;
	for (Lane &l : lanes) if (l.id == u.id) { lane = &l; break; }
	if (!lane) {
		if (u.text.empty()) return;
		for (Lane &l : lanes) if (!l.active && fabsf(l.hz - u.f1) < 20) { lane = &l; break; }
		if (lane) {
			for (const char *s = "  "; *s; s++) ctx.events->channel_char(lane->channel, (int)lroundf(u.f1), *s);
		}
		else {
			int ch = 0;
			for (bool used = true; used && ch < MAX_LANES; ) {
				used = false;
				for (const Lane &l : lanes) if (l.channel == ch) { used = true; ch++; break; }
			}
			if (ch >= MAX_LANES) {   // every row in use: the quietest one goes
				size_t oldest = 0;
				for (size_t i = 1; i < lanes.size(); i++) if (lanes[i].last < lanes[oldest].last) oldest = i;
				ch = lanes[oldest].channel;
				ctx.events->channel_clear(ch);
				lanes.erase(lanes.begin() + (long)oldest);
			}
			lanes.push_back(Lane{ ch, u.f1, u.id, 0, samples, true });
			lane = &lanes.back();
		}
		lane->id = u.id;
		lane->shown = 0;
	}
	lane->hz = u.f1;
	lane->last = samples;
	lane->active = u.state == jtty::UPDATE_GROWING;
	for (size_t i = lane->shown; i < u.text.size(); i++) ctx.events->channel_char(lane->channel, (int)lroundf(u.f1), u.text[i]);
	if (u.text.size() > lane->shown) lane->shown = u.text.size();
}
