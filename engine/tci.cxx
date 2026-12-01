// tci.cxx -- TCI client, receive side. Based on src/rigcontrol/tci.cxx in
// TCIdigi: the same handshake, the same audio subscription, the same reading
// of the 64-byte audio header, with the UI and the transmit half left out.
//
// What was learned there and is kept here:
//  - ExpertSDR3 stops reading a text message at the first command it does
//    not know, so audio_start goes out in a message of its own.
//  - Subscriptions sent before the server's "ready" can be ignored, so they
//    are sent on "ready" (or after 2 s for a server that never says it).
//  - ExpertSDR3 splits big audio blocks over several WebSocket frames
//    (ws::Parser joins them).
//  - Zeus / SimpleHPSDR leaves the channel-count field of the audio header
//    at zero and sends stereo with left = right. Reading that as mono plays
//    everything at half speed, so zero means "what was negotiated" (2).
//  - The header's length field counts samples over all channels by the
//    spec; older ExpertSDR3 builds counted frames. Both are accepted.
#include "net.h"
#include "tci.h"
#include "ws.h"
#include "host.h"
#include "events.h"

#include <cctype>
#include <chrono>
#include <ctime>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>
#include <vector>

namespace {

enum { TCI_RX_AUDIO = 1, TCI_TX_AUDIO = 2, TCI_TX_CHRONO = 3, TCI_LINEOUT = 4 };

// Every command this client may send. Nothing that keys, tunes or retunes a
// radio is on the list, and send_text() refuses anything that is not. Session
// S2b adds the transmit commands, behind the transmit lock.
const char *const ALLOWED[] = {
	"audio_samplerate", "audio_stream_sample_type", "audio_stream_channels",
	"audio_stream_samples", "audio_start", "audio_stop", "line_out_start", "line_out_stop",
};

std::string lower(std::string s)
{
	for (char &c : s) c = (char)tolower((unsigned char)c);
	return s;
}
std::string trim(const std::string &s)
{
	size_t a = 0, b = s.size();
	while (a < b && isspace((unsigned char)s[a])) a++;
	while (b > a && isspace((unsigned char)s[b - 1])) b--;
	return s.substr(a, b - a);
}
bool is_lsb(const std::string &m)
{
	std::string s = lower(m);
	return s == "lsb" || s == "digl" || s == "cwl" || s == "cw-l" || s == "lcw" || s.find("lsb") != std::string::npos;
}
unsigned long long parse_hz(const std::string &s)
{
	char *end = 0;
	double v = strtod(s.c_str(), &end);
	if (end == s.c_str() || v < 1.0 || v > 25e9) return 0;
	return (unsigned long long)(v + 0.5);
}

} // namespace

struct TciClient::Session {
	TciClient &c;
	sock_t s = SOCK_NONE;
	unsigned source = 0;
	bool subscribed = false;
	bool audio_running = false;
	int channels = 2;          // negotiated; used when the frame header says 0
	time_t last_rx_audio = 0;
	// rig state as the server reports it
	std::string protocol, device, modulation = "";
	unsigned long long freq = 0;
	int filt_lo = 0, filt_hi = 0;
	bool trx = false, dirty = true;

	explicit Session(TciClient &cl) : c(cl) {}

	bool send_text(const std::string &cmds)
	{
		// check every command in the message against the allowlist
		std::stringstream ss(cmds);
		std::string one;
		while (std::getline(ss, one, ';')) {
			one = trim(one);
			if (one.empty()) continue;
			std::string name = lower(one.substr(0, one.find(':')));
			bool ok = false;
			for (const char *a : ALLOWED) ok = ok || name == a;
			if (!ok) {
				fprintf(stderr, "simpledigi-engine: refused to send TCI command '%s' (receive only)\n", name.c_str());
				return false;
			}
		}
		std::string frame;
		ws::encode(frame, ws::OP_TEXT, cmds.data(), cmds.size(), true);
		return net::send_all(s, frame.data(), frame.size(), 2000);
	}

	void subscribe()
	{
		if (subscribed) return;
		subscribed = true;
		char b[64];
		snprintf(b, sizeof b, "audio_start:%d;", c.receiver);
		std::string start = b;
		send_text(start);
		// Line-out is the receiver copy every client gets; with it a SunSDR
		// starts audio without a transmit.
		snprintf(b, sizeof b, "line_out_start:%d;", c.receiver);
		send_text(b);
		send_text("audio_samplerate:48000;audio_stream_sample_type:float32;"
		          "audio_stream_channels:2;audio_stream_samples:2048;");
		send_text(start);
	}

	void push_rig(bool connected)
	{
		Json j = Json::object();
		j["connected"] = connected;
		j["protocol"] = protocol;
		j["device"] = device;
		j["frequencyHz"] = freq;
		j["modulation"] = modulation;
		j["sideband"] = is_lsb(modulation) ? "lsb" : "usb";
		j["filterLoHz"] = filt_lo;
		j["filterHiHz"] = filt_hi;
		j["transmitting"] = connected && trx;
		c.events.push(Event::state("rig", j));
		unsigned long long f = freq;
		bool usb = !is_lsb(modulation);
		Host *h = &c.host;
		h->post([h, f, usb] { h->set_rig(f, usb); });
		dirty = false;
	}

	void on_text(const std::string &msg)
	{
		std::stringstream all(msg);
		std::string one;
		while (std::getline(all, one, ';')) {
			one = trim(one);
			if (one.empty()) continue;
			size_t colon = one.find(':');
			std::string name = lower(one.substr(0, colon));
			std::vector<std::string> av;
			if (colon != std::string::npos) {
				std::stringstream as(one.substr(colon + 1));
				std::string item;
				while (std::getline(as, item, ',')) av.push_back(trim(item));
			}
			int rx = c.receiver;
			if (name == "ready") {
				subscribe();
			} else if (name == "protocol" && !av.empty()) {
				protocol = one.substr(colon + 1); dirty = true;
			} else if (name == "device" && !av.empty()) {
				device = av[0]; dirty = true;
			} else if (name == "vfo" && av.size() >= 2) {
				if (atoi(av[0].c_str()) != rx) continue;
				int channel = av.size() >= 3 ? atoi(av[1].c_str()) : 0;
				unsigned long long hz = parse_hz(av.size() >= 3 ? av[2] : av[1]);
				if (channel != 0 || hz == 0) continue;
				if (hz != freq) { freq = hz; dirty = true; }
			} else if ((name == "modulation" || name == "mode") && av.size() >= 2) {
				if (atoi(av[0].c_str()) != rx) continue;
				if (lower(av[1]) != lower(modulation)) { modulation = av[1]; dirty = true; }
			} else if (name == "rx_filter_band" && av.size() >= 3) {
				if (atoi(av[0].c_str()) != rx) continue;
				int lo = atoi(av[1].c_str()), hi = atoi(av[2].c_str());
				if (lo != filt_lo || hi != filt_hi) { filt_lo = lo; filt_hi = hi; dirty = true; }
			} else if (name == "trx" && av.size() >= 2) {
				if (atoi(av[0].c_str()) != rx) continue;
				std::string b = lower(av[1]);
				bool on = b == "true" || b == "1";
				if (on != trx) { trx = on; dirty = true; }
			} else if (name == "audio_stream_channels" && !av.empty()) {
				int ch = atoi(av.back().c_str());
				if (ch == 1 || ch == 2) channels = ch;
			}
		}
		if (dirty) push_rig(true);
	}

	void on_binary(const std::string &data)
	{
		if (data.size() < 64) return;
		uint32_t hdr[16];
		memcpy(hdr, data.data(), 64);   // little-endian on the wire and on every system this builds for
		uint32_t rate = hdr[1], fmt = hdr[2], length = hdr[5], type = hdr[6], ch = hdr[7];
		if (type == TCI_RX_AUDIO) {
			last_rx_audio = time(0);
		} else if (type == TCI_LINEOUT) {
			// use line-out only while no receiver audio is arriving
			time_t now = time(0);
			if (last_rx_audio != 0 && now - last_rx_audio < 2) return;
		} else {
			return;   // TX_CHRONO and anything else: transmit is not here
		}
		if (rate < 8000 || rate > 384000 || fmt > 3) return;
		int bps = fmt == 0 ? 2 : fmt == 1 ? 3 : 4;
		size_t avail = (data.size() - 64) / (size_t)bps;
		int chans = (ch == 1 || ch == 2) ? (int)ch : channels;
		size_t frames;
		if (length > 0 && (size_t)length * chans == avail) frames = length;          // old ExpertSDR3: length in frames
		else if (length > 0 && length <= avail) frames = length / (size_t)chans;     // the spec: length in samples
		else frames = avail / (size_t)chans;
		if (frames < 1) return;

		std::vector<float> mono(frames);
		const unsigned char *p = (const unsigned char *)data.data() + 64;
		for (size_t i = 0; i < frames; i++) {
			float acc = 0.f;
			for (int k = 0; k < chans; k++) {
				float v;
				if (fmt == 0) { int16_t x; memcpy(&x, p, 2); v = x / 32768.f; }
				else if (fmt == 1) {
					int32_t x = p[0] | (p[1] << 8) | (p[2] << 16);
					if (x & 0x800000) x |= ~0xffffff;
					v = x / 8388608.f;
				}
				else if (fmt == 2) { int32_t x; memcpy(&x, p, 4); v = x / 2147483648.f; }
				else memcpy(&v, p, 4);
				p += bps;
				acc += v;
			}
			mono[i] = acc / chans;
		}
		if (!audio_running) {
			audio_running = true;
			char detail[300];
			snprintf(detail, sizeof detail, "%s:%d", c.server.c_str(), c.port);
			c.host.audio_status("tci", "running", detail, (int)rate);
		}
		// time of the block's first sample: now, less its own length
		c.host.push_audio(source, mono.data(), mono.size(), (int)rate, false, now_ms() - 1000.0 * mono.size() / rate);
	}
};

TciClient::TciClient(Host &h, EventQueue &q) : host(h), events(q) {}
TciClient::~TciClient() { close(); }

void TciClient::open(const std::string &h, int p, int rx)
{
	close();
	server = h; port = p; receiver = rx < 0 ? 0 : rx;
	quit = false;
	thread = std::thread([this] { run(); });
}

void TciClient::close()
{
	if (!thread.joinable()) return;
	quit = true;
	thread.join();
}

void TciClient::run()
{
	char detail[300];
	snprintf(detail, sizeof detail, "%s:%d", server.c_str(), port);
	while (!quit) {
		Session ss(*this);
		ss.source = host.audio_begin();
		host.audio_status("tci", "connecting", detail, 0);
		std::string err;
		ss.s = net::connect_tcp(server, port, 3000, err);
		bool up = false;
		std::string buf;
		if (ss.s != SOCK_NONE) {
			std::string key, req = ws::client_request(server, port, key);
			net::send_all(ss.s, req.data(), req.size(), 2000);
			auto until = std::chrono::steady_clock::now() + std::chrono::seconds(5);
			char tmp[8192];
			while (!quit && buf.find("\r\n\r\n") == std::string::npos && std::chrono::steady_clock::now() < until) {
				if (!net::wait_readable(ss.s, 200)) continue;
				int r = net::recv_some(ss.s, tmp, sizeof tmp);
				if (r == -2) continue;
				if (r <= 0) break;
				buf.append(tmp, (size_t)r);
			}
			size_t end = buf.find("\r\n\r\n");
			if (end != std::string::npos && ws::client_check(buf.substr(0, end + 2), key)) {
				buf.erase(0, end + 4);
				up = true;
			} else err = "the server did not accept the WebSocket";
		}
		if (up) {
			ws::Parser parser(false);
			auto connected_at = std::chrono::steady_clock::now();
			char tmp[65536];
			bool alive = true;
			while (!quit && alive) {
				int op;
				std::string payload;
				int r;
				while ((r = parser.next(buf, op, payload)) == 1) {
					if (op == ws::OP_TEXT) ss.on_text(payload);
					else if (op == ws::OP_BINARY) ss.on_binary(payload);
					else if (op == ws::OP_PING) {
						std::string pong;
						ws::encode(pong, ws::OP_PONG, payload.data(), payload.size(), true);
						if (!net::send_all(ss.s, pong.data(), pong.size(), 2000)) { alive = false; break; }
					} else if (op == ws::OP_CLOSE) { alive = false; break; }
				}
				if (r < 0) alive = false;
				if (!alive) break;
				if (!ss.subscribed && std::chrono::steady_clock::now() - connected_at > std::chrono::seconds(2))
					ss.subscribe();   // a server that never says "ready"
				if (!net::wait_readable(ss.s, 200)) continue;
				int n = net::recv_some(ss.s, tmp, sizeof tmp);
				if (n == -2) continue;
				if (n <= 0) { alive = false; break; }
				buf.append(tmp, (size_t)n);
			}
			if (quit) {
				char b[64];
				snprintf(b, sizeof b, "audio_stop:%d;", receiver);
				ss.send_text(b);
				snprintf(b, sizeof b, "line_out_stop:%d;", receiver);
				ss.send_text(b);
			}
			err = "connection lost";
		}
		net::close(ss.s);
		ss.push_rig(false);
		if (quit) break;
		host.audio_status("tci", "error", std::string(detail) + ": " + err + "; retrying", 0);
		for (int i = 0; i < 30 && !quit; i++) std::this_thread::sleep_for(std::chrono::milliseconds(100));
	}
}
