// nbems.cxx -- see nbems.h. What fldigi does, from its sources: the ARQ
// socket from src/misc/arq_io.cxx, the methods from src/network/xmlrpc.cxx,
// the reply format from its XmlRpc++ (src/xmlrpcpp), the flmsg hand-over
// from src/logger/rx_extract.cxx. The methods are the ones flmsg 4.0.24 and
// flamp 2.2.14 call (their binaries name them); flarq uses the ARQ socket only.
#include "net.h"
#include "nbems.h"
#include "host.h"
#include "settings.h"
#include "ws.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <set>

namespace {

using Clock = std::chrono::steady_clock;

enum {
	MAX_HEADER = 16384,          // an HTTP request's header
	MAX_BODY = 8 << 20,          // an XML-RPC request
	MAX_OUT = 4 << 20,           // waiting for one program; past this it is dropped
	MAX_BACKLOG = 4 << 20,       // text to send, not yet in the transmit queue
	FEED_TARGET = 4000,          // the transmit queue is kept this full while text waits
	RX_DATA_MAX = 65536,         // received text kept for rx.get_data
	WRAP_MAX = 4 << 20,          // one wrapped flmsg message
	FLMSG_DATA_MAX = 16 << 20,   // received messages waiting for flmsg
	WRAP_TIMEOUT_S = 60,         // a message whose end does not come is given up
	KEEPALIVE_S = 5,             // fldigi's CLIENT_TIMEOUT: a NUL to an ARQ program that heard nothing
	FLMSG_ONLINE_S = 5,          // flmsg counts as running this long after its last call
	RETRY_S = 10,                // a port that could not be opened is tried again
	ANSWER_S = 120               // the modem thread's answer to one request (main.get_char_rates in a slow mode is long)
};

// The start of an HTTP request (a web page's, sent to the ARQ port). flarq
// and the others open with text or "<cmd>", never with one of these.
bool looks_like_http(const std::string &d)
{
	static const char *const METHODS[] = { "GET ", "POST ", "PUT ", "HEAD ", "OPTIONS ", "DELETE ", "PATCH ", "CONNECT ", "TRACE " };
	for (const char *m : METHODS) {
		const size_t n = strlen(m);
		if (d.size() >= n ? d.compare(0, n, m) == 0 : d.size() >= 3 && std::string(m).compare(0, d.size(), d) == 0) return true;
	}
	return false;
}

double wall_ms()
{
	return (double)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

// ---- XML-RPC values, written as fldigi's XmlRpc++ writes them -------------------

std::string xml_escape(const std::string &s)
{
	std::string o;
	o.reserve(s.size());
	for (char c : s) {
		switch (c) {
		case '<': o += "&lt;"; break;
		case '>': o += "&gt;"; break;
		case '&': o += "&amp;"; break;
		case '\'': o += "&apos;"; break;
		case '"': o += "&quot;"; break;
		default: o += c;
		}
	}
	return o;
}

std::string xml_unescape(const std::string &s)
{
	if (s.find('&') == std::string::npos) return s;
	std::string o;
	o.reserve(s.size());
	for (size_t i = 0; i < s.size(); i++) {
		if (s[i] != '&') { o += s[i]; continue; }
		const size_t semi = s.find(';', i);
		if (semi == std::string::npos || semi - i > 10) { o += s[i]; continue; }
		const std::string ent = s.substr(i + 1, semi - i - 1);
		if (ent == "lt") o += '<';
		else if (ent == "gt") o += '>';
		else if (ent == "amp") o += '&';
		else if (ent == "apos") o += '\'';
		else if (ent == "quot") o += '"';
		else if (ent.size() > 1 && ent[0] == '#') {
			const long v = ent[1] == 'x' || ent[1] == 'X' ? strtol(ent.c_str() + 2, 0, 16) : strtol(ent.c_str() + 1, 0, 10);
			if (v < 0 || v > 255) { o += s[i]; continue; }   // bytes only: the text these programs send is bytes
			o += (char)v;
		} else { o += s[i]; continue; }
		i = semi;
	}
	return o;
}

std::string x_str(const std::string &s) { return "<value>" + xml_escape(s) + "</value>"; }
std::string x_int(long v) { char b[64]; snprintf(b, sizeof b, "<value><i4>%ld</i4></value>", v); return b; }
std::string x_bool(bool v) { return v ? "<value><boolean>1</boolean></value>" : "<value><boolean>0</boolean></value>"; }
std::string x_nil() { return "<value><nil/></value>"; }
std::string x_b64(const std::string &bytes) { return "<value><base64>" + ws::base64(bytes) + "</base64></value>"; }
std::string x_array(const std::vector<std::string> &items)
{
	std::string o = "<value><array><data>";
	for (const std::string &s : items) o += x_str(s);
	return o + "</data></array></value>";
}

Json value(const std::string &xml) { Json j = Json::object(); j["value"] = xml; return j; }
Json failure(const std::string &msg) { Json j = Json::object(); j["fault"] = msg; return j; }

// ---- fldigi's tables ---------------------------------------------------------------

// The modes fldigi lets the ARQ and KISS interfaces use (its mode_info[].iface_io),
// what flamp offers (modem.get_io_names).
const std::set<std::string> &io_modes()
{
	static const std::set<std::string> s = {
		"DOMX16", "DOMX22", "DOMX44", "DOMX88", "MFSK16", "MFSK32", "MFSK31", "MFSK64", "MFSK128", "MFSK64L", "MFSK128L",
		"MT63-500S", "MT63-500L", "MT63-1KS", "MT63-1KL", "MT63-2KS", "MT63-2KL",
		"BPSK31", "BPSK63", "BPSK63F", "BPSK125", "BPSK250", "BPSK500", "BPSK1000",
		"PSK125C12", "PSK250C6", "PSK500C2", "PSK500C4", "PSK800C2", "PSK1000C2",
		"QPSK31", "QPSK63", "QPSK125", "QPSK250", "QPSK500",
		"8PSK125", "8PSK125FL", "8PSK125F", "8PSK250", "8PSK250FL", "8PSK250F", "8PSK500", "8PSK500F", "8PSK1000", "8PSK1000F", "8PSK1200F",
		"OFDM500F", "OFDM750F", "OFDM3500",
		"OLIVIA-4/125", "OLIVIA-4/250", "OLIVIA-4/500", "OLIVIA-4/1K", "OLIVIA-4/2K",
		"OLIVIA-8/125", "OLIVIA-8/250", "OLIVIA-8/500", "OLIVIA-8/1K", "OLIVIA-8/2K",
		"OLIVIA-16/500", "OLIVIA-16/1K", "OLIVIA-16/2K", "OLIVIA-32/1K", "OLIVIA-32/2K",
		"OLIVIA-64/500", "OLIVIA-64/1K", "OLIVIA-64/2K",
		"THOR16", "THOR22", "THOR25", "THOR32", "THOR44", "THOR56", "THOR25x4", "THOR50x1", "THOR50x2", "THOR100",
		"PSK125R", "PSK250R", "PSK500R", "PSK1000R",
		"PSK63RC4", "PSK63RC5", "PSK63RC10", "PSK63RC20", "PSK63RC32",
		"PSK125RC4", "PSK125RC5", "PSK125RC10", "PSK125RC12", "PSK125RC16",
		"PSK250RC2", "PSK250RC3", "PSK250RC5", "PSK250RC6", "PSK250RC7",
		"PSK500RC2", "PSK500RC3", "PSK500RC4", "PSK800RC2", "PSK1000RC2",
	};
	return s;
}

// The names PSKmail gives modes in the ARQ socket's <mode> command (fldigi's
// mode_info[].pskmail_name), where they differ from the short name.
std::string from_pskmail(const std::string &n)
{
	static const std::map<std::string, std::string> m = {
		{"DOMINOEXMICRO","DOMEXM"}, {"DOMINOEX4","DOMEX4"}, {"DOMINOEX5","DOMEX5"}, {"DOMINOEX8","DOMEX8"}, {"DOMINOEX11","DOMX11"},
		{"DOMINOEX16","DOMX16"}, {"DOMINOEX22","DOMX22"}, {"DOMINOEX44","DOMX44"}, {"DOMINOEX88","DOMX88"},
		{"WEFAXIOC576","WEFAX576"}, {"WEFAXIOC288","WEFAX288"},
		{"MT63-1XXS","MT63-1KS"}, {"MT63-1XXL","MT63-1KL"}, {"MT63-2XXS","MT63-2KS"}, {"MT63-2XXL","MT63-2KL"},
		{"PSK31","BPSK31"}, {"PSK63","BPSK63"}, {"PSK63F","BPSK63F"}, {"PSK125","BPSK125"}, {"PSK250","BPSK250"}, {"PSK500","BPSK500"}, {"PSK1000","BPSK1000"},
		{"OLIV 4-125","OLIVIA-4/125"}, {"OLIV 4-250","OLIVIA-4/250"}, {"OLIV 4-500","OLIVIA-4/500"}, {"OLIV 4-1K","OLIVIA-4/1K"}, {"OLIV 4-2K","OLIVIA-4/2K"},
		{"OLIV 8-125","OLIVIA-8/125"}, {"OLIV 8-250","OLIVIA-8/250"}, {"OLIV 8-500","OLIVIA-8/500"}, {"OLIV 8-1K","OLIVIA-8/1K"}, {"OLIV 8-2K","OLIVIA-8/2K"},
		{"OLIV 16-500","OLIVIA-16/500"}, {"OLIV 16-1K","OLIVIA-16/1K"}, {"OLIV 16-2K","OLIVIA-16/2K"}, {"OLIV 32-1K","OLIVIA-32/1K"},
		{"OLIV 32-2K","OLIVIA-32/2K"}, {"OLIV 64-500","OLIVIA-64/500"}, {"OLIV 64-1K","OLIVIA-64/1K"}, {"OLIV 64-2K","OLIVIA-64/2K"},
	};
	auto it = m.find(n);
	return it == m.end() ? n : it->second;
}

// Modes that send no characters: fldigi's timing methods answer these at once.
bool sends_no_text(const std::string &mode, bool tx_timing)
{
	if (mode.compare(0, 5, "WEFAX") == 0 || mode == "SSB" || mode == "WWV" || mode == "ANALYSIS") return true;
	return tx_timing && (mode == "NAVTEX" || mode == "SITORB");
}

// ---- timings: fldigi's number_of_samples(), done with a spare modem -------------------
// Modem thread only (these run inside Host::post).

std::atomic<unsigned> timing_gen{0};   // a modem setting changed: the cache below is stale

bool samples_of(Host *h, const std::string &text, unsigned long long &n, int &rate)
{
	Err e;
	if (h->tx_samples(text, n, rate, e)) return true;
	fprintf(stderr, "simpledigi-engine: NBEMS: transmit timing: %s\n", e.message.c_str());
	return false;
}

std::string tx_timing(Host *h, const std::string &text)
{
	const std::string mode = h->mode_json(0)["mode"].str();
	unsigned long long n = 0;
	int rate = 1;
	if (text.empty() || sends_no_text(mode, true) || !samples_of(h, text, n, rate)) return "0:1:0.0";
	char b[96];
	snprintf(b, sizeof b, "%llu : %d : %.9f", n, rate, (double)n / rate);
	return b;
}

// One character's samples and the transmission's overhead, from the
// difference between 4 and 36 of them: right for the modes that send a
// character at a time and, to a thirty-second of a block, for those that
// send blocks (fldigi searched for the block size; the result is the same).
std::string char_timing(Host *h, int c)
{
	const std::string mode = h->mode_json(0)["mode"].str();
	if (sends_no_text(mode, false) || c < 0 || c > 255) return "0:1:0";
	unsigned long long a = 0, b = 0;
	int rate = 1;
	if (!samples_of(h, std::string(4, (char)c), a, rate) || !samples_of(h, std::string(36, (char)c), b, rate)) return "0:1:0";
	const unsigned long long ch = b > a ? (b - a) / 32 : 0;
	const unsigned long long over = a > 4 * ch ? a - 4 * ch : 0;
	char out[64];
	snprintf(out, sizeof out, "%5u:%6u:%6u", (unsigned)ch, (unsigned)rate, (unsigned)over);
	return out;
}

// Seconds a character, for all 256, eight to a line as fldigi writes them.
std::string char_rates(Host *h, unsigned gen)
{
	static std::map<std::string, std::string> cache;   // mode and settings generation -> answer
	const std::string mode = h->mode_json(0)["mode"].str();
	if (sends_no_text(mode, false)) return "0:1:0";
	const std::string key = mode + "#" + std::to_string(gen);
	auto it = cache.find(key);
	if (it != cache.end()) return it->second;
	std::string out;
	for (int m = 0; m < 32; m++) {
		for (int k = 0; k < 8; k++) {
			const int c = m * 8 + k;
			unsigned long long a = 0, b = 0;
			int rate = 1;
			if (!samples_of(h, std::string(2, (char)c), a, rate) || !samples_of(h, std::string(10, (char)c), b, rate)) return "0:1:0";
			char one[32];
			snprintf(one, sizeof one, k == 7 ? " %.8f\n" : k == 0 ? "%.8f," : " %.8f,", (b > a ? (double)(b - a) / 8 : 0.0) / rate);
			out += one;
		}
	}
	if (cache.size() > 64) cache.clear();
	cache[key] = out;
	return out;
}

std::string lower(std::string s) { for (char &c : s) c = (char)tolower((unsigned char)c); return s; }

// The NBEMS folder flmsg reads received messages from: fldigi's.
std::string nbems_dir()
{
#ifdef _WIN32
	const char *home = getenv("USERPROFILE");
	return std::string(home ? home : ".") + "\\NBEMS.files\\";
#else
	const char *home = getenv("HOME");
	return std::string(home ? home : ".") + "/.nbems/";
#endif
}

} // namespace

// ---- life ----------------------------------------------------------------------

Nbems::Nbems(Host &h, Engine e, bool v) : host(h), eng(std::move(e)), verbose(v) {}

Nbems::~Nbems() { close(); }

void Nbems::configure(bool want, int arq, int rpc)
{
	if (want == on && arq == arq_port && rpc == rpc_port) return;
	close_listeners();
	if (on && !want) {
		// Off: the programs already connected are cut off as well, or they
		// could go on asking for transmissions after the ports have closed.
		for (Arq &a : arqs) net::close(a.s);
		for (Rpc &r : rpcs) net::close(r.s);
		arqs.clear();
		rpcs.clear();
		drop_tx(0);
	}
	on = want;
	arq_port = arq;
	rpc_port = rpc;
	error.clear();
	if (on) open_listeners();
	publish_if_changed();
}

void Nbems::close()
{
	for (Arq &a : arqs) net::close(a.s);
	for (Rpc &r : rpcs) net::close(r.s);
	arqs.clear();
	rpcs.clear();
	close_listeners();
}

static std::chrono::steady_clock::time_point last_try;

bool Nbems::open_listeners()
{
	last_try = Clock::now();
	std::string why, err;
	if (arq_l == SOCK_NONE) {
		int p = arq_port;
		arq_l = net::listen_tcp("127.0.0.1", p, err);
		if (arq_l == SOCK_NONE) why = "ARQ port " + std::to_string(arq_port) + ": " + err;
		else net::set_nonblocking(arq_l, true);
	}
	if (rpc_l == SOCK_NONE) {
		int p = rpc_port;
		rpc_l = net::listen_tcp("127.0.0.1", p, err);
		if (rpc_l == SOCK_NONE) why += std::string(why.empty() ? "" : "; ") + "XML-RPC port " + std::to_string(rpc_port) + ": " + err;
		else net::set_nonblocking(rpc_l, true);
	}
	if (why.empty()) {
		if (!error.empty()) fprintf(stderr, "simpledigi-engine: NBEMS: listening on 127.0.0.1:%d (ARQ) and :%d (XML-RPC)\n", arq_port, rpc_port);
		error.clear();
		return true;
	}
	// fldigi (or another SimpleDigi) has the port: said once, tried again every RETRY_S.
	if (error != why) fprintf(stderr, "simpledigi-engine: NBEMS: cannot listen: %s (is fldigi running?)\n", why.c_str());
	error = why;
	return false;
}

void Nbems::close_listeners()
{
	if (arq_l != SOCK_NONE) net::close(arq_l);
	if (rpc_l != SOCK_NONE) net::close(rpc_l);
	arq_l = rpc_l = SOCK_NONE;
}

// ---- the select() loop ----------------------------------------------------------------

void Nbems::add_fds(fd_set &rd, fd_set &wr, sock_t &top)
{
	auto add = [&](sock_t s, fd_set &set) { FD_SET(s, &set); if (s > top) top = s; };
	if (arq_l != SOCK_NONE) add(arq_l, rd);
	if (rpc_l != SOCK_NONE) add(rpc_l, rd);
	for (Arq &a : arqs) { add(a.s, rd); if (!a.out.empty()) add(a.s, wr); }
	for (Rpc &r : rpcs) { add(r.s, rd); if (!r.out.empty()) add(r.s, wr); }
}

void Nbems::io(fd_set &rd, fd_set &wr)
{
	if (arq_l != SOCK_NONE && FD_ISSET(arq_l, &rd)) accept_arq();
	if (rpc_l != SOCK_NONE && FD_ISSET(rpc_l, &rd)) accept_rpc();
	for (Arq &a : arqs) {
		if (a.dead) continue;
		if (FD_ISSET(a.s, &rd)) read_arq(a);
		if (!a.dead && !a.out.empty() && FD_ISSET(a.s, &wr)) {
			int n = net::send_some(a.s, a.out.data(), (int)std::min<size_t>(a.out.size(), 65536));
			if (n > 0) { a.out.erase(0, (size_t)n); a.sent = Clock::now(); }
			else if (n == -1) a.dead = true;
		}
	}
	for (Rpc &r : rpcs) {
		if (r.dead) continue;
		if (FD_ISSET(r.s, &rd)) read_rpc(r);
		if (!r.dead && !r.out.empty() && FD_ISSET(r.s, &wr)) {
			int n = net::send_some(r.s, r.out.data(), (int)std::min<size_t>(r.out.size(), 65536));
			if (n > 0) r.out.erase(0, (size_t)n);
			else if (n == -1) r.dead = true;
		}
		// HTTP/1.0, or "Connection: close": the answer was the last thing on it.
		if (!r.dead && r.out.empty() && !r.waiting && !r.keep_alive) r.dead = true;
	}
}

void Nbems::tick()
{
	TxControl &t = host.tx;
	const auto now = Clock::now();
	if (on && (arq_l == SOCK_NONE || rpc_l == SOCK_NONE) && now - last_try > std::chrono::seconds(RETRY_S)) open_listeners();

	// A transmission ended. fldigi tells the ARQ program after every one (ACK,
	// trx.cxx), which is how flarq knows its frame has gone.
	const int st = t.state;
	if (last_state != TxControl::RX && st == TxControl::RX) {
		to_arq("\x06");
		if (t.abort || t.locked) { backlog.clear(); eot = auto_start = false; }
		else if (backlog.empty()) eot = auto_start = false;
		else if (!auto_start) { backlog.clear(); eot = false; }   // XML-RPC text left over: fldigi's ^r cleared it
	}
	last_state = st;
	feed_tx();
	// Text with nothing starting or running for it (text.add_tx and no
	// main.tx after it): given BACKLOG_STALE_S, then dropped, so that it
	// cannot go out with whatever transmission comes next, perhaps the
	// operator's own hours later.
	if (!backlog.empty() && t.state == TxControl::RX) {
		if (!backlog_idle) { backlog_idle = true; backlog_idle_at = now; }
		else if (now - backlog_idle_at > std::chrono::seconds(BACKLOG_STALE_S)) {
			drop_tx(0);
			note("A message program (flmsg, flamp or flarq) gave text to send but did not start a transmission for it within " +
			     std::to_string((int)BACKLOG_STALE_S) + " seconds: the text was dropped, so that it cannot go out with a later transmission.");
		}
	} else backlog_idle = false;

	for (Arq &a : arqs)
		if (!a.dead && a.out.empty() && now - a.sent > std::chrono::seconds(KEEPALIVE_S)) { a.out.assign(1, '\0'); }
	if (in_wrap && now - wrap_heard > std::chrono::seconds(WRAP_TIMEOUT_S)) {
		in_wrap = false;
		wrap.clear();
		note("An flmsg message stopped before its end: given up.");
	}

	// An answer lost on the way back (the event queue overflowed) must not
	// leave a program waiting for ever.
	for (Rpc &r : rpcs)
		if (r.waiting && !r.dead && now - r.asked > std::chrono::seconds(ANSWER_S)) {
			r.waiting = false;
			fault(r, -1, "SimpleDigi did not answer in time");
			while (!r.dead && !r.waiting && next_request(r)) {}
		}

	for (auto it = arqs.begin(); it != arqs.end();) {
		if (it->dead) { net::close(it->s); it = arqs.erase(it); if (verbose) fprintf(stderr, "NBEMS: ARQ program gone\n"); }
		else ++it;
	}
	for (auto it = rpcs.begin(); it != rpcs.end();) {
		if (it->dead) { net::close(it->s); it = rpcs.erase(it); }
		else ++it;
	}
	publish_if_changed();
}

// ---- ARQ socket ------------------------------------------------------------------------

void Nbems::accept_arq()
{
	for (;;) {
		sock_t s = accept(arq_l, 0, 0);
		if (s == SOCK_NONE) return;
		if (arqs.size() >= MAX_CLIENTS) { net::close(s); continue; }
		net::set_nonblocking(s, true);
		net::set_nodelay(s);
		Arq a;
		a.s = s;
		a.sent = Clock::now();
		arqs.push_back(a);
		if (verbose) fprintf(stderr, "NBEMS: an ARQ program connected\n");
	}
}

void Nbems::read_arq(Arq &a)
{
	std::string data;
	char buf[8192];
	for (;;) {
		int n = net::recv_some(a.s, buf, sizeof buf);
		if (n > 0) { data.append(buf, (size_t)n); if (data.size() > MAX_BACKLOG) break; continue; }
		if (n != -2) a.dead = true;
		break;
	}
	if (data.empty()) return;
	if (a.fresh) {
		a.fresh = false;
		if (looks_like_http(data)) {   // a web page's request: what follows the header would be transmitted
			fprintf(stderr, "simpledigi-engine: NBEMS: closed a connection to the ARQ port that began with an HTTP request (a web page?)\n");
			note_web();
			a.dead = true;
			return;
		}
	}
	std::string s = a.hold + data;
	a.hold.clear();
	// fldigi's parse_arqtext: the commands come out, the rest is text to send.
	for (;;) {
		const size_t b = s.find("<cmd>");
		if (b == std::string::npos) break;
		const size_t e = s.find("</cmd>", b);
		if (e == std::string::npos) {
			if (s.size() - b < 256) { a.hold = s.substr(b); s.erase(b); }   // its end is still on the way
			break;
		}
		const std::string cmd = s.substr(b + 5, e - b - 5);
		s.erase(b, e - b + 6);
		if (b == 0) while (!s.empty() && (s[0] == '\n' || s[0] == '\r')) s.erase(0, 1);
		arq_command(cmd);
	}
	if (!s.empty()) add_tx(s, true, false);
}

void Nbems::arq_command(const std::string &cmd)
{
	if (verbose) fprintf(stderr, "NBEMS: ARQ command %s\n", cmd.c_str());
	auto inner = [&cmd](const char *tag, std::string &out) {
		const std::string open = std::string("<") + tag + ">", close = std::string("</") + tag + ">";
		const size_t b = cmd.find(open), e = cmd.find(close);
		if (b == std::string::npos || e == std::string::npos || e < b) return false;
		out = cmd.substr(b + open.size(), e - b - open.size());
		return true;
	};
	std::string v;
	Host *h = &host;
	if (cmd == "abort") {
		stop_tx(false);   // fldigi's AbortARQ: the text goes, and with it the transmission
	} else if (cmd == "server" || cmd == "client" || cmd == "normal") {
		// PSKmail's: not for flmsg, flamp or flarq.
	} else if (inner("mode", v)) {
		if (v.compare(0, 7, "XMTTUNE") == 0 || v.compare(0, 7, "PTTTUNE") == 0) {
			note("A program asked for PSKmail's timed tune, which SimpleDigi does not do.");
			to_arq("\x02");
			return;
		}
		const std::string name = from_pskmail(v);
		const int id = ARQ_MODE_ID;
		host.post([h, name, id] {
			Err e;
			if (h->mode_json(0)["mode"].str() != name && !h->set_mode(0, name, e))
				fprintf(stderr, "simpledigi-engine: NBEMS: mode %s: %s\n", name.c_str(), e.message.c_str());
			h->emit(Event::reply(id, Json::object()));   // then STX to the ARQ program, as fldigi
		});
	} else if (inner("rsid", v) || inner("txrsid", v)) {
		const std::string key = cmd.find("<txrsid>") != std::string::npos ? "modem.TransmitRSid" : "modem.rsid";
		if (v != "ON" && v != "OFF") return;
		const bool b = v == "ON";
		host.post([h, key, b] { Err e; h->set_setting(key, Json(b), e); });
	}
}

void Nbems::to_arq(const std::string &bytes)
{
	for (Arq &a : arqs) {
		if (a.dead) continue;
		a.out += bytes;
		if (a.out.size() > MAX_OUT) a.dead = true;   // not reading: it would only fall further behind
	}
}

// ---- received text ---------------------------------------------------------------------

void Nbems::rx_bytes(const std::string &raw)
{
	if (!on || raw.empty()) return;
	to_arq(raw);
	rx_data += raw;
	if (rx_data.size() > RX_DATA_MAX) rx_data.erase(0, rx_data.size() - RX_DATA_MAX);
	for (unsigned char c : raw) extract(c);
}

// fldigi's rx_extract_add, the part for flmsg: from [WRAP:beg] to [WRAP:end].
void Nbems::extract(unsigned char c)
{
	if (c == 0) return;
	window += (char)c;
	if (window.size() > 64) window.erase(0, window.size() - 64);
	if (!in_wrap) {
		if (window.find("[WRAP:beg]") != std::string::npos) {
			in_wrap = true;
			wrap = "[WRAP:beg]";
			wrap_heard = Clock::now();
		}
		return;
	}
	wrap += (char)c;
	wrap_heard = Clock::now();
	if (wrap.size() > WRAP_MAX) { in_wrap = false; wrap.clear(); window.clear(); return; }
	if (window.find("[WRAP:end]") != std::string::npos) {
		wrap_done();
		in_wrap = false;
		wrap.clear();
		window.clear();
	}
}

void Nbems::wrap_done()
{
	if (flmsg_online()) {
		// Messages flmsg has not fetched: kept up to FLMSG_DATA_MAX, then the
		// oldest go (flmsg takes them as a whole, at its next look).
		if (flmsg_data.size() + wrap.size() > FLMSG_DATA_MAX) {
			flmsg_data.clear();
			note("Received flmsg messages that flmsg did not collect were dropped to make room.");
		}
		flmsg_data += wrap;
		note("Received an flmsg message and handed it to flmsg.", false);
		return;
	}
	// flmsg is not running: where fldigi puts it, for flmsg to open.
	char stamp[32];
	time_t now = time(0);
	struct tm tmv;
#ifdef _WIN32
	gmtime_s(&tmv, &now);
#else
#ifdef _WIN32
	gmtime_s(&tmv, &now);
#else
	gmtime_r(&now, &tmv);
#endif
#endif
	strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", &tmv);
	const std::string dir = nbems_dir() + "WRAP" + (char)std::filesystem::path::preferred_separator + "recv";
	std::error_code ec;
	std::filesystem::create_directories(dir, ec);
	// Two messages in one second: the second gets -2, and so on. Never one written over another.
	std::string path;
	for (int n = 1; n < 1000; n++) {
		path = dir + (char)std::filesystem::path::preferred_separator + "extract-" + stamp + (n > 1 ? "-" + std::to_string(n) : std::string()) + ".wrap";
		if (!std::filesystem::exists(path, ec)) break;
	}
	std::ofstream f(path, std::ios::binary);
	if (f) f << wrap;
	if (f && f.good()) note("Received an flmsg message; flmsg was not running, so it was saved to " + path + ".", false);
	else note("Received an flmsg message, but it could not be saved to " + path + ".");
}

bool Nbems::flmsg_online() const
{
	return flmsg_seen.time_since_epoch().count() != 0 && Clock::now() - flmsg_seen < std::chrono::seconds(FLMSG_ONLINE_S);
}

void Nbems::mode(const std::string &name) { cur_mode = name; }
void Nbems::squelch(bool open) { squelch_open = open; }
void Nbems::modem_settings_changed() { timing_gen++; }

// ---- transmit --------------------------------------------------------------------------

void Nbems::add_tx(const std::string &text, bool from_arq, bool queue_mode)
{
	TxControl &t = host.tx;
	if (!on) return;
	std::string s = text;
	bool end = from_arq || queue_mode;
	if (!from_arq) {
		// fldigi's transmit text: ^r (or ^R) ends the transmission there; what follows it is dropped.
		size_t cut = std::min(s.find("^r"), s.find("^R"));
		if (cut != std::string::npos) { s.erase(cut); end = true; }
	}
	s.erase(std::remove(s.begin(), s.end(), '\0'), s.end());
	if (verbose) fprintf(stderr, "NBEMS: %zu bytes to send (%s)%s\n", s.size(), from_arq ? "ARQ" : queue_mode ? "text.add_tx_queu" : "text.add_tx", end ? ", then receive" : "");
	if (t.locked) {
		drop_tx(0);
		note("A message program (flmsg, flamp or flarq) gave text to send, but transmit is locked, so it was dropped. Unlock transmit in SimpleDigi first.");
		return;
	}
	if (backlog.size() + s.size() > MAX_BACKLOG) {
		note("A message program gave more text to send than SimpleDigi holds (4 MB): dropped.");
		return;
	}
	backlog += s;
	if (from_arq) auto_start = true;
	if (end) eot = true;
	feed_tx();
}

bool Nbems::start_tx(bool tune)
{
	TxControl &t = host.tx;
	if (!on) return false;
	if (t.locked) {
		drop_tx(0);
		note("A message program (flmsg, flamp or flarq) asked to transmit, but transmit is locked. Unlock transmit in SimpleDigi first.");
		return false;
	}
	if (t.state != TxControl::RX) return true;   // already transmitting: fldigi's main.tx does nothing then
	std::string why;
	if (!eng.start(tune, !tune && eot, why)) {
		drop_tx(0);
		note(why == "no_radio" ? "A message program asked to transmit, but no radio is connected." :
		     "A message program asked to transmit, but the transmission could not start (" + why + ").");
		return false;
	}
	if (verbose) fprintf(stderr, "NBEMS: %s started%s\n", tune ? "tune" : "transmission", !tune && eot ? ", ends when the text has gone" : "");
	if (!tune) feed_tx();
	return true;
}

void Nbems::stop_tx(bool abort)
{
	TxControl &t = host.tx;
	if (t.state != TxControl::RX) {
		if (abort) t.abort_with("aborted");
		else t.request_stop(false);
	}
	drop_tx(0);
}

void Nbems::stopped()
{
	if (!backlog.empty()) note("The transmission was stopped: the rest of the text a message program gave to send was dropped.", false);
	drop_tx(0);
}

void Nbems::drop_tx(const char *)
{
	backlog.clear();
	eot = auto_start = false;
}

// The text waiting goes into the transmit queue as the queue empties; the
// transmission that is ours to end ends when it has all gone.
void Nbems::feed_tx()
{
	TxControl &t = host.tx;
	if (t.locked) {
		if (!backlog.empty()) {
			drop_tx(0);
			note("Transmit was locked: the text a message program gave to send was dropped.");
		}
		return;
	}
	const int st = t.state;
	if (st == TxControl::RX) {
		if (auto_start && !backlog.empty()) start_tx(false);   // ARQ text starts its own transmission
		return;
	}
	if (t.kind() != TxControl::TX) return;                          // a tune: the text waits for its end
	if (t.ending || t.abort || t.stop != TxControl::STOP_NONE) return;   // too late for this one; ARQ text starts the next
	while (!backlog.empty() && t.queued_text() < (size_t)FEED_TARGET) {
		const size_t k = std::min<size_t>(backlog.size(), FEED_TARGET);
		size_t q = 0;
		bool ending = false;
		if (!t.add_text(backlog.substr(0, k), q, ending)) break;
		backlog.erase(0, k);
	}
	if (eot && backlog.empty()) t.stop_when_empty = true;
}

// ---- XML-RPC ---------------------------------------------------------------------------

void Nbems::accept_rpc()
{
	for (;;) {
		sock_t s = accept(rpc_l, 0, 0);
		if (s == SOCK_NONE) return;
		if (rpcs.size() >= MAX_CLIENTS) { net::close(s); continue; }
		net::set_nonblocking(s, true);
		net::set_nodelay(s);
		Rpc r;
		r.s = s;
		r.id = next_rpc_id--;
		if (next_rpc_id < -1000000000) next_rpc_id = FIRST_RPC_ID;
		r.heard = Clock::now();
		rpcs.push_back(r);
	}
}

Nbems::Rpc *Nbems::rpc_by_id(int id)
{
	for (Rpc &r : rpcs) if (r.id == id && !r.dead) return &r;
	return 0;
}

void Nbems::read_rpc(Rpc &r)
{
	char buf[16384];
	for (;;) {
		int n = net::recv_some(r.s, buf, sizeof buf);
		if (n > 0) { r.in.append(buf, (size_t)n); if (r.in.size() > (size_t)MAX_BODY + MAX_HEADER) { r.dead = true; return; } continue; }
		if (n != -2) r.dead = true;   // closed: whatever it asked last is answered to nobody
		break;
	}
	r.heard = Clock::now();
	if (r.refused) { r.in.clear(); return; }   // closed once the 403 has gone
	while (!r.dead && !r.waiting && next_request(r)) {}
}

bool Nbems::next_request(Rpc &r)
{
	const size_t he = r.in.find("\r\n\r\n");
	if (he == std::string::npos) {
		if (r.in.size() > MAX_HEADER) r.dead = true;
		return false;
	}
	const std::string header = r.in.substr(0, he);
	long len = -1;
	std::string conn, origin, ctype;
	bool has_origin = false;
	size_t at = 0;
	while (at < header.size()) {
		size_t e = header.find("\r\n", at);
		if (e == std::string::npos) e = header.size();
		const std::string line = header.substr(at, e - at);
		const size_t colon = line.find(':');
		if (colon != std::string::npos) {
			const std::string name = lower(line.substr(0, colon));
			std::string val = line.substr(colon + 1);
			while (!val.empty() && (val[0] == ' ' || val[0] == '\t')) val.erase(0, 1);
			if (name == "content-length") len = strtol(val.c_str(), 0, 10);
			else if (name == "connection") conn = lower(val);
			else if (name == "origin") { has_origin = true; origin = val; }
			else if (name == "content-type") ctype = lower(val);
		}
		at = e + 2;
	}
	// A web page in a browser on this computer may send requests here.
	// Browsers send Origin with every POST; the content types a page can
	// send without the browser asking first are not XML. flmsg, flamp and
	// fldigi's other clients send text/xml and no Origin.
	if (has_origin || (!ctype.empty() && ctype.find("xml") == std::string::npos)) {
		fprintf(stderr, "simpledigi-engine: NBEMS: refused an XML-RPC request from %s (a web page?); programs must send Content-Type: text/xml\n",
			has_origin ? ("Origin " + origin.substr(0, 100)).c_str() : ("content type " + ctype.substr(0, 100)).c_str());
		note_web();
		r.refused = true;
		r.in.clear();
		r.keep_alive = false;
		r.out += "HTTP/1.1 403 Forbidden\r\nServer: SimpleDigi\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
		return false;
	}
	if (len < 0 || len > MAX_BODY) { r.dead = true; return false; }
	if (r.in.size() < he + 4 + (size_t)len) return false;
	const std::string body = r.in.substr(he + 4, (size_t)len);
	r.in.erase(0, he + 4 + (size_t)len);
	const bool http10 = header.find("HTTP/1.0") != std::string::npos;
	r.keep_alive = http10 ? conn.compare(0, 10, "keep-alive") == 0 : conn.compare(0, 5, "close") != 0;

	// <methodCall><methodName>NAME</methodName><params><param><value>...</value></param>...</params></methodCall>
	const size_t mb = body.find("<methodName>"), me = body.find("</methodName>");
	if (mb == std::string::npos || me == std::string::npos || me < mb) { fault(r, -1, "not an XML-RPC call"); return true; }
	std::string method = body.substr(mb + 12, me - mb - 12);
	method.erase(0, method.find_first_not_of(" \t\r\n"));
	method.erase(method.find_last_not_of(" \t\r\n") + 1);
	std::vector<Param> params;
	size_t p = me;
	for (;;) {
		const size_t pb = body.find("<param>", p);
		if (pb == std::string::npos) break;
		const size_t vb = body.find("<value>", pb);
		if (vb == std::string::npos) break;
		size_t q = vb + 7;
		Param one;
		size_t k = q;
		while (k < body.size() && isspace((unsigned char)body[k])) k++;
		size_t ve;
		if (body.compare(k, 8, "</value>") == 0) {   // an untyped string of spaces, or empty
			one.t = Param::STR;
			one.s = body.substr(q, k - q);
			ve = k;
		} else if (k < body.size() && body[k] == '<') {
			const size_t te = body.find('>', k);
			if (te == std::string::npos) break;
			std::string tag = body.substr(k + 1, te - k - 1);
			if (!tag.empty() && tag.back() == '/') {   // <nil/>
				one.t = Param::NIL;
				ve = body.find("</value>", te);
			} else {
				const std::string close = "</" + tag + ">";
				const size_t ce = body.find(close, te);
				if (ce == std::string::npos) break;
				const std::string inner = body.substr(te + 1, ce - te - 1);
				if (tag == "string") { one.t = Param::STR; one.s = xml_unescape(inner); }
				else if (tag == "i4" || tag == "int") { one.t = Param::INT; one.n = (double)strtol(inner.c_str(), 0, 10); one.s = inner; }
				else if (tag == "boolean") { one.t = Param::BOOL; one.n = strtol(inner.c_str(), 0, 10) != 0; one.s = inner; }
				else if (tag == "double") { one.t = Param::DBL; one.n = strtod(inner.c_str(), 0); one.s = inner; }
				else if (tag == "base64") {
					std::string clean;
					for (char c : inner) if (!isspace((unsigned char)c)) clean += c;
					std::vector<unsigned char> bytes;
					if (!ws::base64_decode(clean, bytes)) { fault(r, -1, "bad base64"); return true; }
					one.t = Param::B64;
					one.s.assign(bytes.begin(), bytes.end());
				} else { fault(r, -1, "values of type " + tag + " are not taken here"); return true; }
				ve = body.find("</value>", ce);
			}
		} else {   // an untyped string
			one.t = Param::STR;
			ve = body.find("</value>", q);
			if (ve == std::string::npos) break;
			one.s = xml_unescape(body.substr(q, ve - q));
		}
		if (ve == std::string::npos) break;
		params.push_back(one);
		p = ve + 8;
	}
	call(r, method, params);
	return true;
}

void Nbems::answer(Rpc &r, const std::string &value_xml)
{
	const std::string body = "<?xml version=\"1.0\"?>\r\n<methodResponse><params><param>\r\n\t" + value_xml + "\r\n</param></params></methodResponse>\r\n";
	r.out += "HTTP/1.1 200 OK\r\nServer: SimpleDigi\r\nContent-Type: text/xml\r\nContent-length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
	if (r.out.size() > MAX_OUT) r.dead = true;
}

void Nbems::fault(Rpc &r, int code, const std::string &msg)
{
	if (verbose) fprintf(stderr, "NBEMS: fault: %s\n", msg.c_str());
	const std::string body = "<?xml version=\"1.0\"?>\r\n<methodResponse><fault>\r\n\t<value><struct><member><name>faultCode</name>" + x_int(code) +
		"</member><member><name>faultString</name>" + x_str(msg) + "</member></struct></value>\r\n</fault></methodResponse>\r\n";
	r.out += "HTTP/1.1 200 OK\r\nServer: SimpleDigi\r\nContent-Type: text/xml\r\nContent-length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
	if (r.out.size() > MAX_OUT) r.dead = true;   // not reading: it would only fall further behind
}

// The answer needs the modem thread (the settings, the modem): handed over
// there, and the connection waits for it (Event::REPLY with its id, reply()).
void Nbems::post_answer(Rpc &r, std::function<Json()> work)
{
	r.waiting = true;
	r.asked = Clock::now();
	Host *h = &host;
	const int id = r.id;
	const unsigned ask = ++r.ask;
	host.post([h, id, ask, work] {
		Json j = work();
		j["_ask"] = (double)ask;
		h->emit(Event::reply(id, j));
	});
}

void Nbems::reply(int id, const Json &j)
{
	if (id == ARQ_MODE_ID) { to_arq("\x02"); return; }
	Rpc *r = rpc_by_id(id);
	if (!r) return;   // it went meanwhile
	// The answer to a request given up on (ANSWER_S) comes late: the program
	// had its fault for that one, and this is not the answer to the next.
	if (!r->waiting || (unsigned)j["_ask"].num() != r->ask) return;
	r->waiting = false;
	if (j.has("fault")) fault(*r, -1, j["fault"].str());
	else answer(*r, j["value"].str());
	while (!r->dead && !r->waiting && next_request(*r)) {}
}

void Nbems::call(Rpc &r, const std::string &m, const std::vector<Param> &p)
{
	TxControl &t = host.tx;
	Host *h = &host;
	const std::string a0 = p.empty() ? std::string() : p[0].s;   // a string, or base64's bytes
	const bool b0 = !p.empty() && (p[0].t == Param::BOOL || p[0].t == Param::INT || p[0].t == Param::DBL ? p[0].n != 0 : a0 == "1" || lower(a0) == "true");
	if (verbose) fprintf(stderr, "NBEMS: %s%s%s\n", m.c_str(), p.empty() ? "" : " ", a0.substr(0, 60).c_str());

	if (m == "fldigi.version") return answer(r, x_str(FLDIGI_VERSION));
	if (m == "io.in_use") return answer(r, x_str("ARQ"));
	if (m == "io.enable_arq") return answer(r, x_nil());
	if (m == "io.enable_kiss") return answer(r, x_nil());   // there is no KISS: the ARQ socket stays

	// flmsg calls these every few seconds while it runs.
	if (m == "main.flmsg_online") { flmsg_seen = Clock::now(); return answer(r, x_nil()); }
	if (m == "main.flmsg_available") { flmsg_seen = Clock::now(); return answer(r, x_int((long)flmsg_data.size())); }
	if (m == "main.flmsg_transfer") {
		flmsg_seen = Clock::now();
		const std::string s = flmsg_data;
		flmsg_data.clear();
		return answer(r, x_str(s));
	}
	if (m == "main.flmsg_squelch") { flmsg_seen = Clock::now(); return answer(r, x_bool(squelch_open)); }

	if (m == "main.get_rsid" || m == "main.get_txid") {
		const std::string key = m == "main.get_rsid" ? "modem.rsid" : "modem.TransmitRSid";
		return post_answer(r, [key] { Json v; settings::get(key, v); return value(x_bool(v.boolean())); });
	}
	if (m == "main.set_rsid" || m == "main.set_txid") {
		const std::string key = m == "main.set_rsid" ? "modem.rsid" : "modem.TransmitRSid";
		const bool b = b0;
		return post_answer(r, [h, key, b] {
			Json v;
			settings::get(key, v);
			Err e;
			if (v.boolean() != b && !h->set_setting(key, Json(b), e)) fprintf(stderr, "simpledigi-engine: NBEMS: %s: %s\n", key.c_str(), e.message.c_str());
			return value(x_bool(v.boolean()));   // as fldigi: what it was
		});
	}
	if (m == "main.get_trx_state") {
		const int st = t.state;
		return answer(r, x_str(st == TxControl::RX ? "RX" : "TX"));
	}
	if (m == "main.tx") { start_tx(false); return answer(r, x_nil()); }
	if (m == "main.tune") { start_tx(true); return answer(r, x_nil()); }
	if (m == "main.rx") { stop_tx(false); return answer(r, x_nil()); }
	if (m == "main.abort") { stop_tx(true); return answer(r, x_nil()); }
	if (m == "main.get_tx_timing") { const std::string text = a0; return post_answer(r, [h, text] { return value(x_str(tx_timing(h, text))); }); }
	if (m == "main.get_char_timing") {
		int c = -1;
		if (sscanf(a0.c_str(), "%d", &c) != 1) return answer(r, x_str("0:1:0"));
		return post_answer(r, [h, c] { return value(x_str(char_timing(h, c))); });
	}
	if (m == "main.get_char_rates") { const unsigned gen = timing_gen; return post_answer(r, [h, gen] { return value(x_str(char_rates(h, gen))); }); }

	if (m == "modem.get_name") return answer(r, x_str(cur_mode));
	if (m == "modem.get_names" || m == "modem.get_io_names") {
		std::vector<std::string> names;
		for (const std::string &n : Host::mode_names())
			if (m == "modem.get_names" || io_modes().count(n)) names.push_back(n);
		return answer(r, x_array(names));
	}
	if (m == "modem.set_by_name") {
		const std::string name = a0;
		return post_answer(r, [h, name] {
			const std::string was = h->mode_json(0)["mode"].str();
			Err e;
			if (was == name || h->set_mode(0, name, e)) return value(x_str(was));
			if (e.code == "unknown_mode") return value(x_str("No such modem"));   // fldigi's answer
			return failure(e.message);
		});
	}
	if (m == "rx.get_data") {
		const std::string s = rx_data;
		rx_data.clear();
		return answer(r, x_b64(s));
	}
	if (m == "text.add_tx") { add_tx(a0, false, false); return answer(r, x_nil()); }
	if (m == "text.add_tx_queu") { add_tx(a0, false, true); return answer(r, x_nil()); }
	if (m == "text.clear_tx") {
		drop_tx(0);
		if (t.state == TxControl::RX) t.clear_text();
		return answer(r, x_nil());
	}
	if (m == "text.clear_rx") return answer(r, x_nil());   // SimpleDigi's received text stays on screen
	if (m == "system.listMethods") {
		return answer(r, x_array({ "fldigi.version", "io.enable_arq", "io.enable_kiss", "io.in_use", "main.abort", "main.flmsg_available",
			"main.flmsg_online", "main.flmsg_squelch", "main.flmsg_transfer", "main.get_char_rates", "main.get_char_timing", "main.get_rsid",
			"main.get_trx_state", "main.get_tx_timing", "main.get_txid", "main.rx", "main.set_rsid", "main.set_txid", "main.tune", "main.tx",
			"modem.get_io_names", "modem.get_name", "modem.get_names", "modem.set_by_name", "rx.get_data", "text.add_tx", "text.add_tx_queu",
			"text.clear_rx", "text.clear_tx", "system.listMethods" }));
	}
	fault(r, -1, m + ": SimpleDigi does not have this fldigi method");
}

// ---- the "nbems" event -----------------------------------------------------------------

void Nbems::note_web()
{
	if (web_noted) return;   // once: a page may keep trying
	web_noted = true;
	note("Something that looks like a web page tried to use the NBEMS ports (flmsg, flamp, flarq) and was refused. "
	     "If it was your own script, send XML-RPC with Content-Type: text/xml and no Origin header.");
}

void Nbems::note(const std::string &text, bool problem)
{
	note_text = text;
	note_problem = problem;
	note_ms = wall_ms();
	fprintf(stderr, "simpledigi-engine: NBEMS: %s\n", text.c_str());
	publish_if_changed();
}

Json Nbems::json() const
{
	Json j = Json::object();
	j["enabled"] = on;
	j["listening"] = on && arq_l != SOCK_NONE && rpc_l != SOCK_NONE;
	j["arqPort"] = arq_port;
	j["xmlrpcPort"] = rpc_port;
	if (!error.empty()) j["error"] = error;
	j["arqClients"] = (int)arqs.size();
	j["xmlrpcClients"] = (int)rpcs.size();
	j["flmsgOnline"] = flmsg_online();
	if (!note_text.empty()) {
		j["note"] = note_text;
		j["noteTimeMs"] = note_ms;
		j["noteIsProblem"] = note_problem;
	}
	return j;
}

void Nbems::publish_if_changed()
{
	const Json j = json();
	const std::string s = j.dump();
	if (s == published) return;
	published = s;
	if (eng.publish) eng.publish(j);
}
