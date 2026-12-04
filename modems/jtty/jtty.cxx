// jtty.cxx -- the JTTY modem (see jtty.h).
#include "jtty.h"

#include <cmath>
#include <cstdio>

#include "jtty_fec.h"

namespace {
const char *const STATE_NAMES[] = { "growing", "complete", "expired", "ended" };
const int MAX_LANES = 128;                  // the host's scanner channels
const int64_t LANE_IDLE = 300LL * jtty::RX_RATE;   // a quiet row goes after 5 minutes
const int FRAME_SAMPLES = jtty::NSYM * jtty::TX_NSPS;   // one frame at 12 kHz
const int MAX_DIDDLES = 32;                 // WSJT-X's kJttyMaxDiddleFrames
const std::chrono::milliseconds IDLE_FLUSH(1500);   // kJttyAutoAdvanceIdleMs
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
	cap = CAP_RX | CAP_TX;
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
	for (jtty::Update u : rx.take_updates()) {
		// diddle ("<<<<<") is not text: hidden, as WSJT-X hides it
		u.text = jtty::strip_filler(u.text);
		if (u.text.empty() && u.state == jtty::UPDATE_GROWING) continue;
		if (ctx.events && !u.text.empty()) {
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

// ---- transmit ----------------------------------------------------------------

void jtty_modem::tx_init()
{
	over.reset();
	over.set_profile(std::max(0, std::min(cfg.jtty_exchange, 2)));
	txq.clear();
	tx_frame = 0;
	uncommitted.clear();
	after_word = true;
	text_ended = tx_ending = false;
	diddles = 0;
	last_char = std::chrono::steady_clock::now();
	echo_line = jtty::ReceivedLine();
	echoed.clear();
}

void jtty_modem::tx_queue(const jtty::Segment &s)
{
	TxSegment t;
	t.frames = s.frames;
	std::vector<int> tones(s.frames.size() * jtty::NSYM);
	for (size_t i = 0; i < s.frames.size(); i++) jtty::frame_tones(s.frames[i], &tones[i * jtty::NSYM]);
	jtty::render_wave(tones.data(), (int)tones.size(), jtty::TX_RATE, (float)get_txfreq_woffset(), t.wave);
	txq.push_back(std::move(t));
}

// What the queue has run out of: the next text, or diddle, or the end.
void jtty_modem::tx_refill()
{
	if (get_stopflag()) { tx_ending = true; return; }   // tx.stop: what was not sent is dropped
	const auto now = std::chrono::steady_clock::now();
	while (!text_ended) {
		const int c = get_tx_char();
		if (c == simpledigi::TxText::ETX) text_ended = true;
		else if (c < 0) break;
		else { uncommitted += (char)c; last_char = now; }
	}
	if (get_stopflag()) { tx_ending = true; return; }
	const bool idle = now - last_char >= IDLE_FLUSH;
	size_t n = jtty::plan_commit(uncommitted, text_ended || idle);
	std::string chunk = uncommitted.substr(0, n);
	uncommitted.erase(0, n);
	if (jtty::prepare_text(chunk).find_first_not_of(" \n") != std::string::npos) {
		const bool final = text_ended && uncommitted.empty();
		size_t dropped = 0;
		const std::vector<jtty::Segment> segs = over.commit(jtty::prepare_text(chunk), final, after_word, &dropped);
		if (dropped) {
			char m[96];
			snprintf(m, sizeof m, "JTTY: %zu characters could not be encoded and were not sent", dropped);
			put_MODEstatus(m);
		}
		const char last = chunk.back();
		after_word = last == ' ' || last == '\n' || last == '\r';
		for (const jtty::Segment &s : segs) tx_queue(s);
		if (!segs.empty()) { diddles = 0; return; }
	}
	else if (!chunk.empty()) after_word = true;   // blanks: the next text is a new word
	if (text_ended) { tx_ending = true; return; }
	if (diddles >= MAX_DIDDLES) {
		put_MODEstatus("JTTY: a minute of diddle with nothing to send; transmission ended");
		tx_ending = true;
		return;
	}
	diddles++;
	tx_queue(over.filler());
}

// The echo: what a receiver shows of the message, a line per message.
void jtty_modem::tx_echo(jtty::Frame f)
{
	echo_line.add(f);
	const std::string now = echo_line.shown();
	if (now.size() > echoed.size() && now.compare(0, echoed.size(), echoed) == 0) {
		for (size_t i = echoed.size(); i < now.size(); i++) put_echo_char((unsigned char)now[i]);
		echoed = now;
	}
	if (!echo_line.open) tx_echo_end();
}

void jtty_modem::tx_echo_end()
{
	if (!echoed.empty()) put_echo_char('\n');
	echoed.clear();
}

int jtty_modem::tx_process()
{
	if (txq.empty() && !tx_ending) tx_refill();
	if (txq.empty()) {
		tx_echo_end();
		return -1;
	}
	TxSegment &seg = txq.front();
	const bool stopping = get_stopflag();
	const bool more = tx_frame + 1 < seg.frames.size();
	static thread_local std::vector<double> buf;
	buf.resize(FRAME_SAMPLES);
	const float *w = seg.wave.data() + tx_frame * FRAME_SAMPLES;
	for (int i = 0; i < FRAME_SAMPLES; i++) buf[(size_t)i] = w[i];
	if (stopping && more) {
		// the segment goes on past this frame: end it with its ramp
		const int nramp = jtty::TX_NSPS / 8;
		for (int i = 0; i < nramp; i++)
			buf[(size_t)(FRAME_SAMPLES - nramp + i)] *= (1 + cos(M_PI * i / nramp)) / 2;
	}
	ModulateXmtr(buf.data(), FRAME_SAMPLES);
	tx_echo(seg.frames[tx_frame]);
	if (++tx_frame >= seg.frames.size()) { txq.pop_front(); tx_frame = 0; }
	if (stopping) { txq.clear(); tx_frame = 0; tx_ending = true; }
	return 0;
}
