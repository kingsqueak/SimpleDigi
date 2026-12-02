// server.cxx -- see server.h. One thread, one select() loop: the listening
// socket, the clients, and a wake-up socket the event queue pokes.
#include "net.h"
#include "server.h"
#include "ws.h"
#include "host.h"
#include "tci.h"
#include "settings.h"
#include "auth.h"

#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <list>
#include <map>

namespace {

struct Client {
	int id = 0;
	sock_t s = SOCK_NONE;
	std::string in, out;
	bool open = false;      // WebSocket handshake done
	bool dead = false;
	bool closing = false;   // drop once out is sent
	bool control = false;   // presented the token: may send every command. Otherwise a monitor.
	int auth_fails = 0;
	ws::Parser parser{true, 1u << 20};
	bool spectrum = false, scope = false, images = false;
	int lo = 0, hi = 4000, every = 1;
	long rows = 0;
	uint32_t seq_image = 0;
	uint32_t seq_spectrum = 0, seq_scope = 0;   // count per client: a gap is a frame this client missed
	std::chrono::steady_clock::time_point heard = std::chrono::steady_clock::now();   // when anything last arrived from it
	std::chrono::steady_clock::time_point pinged = heard;
};

// While it transmits, the engine pings the client that holds transmit, and
// takes this much silence from it as the client being gone. A process that
// dies closes its socket and is noticed at once; this is for a client on
// another machine that vanishes without a word (power, network).
const int HOLDER_PING_S = 2, HOLDER_SILENCE_S = 10;

// Every command, and whether it needs the token (docs/PROTOCOL.md, "Who may
// connect"). A command that is not here does not exist. What a monitor may
// send changes nothing for anyone else, with one exception on purpose:
// stopping a transmission (tx.abort, tx.lock) is never refused.
struct CommandInfo { const char *name; bool control; };
const CommandInfo COMMANDS[] = {
	{ "ping", false }, { "auth", false }, { "state.get", false }, { "mode.list", false },
	{ "rx.history", false }, { "stream.set", false }, { "settings.list", false }, { "settings.get", false },
	{ "tx.abort", false }, { "tx.lock", false },
	{ "engine.quit", true }, { "rx.clear", true }, { "mode.set", true }, { "rx.set", true },
	{ "audio.open", true }, { "audio.close", true }, { "audio.set", true },
	{ "settings.set", true }, { "settings.save", true }, { "rig.set", true },
	{ "tx.unlock", true }, { "tx.send", true }, { "tx.start", true }, { "tx.stop", true },
	{ "tx.tune", true }, { "tx.set", true },
	// reserved (not_implemented)
	{ "decoder.create", true }, { "decoder.destroy", true }, { "decoder.list", false },
	{ "audio.buffer", false }, { "audio.export", true },
};
const CommandInfo *find_command(const std::string &name)
{
	for (const CommandInfo &ci : COMMANDS) if (name == ci.name) return &ci;
	return 0;
}

const size_t MAX_CLIENTS = 32;
const size_t SOFT_LIMIT = 1u << 20;   // more than this waiting: skip spectrum and scope frames
const size_t HARD_LIMIT = 8u << 20;   // more than this waiting: the client is gone

void put16(std::string &o, uint16_t v) { o += (char)(v & 0xFF); o += (char)(v >> 8); }
void put32(std::string &o, uint32_t v) { for (int i = 0; i < 4; i++) o += (char)((v >> (i * 8)) & 0xFF); }
void putf32(std::string &o, float v) { uint32_t u; memcpy(&u, &v, 4); put32(o, u); }
void putf64(std::string &o, double v) { uint64_t u; memcpy(&u, &v, 8); for (int i = 0; i < 8; i++) o += (char)((u >> (i * 8)) & 0xFF); }

void binary_header(std::string &o, int type, int header_len, uint32_t seq, double time_ms)
{
	o += (char)type;
	o += (char)0;
	put16(o, (uint16_t)header_len);
	put32(o, seq);
	putf64(o, time_ms);
}

class Server {
public:
	Server(Host &h, EventQueue &q, const ServerOptions &o, std::atomic<bool> &st)
		: host(h), events(q), opt(o), stop(st), tci(h, q) {}

	int run()
	{
		std::string err;
		int port = opt.port;
		lsock = net::listen_tcp(opt.bind, port, err);
		if (lsock == SOCK_NONE) {
			fprintf(stderr, "simpledigi-engine: cannot listen on %s:%d: %s\n", opt.bind.c_str(), opt.port, err.c_str());
			return 1;
		}
		net::set_nonblocking(lsock, true);
		if (!net::wake_pair(wake_rd, wake_wr)) {
			fprintf(stderr, "simpledigi-engine: cannot make the wake-up socket: %s\n", net::last_error().c_str());
			return 1;
		}
		sock_t w = wake_wr;
		events.on_push([w] { char b = 1; send(w, &b, 1, 0); });

		cache["tx"] = host.tx.json();   // locked: every start begins that way
		Json rig = Json::object();
		rig["connected"] = false;
		cache["rig"] = rig;

		// The line a program that starts the engine waits for.
		printf("simpledigi-engine %s listening on ws://%s:%d\n", SIMPLEDIGI_ENGINE_VERSION, opt.bind.c_str(), port);
		printf("simpledigi-engine token file: %s\n", opt.token_file.c_str());
		fflush(stdout);

		open_saved_source();

		while (!stop && !quit) {
			fd_set rd, wr;
			FD_ZERO(&rd); FD_ZERO(&wr);
			sock_t top = lsock > wake_rd ? lsock : wake_rd;
			FD_SET(lsock, &rd);
			FD_SET(wake_rd, &rd);
			for (Client &c : clients) {
				FD_SET(c.s, &rd);
				if (!c.out.empty()) FD_SET(c.s, &wr);
				if (c.s > top) top = c.s;
			}
			timeval tv = { 0, 250000 };
			int n = select((int)top + 1, &rd, &wr, 0, &tv);
			if (n > 0) {
				if (FD_ISSET(wake_rd, &rd)) { char b[256]; while (recv(wake_rd, b, sizeof b, 0) > 0) {} }
				if (FD_ISSET(lsock, &rd)) accept_client();
				for (Client &c : clients) {
					if (FD_ISSET(c.s, &rd)) read_client(c);
				}
			}
			drain_events();
			host.tx.expire_start();
			watch_holder();
			for (Client &c : clients) flush(c);
			reap();
		}

		// stopping: unkey first (the TCI thread sends it before it closes the
		// connection), then say goodbye, close the sources, let the host save settings
		host.tx.lock("engine_exit");
		for (Client &c : clients) {
			if (c.open) ws::encode(c.out, ws::OP_CLOSE, "\x03\xe9", 2, false);   // 1001 going away
			if (!c.out.empty()) net::send_all(c.s, c.out.data(), c.out.size(), 500);   // a client that is not reading does not hold up the exit
			net::close(c.s);
		}
		tci.close();
		host.stop();
		net::close(lsock);
		net::close(wake_rd);
		net::close(wake_wr);
		return 0;
	}

private:
	Host &host;
	EventQueue &events;
	ServerOptions opt;
	std::atomic<bool> &stop;
	TciClient tci;
	sock_t lsock = SOCK_NONE, wake_rd = SOCK_NONE, wake_wr = SOCK_NONE;
	std::list<Client> clients;
	int next_id = 1;
	bool quit = false;
	std::map<std::string, Json> cache;   // latest mode, rx, audio, rig, tx
	std::string history;                 // recent received text
	unsigned long long text_count[3] = { 0, 0, 0 };   // characters sent so far per text channel: the stream offsets

	// ---- connections -----------------------------------------------------
	void accept_client()
	{
		for (;;) {
			sock_t s = accept(lsock, 0, 0);
			if (s == SOCK_NONE) return;
			if (clients.size() >= MAX_CLIENTS) { net::close(s); continue; }   // select() has a limit; so do we
			net::set_nonblocking(s, true);
			net::set_nodelay(s);
			clients.emplace_back();
			clients.back().id = next_id++;
			clients.back().s = s;
		}
	}

	void read_client(Client &c)
	{
		char buf[16384];
		for (;;) {
			int r = net::recv_some(c.s, buf, sizeof buf);
			if (r == -2) break;
			if (r <= 0) { c.dead = true; return; }
			c.heard = std::chrono::steady_clock::now();
			c.in.append(buf, (size_t)r);
			if (c.in.size() > (2u << 20)) { c.dead = true; return; }
		}
		if (!c.open) {
			size_t end = c.in.find("\r\n\r\n");
			if (end == std::string::npos) {
				if (c.in.size() > 16384) c.dead = true;
				return;
			}
			const std::string head = c.in.substr(0, end + 2);
			c.in.erase(0, end + 4);
			auto refuse = [&c](const char *status, const char *why) {
				c.out += std::string("HTTP/1.1 ") + status + "\r\nContent-Type: text/plain\r\nConnection: close\r\n\r\n" + why + "\n";
				c.closing = true;
			};
			std::string resp = ws::server_handshake(head);
			if (resp.empty()) { refuse("400 Bad Request", "simpledigi-engine speaks WebSocket only. See docs/PROTOCOL.md."); return; }
			// A browser sends Origin with every WebSocket request and a page
			// cannot change it; nothing stops a page from connecting to
			// 127.0.0.1. So a request with an Origin is refused unless that
			// origin is on the list, on loopback as anywhere. A program that is
			// not a browser sends none and is let in (as a monitor, without the token).
			const std::string origin = ws::header_value(head, "origin");
			if (!origin.empty() && !auth::origin_allowed(origin, opt.origins)) {
				fprintf(stderr, "simpledigi-engine: refused a connection from the web page %.200s (not in engine.allowedOrigins)\n", origin.c_str());
				refuse("403 Forbidden", "This origin is not allowed to connect to simpledigi-engine (engine.allowedOrigins).");
				return;
			}
			std::string bearer = ws::header_value(head, "authorization");
			if (!bearer.empty()) {
				// A token that is wrong is an error, not a quiet step down to monitor.
				std::string scheme = bearer.substr(0, 7);
				for (char &ch : scheme) ch = (char)tolower((unsigned char)ch);
				if (scheme != "bearer " || !auth::same(bearer.substr(7), opt.token)) { refuse("401 Unauthorized", "Wrong token."); return; }
				c.control = true;
			}
			c.out += resp;
			c.open = true;
			greet(c);
		}
		int op;
		std::string payload;
		int r;
		while (!c.closing && (r = c.parser.next(c.in, op, payload)) != 0) {
			if (r < 0) { c.dead = true; return; }
			if (op == ws::OP_TEXT) on_command(c, payload);
			else if (op == ws::OP_PING) ws::encode(c.out, ws::OP_PONG, payload.data(), payload.size(), false);
			else if (op == ws::OP_CLOSE) { ws::encode(c.out, ws::OP_CLOSE, payload.data(), payload.size() < 2 ? 0 : 2, false); c.closing = true; }
			else if (op == ws::OP_BINARY) {   // clients never send binary
				ws::encode(c.out, ws::OP_CLOSE, "\x03\xeb", 2, false);   // 1003 unsupported data
				c.closing = true;
			}
		}
	}

	void flush(Client &c)
	{
		while (!c.dead && !c.out.empty()) {
			int r = net::send_some(c.s, c.out.data(), (int)(c.out.size() > 262144 ? 262144 : c.out.size()));
			if (r == -2) break;
			if (r < 0) { c.dead = true; break; }
			c.out.erase(0, (size_t)r);
		}
		if (c.out.size() > HARD_LIMIT) c.dead = true;
		if (c.closing && c.out.empty()) c.dead = true;
	}

	// The PTT watchdog's rule for a holder that is still connected as far as
	// TCP knows but says nothing: see HOLDER_SILENCE_S.
	void watch_holder()
	{
		const int holder = host.tx.holder;
		// A holder that is leaving (it sent CLOSE, or broke the protocol) is
		// gone now, not when the last of its output has been written.
		for (Client &c : clients)
			if (holder != 0 && c.id == holder && (c.closing || c.dead)) { host.tx.lock("client_gone"); break; }
		if (host.tx.state == TxControl::RX) return;
		const auto now = std::chrono::steady_clock::now();
		for (Client &c : clients) {
			if (c.id != holder || !c.open || c.dead) continue;
			if (now - c.heard > std::chrono::seconds(HOLDER_SILENCE_S)) {
				fprintf(stderr, "simpledigi-engine: PTT watchdog: nothing from the client that holds transmit for %d s: dropped\n", HOLDER_SILENCE_S);
				c.dead = true;   // reap() unkeys, empties the queue and locks
			} else if (now - c.pinged > std::chrono::seconds(HOLDER_PING_S)) {
				c.pinged = now;
				ws::encode(c.out, ws::OP_PING, "tx", 2, false);
			}
		}
	}

	void reap()
	{
		bool changed = false;
		for (auto it = clients.begin(); it != clients.end();) {
			if (it->dead) {
				// The PTT watchdog's first rule: when the client that holds
				// transmit goes, however it goes, unkey, empty the queue, lock.
				if (it->id == host.tx.holder) host.tx.lock("client_gone");
				net::close(it->s); it = clients.erase(it); changed = true;
			}
			else ++it;
		}
		if (changed) update_wanted();
	}

	void update_wanted()
	{
		bool sp = false, sc = false;
		for (Client &c : clients) { sp = sp || c.spectrum; sc = sc || c.scope; }
		host.spectrum_wanted = sp;
		host.scope_wanted = sc;
	}

	// ---- sending ---------------------------------------------------------
	void send_json(Client &c, const Json &j)
	{
		if (!c.open || c.closing) return;
		std::string s = j.dump();
		ws::encode(c.out, ws::OP_TEXT, s.data(), s.size(), false);
	}
	void broadcast(const Json &j)
	{
		std::string s = j.dump(), frame;
		ws::encode(frame, ws::OP_TEXT, s.data(), s.size(), false);
		for (Client &c : clients) if (c.open && !c.closing) c.out += frame;
		if (opt.verbose) fprintf(stderr, "event %s\n", s.c_str());
	}

	Json snapshot()
	{
		Json j = Json::object();
		for (const char *k : { "mode", "rx", "audio", "rig", "tx" }) {
			auto it = cache.find(k);
			j[k] = it != cache.end() ? it->second : Json::object();
		}
		return j;
	}

	void greet(Client &c)
	{
		Json h = Json::object();
		h["event"] = "hello";
		h["protocol"] = "simpledigi";
		h["version"] = SIMPLEDIGI_PROTOCOL_VERSION;
		h["engine"] = SIMPLEDIGI_ENGINE_VERSION;
		h["clientId"] = c.id;
		h["role"] = c.control ? "control" : "monitor";
		Json caps = Json::array();
		for (const char *k : { "rx", "tx", "rig", "spectrum", "scope", "images", "rsid", "sigid", "audio.tci", "audio.wav", "settings" }) caps.push(k);
		h["capabilities"] = caps;
		send_json(c, h);
		Json st = Json::object();
		st["event"] = "state";
		const Json snap = snapshot();
		for (const auto &kv : snap.items()) st[kv.first] = kv.second;
		send_json(c, st);
	}

	// ---- events from the host ----------------------------------------------
	void drain_events()
	{
		std::vector<Event> evs;
		events.take(evs);
		static const char *const CHANNEL[] = { "rx", "echo", "secondary" };
		static const char *const STYLE[] = { "recv", "xmit", "ctrl", "skip", "altr" };
		static const char *const SLOT[] = { "main", "s1", "s2", "mode" };
		for (Event &e : evs) {
			Json j = Json::object();
			// every event from a decoder says which one, and when on the audio time line
			auto from_decoder = [&](const char *name) {
				j["event"] = name;
				j["decoder"] = e.decoder;
				j["timeMs"] = e.time_ms;
			};
			switch (e.type) {
			case Event::TEXT: {
				int ch = e.a < 0 || e.a > 2 ? 0 : e.a;
				from_decoder("rx.text");
				j["channel"] = CHANNEL[ch];
				j["offset"] = (double)text_count[ch];   // position of the first character in this stream
				j["audioHz"] = e.x;
				j["text"] = e.s;
				j["style"] = STYLE[e.b < 0 || e.b > 4 ? 0 : e.b];
				for (unsigned char b : e.s) if ((b & 0xC0) != 0x80) text_count[ch]++;   // characters, not bytes
				if (e.a == 0) {
					history += e.s;
					if (history.size() > 64000) {
						size_t cut = history.size() - 64000;
						while (cut < history.size() && ((unsigned char)history[cut] & 0xC0) == 0x80) cut++;   // not inside a character
						history.erase(0, cut);
					}
				}
				broadcast(j);
				break;
			}
			case Event::MESSAGE:
				from_decoder("rx.message");
				for (const auto &kv : e.json.items()) j[kv.first] = kv.second;
				broadcast(j);
				break;
			case Event::STATUS:
				from_decoder("rx.status");
				j["slot"] = SLOT[e.a < 0 || e.a > 3 ? 0 : e.a];
				j["text"] = e.s;
				j["timeoutS"] = e.x;
				j["dim"] = e.flag;
				broadcast(j);
				break;
			case Event::METRIC:
				from_decoder("rx.metric");
				j["value"] = e.x;
				j["squelchOpen"] = e.flag;
				broadcast(j);
				break;
			case Event::FREQUENCY:
				from_decoder("rx.frequency");
				j["audioHz"] = e.x;
				j["bandwidthHz"] = e.y;
				broadcast(j);
				break;
			case Event::CHANNEL_TEXT:
				from_decoder("rx.channelText");
				j["channel"] = e.a;
				j["audioHz"] = e.x;
				j["text"] = e.s;
				broadcast(j);
				break;
			case Event::CHANNEL_CLEAR:
				from_decoder("rx.channelClear");
				j["channel"] = e.a;
				broadcast(j);
				break;
			case Event::IMAGE_START:
				from_decoder("image.start");
				j["imageId"] = e.a;
				j["width"] = e.b;
				j["height"] = e.x;   // 0: not known yet, rows keep coming until image.end
				j["format"] = e.flag ? "gray8" : "rgb8";
				j["kind"] = e.y == 1 ? "hell" : e.y == 2 ? "fax" : "picture";
				broadcast(j);
				break;
			case Event::IMAGE_END:
				from_decoder("image.end");
				j["imageId"] = e.a;
				j["rows"] = e.b;
				j["height"] = e.x;
				broadcast(j);
				break;
			case Event::IMAGE_ROW:
				for (Client &c : clients) {
					if (!c.open || c.closing || !c.images) continue;
					uint32_t seq = c.seq_image++;
					if (c.out.size() > SOFT_LIMIT) continue;
					std::string f;
					binary_header(f, 3, 28, seq, e.time_ms);
					put32(f, (uint32_t)e.a);                       // imageId
					put16(f, (uint16_t)e.b);                       // row
					put16(f, (uint16_t)(e.bytes.size() / (e.flag ? 1 : 3)));   // width
					f += (char)(e.flag ? 2 : 1);                   // format: 1 rgb8, 2 gray8
					f += (char)0; f += (char)0; f += (char)0;
					f.append((const char *)e.bytes.data(), e.bytes.size());
					ws::encode(c.out, ws::OP_BINARY, f.data(), f.size(), false);
				}
				break;
			case Event::STATE:
				if (e.s.compare(0, 3, "rx.") == 0) from_decoder(e.s.c_str());   // from the decoder: rx.cwSpeed, rx.rsid, rx.sigid
				j["event"] = e.s;
				for (const auto &kv : e.json.items()) j[kv.first] = kv.second;
				if (e.s == "mode" || e.s == "rx" || e.s == "audio" || e.s == "rig" || e.s == "tx") cache[e.s] = e.json;
				broadcast(j);
				break;
			case Event::REPLY:
				for (Client &c : clients) if (c.id == e.a) send_json(c, e.json);
				break;
			case Event::SPECTRUM:
				send_spectrum(e);
				break;
			case Event::SCOPE:
				send_scope(e);
				break;
			case Event::QUIT:
				quit = true;
				break;
			}
		}
	}

	void send_spectrum(const Event &e)
	{
		for (Client &c : clients) {
			if (!c.open || c.closing || !c.spectrum) continue;
			if (c.rows++ % c.every != 0) continue;
			uint32_t seq = c.seq_spectrum++;
			if (c.out.size() > SOFT_LIMIT) continue;    // a slow client misses rows; seq shows the gap
			int lo = c.lo, hi = c.hi;
			if (hi > (int)e.bytes.size()) hi = (int)e.bytes.size();
			if (lo >= hi) continue;
			std::string f;
			binary_header(f, 1, 36, seq, e.time_ms);
			f += (char)1;                // format: one byte per bin
			f += (char)0;
			put16(f, (uint16_t)(hi - lo));
			putf32(f, (float)lo);        // startHz
			putf32(f, 1.0f);             // hzPerBin
			putf32(f, 0.0f);             // refDb
			putf32(f, 0.5f);             // dbPerStep
			f.append((const char *)e.bytes.data() + lo, (size_t)(hi - lo));
			ws::encode(c.out, ws::OP_BINARY, f.data(), f.size(), false);
		}
	}

	void send_scope(const Event &e)
	{
		std::string body;
		body += (char)e.a;
		body += (char)(e.flag ? 1 : 0);
		put16(body, (uint16_t)(e.a == 4 ? e.f.size() / 2 : e.f.size()));
		put32(body, 0);
		for (float v : e.f) putf32(body, v);
		const double t = now_ms();
		for (Client &c : clients) {
			if (!c.open || c.closing || !c.scope) continue;
			uint32_t seq = c.seq_scope++;
			if (c.out.size() > SOFT_LIMIT) continue;
			std::string f;
			binary_header(f, 2, 24, seq, t);
			f += body;
			ws::encode(c.out, ws::OP_BINARY, f.data(), f.size(), false);
		}
	}

	// ---- commands ----------------------------------------------------------
	static Json reply_ok(const std::string &cmd, const Json &id)
	{
		Json r = Json::object();
		r["reply"] = cmd;
		if (!id.is_null()) r["id"] = id;
		r["ok"] = true;
		return r;
	}
	static Json reply_fail(const std::string &cmd, const Json &id, const std::string &code, const std::string &message)
	{
		Json r = Json::object();
		r["reply"] = cmd;
		if (!id.is_null()) r["id"] = id;
		r["ok"] = false;
		r["error"] = code;
		r["message"] = message;
		return r;
	}

	void close_sources()
	{
		host.tx.source_changed();   // a transmission, or a start on its way, does not outlive its radio connection
		tci.close();
		host.close_wav();
		host.audio_begin();   // drop audio still waiting
	}

	bool open_source(const Json &j, std::string &code, std::string &message)
	{
		std::string source = j["source"].str();
		if (source == "tci") {
			std::string h = j["host"].str("127.0.0.1");
			double port = j["port"].num(50001), rx = j["receiver"].num(0);
			if (h.empty() || h.size() > 253 || !(port >= 1 && port <= 65535) || !(rx >= 0 && rx <= 15)) { code = "bad_request"; message = "tci needs host and port"; return false; }
			close_sources();
			tci.open(h, (int)port, (int)rx);
			int p = (int)port, r = (int)rx;
			host.post([h, p, r] {
				settings::engine.audioSource = "tci";
				settings::engine.tciHost = h;
				settings::engine.tciPort = p;
				settings::engine.tciReceiver = r;
			});
			return true;
		}
		if (source == "wav") {
			std::string path = j["path"].str();
			std::string pace = j["pace"].str("realtime");
			if (path.empty() || (pace != "realtime" && pace != "fast")) {
				code = "bad_request"; message = "wav needs path; pace is realtime or fast"; return false;
			}
			if (host.tx.state != TxControl::RX) { code = "busy"; message = "not while transmitting"; return false; }
			close_sources();
			if (!host.open_wav(path, pace == "fast", j["loop"].boolean(false), message)) {
				code = "failed";
				host.audio_status("wav", "error", message, 0);
				return false;
			}
			// Not remembered as the start-up source: a recording opened by a
			// command is a one-off. Set engine.audioSource and engine.wavPath
			// to have the engine play a file every time it starts.
			return true;
		}
		code = "bad_request";
		message = "source must be tci or wav";
		return false;
	}

	void open_saved_source()
	{
		const EngineSettings &es = host.startup();
		Json j = Json::object();
		j["source"] = es.audioSource;
		j["host"] = es.tciHost;
		j["port"] = es.tciPort;
		j["receiver"] = es.tciReceiver;
		j["path"] = es.wavPath;
		std::string code, message;
		if (es.audioSource == "tci" || es.audioSource == "wav") {
			if (!open_source(j, code, message))
				fprintf(stderr, "simpledigi-engine: saved audio source: %s\n", message.c_str());
		} else {
			host.audio_status("none", "closed", "", 0);
		}
	}

	void on_command(Client &c, const std::string &text)
	{
		Json j;
		std::string perr;
		if (!Json::parse(text, j, perr) || !j.is_obj()) {
			send_json(c, reply_fail("", Json(), "bad_json", perr.empty() ? "a command is a JSON object" : perr));
			return;
		}
		const Json id = j["id"];
		if (!j["cmd"].is_str()) { send_json(c, reply_fail("", id, "bad_request", "no cmd")); return; }
		const std::string cmd = j["cmd"].str();
		if (opt.verbose) fprintf(stderr, "command from %d: %s\n", c.id, text.c_str());
		const int cid = c.id;
		Host *h = &host;
		// One decoder for now. The field is in the protocol so that more
		// can be added without changing the shape of any command.
		if (j.has("decoder") && !(j["decoder"].is_num() && j["decoder"].num() == 0)) {
			send_json(c, reply_fail(cmd, id, "out_of_range", "this engine has one decoder: 0"));
			return;
		}

		const CommandInfo *known = find_command(cmd);
		if (known && known->control && !c.control) {
			send_json(c, reply_fail(cmd, id, "not_authorized", "this connection is a monitor: present the token (auth) to send this command"));
			return;
		}

		if (cmd == "ping") {
			send_json(c, reply_ok(cmd, id));
		} else if (cmd == "auth") {
			if (j["token"].is_str() && auth::same(j["token"].str(), opt.token)) {
				c.control = true;
				Json r = reply_ok(cmd, id);
				r["role"] = "control";
				send_json(c, r);
			} else {
				send_json(c, reply_fail(cmd, id, j["token"].is_str() ? "not_authorized" : "bad_request", "wrong token"));
				if (++c.auth_fails >= 3) {   // no guessing over one connection
					ws::encode(c.out, ws::OP_CLOSE, "\x03\xf0", 2, false);   // 1008 policy violation
					c.closing = true;
				}
			}
		} else if (cmd == "state.get") {
			Json r = reply_ok(cmd, id);
			r["state"] = snapshot();
			send_json(c, r);
		} else if (cmd == "engine.quit") {
			send_json(c, reply_ok(cmd, id));
			quit = true;
		} else if (cmd == "rx.history") {
			Json r = reply_ok(cmd, id);
			double want = j["maxChars"].num(-1);
			size_t max = want >= 0 && want < (double)history.size() ? (size_t)want : history.size();
			size_t at = history.size() > max ? history.size() - max : 0;
			while (at < history.size() && ((unsigned char)history[at] & 0xC0) == 0x80) at++;
			std::string part = history.substr(at);
			unsigned long long chars = 0;
			for (unsigned char b : part) if ((b & 0xC0) != 0x80) chars++;
			r["offset"] = (double)(text_count[0] - chars);   // stream offset of the first character returned
			r["text"] = part;
			send_json(c, r);
		} else if (cmd == "rx.clear") {
			history.clear();
			send_json(c, reply_ok(cmd, id));
		} else if (cmd == "stream.set") {
			if (j.has("events")) {   // per-client choice of events: reserved
				send_json(c, reply_fail(cmd, id, "not_implemented", "choosing events per client is not in this engine yet"));
				return;
			}
			const Json &sp = j["spectrum"], &sc = j["scope"];
			if (sp.is_obj()) {
				if (sp.has("enabled")) c.spectrum = sp["enabled"].boolean();
				double dlo = sp["loHz"].num(c.lo), dhi = sp["hiHz"].num(c.hi), dev = sp["every"].num(c.every);
				int lo = 0, hi = 0, every = 0;
				bool ok = dlo >= 0 && dhi <= 4000 && dlo < dhi && dev >= 1 && dev <= 1000;
				if (ok) { lo = (int)dlo; hi = (int)dhi; every = (int)dev; ok = lo < hi; }
				if (!ok) {
					send_json(c, reply_fail(cmd, id, "out_of_range", "need 0 <= loHz < hiHz <= 4000 and every from 1 to 1000"));
					return;
				}
				c.lo = lo; c.hi = hi; c.every = every;
			}
			if (sc.is_obj() && sc.has("enabled")) c.scope = sc["enabled"].boolean();
			if (j["images"].is_obj() && j["images"].has("enabled")) c.images = j["images"]["enabled"].boolean();
			update_wanted();
			Json r = reply_ok(cmd, id);
			Json a = Json::object();
			a["enabled"] = c.spectrum; a["loHz"] = c.lo; a["hiHz"] = c.hi; a["every"] = c.every;
			r["spectrum"] = a;
			Json b = Json::object();
			b["enabled"] = c.scope;
			r["scope"] = b;
			Json im = Json::object();
			im["enabled"] = c.images;
			r["images"] = im;
			send_json(c, r);
		} else if (cmd == "audio.open") {
			std::string code, message;
			if (open_source(j, code, message)) send_json(c, reply_ok(cmd, id));
			else send_json(c, reply_fail(cmd, id, code, message));
		} else if (cmd == "audio.close") {
			close_sources();
			host.audio_status("none", "closed", "", 0);
			host.post([] { settings::engine.audioSource = "none"; });
			send_json(c, reply_ok(cmd, id));
		} else if (cmd == "audio.set") {
			if (!j["gainDb"].is_num()) { send_json(c, reply_fail(cmd, id, "bad_request", "gainDb must be a number")); return; }
			double db = j["gainDb"].num();
			host.post([h, cid, cmd, id, db] {
				Err e;
				h->emit(Event::reply(cid, h->set_gain(db, e) ? reply_ok(cmd, id) : reply_fail(cmd, id, e.code, e.message)));
			});
		} else if (cmd == "mode.list") {
			host.post([h, cid, cmd, id] {
				Json r = reply_ok(cmd, id);
				r["modes"] = h->mode_list();
				h->emit(Event::reply(cid, r));
			});
		} else if (cmd == "mode.set") {
			if (!j["mode"].is_str()) { send_json(c, reply_fail(cmd, id, "bad_request", "mode must be a name")); return; }
			std::string mode = j["mode"].str();
			host.post([h, cid, cmd, id, mode] {
				Err e;
				h->emit(Event::reply(cid, h->set_mode(mode, e) ? reply_ok(cmd, id) : reply_fail(cmd, id, e.code, e.message)));
			});
		} else if (cmd == "rx.set") {
			host.post([h, cid, cmd, id, j] {
				Err e;
				h->emit(Event::reply(cid, h->set_rx(j, e) ? reply_ok(cmd, id) : reply_fail(cmd, id, e.code, e.message)));
			});
		} else if (cmd == "settings.list") {
			std::string prefix = j["prefix"].str("");
			host.post([h, cid, cmd, id, prefix] {
				Json r = reply_ok(cmd, id);
				r["settings"] = settings::list(prefix);
				h->emit(Event::reply(cid, r));
			});
		} else if (cmd == "settings.get") {
			std::string key = j["key"].str("");
			host.post([h, cid, cmd, id, key] {
				Json v;
				if (!settings::get(key, v)) { h->emit(Event::reply(cid, reply_fail(cmd, id, "unknown_setting", "no setting named " + key))); return; }
				Json r = reply_ok(cmd, id);
				r["key"] = key;
				r["value"] = v;
				h->emit(Event::reply(cid, r));
			});
		} else if (cmd == "settings.set") {
			std::string key = j["key"].str("");
			Json value = j["value"];
			host.post([h, cid, cmd, id, key, value] {
				Err e;
				h->emit(Event::reply(cid, h->set_setting(key, value, e) ? reply_ok(cmd, id) : reply_fail(cmd, id, e.code, e.message)));
			});
		} else if (cmd == "settings.save") {
			host.post([h, cid, cmd, id] {
				std::string err;
				h->emit(Event::reply(cid, h->save_settings(err) ? reply_ok(cmd, id) : reply_fail(cmd, id, "failed", err)));
			});
		} else if (cmd == "rig.set") {
			const Json &f = j["frequencyHz"], &md = j["modulation"];
			if (f.is_null() && md.is_null()) { send_json(c, reply_fail(cmd, id, "bad_request", "rig.set needs frequencyHz or modulation")); return; }
			if ((!f.is_null() && !f.is_num()) || (!md.is_null() && !md.is_str())) {
				send_json(c, reply_fail(cmd, id, "bad_request", "frequencyHz is a number, modulation a name")); return;
			}
			if (f.is_num() && !(f.num() >= 10000 && f.num() <= 25e9)) { send_json(c, reply_fail(cmd, id, "out_of_range", "frequencyHz must be from 10000 to 25000000000")); return; }
			std::string m = md.str("");
			bool name_ok = md.is_null() || (!m.empty() && m.size() <= 16);
			for (char ch : m) name_ok = name_ok && (isalnum((unsigned char)ch) || ch == '-' || ch == '_');
			if (!name_ok) { send_json(c, reply_fail(cmd, id, "bad_request", "modulation: letters, digits, - and _, 16 at most")); return; }
			if (host.tx.state != TxControl::RX) { send_json(c, reply_fail(cmd, id, "busy", "not while transmitting")); return; }
			if (!host.tx.radio_up) { send_json(c, reply_fail(cmd, id, "no_radio", "no radio connected: open a TCI source first")); return; }
			if (tci.set_rig(f.is_num() ? (unsigned long long)(f.num() + 0.5) : 0, m)) send_json(c, reply_ok(cmd, id));
			else send_json(c, reply_fail(cmd, id, "failed", "the request could not be sent to the radio"));
		} else if (cmd == "tx.unlock") {
			if (host.tx.unlock(c.id)) send_json(c, reply_ok(cmd, id));
			else send_json(c, reply_fail(cmd, id, "not_holder", "another client holds transmit; tx.lock first"));
		} else if (cmd == "tx.lock") {
			host.tx.lock("locked");       // any client, any time
			send_json(c, reply_ok(cmd, id));
		} else if (cmd == "tx.abort") {
			host.tx.abort_with("aborted");   // any client, any time: never refused
			send_json(c, reply_ok(cmd, id));
		} else if (cmd == "tx.send" || cmd == "tx.start" || cmd == "tx.stop" || cmd == "tx.tune" || cmd == "tx.set") {
			TxControl &t = host.tx;
			if (t.locked) { send_json(c, reply_fail(cmd, id, "tx_locked", "transmit is locked: tx.unlock first")); return; }
			if (t.holder != c.id) { send_json(c, reply_fail(cmd, id, "not_holder", "another client holds transmit")); return; }
			if (cmd == "tx.send") {
				if (!j["text"].is_str() || j["text"].str().empty() || j["text"].str().find('\0') != std::string::npos) {
					send_json(c, reply_fail(cmd, id, "bad_request", "text must be a string of at least one character, without NUL")); return;
				}
				size_t queued = 0;
				if (!t.add_text(j["text"].str(), queued)) {
					send_json(c, reply_fail(cmd, id, "out_of_range", "the transmit queue holds 16000 bytes at most; nothing was added")); return;
				}
				Json r = reply_ok(cmd, id);
				r["queued"] = (double)queued;
				send_json(c, r);
			} else if (cmd == "tx.stop") {
				if (j.has("afterQueue") && !j["afterQueue"].is_bool()) { send_json(c, reply_fail(cmd, id, "bad_request", "afterQueue must be true or false")); return; }
				t.request_stop(j["afterQueue"].boolean(false));   // also cancels a tx.start that has not begun yet
				send_json(c, reply_ok(cmd, id));
			} else if (cmd == "tx.set") {
				if (!j["levelDb"].is_num()) { send_json(c, reply_fail(cmd, id, "bad_request", "levelDb must be a number")); return; }
				double db = j["levelDb"].num();
				host.post([h, cid, cmd, id, db] {
					Err e;
					h->emit(Event::reply(cid, h->set_tx_level(db, e) ? reply_ok(cmd, id) : reply_fail(cmd, id, e.code, e.message)));
				});
			} else {
				bool tune = cmd == "tx.tune";
				if (tune && !j["on"].is_bool()) { send_json(c, reply_fail(cmd, id, "bad_request", "on must be true or false")); return; }
				if (!tune && j.has("stopWhenEmpty") && !j["stopWhenEmpty"].is_bool()) { send_json(c, reply_fail(cmd, id, "bad_request", "stopWhenEmpty must be true or false")); return; }
				if (tune && !j["on"].boolean()) {
					if (t.kind() == TxControl::TX) { send_json(c, reply_fail(cmd, id, "busy", "transmitting text, not tuning: tx.stop or tx.abort")); return; }
					t.request_stop(false);   // ends a tune, or cancels one that has not begun yet
					send_json(c, reply_ok(cmd, id));
					return;
				}
				// Accepted or refused here, at once: the state goes to "starting"
				// and the transmission gets its number before anything is handed
				// to the modem thread. Whatever happens between now and the
				// moment the modem thread begins (an abort, a lock, the source or
				// the radio going away) cancels that number, and a cancelled
				// number is never carried out.
				unsigned txid = 0;
				std::string why;
				if (!t.request_start(tune ? TxControl::TUNE : TxControl::TX, c.id, j["stopWhenEmpty"].boolean(true), txid, why)) {
					const char *text = why == "tx_locked" ? "transmit is locked: tx.unlock first" : why == "not_holder" ? "another client holds transmit" :
						why == "busy" ? "already transmitting" : "no radio connected: open a TCI source first";
					send_json(c, reply_fail(cmd, id, why, text));
					return;
				}
				host.post([h, cid, cmd, id, txid, tune] {
					Err e;
					bool ok = tune ? h->tx_tune(txid, e) : h->tx_start(txid, e);
					Json r = ok ? reply_ok(cmd, id) : reply_fail(cmd, id, e.code, e.message);
					r["txId"] = (double)txid;
					h->emit(Event::reply(cid, r));
				});
			}
		} else if (cmd == "decoder.create" || cmd == "decoder.destroy" || cmd == "decoder.list" ||
		           cmd == "audio.buffer" || cmd == "audio.export") {
			// Reserved in the protocol and not built yet: several decoders, the audio buffer.
			send_json(c, reply_fail(cmd, id, "not_implemented", "defined in the protocol, not in this engine yet"));
		} else {
			send_json(c, reply_fail(cmd, id, "unknown_command", "no command named " + cmd));
		}
	}
};

} // namespace

int run_server(Host &host, EventQueue &events, const ServerOptions &opt, std::atomic<bool> &stop)
{
	Server s(host, events, opt, stop);
	return s.run();
}
