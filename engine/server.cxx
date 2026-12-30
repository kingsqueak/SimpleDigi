// server.cxx -- see server.h. One thread, one select() loop: the listening
// socket, the clients, and a wake-up socket the event queue pokes.
#include "net.h"
#include "server.h"
#include "ws.h"
#include "host.h"
#include "tci.h"
#include "soundcard.h"
#include "rig_control.h"
#include "iq.h"
#include "settings.h"
#include "auth.h"
#include "nbems.h"
#include "browser_spots.h"
#include "pskreporter.h"

#include <cctype>
#include <cmath>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <future>
#include <list>
#include <map>
#include <memory>
#include <random>
#include <thread>

namespace {

struct Client {
	int id = 0;
	sock_t s = SOCK_NONE;
	std::string in;
	// Output, in three classes (docs/PROTOCOL.md, "A client that is slow"):
	// 0 control (events, replies), 1 picture rows, 2 spectrum and scope.
	// A lower class is always sent first, so a waterfall never stands
	// between a client and a change of the transmit state.
	std::string cur;        // the frame being written
	size_t cur_at = 0;
	std::deque<std::string> q[3];
	size_t waiting[3] = { 0, 0, 0 };
	bool open = false;      // WebSocket handshake done
	bool dead = false;
	bool closing = false;   // drop once the output is sent and the other end has closed, or after CLOSE_WAIT_MS
	bool shut = false;      // closing: all sent, our side of the stream ended (shutdown_send)
	std::chrono::steady_clock::time_point close_by;
	bool pending() const { return cur_at < cur.size() || !q[0].empty() || !q[1].empty() || !q[2].empty(); }
	bool control = false;   // presented the token: may send every command. Otherwise a monitor.
	int auth_fails = 0;
	ws::Parser parser{true, 1u << 20};   // a monitor's limit; the token raises it (MAX_MESSAGE)
	// Commands of this client handed to the modem thread and not yet run there (MAX_TASKS).
	std::shared_ptr<std::atomic<int> > tasks = std::make_shared<std::atomic<int> >(0);
	std::chrono::steady_clock::time_point accepted = std::chrono::steady_clock::now();
	bool spectrum = false, scope = false, images = false;
	int lo = 0, hi = 4000, every = 1;
	long rows = 0;
	// stream 1: the spectrum of an IQ source's window, -4500 to +4500 Hz around its centre
	bool wide = false;
	int wlo = -4500, whi = 4500, wevery = 1;
	long wrows = 0;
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
struct CommandInfo { const char *name; bool control; bool reserved; };
const CommandInfo COMMANDS[] = {
	{ "ping", false }, { "auth", false }, { "state.get", false }, { "mode.list", false },
	{ "rx.history", false }, { "stream.set", false }, { "settings.list", false }, { "settings.get", false },
	{ "tx.abort", false }, { "tx.lock", false },
	{ "engine.quit", true }, { "rx.clear", true }, { "mode.set", true }, { "rx.set", true },
	{ "rx.search", true },
	{ "decoder.create", true }, { "decoder.destroy", true }, { "decoder.list", false },
	{ "audio.open", true }, { "audio.close", true }, { "audio.set", true }, { "audio.devices", true },
	{ "settings.set", true }, { "settings.save", true }, { "settings.import", true }, { "rig.set", true },
	{ "rig.ports", false }, { "rig.hamlib", false }, { "rig.reconnect", true }, { "rig.qsy", true },
	{ "tx.unlock", true }, { "tx.send", true }, { "tx.start", true }, { "tx.stop", true },
	{ "tx.tune", true }, { "tx.set", true }, { "tx.picture", true },
	{ "spot.report", true },
	{ "audio.record", true }, { "tx.wav", true },
	// reserved: defined in the protocol, answered with not_implemented
	{ "audio.buffer", false, true }, { "audio.export", true, true },
	{ "tx.schedule", true, true }, { "tx.cancel", false, true },
};
const CommandInfo *find_command(const std::string &name)
{
	for (const CommandInfo &ci : COMMANDS) if (name == ci.name) return &ci;
	return 0;
}

// Every field of every command and its JSON type: the validation table of
// docs/PROTOCOL.md. A field that is not here is refused (bad_request), so a
// misspelt or not yet existing option never looks as if it had been obeyed.
// A field given as null counts as not given. "a/b" names the fields of the
// object b of command a.
enum FieldType { F_BOOL, F_NUM, F_INT, F_STR, F_OBJ, F_ANY };
struct FieldSpec { const char *cmd, *field; FieldType type; bool required; };
const FieldSpec FIELDS[] = {
	{ "auth", "token", F_STR, true },
	{ "rx.history", "maxChars", F_INT, false }, { "rx.history", "fromOffset", F_INT, false },
	{ "rx.history", "annotations", F_BOOL, false }, { "rx.history", "kind", F_STR, false }, { "rx.history", "max", F_INT, false },
	{ "stream.set", "spectrum", F_OBJ, false }, { "stream.set", "scope", F_OBJ, false }, { "stream.set", "images", F_OBJ, false },
	{ "stream.set", "events", F_ANY, false }, { "stream.set", "decoders", F_ANY, false },
	{ "stream.set/spectrum", "enabled", F_BOOL, false }, { "stream.set/spectrum", "loHz", F_NUM, false },
	{ "stream.set/spectrum", "hiHz", F_NUM, false }, { "stream.set/spectrum", "every", F_INT, false },
	{ "stream.set/scope", "enabled", F_BOOL, false }, { "stream.set/images", "enabled", F_BOOL, false },
	{ "stream.set", "wideband", F_OBJ, false },
	{ "stream.set/wideband", "enabled", F_BOOL, false }, { "stream.set/wideband", "loHz", F_NUM, false },
	{ "stream.set/wideband", "hiHz", F_NUM, false }, { "stream.set/wideband", "every", F_INT, false },
	{ "audio.open", "source", F_STR, true }, { "audio.open", "kind", F_STR, false }, { "audio.open", "host", F_STR, false },
	{ "audio.open", "port", F_INT, false }, { "audio.open", "receiver", F_INT, false }, { "audio.open", "path", F_STR, false },
	{ "audio.open", "pace", F_STR, false }, { "audio.open", "loop", F_BOOL, false },
	{ "audio.open", "input", F_STR, false }, { "audio.open", "output", F_STR, false },
	{ "audio.set", "gainDb", F_NUM, false }, { "audio.set", "iqSwap", F_BOOL, false },
	{ "mode.set", "mode", F_STR, true },
	{ "decoder.create", "mode", F_STR, true }, { "decoder.create", "carrierHz", F_NUM, false }, { "decoder.create", "rfHz", F_NUM, false },
	{ "decoder.create", "fromTimeMs", F_NUM, false }, { "decoder.create", "toTimeMs", F_NUM, false },
	{ "rx.set", "carrierHz", F_NUM, false }, { "rx.set", "afc", F_BOOL, false }, { "rx.set", "squelch", F_BOOL, false },
	{ "rx.set", "squelchLevel", F_NUM, false }, { "rx.set", "reverse", F_BOOL, false }, { "rx.set", "rfHz", F_NUM, false },
	{ "rx.set", "snap", F_BOOL, false }, { "rx.set", "txLock", F_BOOL, false },
	{ "rx.search", "direction", F_STR, true },
	{ "settings.list", "prefix", F_STR, false },
	{ "settings.get", "key", F_STR, true },
	{ "settings.set", "key", F_STR, true }, { "settings.set", "value", F_ANY, true },
	{ "settings.import", "path", F_STR, false }, { "settings.import", "apply", F_BOOL, false },
	{ "settings.import", "keys", F_ANY, false },
	{ "rig.set", "frequencyHz", F_NUM, false }, { "rig.set", "modulation", F_STR, false }, { "rig.set", "centerRfHz", F_NUM, false },
	{ "rig.hamlib", "refresh", F_BOOL, false },
	{ "rig.qsy", "undo", F_BOOL, false },
	{ "tx.send", "text", F_STR, true },
	{ "audio.record", "on", F_BOOL, true }, { "audio.record", "path", F_STR, false }, { "audio.record", "overwrite", F_BOOL, false },
	{ "tx.wav", "text", F_STR, true }, { "tx.wav", "path", F_STR, true }, { "tx.wav", "sampleRate", F_INT, false },
	{ "tx.wav", "overwrite", F_BOOL, false }, { "tx.wav", "modeId", F_BOOL, false }, { "tx.wav", "cwId", F_BOOL, false },
	{ "tx.start", "stopWhenEmpty", F_BOOL, false }, { "tx.start", "rfHz", F_NUM, false },
	{ "tx.start", "modeId", F_BOOL, false }, { "tx.start", "cwId", F_BOOL, false },
	{ "tx.stop", "afterQueue", F_BOOL, false },
	{ "tx.tune", "on", F_BOOL, true }, { "tx.tune", "rfHz", F_NUM, false },
	{ "tx.set", "levelDb", F_NUM, true },
	{ "tx.picture", "width", F_INT, true }, { "tx.picture", "height", F_INT, true },
	{ "tx.picture", "format", F_STR, false }, { "tx.picture", "data", F_STR, true },
	{ "tx.picture", "grey", F_BOOL, false }, { "tx.picture", "estimate", F_BOOL, false },
	{ "spot.report", "call", F_STR, true }, { "spot.report", "rfHz", F_NUM, true }, { "spot.report", "mode", F_STR, true },
	{ "spot.report", "locator", F_STR, false }, { "spot.report", "timeMs", F_NUM, false }, { "spot.report", "source", F_STR, false },
	{ "spot.report", "snrDb", F_NUM, false },
};
const double MAX_WHOLE = 9007199254740992.0;   // 2^53: whole numbers up to here are exact in JSON
bool whole(const Json &v) { return v.is_num() && v.num() == std::floor(v.num()) && std::fabs(v.num()) <= MAX_WHOLE; }

// The fields of j against the table for cmd. top: j is the command itself
// (cmd, id and decoder belong to every command). False + why.
bool check_fields(const std::string &cmd, const Json &j, bool top, std::string &why)
{
	static const char *const TYPE[] = { "true or false", "a number", "a whole number", "a string", "an object", "" };
	for (const auto &kv : j.items()) {
		if (top && (kv.first == "cmd" || kv.first == "id" || kv.first == "decoder")) continue;
		const FieldSpec *spec = 0;
		for (const FieldSpec &f : FIELDS) if (cmd == f.cmd && kv.first == f.field) { spec = &f; break; }
		if (!spec) { why = "no field named " + kv.first.substr(0, 40) + " in " + cmd; return false; }
		const Json &v = kv.second;
		if (v.is_null()) continue;
		bool ok = spec->type == F_BOOL ? v.is_bool() : spec->type == F_NUM ? v.is_num() : spec->type == F_INT ? whole(v) :
			spec->type == F_STR ? v.is_str() : spec->type == F_OBJ ? v.is_obj() : true;
		if (!ok) { why = kv.first + " must be " + TYPE[spec->type]; return false; }
	}
	for (const FieldSpec &f : FIELDS)
		if (f.required && cmd == f.cmd && j[f.field].is_null()) { why = std::string(cmd) + " needs " + f.field; return false; }
	return true;
}

// Places (docs/PROTOCOL.md, "Limits"). MAX_CLIENTS connections that have
// finished the handshake, of which a monitor may take all but RESERVED: a
// client with the token always finds a place. Besides them, MAX_PENDING
// sockets that have not finished the handshake yet, for HANDSHAKE_S at most;
// a new one pushes out the oldest, so idle sockets cannot keep anyone out.
// (Windows' select() takes 64 sockets: these, NBEMS's and the listeners fit.)
const size_t MAX_CLIENTS = 32, RESERVED = 2, MAX_PENDING = 6;
const int HANDSHAKE_S = 5;
// The longest message a client may send: a client with the token 16 MiB (a
// picture of 4,000,000 pixels in base64), a monitor 1 MiB. Past it: CLOSE 1009.
const size_t MAX_MESSAGE = 16u << 20;   // (a monitor's 1 MiB is where Client::parser is made)
// The keys of one JSON object, and the values in one command, at most.
const size_t MAX_KEYS = 256, MAX_VALUES = 100000;
// Commands of one client waiting for the modem thread; past this, busy.
const int MAX_TASKS = 256;
// What may wait for one client, per class, checked before every frame is
// added. Control or picture rows over the limit: the client is told it is
// too slow (close code 4001) and dropped; it reconnects and gets a new
// snapshot. Spectrum and scope over the limit: the oldest frames go.
size_t OUT_LIMIT[3] = { 4u << 20, 8u << 20, 1u << 20 };   // (a test makes them smaller: main.cxx)
bool TEST_MESSAGES = false;           // test only: {"cmd":"ping","id":"test-messages"} makes the host emit two rx.message and an rx.slot
int TEST_STALL_MS = 0;                // test only: the network thread sleeps this long on {"cmd":"ping","id":"stall"}
const int CLOSE_WAIT_MS = 2000;       // a closing client that does not take its last frames is dropped after this
const size_t EVENTS_A_TURN = 2000;    // events handled before the loop looks at sockets and watchdogs again

void put16(std::string &o, uint16_t v) { o += (char)(v & 0xFF); o += (char)(v >> 8); }
void put32(std::string &o, uint32_t v) { for (int i = 0; i < 4; i++) o += (char)((v >> (i * 8)) & 0xFF); }
void putf32(std::string &o, float v) { uint32_t u; memcpy(&u, &v, 4); put32(o, u); }
void putf64(std::string &o, double v) { uint64_t u; memcpy(&u, &v, 8); for (int i = 0; i < 8; i++) o += (char)((u >> (i * 8)) & 0xFF); }

// The header every binary frame starts with (docs/PROTOCOL.md, "Binary
// frames"): 24 bytes, then the type's own. stream: 0 = the audio the decoder
// hears; other numbers are for wideband sources.
enum { COMMON_HEADER = 24, SUBPROTOCOL_VERSION = 2 };
const char *const SUBPROTOCOL = "simpledigi-v2";
void binary_header(std::string &o, int type, int header_len, uint32_t seq, const Event &e, int stream = 0, int flags = 0)
{
	o += (char)type;
	o += (char)flags;             // spectrum rows: 1 = the transmitted signal
	put16(o, (uint16_t)header_len);
	put32(o, seq);
	putf64(o, e.time_ms);
	put16(o, (uint16_t)e.decoder);
	o += (char)stream;            // stream
	o += (char)0;
	put32(o, e.disc);
}

class Server {
public:
	Server(Host &h, EventQueue &q, const ServerOptions &o, std::atomic<bool> &st)
		: host(h), events(q), opt(o), stop(st), tci(h, q), sound(h, q),
		  nbems(h, Nbems::Engine{
			  [this](bool tune, bool when_empty, std::string &why) { return nbems_start(tune, when_empty, why); },
			  [this](const Json &j) { nbems_publish(j); } }, o.verbose),
		  pskr([this](const Json &j) { pskr_publish(j); }, o.verbose) {}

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
		decs[0];                        // decoder 0 always exists
		Json rig = Json::object();
		rig["connected"] = false;
		cache["rig"] = rig;

		// The line a program that starts the engine waits for.
		printf("simpledigi-engine %s listening on ws://%s:%d\n", SIMPLEDIGI_ENGINE_VERSION, opt.bind.c_str(), port);
		printf("simpledigi-engine token file: %s\n", opt.token_file.c_str());
		fflush(stdout);

		open_saved_source();
		nb_on = host.startup().nbems;
		nb_arq = host.startup().nbemsArqPort;
		nb_rpc = host.startup().nbemsXmlrpcPort;
		nbems.configure(nb_on, nb_arq, nb_rpc);
		{
			const EngineSettings &e = host.startup();
			ps_on = e.pskReporter; ps_server = e.pskReporterServer; ps_browser = e.pskReporterBrowser;
			ps_station.call = host.startup_call(); ps_station.locator = e.locator;
			ps_station.antenna = e.antenna; ps_station.rig = e.rig;
			pskr_configure();
		}

		while (!stop && !quit) {
			fd_set rd, wr;
			FD_ZERO(&rd); FD_ZERO(&wr);
			sock_t top = lsock > wake_rd ? lsock : wake_rd;
			FD_SET(lsock, &rd);
			FD_SET(wake_rd, &rd);
			for (Client &c : clients) {
				FD_SET(c.s, &rd);
				if (c.pending()) FD_SET(c.s, &wr);
				if (c.s > top) top = c.s;
			}
			nbems.add_fds(rd, wr, top);
			timeval tv = { 0, more_events() || resync_due ? 0 : 250000 };
			int n = select((int)top + 1, &rd, &wr, 0, &tv);
			if (n > 0) {
				if (FD_ISSET(wake_rd, &rd)) { char b[256]; while (recv(wake_rd, b, sizeof b, 0) > 0) {} }
				if (FD_ISSET(lsock, &rd)) accept_client();
				for (Client &c : clients) {
					if (FD_ISSET(c.s, &rd)) read_client(c);
				}
				nbems.io(rd, wr);
			}
			drain_events();
			host.tx.expire_start();
			watch_handshakes();
			watch_holder();
			nbems.tick();
			pskr.tick();
			for (Client &c : clients) flush(c);
			reap();
		}

		// stopping: unkey first (the TCI thread sends it before it closes the
		// connection), then say goodbye, close the sources, let the host save settings
		host.tx.lock("engine_exit");
		for (Client &c : clients) {
			// 1001 going away. What matters goes: the frame in hand, then control.
			// A client that is not reading does not hold up the exit.
			std::string last(c.cur, c.cur_at);
			for (const std::string &f : c.q[0]) last += f;
			if (c.open) ws::encode(last, ws::OP_CLOSE, "\x03\xe9", 2, false);
			if (!last.empty()) net::send_all(c.s, last.data(), last.size(), 500);
			net::close(c.s);
		}
		nbems.close();
		pskr.close();   // what is waiting goes now
		tci.close();
		sound.close();
		if (hamlib_worker.joinable()) hamlib_worker.join();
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
	SoundCard sound;
	std::thread hamlib_worker;
	std::atomic<bool> hamlib_running{false};
	// flmsg, flamp and flarq (engine.nbems): their listeners live in this loop.
	Nbems nbems;
	// PSK Reporter (engine.pskReporter): fed by the spotter's messages and spot.report.
	PskReporter pskr;
	bool ps_on = false;
	// engine.pskReporterBrowser: the calls in the signal browser's rows are reported too.
	bool ps_browser = false;
	BrowserSpots browser_spots;
	std::string ps_server;
	PskReporter::Station ps_station;
	bool nb_on = false;
	int nb_arq = Nbems::ARQ_PORT, nb_rpc = Nbems::XMLRPC_PORT;
	sock_t lsock = SOCK_NONE, wake_rd = SOCK_NONE, wake_wr = SOCK_NONE;
	std::list<Client> clients;
	// watch_holder(): a transmission is starting or running, and since when.
	bool holder_watch = false;
	std::chrono::steady_clock::time_point holder_watch_from;
	int next_id = 1;
	bool quit = false;
	std::map<std::string, Json> cache;   // latest audio, rig, tx, audio.timeline
	// One run of the engine is one session: its id is new at every start, so
	// a client that reconnects can tell an engine that was restarted (ids,
	// offsets and numbers start again) from the one it knew.
	std::string session = auth::make_id();
	unsigned long long seq = 0;          // number of the last event broadcast
	unsigned long long rev = 0;          // counts changes of the state in the snapshot
	// A decoder, as the events sent so far describe it. Decoder 0 is there
	// from the start; the others from their decoder.created to their
	// decoder.destroyed.
	struct Dec {
		Json mode = Json::object(), rx = Json::object();   // its latest mode and rx events
		DecoderTrack track;
		std::deque<Json> messages;           // the latest rx.message events, for rx.history
		std::string history;                 // recent received text (channel rx)
		unsigned long long hist_start = 0;   // stream offset of its first character
		double last_text_ms = 0;             // audio-clock time of the last received text sent (channel rx)
	};
	std::map<int, Dec> decs;
	Dec *dec_of(int n) { auto it = decs.find(n); return it == decs.end() ? 0 : &it->second; }
	EventQueue::Taken taken;             // events taken from the queue, handled EVENTS_A_TURN at a time
	size_t taken_at = 0, bulk_at = 0;
	bool resync_due = false;
	unsigned long resync_lost = 0, resync_replies = 0;
	bool resync_ready = false;           // resync_tracks was taken together with the events being sent now
	std::map<int, DecoderTrack> resync_tracks;

	// ---- connections -----------------------------------------------------
	void accept_client()
	{
		for (;;) {
			sock_t s = accept(lsock, 0, 0);
			if (s == SOCK_NONE) return;
			// select() has a limit; so do we. A socket that has not finished
			// its handshake makes room for a new one: the oldest goes.
			size_t pending = 0;
			for (const Client &c : clients) if (!c.open && !c.dead) pending++;
			if (pending >= MAX_PENDING)
				for (auto it = clients.begin(); it != clients.end(); ++it)
					if (!it->open && !it->dead) { net::close(it->s); clients.erase(it); break; }
			if (clients.size() >= MAX_CLIENTS + MAX_PENDING) { net::close(s); continue; }
			net::set_nonblocking(s, true);
			net::set_nodelay(s);
			// A fixed send buffer: what waits for a client waits here, where
			// the limits and the priorities are, not out of sight in the kernel.
			net::set_sndbuf(s, 262144);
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
			if (c.closing) { c.in.clear(); continue; }   // leaving: what it still sends is not read
			c.in.append(buf, (size_t)r);
			// Whole messages are taken out as they arrive: what is left is
			// one message on its way, never more than its limit and a header.
			take_input(c);
			if (c.dead) return;
			if (!c.closing && c.open && c.in.size() > c.parser.max_message() + ws::Parser::MAX_HEADER) too_big(c);
		}
	}

	// A message over the client's limit (MAX_MESSAGE): CLOSE 1009.
	void too_big(Client &c)
	{
		fprintf(stderr, "simpledigi-engine: client %d sent a message over %zu bytes: closed with 1009\n", c.id, c.parser.max_message());
		c.in.clear();
		close_with(c, "\x03\xf1", "message too big");
	}

	// The handshake, then the messages that have arrived whole.
	void take_input(Client &c)
	{
		if (!c.open) {
			size_t end = c.in.find("\r\n\r\n");
			if (end == std::string::npos) {
				if (c.in.size() > 16384) c.dead = true;
				return;
			}
			const std::string head = c.in.substr(0, end + 2);
			c.in.erase(0, end + 4);
			auto refuse = [&c, this](const char *status, const char *why) {
				raw(c, std::string("HTTP/1.1 ") + status + "\r\nContent-Type: text/plain\r\nConnection: close\r\n\r\n" + why + "\n");
				start_close(c);
			};
			std::string resp = ws::server_handshake(head, SUBPROTOCOL);
			if (resp.empty()) { refuse("400 Bad Request", "simpledigi-engine speaks WebSocket only. See docs/PROTOCOL.md."); return; }
			// The version of the protocol is agreed here, before anything is
			// said: the client lists what it can speak (Sec-WebSocket-Protocol)
			// and gets this engine's, or is refused. No client is left talking
			// to an engine whose commands mean something else.
			{
				bool speaks = false;
				for (const std::string &one : auth::split_origins(ws::header_value(head, "sec-websocket-protocol")))
					speaks = speaks || one == SUBPROTOCOL;
				if (!speaks) {
					refuse("400 Bad Request", "This engine speaks the WebSocket subprotocol simpledigi-v2 only (Sec-WebSocket-Protocol). See docs/PROTOCOL.md, \"Versions\".");
					return;
				}
			}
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
			// The last places are kept for a client with the token.
			size_t open = 0, monitors = 0;
			for (const Client &o : clients)
				if (o.open && !o.dead) { open++; if (!o.control) monitors++; }
			if (open >= MAX_CLIENTS || (!c.control && monitors >= MAX_CLIENTS - RESERVED)) {
				refuse("503 Service Unavailable", c.control ? "simpledigi-engine has 32 clients connected already." :
					"simpledigi-engine has as many clients without the token as it takes (the last places are kept for clients with the token).");
				return;
			}
			if (c.control) c.parser.set_limit(MAX_MESSAGE);
			raw(c, resp);
			c.open = true;
			greet(c);
		}
		int op;
		std::string payload;
		int r;
		while (!c.closing && !c.dead && (r = c.parser.next(c.in, op, payload)) != 0) {
			if (r == -2) { too_big(c); return; }
			if (r < 0) { c.dead = true; return; }
			if (op == ws::OP_TEXT) on_command(c, payload);
			else if (op == ws::OP_PING) { std::string f; ws::encode(f, ws::OP_PONG, payload.data(), payload.size(), false); enqueue(c, 0, std::move(f)); }
			else if (op == ws::OP_CLOSE) close_with(c, payload.size() < 2 ? std::string() : payload.substr(0, 2));
			else if (op == ws::OP_BINARY) close_with(c, "\x03\xeb");   // clients never send binary: 1003 unsupported data
		}
	}

	// ---- output ------------------------------------------------------------
	// Bytes that are not a frame of one of the classes (the handshake's
	// answer, a CLOSE): straight to the control queue, no limit applied.
	void raw(Client &c, std::string bytes)
	{
		c.waiting[0] += bytes.size();
		c.q[0].push_back(std::move(bytes));
	}
	void start_close(Client &c)
	{
		if (c.closing) return;
		c.closing = true;
		c.close_by = std::chrono::steady_clock::now() + std::chrono::milliseconds(CLOSE_WAIT_MS);
	}
	// Sends CLOSE with this status (two bytes, or none) and a reason, then drops the client.
	void close_with(Client &c, const std::string &status, const char *reason = "")
	{
		if (c.closing) return;
		std::string body = status, f;
		if (!status.empty()) body += reason;
		ws::encode(f, ws::OP_CLOSE, body.data(), body.size(), false);
		raw(c, std::move(f));
		start_close(c);
	}
	// A client that does not read as fast as the engine has to say things
	// is not kept at the cost of the others, and not left with a hole it
	// cannot see either: everything waiting for it is dropped, it gets
	// CLOSE 4001, and when it connects again it starts from a new snapshot.
	void too_slow(Client &c, int cls)
	{
		fprintf(stderr, "simpledigi-engine: client %d does not read fast enough (%s waiting): closed with 4001\n",
			c.id, cls == 0 ? "events" : "picture rows");
		for (int k = 0; k < 3; k++) { c.q[k].clear(); c.waiting[k] = 0; }
		close_with(c, "\x0f\xa1", "too slow");
	}
	void enqueue(Client &c, int cls, std::string &&frame)
	{
		if (c.dead || c.closing) return;
		if (cls == 2) {
			if (frame.size() > OUT_LIMIT[2]) return;
			while (c.waiting[2] + frame.size() > OUT_LIMIT[2] && !c.q[2].empty()) {   // the oldest go; the frame numbers show it
				c.waiting[2] -= c.q[2].front().size();
				c.q[2].pop_front();
			}
		} else if (c.waiting[cls] + frame.size() > OUT_LIMIT[cls]) {
			// Over the limit: first give the socket what it takes, now. Many
			// events are queued in one turn of the loop (EVENTS_A_TURN) before
			// anything is written, and a client that reads well must not be
			// closed for that. Only what the kernel will not take counts.
			flush(c);
			if (c.dead) return;
			if (c.waiting[cls] + frame.size() > OUT_LIMIT[cls]) { too_slow(c, cls); return; }
		}
		c.waiting[cls] += frame.size();
		c.q[cls].push_back(std::move(frame));
	}

	void flush(Client &c)
	{
		while (!c.dead) {
			if (c.cur_at >= c.cur.size()) {
				c.cur.clear();
				c.cur_at = 0;
				for (int k = 0; k < 3; k++) {
					if (c.q[k].empty()) continue;
					c.cur = std::move(c.q[k].front());
					c.q[k].pop_front();
					c.waiting[k] -= c.cur.size();
					break;
				}
				if (c.cur.empty()) break;
			}
			size_t left = c.cur.size() - c.cur_at;
			int r = net::send_some(c.s, c.cur.data() + c.cur_at, (int)(left > 262144 ? 262144 : left));
			if (r == -2) break;
			if (r < 0) { c.dead = true; break; }
			c.cur_at += (size_t)r;
		}
		// Closing: once everything is sent, the stream is ended from this side
		// and what the client still sends is read and dropped until it closes
		// too. Closing at once would make its system reset the connection
		// while it is still sending (a message too big), and the CLOSE frame
		// sent to say why could be lost with it.
		if (c.closing && !c.dead) {
			if (std::chrono::steady_clock::now() > c.close_by) c.dead = true;
			else if (!c.pending() && !c.shut) { net::shutdown_send(c.s); c.shut = true; }
		}
	}

	// A socket that has not finished the handshake in HANDSHAKE_S is closed.
	void watch_handshakes()
	{
		const auto now = std::chrono::steady_clock::now();
		for (Client &c : clients)
			if (!c.open && !c.closing && !c.dead && now - c.accepted > std::chrono::seconds(HANDSHAKE_S)) c.dead = true;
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
		if (host.tx.state == TxControl::RX) { holder_watch = false; return; }
		const auto now = std::chrono::steady_clock::now();
		// The silence counts from the start of the transmission at the
		// earliest: one that flmsg or flarq started while the holder had had
		// nothing to say for a while is not taken for the holder being gone.
		// It is pinged at once.
		if (!holder_watch) { holder_watch = true; holder_watch_from = now; }
		for (Client &c : clients) {
			if (c.id != holder || !c.open || c.dead) continue;
			const auto heard = c.heard > holder_watch_from ? c.heard : holder_watch_from;
			if (now - heard > std::chrono::seconds(HOLDER_SILENCE_S)) {
				fprintf(stderr, "simpledigi-engine: PTT watchdog: nothing from the client that holds transmit for %d s: dropped\n", HOLDER_SILENCE_S);
				c.dead = true;   // reap() unkeys, empties the queue and locks
			} else if (now - c.pinged > std::chrono::seconds(HOLDER_PING_S) || c.pinged < holder_watch_from) {
				c.pinged = now;
				std::string f;
				ws::encode(f, ws::OP_PING, "tx", 2, false);
				enqueue(c, 0, std::move(f));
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
		bool sp = false, sc = false, wb = false;
		for (Client &c : clients) { sp = sp || c.spectrum; sc = sc || c.scope; wb = wb || c.wide; }
		host.spectrum_wanted = sp;
		host.wideband_wanted = wb;
		host.scope_wanted = sc;
	}

	// ---- sending ---------------------------------------------------------
	void send_json(Client &c, const Json &j)
	{
		if (!c.open || c.closing) return;
		std::string s = j.dump(), f;
		ws::encode(f, ws::OP_TEXT, s.data(), s.size(), false);
		enqueue(c, 0, std::move(f));
	}
	// To every client, numbered: seq goes up by one with each event sent this way.
	void broadcast(Json &j)
	{
		j["seq"] = (double)++seq;
		std::string s = j.dump(), frame;
		ws::encode(frame, ws::OP_TEXT, s.data(), s.size(), false);
		for (Client &c : clients) if (c.open && !c.closing) enqueue(c, 0, std::string(frame));
		if (opt.verbose) fprintf(stderr, "event %s\n", s.c_str());
	}

	// The state as of event seq: what a client needs to draw everything
	// without having seen an event before.
	Json snapshot()
	{
		auto cached = [this](const char *k) {
			auto it = cache.find(k);
			return it != cache.end() ? it->second : Json::object();
		};
		Json j = Json::object();
		j["sessionId"] = session;
		j["seq"] = (double)seq;
		j["rev"] = (double)rev;
		j["audio"] = cached("audio");
		j["timeline"] = cache.count("audio.timeline") ? cache["audio.timeline"] : Json();
		j["rig"] = cached("rig");
		j["tx"] = cached("tx");
		j["nbems"] = cached("nbems");
		j["pskReporter"] = cached("pskreporter");
		j["record"] = cached("audio.record");
		j["monitor"] = cached("audio.monitor");
		Json all = Json::array();
		for (const auto &one : decs) {
			Json dec = Json::object();
			dec["decoder"] = one.first;
			dec["mode"] = one.second.mode;
			dec["rx"] = one.second.rx;
			const Json t = one.second.track.json();
			for (const auto &kv : t.items()) dec[kv.first] = kv.second;
			all.push(dec);
		}
		j["decoders"] = all;
		return j;
	}

	void greet(Client &c)
	{
		Json h = Json::object();
		h["event"] = "hello";
		h["protocol"] = "simpledigi";
		h["version"] = SIMPLEDIGI_PROTOCOL_VERSION;
		h["engine"] = SIMPLEDIGI_ENGINE_VERSION;
		h["sessionId"] = session;
		h["seq"] = (double)seq;
		h["clientId"] = c.id;
		h["role"] = c.control ? "control" : "monitor";
		Json caps = Json::array();
		// audio.iq: TCI IQ sources, stream 1, rfHz on rx.set and tx.*, rig.set centerRfHz, audio.set iqSwap
		for (const char *k : { "rx", "tx", "rig", "rig.control", "spectrum", "scope", "images", "messages", "rsid", "sigid", "audio.tci", "audio.wav", "audio.iq", "audio.soundcard", "settings", "decoders", "tx.picture", "nbems", "spots", "pskreporter", "audio.record", "audio.monitor", "tx.wav" }) caps.push(k);
		h["capabilities"] = caps;
		send_json(c, h);
		send_state(c);
	}
	void send_state(Client &c)
	{
		Json st = Json::object();
		st["event"] = "state";
		const Json snap = snapshot();
		for (const auto &kv : snap.items()) st[kv.first] = kv.second;
		send_json(c, st);
	}

	// ---- events from the host ----------------------------------------------
	bool more_events() const { return taken_at < taken.events.size() || bulk_at < taken.bulk.size(); }

	// At most EVENTS_A_TURN events, then back to the loop: a long queue does
	// not keep the engine from its sockets and its watchdogs.
	void drain_events()
	{
		if (!more_events()) {
			// After an overflow the next take brings the host's record of the
			// decoder with it, from the same moment: the snapshot sent after
			// these events is then exactly the state after the last of them.
			if (resync_due) { resync_tracks = host.take_with_tracks(taken); resync_ready = true; }
			else events.take(taken);
			taken_at = bulk_at = 0;
			if (taken.lost) { resync_due = true; resync_ready = false; resync_lost += taken.lost; resync_replies += taken.lost_replies; }
			// spectrum and scope left out upstream count as frames each client missed
			for (unsigned long k = 0; k < taken.dropped_spectrum; k++)
				for (Client &c : clients) if (c.open && c.spectrum && c.rows++ % c.every == 0) c.seq_spectrum++;
			for (Client &c : clients) if (c.open && c.scope) c.seq_scope += (uint32_t)taken.dropped_scope;
			for (unsigned long k = 0; k < taken.dropped_wideband; k++)
				for (Client &c : clients) if (c.open && c.wide && c.wrows++ % c.wevery == 0) c.seq_spectrum++;
		}
		size_t done = 0;
		for (; taken_at < taken.events.size() && done < EVENTS_A_TURN; taken_at++, done++) handle(taken.events[taken_at]);
		for (; bulk_at < taken.bulk.size() && done < EVENTS_A_TURN; bulk_at++, done++) {
			const Event &e = taken.bulk[bulk_at];
			// A decoder's scope frame can be older than its decoder.destroyed,
			// which went ahead of it in the other queue: nothing of a decoder
			// is sent after that event, so the frame is dropped here.
			if (e.type == Event::SPECTRUM) send_spectrum(e);
			else if (dec_of(e.decoder)) send_scope(e);
		}
		if (!more_events() && resync_due && resync_ready) {
			// The queue from the modem thread overflowed and decoded data was
			// left out (events.h). Nobody is left to guess: every client is
			// told, and gets the state as it is after the last event sent.
			// decoder.created and decoder.destroyed are never left out (events.h),
			// so the decoders here are the host's.
			for (auto &one : decs) {
				auto it = resync_tracks.find(one.first);
				if (it != resync_tracks.end()) one.second.track = it->second;
			}
			Json j = Json::object();
			j["event"] = "resync";
			j["reason"] = "overflow";
			j["lost"] = (double)resync_lost;
			if (resync_replies) j["repliesLost"] = (double)resync_replies;
			broadcast(j);
			for (Client &c : clients) if (c.open && !c.closing) send_state(c);
			fprintf(stderr, "simpledigi-engine: the event queue overflowed, %lu events left out: clients told to resynchronise\n", resync_lost);
			resync_due = resync_ready = false;
			resync_lost = resync_replies = 0;
		}
	}

	void handle(Event &e)
	{
		static const char *const CHANNEL[] = { "rx", "echo", "secondary" };
		static const char *const STYLE[] = { "recv", "xmit", "ctrl", "skip", "altr" };
		static const char *const SLOT[] = { "main", "s1", "s2", "mode" };
		// A decoder is here from its decoder.created (which comes before
		// anything else of it) to its decoder.destroyed (which comes last).
		if (e.type == Event::STATE && e.s == "decoder.created") decs[e.decoder];
		Dec *dp = dec_of(e.decoder);
		if (!dp) {
			if (e.type != Event::REPLY && e.type != Event::QUIT) return;   // from a decoder that is gone: nobody may hear of it
			dp = &decs[0];
		}
		Dec &dc = *dp;
		const unsigned long long rx_next = dc.track.text_next[0];   // where the stream was before this event
		dc.track.apply(e);
		{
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
				j["offset"] = (double)e.n;   // position of the first character in this stream, counted by the host
				j["audioHz"] = e.x;
				if (e.rf > 0) j["rfHz"] = e.rf;
				j["text"] = e.s;
				j["style"] = STYLE[e.b < 0 || e.b > 4 ? 0 : e.b];
				// What decoder 0 receives goes to the NBEMS programs, byte for byte (not the engine's own notes).
				if (e.a == 0 && e.decoder == 0 && e.b != 2 && !e.bytes.empty()) nbems.rx_bytes(std::string(e.bytes.begin(), e.bytes.end()));
				if (e.a == 0) {
					std::string &history = dc.history;
					dc.last_text_ms = e.time_ms;
					// text was left out before this (the queue overflowed): what is kept starts again here
					if (e.n != rx_next) { history.clear(); dc.hist_start = e.n; }
					history += e.s;
					if (history.size() > 64000) {
						size_t cut = history.size() - 64000;
						while (cut < history.size() && ((unsigned char)history[cut] & 0xC0) == 0x80) cut++;   // not inside a character
						for (size_t i = 0; i < cut; i++) if (((unsigned char)history[i] & 0xC0) != 0x80) dc.hist_start++;
						history.erase(0, cut);
					}
				}
				
				broadcast(j);
				break;
			}
			case Event::MESSAGE:
				from_decoder("rx.message");
				j["messageId"] = (double)e.n;
				for (const auto &kv : e.json.items()) j[kv.first] = kv.second;
				broadcast(j);
				dc.messages.push_back(j);
				if (dc.messages.size() > 500) dc.messages.pop_front();
				pskr_spot(e.json);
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
				if (e.decoder == 0) nbems.squelch(e.flag);
				break;
			case Event::FREQUENCY:
				from_decoder("rx.frequency");
				j["audioHz"] = e.x;
				j["bandwidthHz"] = e.y;
				if (e.rf > 0) j["rfHz"] = e.rf;
				broadcast(j);
				break;
			case Event::CHANNEL_TEXT:
				from_decoder("rx.channelText");
				j["channel"] = e.a;
				j["audioHz"] = e.x;
				if (e.rf > 0) j["rfHz"] = e.rf;
				j["text"] = e.s;
				broadcast(j);
				if (ps_browser && ps_on) pskr_browser(e, dc);
				break;
			case Event::CHANNEL_CLEAR:
				from_decoder("rx.channelClear");
				j["channel"] = e.a;
				broadcast(j);
				browser_spots.clear(e.decoder, e.a);
				break;
			case Event::IMAGE_START:
				from_decoder("image.start");
				j["imageId"] = e.a;
				j["width"] = e.b;
				j["height"] = e.x;   // 0: not known yet, rows keep coming until image.end
				j["format"] = e.flag ? "gray8" : "rgb8";
				j["kind"] = DecoderTrack::kind_name((int)e.y);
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
					std::string f;
					binary_header(f, 3, COMMON_HEADER + 12, seq, e);
					put32(f, (uint32_t)e.a);                       // imageId
					put16(f, (uint16_t)e.b);                       // row
					put16(f, (uint16_t)(e.bytes.size() / (e.flag ? 1 : 3)));   // width
					f += (char)(e.flag ? 2 : 1);                   // format: 1 rgb8, 2 gray8
					f += (char)0; f += (char)0; f += (char)0;
					f.append((const char *)e.bytes.data(), e.bytes.size());
					std::string w;
					ws::encode(w, ws::OP_BINARY, f.data(), f.size(), false);
					enqueue(c, 1, std::move(w));   // never left out: a picture with holes is not the picture
				}
				break;
			case Event::STATE: {
				if (e.s.compare(0, 3, "rx.") == 0) from_decoder(e.s.c_str());   // from the decoder: rx.cwSpeed, rx.rsid, rx.sigid, rx.slot
				j["event"] = e.s;
				// the decoder's mode, its receive settings, its coming and going
				const bool of_decoder = e.s == "mode" || e.s == "rx" || e.s == "decoder.created" || e.s == "decoder.destroyed";
				if (of_decoder) j["decoder"] = e.decoder;
				for (const auto &kv : e.json.items()) j[kv.first] = kv.second;
				if (e.s == "mode") { dc.mode = e.json; browser_spots.clear(e.decoder); if (e.decoder == 0) nbems.mode(e.json["mode"].str()); }
				else if (e.s == "decoder.destroyed") browser_spots.clear(e.decoder);
				else if (e.s == "rx") dc.rx = e.json;
				else if (e.s == "audio" || e.s == "rig" || e.s == "tx" || e.s == "audio.timeline" || e.s == "audio.record" || e.s == "audio.monitor") cache[e.s] = e.json;
				if (of_decoder || e.s == "audio" || e.s == "rig" || e.s == "tx") j["rev"] = (double)++rev;   // the snapshot is another one from here on
				broadcast(j);
				if (e.s == "settings") { nbems_setting(e.json["key"].str(), e.json["value"]); pskr_setting(e.json["key"].str(), e.json["value"]); }
				if (e.s == "decoder.destroyed" && e.decoder != 0) decs.erase(e.decoder);   // dc is gone with it
				break;
			}
			case Event::REPLY:
				if (Nbems::ours(e.a)) { nbems.reply(e.a, e.json); break; }
				for (Client &c : clients) if (c.id == e.a) send_json(c, e.json);
				break;
			case Event::SPECTRUM:   // these two come through the bulk queue
			case Event::SCOPE:
				break;
			case Event::QUIT:
				quit = true;
				break;
			}
		}
	}

	// ---- NBEMS (engine/nbems.h) -----------------------------------------
	// A transmission for flmsg, flamp or flarq: asked for as the client that
	// holds transmit would ask, so every check of tx.start applies (locked, no
	// radio, busy), and the radio is keyed only as for any transmission.
	bool nbems_start(bool tune, bool when_empty, std::string &why)
	{
		TxControl &t = host.tx;
		unsigned txid = 0;
		if (!t.request_start(tune ? TxControl::TUNE : TxControl::TX, t.holder, when_empty, txid, why)) return false;
		Host *h = &host;
		host.post([h, txid, tune] {
			h->tx_request(txid, tune, 0, [txid](bool ok, const Err &e) {
				if (!ok) fprintf(stderr, "simpledigi-engine: NBEMS: transmission %u did not start: %s\n", txid, e.message.c_str());
			});
		});
		return true;
	}
	void nbems_publish(const Json &state)
	{
		cache["nbems"] = state;
		Json j = Json::object();
		j["event"] = "nbems";
		for (const auto &kv : state.items()) j[kv.first] = kv.second;
		broadcast(j);
	}
	void nbems_setting(const std::string &key, const Json &v)
	{
		if (key.compare(0, 6, "modem.") == 0) { nbems.modem_settings_changed(); return; }
		if (key == "engine.nbems") nb_on = v.boolean(nb_on);
		else if (key == "engine.nbemsArqPort") nb_arq = (int)v.num(nb_arq);
		else if (key == "engine.nbemsXmlrpcPort") nb_rpc = (int)v.num(nb_rpc);
		else return;
		nbems.configure(nb_on, nb_arq, nb_rpc);
	}

	// ---- PSK Reporter (engine/pskreporter.h) ------------------------------
	void pskr_configure()
	{
		PskReporter::Station st = ps_station;
		st.software = std::string("SimpleDigi ") + SIMPLEDIGI_ENGINE_VERSION;
		st.id = pskr_identifier();
		pskr.configure(ps_on, st, ps_server);
	}
	// persistentIdentifier: 8 random characters made once, kept beside the settings file
	std::string pskr_identifier()
	{
		if (!ps_on) return "";
		static std::string id;
		if (!id.empty()) return id;
		std::string p = host.settings_path();
		size_t slash = p.find_last_of("/\\");
		p = (slash == std::string::npos ? std::string() : p.substr(0, slash + 1)) + "pskreporter-id";
		if (FILE *f = fopen(p.c_str(), "rb")) {
			char b[16] = { 0 };
			size_t n = fread(b, 1, 8, f);
			fclose(f);
			if (n == 8) { id.assign(b, 8); return id; }
		}
		std::random_device rd;
		static const char A[] = "ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz23456789";
		for (int i = 0; i < 8; i++) id += A[rd() % (sizeof A - 1)];
		if (FILE *f = fopen(p.c_str(), "wb")) { fwrite(id.data(), 1, id.size(), f); fclose(f); }
		return id;
	}
	void pskr_publish(const Json &state)
	{
		Json j = Json::object();
		for (const auto &kv : state.items()) j[kv.first] = kv.second;
		j["browser"] = ps_browser;
		cache["pskreporter"] = j;
		j["event"] = "pskreporter";
		broadcast(j);
	}
	void pskr_setting(const std::string &key, const Json &v)
	{
		if (key == "engine.pskReporterBrowser") {
			ps_browser = v.boolean(ps_browser);
			browser_spots.reset();
			pskr_publish(pskr.state());
			return;
		}
		if (key == "engine.pskReporter") { ps_on = v.boolean(ps_on); browser_spots.reset(); }
		else if (key == "engine.pskReporterServer") ps_server = v.str(ps_server);
		else if (key == "engine.locator") ps_station.locator = v.str("");
		else if (key == "engine.antenna") ps_station.antenna = v.str("");
		else if (key == "engine.rig") ps_station.rig = v.str("");
		else if (key == "modem.myCall") ps_station.call = v.str("");
		else return;
		pskr_configure();
	}
	// A confirmed spot from any decoder whose RF frequency is known.
	void pskr_spot(const Json &m)
	{
		if (m["protocol"].str("") != "spot" || m["kind"].str("") != "callsign") return;
		const Json &f = m["fields"];
		if (f["confirmed"].str("") != "1" || !m["rfHz"].is_num()) return;
		PskReporter::Report r;
		r.call = f["call"].str("");
		r.rf_hz = (unsigned long long)(m["rfHz"].num() + 0.5);
		r.mode = Host::adif_name(m["mode"].str(""));
		if (f["snr"].is_str()) r.snr = atoi(f["snr"].str().c_str());
		if (f["imd"].is_str()) r.imd = atoi(f["imd"].str().c_str());
		r.source = PskReporter::AUTOMATIC;
		std::string why;
		pskr.add(r, why);
	}
	// A row of the signal browser (rx.channelText): a call it confirms is
	// reported on the row's own frequency, in its decoder's mode, with no
	// signal-to-noise ratio (the scanners measure none).
	void pskr_browser(const Event &e, const Dec &dc)
	{
		std::vector<std::string> calls;
		browser_spots.feed(e.decoder, e.a, e.s, calls);
		if (calls.empty() || e.rf <= 0) return;
		const std::string mode = Host::adif_name(dc.mode["mode"].str(""));
		for (const std::string &call : calls) {
			PskReporter::Report r;
			r.call = call;
			r.rf_hz = (unsigned long long)(e.rf + 0.5);
			r.mode = mode;
			r.source = PskReporter::AUTOMATIC;
			std::string why;
			pskr.add(r, why);
		}
	}

	void send_spectrum(const Event &e)
	{
		if (e.b == 1) { send_wideband(e); return; }
		for (Client &c : clients) {
			if (!c.open || c.closing || !c.spectrum) continue;
			if (c.rows++ % c.every != 0) continue;
			uint32_t seq = c.seq_spectrum++;
			int lo = c.lo, hi = c.hi;
			if (hi > (int)e.bytes.size()) hi = (int)e.bytes.size();
			if (lo >= hi) continue;
			std::string f;
			const bool dial = e.rf > 0 && e.a != 0;   // stamped by the host with the row, not looked up now
			binary_header(f, 1, COMMON_HEADER + 28, seq, e, 0, e.flag ? 1 : 0);
			f += (char)1;                // format: one byte per bin
			f += (char)(!dial ? 0 : e.a < 0 ? -1 : 1);   // rfDirection: rf = refRfHz + direction * bin frequency
			put16(f, (uint16_t)(hi - lo));
			putf32(f, (float)lo);        // startHz (signed: below zero around the centre of an IQ source)
			putf32(f, 1.0f);             // hzPerBin
			putf32(f, 0.0f);             // refDb
			putf32(f, 0.5f);             // dbPerStep
			putf64(f, dial ? e.rf : 0.0);   // refRfHz: the RF frequency of 0 Hz in this spectrum; 0: not known
			f.append((const char *)e.bytes.data() + lo, (size_t)(hi - lo));
			std::string w;
			ws::encode(w, ws::OP_BINARY, f.data(), f.size(), false);
			enqueue(c, 2, std::move(w));   // a slow client misses rows; seq shows the gap
		}
	}

	// Stream 1: the IQ window. Bin k of the row is -4500 + k Hz from the
	// window's centre (refRfHz); a client takes the slice loHz to hiHz.
	void send_wideband(const Event &e)
	{
		const int half = (int)e.bytes.size() / 2;
		for (Client &c : clients) {
			if (!c.open || c.closing || !c.wide) continue;
			if (c.wrows++ % c.wevery != 0) continue;
			int lo = c.wlo + half, hi = c.whi + half;
			if (lo < 0) lo = 0;
			if (hi > (int)e.bytes.size()) hi = (int)e.bytes.size();
			if (lo >= hi) continue;
			uint32_t seq = c.seq_spectrum++;
			std::string f;
			const bool known = e.rf > 0;
			binary_header(f, 1, COMMON_HEADER + 28, seq, e, 1, e.flag ? 1 : 0);
			f += (char)1;                // format: one byte per bin
			f += (char)(known ? 1 : 0);  // rfDirection: rf = centre + bin frequency
			put16(f, (uint16_t)(hi - lo));
			putf32(f, (float)(lo - half));   // startHz: signed, from the centre
			putf32(f, 1.0f);
			putf32(f, (float)iq::IqSpectrum::REF_DB);   // refDb: an IQ stream's 1 Hz bins sit far lower than audio's
			putf32(f, 0.5f);
			putf64(f, known ? e.rf : 0.0);   // refRfHz: the window's centre
			f.append((const char *)e.bytes.data() + lo, (size_t)(hi - lo));
			std::string w;
			ws::encode(w, ws::OP_BINARY, f.data(), f.size(), false);
			enqueue(c, 2, std::move(w));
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
		for (Client &c : clients) {
			if (!c.open || c.closing || !c.scope) continue;
			uint32_t seq = c.seq_scope++;
			std::string f, w;
			binary_header(f, 2, COMMON_HEADER + 8, seq, e);   // the time of the audio it shows, as every other frame
			f += body;
			ws::encode(w, ws::OP_BINARY, f.data(), f.size(), false);
			enqueue(c, 2, std::move(w));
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

	// A task for the modem thread. While a client's command is being
	// handled (posting set), it counts against that client until it has run.
	std::shared_ptr<std::atomic<int> > posting;
	void post(std::function<void()> fn)
	{
		if (!posting) { host.post(std::move(fn)); return; }
		std::shared_ptr<std::atomic<int> > k = posting;
		++*k;
		host.post([k, fn] { fn(); --*k; });
	}

	void close_sources()
	{
		host.tx.source_changed();   // a transmission, or a start on its way, does not outlive its radio connection
		tci.close();
		sound.close();
		host.close_wav();
		host.audio_begin();   // drop audio still waiting
	}

	static SoundCard::Config build_soundcard_config(const EngineSettings &e, const std::string &settings_path)
	{
		SoundCard::Config sc;
		sc.input = e.soundInput; sc.output = e.soundOutput;
		sc.ptt = e.pttMethod; sc.ptt_port = e.pttPort; sc.ptt_delay_ms = e.pttDelayMs;
		sc.rig_control = e.rigControl;
		sc.rig_hamlib_model = e.rigHamlibModel;
		sc.rig_serial_port = e.rigSerialPort;
		sc.rig_baud = e.rigBaud;
		sc.rig_hamlib_conf = e.rigHamlibConf;
		sc.rigctld_path = e.rigctldPath;
		sc.pid_file = rig_control::pid_file_for(settings_path);
		sc.rig_host = e.rigctldHost; sc.rig_port = e.rigctldPort;
		sc.flrig_host = e.flrigHost; sc.flrig_port = e.flrigPort;
		sc.rx_ppm = e.rxPpm; sc.tx_ppm = e.txPpm;
		return sc;
	}

	static bool is_rig_setting(const std::string &key)
	{
		return key == "engine.rigControl" || key == "engine.rigHamlibModel" ||
			key == "engine.rigSerialPort" || key == "engine.rigBaud" ||
			key == "engine.rigHamlibConf" || key == "engine.rigctldPath" ||
			key == "engine.rigctldHost" || key == "engine.rigctldPort" ||
			key == "engine.flrigHost" || key == "engine.flrigPort" ||
			key == "engine.pttMethod" || key == "engine.pttPort" ||
			key == "engine.pttDelayMs";
	}

	bool open_source(const Json &j, std::string &code, std::string &message)
	{
		std::string source = j["source"].str();
		const std::string kind = j["kind"].str("audio");
		if (kind != "audio" && kind != "iq") { code = "bad_request"; message = "kind is audio or iq"; return false; }
		if (kind == "iq" && source != "tci") { code = "not_implemented"; message = "an IQ source is a TCI server's IQ stream; recordings and sound cards are audio"; return false; }
		if (source == "tci") {
			std::string h = j["host"].str("127.0.0.1");
			double port = j["port"].num(50001), rx = j["receiver"].num(0);
			if (h.empty() || h.size() > 253 || !(port >= 1 && port <= 65535) || !(rx >= 0 && rx <= 15)) { code = "bad_request"; message = "tci needs host and port"; return false; }
			close_sources();
			const bool iq = kind == "iq";
			host.audio_kind(iq);
			post([h = &host, iq] { h->set_source_kind(iq); });
			tci.set_filter_wanted(-1);
			tci.open(h, (int)port, (int)rx, iq);
			// The filter to ask the radio for, read where the settings live.
			post([t = &tci] { t->set_filter_wanted(settings::engine.tciFilterHz); });
			int p = (int)port, r = (int)rx;
			post([hst = &host, h, p, r, kind] {
				settings::engine.audioSource = "tci";
				settings::engine.tciHost = h;
				settings::engine.tciPort = p;
				settings::engine.tciReceiver = r;
				settings::engine.tciKind = kind;
				for (const char *k : { "audioSource", "tciHost", "tciPort", "tciReceiver", "tciKind" }) hst->engine_setting_changed(k);
			});
			return true;
		}
		if (source == "soundcard") {
			if (host.tx.state != TxControl::RX) { code = "busy"; message = "not while transmitting"; return false; }
			// The sound card settings, read where the settings live.
			// Shared with the task: after the time-out below this function has
			// returned, and the task, when it runs, must still have its promise.
			auto p = std::make_shared<std::promise<SoundCard::Config> >();
			std::future<SoundCard::Config> fut = p->get_future();
			const std::string spath = host.settings_path();
			post([p, spath] { p->set_value(build_soundcard_config(settings::engine, spath)); });
			if (fut.wait_for(std::chrono::seconds(5)) != std::future_status::ready) { code = "busy"; message = "the engine is busy: try again"; return false; }
			SoundCard::Config sc = fut.get();
			if (!j["input"].is_null()) sc.input = j["input"].str();
			if (!j["output"].is_null()) sc.output = j["output"].str();
			if (sc.input.size() > 256 || sc.output.size() > 256) { code = "bad_request"; message = "a device name is 256 bytes at most"; return false; }
			close_sources();
			host.audio_kind(false);
			post([h = &host] { h->set_source_kind(false, true); });
			if (!sound.open(sc, code, message)) {
				host.audio_status("soundcard", "error", message, 0);
				return false;
			}
			const std::string in = sc.input, out = sc.output;
			post([hst = &host, in, out] {
				settings::engine.audioSource = "soundcard";
				settings::engine.soundInput = in;
				settings::engine.soundOutput = out;
				for (const char *k : { "audioSource", "soundInput", "soundOutput" }) hst->engine_setting_changed(k);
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
			post([h = &host] { h->set_source_kind(false); });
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
		message = "source must be tci, soundcard or wav";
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
		if (es.audioSource == "tci") j["kind"] = es.tciKind == "iq" ? "iq" : "audio";
		j["path"] = es.wavPath;
		std::string code, message;
		if (es.audioSource == "tci" || es.audioSource == "wav" || es.audioSource == "soundcard") {
			if (!open_source(j, code, message))
				fprintf(stderr, "simpledigi-engine: saved audio source: %s\n", message.c_str());
		} else {
			host.audio_status("none", "closed", "", 0);
		}
	}

	void on_command(Client &c, const std::string &text)
	{
		Json parsed;
		std::string perr;
		// const: reading a field that is not there must not add it (and move the others)
		const Json &j = parsed;
		if (!Json::parse(text, parsed, perr, MAX_KEYS, MAX_VALUES) || !j.is_obj()) {
			send_json(c, reply_fail("", Json(), "bad_json", perr.empty() ? "a command is a JSON object" : perr));
			return;
		}
		// An id is a string (128 bytes at most) or a whole number from 0 to
		// 2^53. Anything else is not echoed: the reply has no id.
		const Json &given = j["id"];
		const bool id_ok = given.is_null() || (given.is_str() && given.str().size() <= 128) || (whole(given) && given.num() >= 0);
		const Json id = id_ok ? given : Json();
		const std::string cmd = j["cmd"].str("").substr(0, 64);
		if (!id_ok) { send_json(c, reply_fail(cmd, id, "bad_request", "id must be a string (128 bytes at most) or a whole number from 0 to 2^53")); return; }
		if (!j["cmd"].is_str()) { send_json(c, reply_fail("", id, "bad_request", "no cmd")); return; }
		// auth carries the token: its name is logged, not its text
		if (opt.verbose) fprintf(stderr, "command from %d: %s\n", c.id, cmd == "auth" ? "{\"cmd\":\"auth\", ...}" : text.c_str());
		const int cid = c.id;
		Host *h = &host;
		// Which decoder the command is for: 0 when it does not say. One that
		// does not exist (here, as the events sent so far have it) is refused,
		// whatever the command.
		int dn = 0;
		if (!j["decoder"].is_null()) {
			if (!whole(j["decoder"])) { send_json(c, reply_fail(cmd, id, "bad_request", "decoder must be a whole number")); return; }
			const double want = j["decoder"].num();
			if (want < 0 || want > 1e9 || !dec_of((int)want)) {
				send_json(c, reply_fail(cmd, id, "out_of_range", "no such decoder (decoder.list has them)"));
				return;
			}
			dn = (int)want;
		}

		const CommandInfo *known = find_command(cmd);
		if (known && known->control && !c.control) {
			send_json(c, reply_fail(cmd, id, "not_authorized", "this connection is a monitor: present the token (auth) to send this command"));
			return;
		}

		if (!known) { send_json(c, reply_fail(cmd, id, "unknown_command", "no command named " + cmd)); return; }
		// What the modem thread has still to do for this client is limited;
		// stopping a transmission (and ping, auth) never waits on that.
		if (c.tasks->load() >= MAX_TASKS && cmd != "tx.abort" && cmd != "tx.lock" && cmd != "tx.stop" && cmd != "ping" && cmd != "auth") {
			send_json(c, reply_fail(cmd, id, "busy", "too many commands from this connection are waiting: wait for their replies"));
			return;
		}
		struct Posting {   // post() counts what this command hands to the modem thread against the client
			Server &s;
			Posting(Server &sv, const std::shared_ptr<std::atomic<int> > &k) : s(sv) { s.posting = k; }
			~Posting() { s.posting.reset(); }
		} posting_for(*this, c.tasks);
		if (known->reserved) {
			// The audio buffer, scheduled transmissions: in the protocol, not built yet.
			send_json(c, reply_fail(cmd, id, "not_implemented", "defined in the protocol, not in this engine yet"));
			return;
		}
		{
			std::string why;
			bool ok = check_fields(cmd, j, true, why);
			if (ok && cmd == "stream.set")
				for (const char *part : { "spectrum", "scope", "images", "wideband" })
					if (ok && j[part].is_obj()) ok = check_fields(std::string("stream.set/") + part, j[part], false, why);
			if (!ok) { send_json(c, reply_fail(cmd, id, "bad_request", why)); return; }
		}

		if (cmd == "ping") {
			if (TEST_STALL_MS && id.is_str() && id.str() == "stall") std::this_thread::sleep_for(std::chrono::milliseconds(TEST_STALL_MS));
			if (TEST_MESSAGES && id.is_str() && id.str() == "test-messages") post([h] { h->test_messages(); });
			send_json(c, reply_ok(cmd, id));
		} else if (cmd == "auth") {
			if (j["token"].is_str() && auth::same(j["token"].str(), opt.token)) {
				c.control = true;
				c.parser.set_limit(MAX_MESSAGE);
				Json r = reply_ok(cmd, id);
				r["role"] = "control";
				send_json(c, r);
			} else {
				send_json(c, reply_fail(cmd, id, "not_authorized", "wrong token"));
				if (++c.auth_fails >= 3) {   // no guessing over one connection
					close_with(c, "\x03\xf0");   // 1008 policy violation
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
			// The text of channel rx the engine still holds. Offsets and
			// counts are characters (Unicode code points), never bytes.
			Dec &dc = decs[dn];
			if (j["annotations"].boolean(false)) {
				send_json(c, reply_fail(cmd, id, "not_implemented", "annotations are not in this engine yet")); return;
			}
			const std::string what = j["kind"].str("text");
			if (what == "messages") {
				// The latest rx.message events as they were sent (seq and
				// messageId included), oldest first.
				double max = j["max"].num(100);
				if (max < 0) { send_json(c, reply_fail(cmd, id, "out_of_range", "max is not negative")); return; }
				Json r = reply_ok(cmd, id), list = Json::array();
				size_t from = dc.messages.size() > (size_t)max ? dc.messages.size() - (size_t)max : 0;
				for (size_t i = from; i < dc.messages.size(); i++) list.push(dc.messages[i]);
				r["messages"] = list;
				r["last"] = (double)dc.track.message_last;
				send_json(c, r);
				return;
			}
			if (what != "text") { send_json(c, reply_fail(cmd, id, "bad_request", "kind is text or messages")); return; }
			const Json &mc = j["maxChars"], &fo = j["fromOffset"];
			if ((mc.is_num() && mc.num() < 0) || (fo.is_num() && fo.num() < 0)) {
				send_json(c, reply_fail(cmd, id, "out_of_range", "maxChars and fromOffset are not negative")); return;
			}
			const unsigned long long next = dc.track.text_next[0];
			unsigned long long from = dc.hist_start;
			Json r = reply_ok(cmd, id);
			if (fo.is_num()) {
				unsigned long long want = (unsigned long long)fo.num();
				if (want > next) want = next;
				if (want < dc.hist_start) r["missed"] = (double)(dc.hist_start - want);   // that many characters are no longer held
				else from = want;
			}
			if (mc.is_num() && mc.num() < (double)(next - from)) from = next - (unsigned long long)mc.num();
			const std::string &history = dc.history;
			size_t at = 0;
			for (unsigned long long k = dc.hist_start; k < from && at < history.size(); k++) {   // to the byte where character "from" starts
				at++;
				while (at < history.size() && ((unsigned char)history[at] & 0xC0) == 0x80) at++;
			}
			r["offset"] = (double)from;    // stream offset of the first character returned
			r["next"] = (double)next;      // the offset the next received character will have
			r["text"] = history.substr(at);
			send_json(c, r);
		} else if (cmd == "rx.clear") {
			// Empties the text the engine keeps for rx.history, for everyone,
			// and says so: a client that shows the shared receive text clears
			// what it shows. Offsets do not start again.
			Dec &dc = decs[dn];
			dc.history.clear();
			dc.hist_start = dc.track.text_next[0];
			send_json(c, reply_ok(cmd, id));
			Json ev = Json::object();
			ev["event"] = "rx.cleared";
			ev["decoder"] = dn;
			ev["timeMs"] = dc.last_text_ms;   // as every rx.* event: here, the time of the last text before the clear
			ev["channel"] = "rx";
			ev["offset"] = (double)dc.track.text_next[0];
			broadcast(ev);
		} else if (cmd == "stream.set") {
			if (!j["events"].is_null() || !j["decoders"].is_null()) {   // per-client choice of events and of decoders: reserved
				send_json(c, reply_fail(cmd, id, "not_implemented", "choosing events or decoders per client is not in this engine yet"));
				return;
			}
			const Json &sp = j["spectrum"], &sc = j["scope"];
			if (sp.is_obj()) {
				double dlo = sp["loHz"].num(c.lo), dhi = sp["hiHz"].num(c.hi), dev = sp["every"].num(c.every);
				int lo = 0, hi = 0, every = 0;
				bool ok = dlo >= 0 && dhi <= 4000 && dlo < dhi && dev >= 1 && dev <= 1000;
				if (ok) { lo = (int)dlo; hi = (int)dhi; every = (int)dev; ok = lo < hi; }
				if (!ok) {
					send_json(c, reply_fail(cmd, id, "out_of_range", "need 0 <= loHz < hiHz <= 4000 and every from 1 to 1000"));
					return;
				}
				c.lo = lo; c.hi = hi; c.every = every;
				if (sp["enabled"].is_bool()) c.spectrum = sp["enabled"].boolean();
			}
			const Json &wb = j["wideband"];
			if (wb.is_obj()) {
				double dlo = wb["loHz"].num(c.wlo), dhi = wb["hiHz"].num(c.whi), dev = wb["every"].num(c.wevery);
				bool ok = dlo >= -4500 && dhi <= 4500 && dlo < dhi && dev >= 1 && dev <= 1000 && (int)floor(dlo) < (int)ceil(dhi);
				if (!ok) { send_json(c, reply_fail(cmd, id, "out_of_range", "wideband: need -4500 <= loHz < hiHz <= 4500 and every from 1 to 1000")); return; }
				if (wb["enabled"].is_bool()) c.wide = wb["enabled"].boolean();
				c.wlo = (int)floor(dlo); c.whi = (int)ceil(dhi); c.wevery = (int)dev;
			}
			if (sc["enabled"].is_bool()) c.scope = sc["enabled"].boolean();
			if (j["images"]["enabled"].is_bool()) c.images = j["images"]["enabled"].boolean();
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
			Json wr = Json::object();
			wr["enabled"] = c.wide; wr["loHz"] = c.wlo; wr["hiHz"] = c.whi; wr["every"] = c.wevery;
			r["wideband"] = wr;
			send_json(c, r);
		} else if (cmd == "audio.open") {
			std::string code, message;
			// Complex (IQ) input is in the protocol and not built: asking for
			// it does not quietly open ordinary audio instead.
			if (open_source(j, code, message)) send_json(c, reply_ok(cmd, id));
			else send_json(c, reply_fail(cmd, id, code, message));
		} else if (cmd == "audio.devices") {
			Json list;
			std::string err;
			if (!SoundCard::devices(list, err)) { send_json(c, reply_fail(cmd, id, "failed", "the sound system did not answer: " + err)); return; }
			Json r = reply_ok(cmd, id);
			r["devices"] = list;
			send_json(c, r);
		} else if (cmd == "audio.close") {
			close_sources();
			host.audio_kind(false);
			post([h] { h->set_source_kind(false); });
			host.audio_status("none", "closed", "", 0);
			post([h] { settings::engine.audioSource = "none"; h->engine_setting_changed("audioSource"); });
			send_json(c, reply_ok(cmd, id));
		} else if (cmd == "audio.set") {
			const Json &g = j["gainDb"], &sw = j["iqSwap"];
			if (g.is_null() && sw.is_null()) { send_json(c, reply_fail(cmd, id, "bad_request", "audio.set needs gainDb or iqSwap")); return; }
			if (!g.is_null() && !(g.num() >= -60 && g.num() <= 60)) { send_json(c, reply_fail(cmd, id, "out_of_range", "gainDb must be from -60 to 60")); return; }
			if (!sw.is_null()) {
				// The I/Q swap of the TCI server that is open, remembered for
				// that server (host, port and the device it names).
				if (!tci.is_open() || !tci.iq()) { send_json(c, reply_fail(cmd, id, "bad_request", "iqSwap is for an IQ source: open one first (audio.open kind iq)")); return; }
				const std::string who = tci.identity();
				if (who.empty()) { send_json(c, reply_fail(cmd, id, "no_radio", "the TCI server has not connected yet: the swap is remembered for the server it is set on")); return; }
				const bool on = sw.boolean();
				tci.set_swap(on);
				host.remember_swap(who, on);
				host.audio_swap(on);
			}
			if (g.is_null()) { send_json(c, reply_ok(cmd, id)); return; }
			double db = g.num();
			post([h, cid, cmd, id, db] {
				Err e;
				h->emit(Event::reply(cid, h->set_gain(db, e) ? reply_ok(cmd, id) : reply_fail(cmd, id, e.code, e.message)));
			});
		} else if (cmd == "mode.list") {
			post([h, cid, cmd, id] {
				Json r = reply_ok(cmd, id);
				r["modes"] = h->mode_list();
				h->emit(Event::reply(cid, r));
			});
		} else if (cmd == "mode.set") {
			if (!j["mode"].is_str()) { send_json(c, reply_fail(cmd, id, "bad_request", "mode must be a name")); return; }
			std::string mode = j["mode"].str();
			post([h, cid, cmd, id, mode, dn] {
				Err e;
				h->emit(Event::reply(cid, h->set_mode(dn, mode, e) ? reply_ok(cmd, id) : reply_fail(cmd, id, e.code, e.message)));
			});
		} else if (cmd == "rx.set") {
			Json f = Json::object();   // a field given as null is a field not given
			for (const auto &kv : j.items()) if (!kv.second.is_null() && kv.first != "decoder") f[kv.first] = kv.second;
			post([h, cid, cmd, id, f, dn] {
				Err e;
				h->emit(Event::reply(cid, h->set_rx(dn, f, e) ? reply_ok(cmd, id) : reply_fail(cmd, id, e.code, e.message)));
			});
		} else if (cmd == "rx.search") {
			const std::string dir = j["direction"].str("");
			if (dir != "up" && dir != "down") { send_json(c, reply_fail(cmd, id, "bad_request", "direction is up or down")); return; }
			post([h, cid, cmd, id, dir, dn] {
				Err e;
				bool moved = false;
				if (!h->search(dn, dir == "up", moved, e)) { h->emit(Event::reply(cid, reply_fail(cmd, id, e.code, e.message))); return; }
				Json r = reply_ok(cmd, id);
				r["moved"] = moved;
				h->emit(Event::reply(cid, r));
			});
		} else if (cmd == "decoder.create") {
			// Another decoder on the audio decoder 0 hears (docs/PROTOCOL.md,
			// "Decoders"). decoder.created goes out before the reply.
			const std::string mode = j["mode"].str();
			Json f = Json::object();
			for (const char *k : { "carrierHz", "rfHz", "fromTimeMs", "toTimeMs" }) if (!j[k].is_null()) f[k] = j[k];
			post([h, cid, cmd, id, mode, f] {
				Err e;
				int number = 0;
				Json r = h->decoder_create(mode, f, number, e) ? reply_ok(cmd, id) : reply_fail(cmd, id, e.code, e.message);
				if (r["ok"].boolean()) r["decoder"] = number;
				h->emit(Event::reply(cid, r));
			});
		} else if (cmd == "decoder.destroy") {
			if (j["decoder"].is_null()) { send_json(c, reply_fail(cmd, id, "bad_request", "decoder.destroy needs decoder")); return; }
			post([h, cid, cmd, id, dn] {
				Err e;
				h->emit(Event::reply(cid, h->decoder_destroy(dn, e) ? reply_ok(cmd, id) : reply_fail(cmd, id, e.code, e.message)));
			});
		} else if (cmd == "decoder.list") {
			post([h, cid, cmd, id] {
				Json r = reply_ok(cmd, id);
				r["decoders"] = h->decoder_list();
				h->emit(Event::reply(cid, r));
			});
		} else if (cmd == "settings.list") {
			std::string prefix = j["prefix"].str("");
			post([h, cid, cmd, id, prefix] {
				Json r = reply_ok(cmd, id);
				r["settings"] = settings::list(prefix);
				r["pages"] = settings::pages();
				h->emit(Event::reply(cid, r));
			});
		} else if (cmd == "settings.get") {
			std::string key = j["key"].str("");
			post([h, cid, cmd, id, key] {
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
			const std::string spath = host.settings_path();
			post([h, s = &sound, cid, cmd, id, key, value, spath] {
				Err e;
				bool ok = h->set_setting(key, value, e);
				h->emit(Event::reply(cid, ok ? reply_ok(cmd, id) : reply_fail(cmd, id, e.code, e.message)));
				s->set_ppm(settings::engine.rxPpm, settings::engine.txPpm);   // the clock corrections apply at once
				if (ok && s->is_open() && is_rig_setting(key))
					s->reconfigure_rig(build_soundcard_config(settings::engine, spath), false);
			});
		} else if (cmd == "settings.import") {
			// Only a file named as fldigi names it: the engine may listen on
			// the network, and a client is not to have it read just any file.
			std::string path = j["path"].str("");
			bool apply = j["apply"].boolean(false);
			std::string base = path.substr(path.find_last_of("/\\") == std::string::npos ? 0 : path.find_last_of("/\\") + 1);
			if (!path.empty() && base != "fldigi_def.xml") {
				send_json(c, reply_fail(cmd, id, "bad_request", "path names a file fldigi_def.xml (fldigi's or TCIdigi's settings)")); return;
			}
			std::vector<std::string> keys;
			if (!j["keys"].is_null()) {
				bool ok = j["keys"].is_arr() && j["keys"].elems().size() <= 1000;
				if (ok) for (const Json &k : j["keys"].elems()) { ok = ok && k.is_str(); if (ok) keys.push_back(k.str()); }
				if (!ok || keys.empty()) { send_json(c, reply_fail(cmd, id, "bad_request", "keys is a list of setting keys (\"modem.myCall\", ...)")); return; }
			}
			post([h, s = &sound, cid, cmd, id, path, apply, keys] {
				Err e;
				Json out;
				if (!h->import_fldigi(path, apply, keys, out, e)) { h->emit(Event::reply(cid, reply_fail(cmd, id, e.code, e.message))); return; }
				s->set_ppm(settings::engine.rxPpm, settings::engine.txPpm);
				Json r = reply_ok(cmd, id);
				for (const auto &kv : out.items()) r[kv.first] = kv.second;
				h->emit(Event::reply(cid, r));
			});
		} else if (cmd == "settings.save") {
			post([h, cid, cmd, id] {
				std::string err;
				h->emit(Event::reply(cid, h->save_settings(err) ? reply_ok(cmd, id) : reply_fail(cmd, id, "failed", err)));
			});
		} else if (cmd == "audio.record") {
			const bool on = j["on"].boolean();
			const std::string path = j["path"].str("");
			const bool over = j["overwrite"].boolean(false);
			if (on && path.empty()) { send_json(c, reply_fail(cmd, id, "bad_request", "audio.record on needs path")); return; }
			post([h, cid, cmd, id, on, path, over] {
				Err e;
				h->emit(Event::reply(cid, h->record(on, path, over, e) ? reply_ok(cmd, id) : reply_fail(cmd, id, e.code, e.message)));
			});
		} else if (cmd == "tx.wav") {
			const std::string text = j["text"].str(""), path = j["path"].str("");
			if (text.size() > TxControl::MAX_TEXT) { send_json(c, reply_fail(cmd, id, "out_of_range", "text is longer than " + std::to_string((int)TxControl::MAX_TEXT) + " bytes")); return; }
			const double sr = j["sampleRate"].num(0);
			if (sr != 0 && !(sr >= 8000 && sr <= 192000)) { send_json(c, reply_fail(cmd, id, "out_of_range", "sampleRate must be from 8000 to 192000")); return; }
			const int rate = (int)sr;
			const bool over = j["overwrite"].boolean(false), mid = j["modeId"].boolean(false), cid_ = j["cwId"].boolean(false);
			post([h, cid, cmd, id, text, path, rate, over, mid, cid_] {
				Err e;
				Json r = reply_ok(cmd, id);
				h->emit(Event::reply(cid, h->tx_wav(text, path, rate, over, mid, cid_, r, e) ? r : reply_fail(cmd, id, e.code, e.message)));
			});
		} else if (cmd == "spot.report") {
			PskReporter::Report r;
			r.call = j["call"].str("");
			const double rf = j["rfHz"].num();
			if (!(rf >= 0 && rf <= 25e9)) { send_json(c, reply_fail(cmd, id, "out_of_range", "rfHz must be from 0 to 25000000000")); return; }
			r.rf_hz = (unsigned long long)(rf + 0.5);
			std::string mode = j["mode"].str("");
			r.mode = Host::adif_name(mode);
			if (r.mode.empty()) r.mode = mode;   // an ADIF name already, as a log has it
			r.locator = j["locator"].str("");
			if (j["timeMs"].is_num()) {
				const double t = j["timeMs"].num();
				if (!(t >= 0 && t <= 4102444800000.0)) { send_json(c, reply_fail(cmd, id, "out_of_range", "timeMs must be from 0 to the year 2100")); return; }
				r.time = (time_t)(t / 1000);
			}
			if (j["snrDb"].is_num()) {
				const double snr = j["snrDb"].num();
				if (!(snr >= -100 && snr <= 100)) { send_json(c, reply_fail(cmd, id, "out_of_range", "snrDb must be from -100 to 100")); return; }
				r.snr = (int)lround(snr);
			}
			const std::string src = j["source"].str("log");
			if (src != "log" && src != "manual") { send_json(c, reply_fail(cmd, id, "bad_request", "source is log or manual")); return; }
			r.source = src == "log" ? PskReporter::LOG : PskReporter::MANUAL;
			std::string why;
			if (pskr.add(r, why)) send_json(c, reply_ok(cmd, id));
			else send_json(c, reply_fail(cmd, id, "not_reported", why));
		} else if (cmd == "rig.ports") {
			Json r = reply_ok(cmd, id);
			Json ports = Json::array();
			for (const std::string &p : rig_control::list_serial_ports()) ports.push(p);
			r["ports"] = ports;
			send_json(c, r);
		} else if (cmd == "rig.hamlib") {
			if (hamlib_running.load()) {
				send_json(c, reply_fail(cmd, id, "busy", "already reading Hamlib rig list"));
				return;
			}
			if (hamlib_worker.joinable()) hamlib_worker.join();
			const bool refresh = j["refresh"].boolean(false);
			auto p = std::make_shared<std::promise<std::string> >();
			std::future<std::string> fut = p->get_future();
			post([p] { p->set_value(settings::engine.rigctldPath); });
			if (fut.wait_for(std::chrono::seconds(5)) != std::future_status::ready) {
				send_json(c, reply_fail(cmd, id, "busy", "the engine is busy: try again"));
				return;
			}
			const std::string custom_path = fut.get();
			hamlib_running = true;
			hamlib_worker = std::thread([this, cid, cmd, id, custom_path, refresh] {
				rig_control::HamlibInfo info = rig_control::hamlib_info(custom_path, refresh);
				Json r = reply_ok(cmd, id);
				r["found"] = info.found;
				r["path"] = info.path;
				r["version"] = info.version;
				r["message"] = info.message;
				Json models = Json::array();
				for (const rig_control::HamlibModel &m : info.models) {
					Json o = Json::object();
					o["id"] = m.id;
					o["mfg"] = m.mfg;
					o["model"] = m.model;
					o["status"] = m.status;
					models.push(o);
				}
				r["models"] = models;
				events.push(Event::reply(cid, r));
				hamlib_running = false;
			});
		} else if (cmd == "rig.reconnect") {
			if (host.tx.state != TxControl::RX) {
				send_json(c, reply_fail(cmd, id, "busy", "not while transmitting"));
				return;
			}
			if (sound.is_open()) {
				auto p = std::make_shared<std::promise<SoundCard::Config> >();
				std::future<SoundCard::Config> fut = p->get_future();
				const std::string spath = host.settings_path();
				post([p, spath] { p->set_value(build_soundcard_config(settings::engine, spath)); });
				if (fut.wait_for(std::chrono::seconds(5)) != std::future_status::ready) {
					send_json(c, reply_fail(cmd, id, "busy", "the engine is busy: try again"));
					return;
				}
				sound.reconfigure_rig(fut.get(), true);
			}
			send_json(c, reply_ok(cmd, id));
		} else if (cmd == "rig.set") {
			const Json &f = j["frequencyHz"], &md = j["modulation"], &ce = j["centerRfHz"];
			if (f.is_null() && md.is_null() && ce.is_null()) { send_json(c, reply_fail(cmd, id, "bad_request", "rig.set needs frequencyHz, modulation or centerRfHz")); return; }
			if (ce.is_num() && !(ce.num() >= 10000 && ce.num() <= 25e9)) { send_json(c, reply_fail(cmd, id, "out_of_range", "centerRfHz must be from 10000 to 25000000000")); return; }
			if (ce.is_num() && !tci.iq()) { send_json(c, reply_fail(cmd, id, "bad_request", "centerRfHz moves an IQ source's window: open one first (audio.open kind iq)")); return; }
			if ((!f.is_null() && !f.is_num()) || (!md.is_null() && !md.is_str())) {
				send_json(c, reply_fail(cmd, id, "bad_request", "frequencyHz is a number, modulation a name")); return;
			}
			if (f.is_num() && !(f.num() >= 10000 && f.num() <= 25e9)) { send_json(c, reply_fail(cmd, id, "out_of_range", "frequencyHz must be from 10000 to 25000000000")); return; }
			std::string m = md.str("");
			bool name_ok = md.is_null() || (!m.empty() && m.size() <= 16);
			for (char ch : m) name_ok = name_ok && (isalnum((unsigned char)ch) || ch == '-' || ch == '_');
			if (!name_ok) { send_json(c, reply_fail(cmd, id, "bad_request", "modulation: letters, digits, - and _, 16 at most")); return; }
			if (host.tx.state != TxControl::RX) { send_json(c, reply_fail(cmd, id, "busy", "not while transmitting")); return; }
			if (!host.tx.radio_up) { send_json(c, reply_fail(cmd, id, "no_radio", "no radio connected: open a TCI source or a sound card first")); return; }
			bool sent = true;
			if (sound.is_open()) {
				std::string why;
				if (!sound.set_rig(f.is_num() ? (unsigned long long)(f.num() + 0.5) : 0, m, why)) { send_json(c, reply_fail(cmd, id, "no_radio", why)); return; }
			} else if (!f.is_null() || !md.is_null()) sent = tci.set_rig(f.is_num() ? (unsigned long long)(f.num() + 0.5) : 0, m);
			if (sent && ce.is_num()) {
				std::string code, message;
				if (!tci.set_center((unsigned long long)(ce.num() + 0.5), code, message)) { send_json(c, reply_fail(cmd, id, code, message)); return; }
			}
			if (sent) send_json(c, reply_ok(cmd, id));
			else send_json(c, reply_fail(cmd, id, "failed", "the request could not be sent to the radio"));
		} else if (cmd == "rig.qsy") {
			if (host.tx.state != TxControl::RX) { send_json(c, reply_fail(cmd, id, "busy", "not while transmitting")); return; }
			if (!sound.is_open()) { send_json(c, reply_fail(cmd, id, "bad_request", "QSY is only available in sound card mode")); return; }
			const bool undo = j["undo"].boolean(false);
			struct PlanResult { bool ok; Host::QsyPlan plan; Err err; };
			auto p = std::make_shared<std::promise<PlanResult> >();
			std::future<PlanResult> fut = p->get_future();
			Host *h = &host;
			post([h, undo, p] {
				PlanResult res;
				res.ok = h->qsy_plan(undo, res.plan, res.err);
				p->set_value(res);
			});
			if (fut.wait_for(std::chrono::seconds(5)) != std::future_status::ready) {
				send_json(c, reply_fail(cmd, id, "busy", "the engine is busy: try again"));
				return;
			}
			PlanResult res = fut.get();
			if (!res.ok) { send_json(c, reply_fail(cmd, id, res.err.code, res.err.message)); return; }
			if (!res.plan.moved) {
				Json r = reply_ok(cmd, id);
				r["moved"] = false;
				r["frequencyHz"] = (double)res.plan.new_dial;
				r["carrierHz"] = (int)lround(res.plan.new_carrier);
				r["canUndo"] = res.plan.can_undo;
				send_json(c, r);
				return;
			}
			std::string why;
			if (!sound.set_rig(res.plan.new_dial, "", why)) {
				send_json(c, reply_fail(cmd, id, "no_radio", why));
				return;
			}
			Host::QsyPlan plan = res.plan;
			post([h, cid, cmd, id, plan] {
				Json r = reply_ok(cmd, id);
				h->qsy_apply(plan, r);
				h->emit(Event::reply(cid, r));
			});
		} else if (cmd == "tx.unlock") {
			if (host.tx.unlock(c.id)) send_json(c, reply_ok(cmd, id));
			else send_json(c, reply_fail(cmd, id, "not_holder", "another client holds transmit; tx.lock first"));
		} else if (cmd == "tx.lock") {
			host.tx.lock("locked");       // any client, any time
			send_json(c, reply_ok(cmd, id));
		} else if (cmd == "tx.abort") {
			host.tx.abort_with("aborted");   // any client, any time: never refused
			send_json(c, reply_ok(cmd, id));
		} else if (cmd == "tx.send" || cmd == "tx.start" || cmd == "tx.stop" || cmd == "tx.tune" || cmd == "tx.set" || cmd == "tx.picture") {
			TxControl &t = host.tx;
			// tx.picture with estimate only times a picture: it keys nothing and
			// keeps nothing, so it needs neither the lock open nor the holder.
			const bool estimate = cmd == "tx.picture" && j["estimate"].boolean(false);
			if (t.locked && !estimate) { send_json(c, reply_fail(cmd, id, "tx_locked", "transmit is locked: tx.unlock first")); return; }
			if (t.holder != c.id && !estimate) { send_json(c, reply_fail(cmd, id, "not_holder", "another client holds transmit")); return; }
			if (cmd == "tx.send") {
				if (!j["text"].is_str() || j["text"].str().empty() || j["text"].str().find('\0') != std::string::npos) {
					send_json(c, reply_fail(cmd, id, "bad_request", "text must be a string of at least one character, without NUL")); return;
				}
				size_t queued = 0;
				bool ending = false;
				if (!t.add_text(j["text"].str(), queued, ending)) {
					if (ending) send_json(c, reply_fail(cmd, id, "busy", "the transmission is ending: send the text again with the next tx.start"));
					else send_json(c, reply_fail(cmd, id, "out_of_range", "the transmit queue holds 16000 bytes at most; nothing was added"));
					return;
				}
				Json r = reply_ok(cmd, id);
				r["queued"] = (double)queued;
				send_json(c, r);
			} else if (cmd == "tx.picture") {
				// One picture for the modem to send (MFSK, THOR, IFKP, FSQ,
				// WEFAX), base64 in the JSON: pixels arrive here and nowhere
				// else, so the engine reads no image files.
				if (dn != 0) { send_json(c, reply_fail(cmd, id, "not_implemented", "this engine transmits with decoder 0's modem only")); return; }
				const double w = j["width"].num(), hgt = j["height"].num();
				if (w < 1 || hgt < 1 || w > TxControl::MAX_PICTURE_SIDE || hgt > TxControl::MAX_PICTURE_SIDE || w * hgt > TxControl::MAX_PICTURE_PIXELS) {
					send_json(c, reply_fail(cmd, id, "out_of_range", "width and height from 1 to 4095, and 4000000 pixels at most")); return;
				}
				const std::string fmt = j["format"].is_str() ? j["format"].str() : "rgb8";
				if (fmt != "rgb8" && fmt != "gray8") { send_json(c, reply_fail(cmd, id, "bad_request", "format must be rgb8 or gray8")); return; }
				const size_t px = (size_t)w * (size_t)hgt, bpp = fmt == "rgb8" ? 3 : 1;
				auto pic = std::make_shared<TxControl::Picture>();
				std::vector<unsigned char> raw;
				if (!ws::base64_decode(j["data"].str(), raw)) { send_json(c, reply_fail(cmd, id, "bad_request", "data must be base64 (standard alphabet, padded, no spaces)")); return; }
				if (raw.size() != px * bpp) {
					send_json(c, reply_fail(cmd, id, "bad_request", "data holds " + std::to_string(raw.size()) + " bytes; width x height x " + std::to_string(bpp) + " is " + std::to_string(px * bpp)));
					return;
				}
				if (bpp == 3) pic->rgb = std::move(raw);
				else {
					pic->rgb.resize(px * 3);
					for (size_t i = 0; i < px; i++) pic->rgb[3 * i] = pic->rgb[3 * i + 1] = pic->rgb[3 * i + 2] = raw[i];
				}
				pic->width = (int)w;
				pic->height = (int)hgt;
				pic->grey = j["grey"].boolean(fmt == "gray8");
				post([h, cid, cmd, id, pic, estimate] {
					Err e;
					double secs = 0;
					const bool ok = h->tx_picture(std::move(*pic), e, &secs, !estimate);
					Json r = ok ? reply_ok(cmd, id) : reply_fail(cmd, id, e.code, e.message);
					if (ok && secs >= 0) r["seconds"] = std::round(secs * 10) / 10;
					h->emit(Event::reply(cid, r));
				});
			} else if (cmd == "tx.stop") {
				t.request_stop(j["afterQueue"].boolean(false));   // also cancels a tx.start that has not begun yet
				nbems.stopped();   // text from flmsg, flamp or flarq still waiting does not key the radio again
				send_json(c, reply_ok(cmd, id));
			} else if (cmd == "tx.set") {
				if (!j["levelDb"].is_num()) { send_json(c, reply_fail(cmd, id, "bad_request", "levelDb must be a number")); return; }
				double db = j["levelDb"].num();
				post([h, cid, cmd, id, db] {
					Err e;
					h->emit(Event::reply(cid, h->set_tx_level(db, e) ? reply_ok(cmd, id) : reply_fail(cmd, id, e.code, e.message)));
				});
			} else {
				bool tune = cmd == "tx.tune";
				// One radio, and decoder 0's modem makes what it sends. The others only listen.
				if (dn != 0 && !(tune && !j["on"].boolean())) {
					send_json(c, reply_fail(cmd, id, "not_implemented", "this engine transmits with decoder 0's modem only"));
					return;
				}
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
				const Json &rfj = j["rfHz"];
				if (rfj.is_num() && !(rfj.num() >= 10000 && rfj.num() <= 25e9)) { send_json(c, reply_fail(cmd, id, "out_of_range", "rfHz must be from 10000 to 25000000000")); return; }
				const double rf = rfj.is_num() ? rfj.num() : 0;
				unsigned txid = 0;
				std::string why;
				if (!t.request_start(tune ? TxControl::TUNE : TxControl::TX, c.id, j["stopWhenEmpty"].boolean(true), txid, why,
				                     !tune && j["modeId"].boolean(false), !tune && j["cwId"].boolean(false))) {
					const char *text = why == "tx_locked" ? "transmit is locked: tx.unlock first" : why == "not_holder" ? "another client holds transmit" :
						why == "busy" ? "already transmitting" : "no radio connected: open a TCI source or a sound card first (with rigctld PTT, rigctld must be running)";
					send_json(c, reply_fail(cmd, id, why, text));
					return;
				}
				post([h, cid, cmd, id, txid, tune, rf] {
					// Carried out now, or (an IQ source) once the radio has
					// confirmed the VFO the transmission goes out with.
					h->tx_request(txid, tune, rf, [h, cid, cmd, id, txid](bool ok, const Err &e) {
						Json r = ok ? reply_ok(cmd, id) : reply_fail(cmd, id, e.code, e.message);
						r["txId"] = (double)txid;
						h->emit(Event::reply(cid, r));
					});
				});
			}
		} else {
			send_json(c, reply_fail(cmd, id, "unknown_command", "no command named " + cmd));
		}
	}
};

} // namespace

void server_test_limits(size_t control, size_t rows, size_t bulk, int stall_ms)
{
	OUT_LIMIT[0] = control; OUT_LIMIT[1] = rows; OUT_LIMIT[2] = bulk;
	TEST_STALL_MS = stall_ms;
	TEST_MESSAGES = true;
}

int run_server(Host &host, EventQueue &events, const ServerOptions &opt, std::atomic<bool> &stop)
{
	Server s(host, events, opt, stop);
	return s.run();
}
