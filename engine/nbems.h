// nbems.h -- flmsg, flamp and flarq (the NBEMS programs) talk to SimpleDigi
// as they talk to fldigi: the ARQ socket (fldigi's port 7322) and the part of
// fldigi's XML-RPC interface (port 7362) those three programs call.
//
// It lives on the network thread, in the server's select() loop, beside the
// WebSocket clients. It is off by default (engine.nbems) and listens on
// 127.0.0.1 only: XML-RPC has no authentication, and the ARQ socket can key
// the transmitter. A web page in a browser on this computer can also send
// requests to 127.0.0.1, so a request with an Origin header (every browser
// sends one with a POST) or a content type other than XML is refused, and
// a connection to the ARQ port that opens with an HTTP request is closed.
// Switching it off closes the programs' connections as well as the ports.
//
// Transmitting: it asks as a client would, through TxControl, for the client
// that holds transmit (tx.unlock). While transmit is locked, nothing these
// programs send is transmitted, and what they asked for is dropped, not kept
// for later; the "nbems" event says so. Every rule of a transmission (time
// limit, watchdogs, the holder going away) holds as for any other. Text that
// waits with nothing transmitting is dropped after BACKLOG_STALE_S, so that
// it cannot go out with some later transmission; tx.stop drops it too.
//
// What it is told by the server: decoder 0's received bytes (rx_bytes), its
// mode and squelch, the replies to work it handed to the modem thread
// (reply). What it tells: the "nbems" event (state through publish).
#ifndef SIMPLEDIGI_NBEMS_H
#define SIMPLEDIGI_NBEMS_H
#include "net.h"
#include <chrono>
#include <functional>
#include <list>
#include <map>
#include <string>
#include <vector>
#include "json.h"

class Host;

class Nbems {
public:
	// Supplied by the server.
	struct Engine {
		// Starts a transmission (tune: a tune carrier) for the client that
		// holds transmit, as tx.start would. when_empty: it ends when the
		// text queue is empty. False, with the word of docs/PROTOCOL.md, when
		// it may not start.
		std::function<bool(bool tune, bool when_empty, std::string &why)> start;
		// The "nbems" event, to every client and into the state snapshot.
		std::function<void(const Json &)> publish;
	};

	// The fldigi version whose interface this follows (fldigi.version).
	static constexpr const char *FLDIGI_VERSION = "4.2.13";
	enum { ARQ_PORT = 7322, XMLRPC_PORT = 7362 };

	Nbems(Host &h, Engine e, bool verbose);
	~Nbems();

	// engine.nbems and the two ports: opens or closes the listeners. Again
	// with the same values changes nothing.
	void configure(bool on, int arq_port, int xmlrpc_port);
	void close();
	// The operator's tx.stop: text these programs gave that is still waiting
	// is dropped, so that it does not start the next transmission at once.
	void stopped();

	// The server's select() loop: what to watch, what happened, and once a
	// turn whatever has to happen by itself (keep-alives, the transmit queue).
	void add_fds(fd_set &rd, fd_set &wr, sock_t &top);
	void io(fd_set &rd, fd_set &wr);
	void tick();

	// From the server's events.
	void rx_bytes(const std::string &raw);   // decoder 0's received text, the bytes as the modem gave them
	void mode(const std::string &name);      // decoder 0's mode
	void squelch(bool open);                 // decoder 0's squelch
	void modem_settings_changed();           // a modem.* setting changed: timings made before are stale
	// An Event::REPLY for an id of ours (ours(id)): the answer to work handed
	// to the modem thread. Json: {"value": XML-RPC value} or {"fault": text}.
	static bool ours(int id) { return id <= ARQ_MODE_ID; }
	void reply(int id, const Json &j);

	Json json() const;

private:
	enum { ARQ_MODE_ID = -999, FIRST_RPC_ID = -1000, MAX_CLIENTS = 8 };
	enum { BACKLOG_STALE_S = 10 };   // text waiting this long with nothing transmitting is dropped
	struct Arq {
		sock_t s = SOCK_NONE;
		std::string out;        // bytes waiting for the program
		std::string hold;       // a "<cmd>" whose "</cmd>" has not arrived yet
		std::chrono::steady_clock::time_point sent;
		bool fresh = true;      // nothing has arrived on it yet
		bool dead = false;
	};
	struct Rpc {
		sock_t s = SOCK_NONE;
		int id = 0;             // an id of ours: the answer from the modem thread comes back with it
		std::string in, out;
		bool waiting = false;   // a request is with the modem thread
		bool keep_alive = true;
		bool refused = false;   // a request from a web page: answered 403, what follows is ignored, then it closes
		bool dead = false;
		std::chrono::steady_clock::time_point heard;
		std::chrono::steady_clock::time_point asked;   // when the request now with the modem thread went there
		unsigned ask = 0;       // number of that request: an answer to an earlier one, given up on, is dropped
	};
	struct Param {
		enum Type { STR, INT, BOOL, DBL, B64, NIL } t = NIL;
		std::string s;          // a string, or the bytes of base64
		double n = 0;
	};

	// listeners
	bool open_listeners();
	void close_listeners();
	void accept_arq();
	void accept_rpc();

	// ARQ socket
	void read_arq(Arq &a);
	void arq_text(std::string text);
	void arq_command(const std::string &cmd);
	void to_arq(const std::string &bytes);

	// XML-RPC
	void read_rpc(Rpc &r);
	bool next_request(Rpc &r);   // one complete request in r.in: handled; false: wait for more
	void call(Rpc &r, const std::string &method, const std::vector<Param> &params);
	void answer(Rpc &r, const std::string &value_xml);
	void fault(Rpc &r, int code, const std::string &msg);
	void post_answer(Rpc &r, std::function<Json()> work);   // work runs on the modem thread
	Rpc *rpc_by_id(int id);

	// transmit
	void add_tx(const std::string &text, bool from_arq, bool queue_mode);
	bool start_tx(bool tune);
	void stop_tx(bool abort);
	void feed_tx();
	void drop_tx(const char *why);

	// received text for flmsg
	void extract(unsigned char c);
	void wrap_done();

	void note(const std::string &text, bool problem = true);   // problem: something did not happen that was asked for
	void note_web();            // a web page's request was refused (said once)
	void publish_if_changed();

	Host &host;
	Engine eng;
	bool verbose;
	bool on = false;
	int arq_port = ARQ_PORT, rpc_port = XMLRPC_PORT;
	std::string error;          // why the listeners are not open
	sock_t arq_l = SOCK_NONE, rpc_l = SOCK_NONE;
	std::list<Arq> arqs;
	std::list<Rpc> rpcs;
	int next_rpc_id = FIRST_RPC_ID;

	std::string cur_mode;
	bool squelch_open = false;

	// The text these programs gave to send, not yet in the transmit queue
	// (TxControl's holds 16000 bytes; a flamp file can be more).
	std::string backlog;
	bool backlog_idle = false;  // it waits with nothing starting or running ...
	std::chrono::steady_clock::time_point backlog_idle_at;   // ... since then
	bool auto_start = false;    // from the ARQ socket: a transmission starts whenever text waits
	bool eot = false;           // the transmission ends when the text has been sent (^r, ARQ, text.add_tx_queu)
	int last_state = 0;         // TxControl state at the last tick

	// received text
	std::string rx_data;        // since the last rx.get_data
	std::string window;         // the last 64 bytes, for the [WRAP:...] tags
	std::string wrap;           // a wrapped flmsg message being received
	bool in_wrap = false;
	std::chrono::steady_clock::time_point wrap_heard;
	std::string flmsg_data;     // received messages waiting for flmsg (main.flmsg_transfer)
	std::chrono::steady_clock::time_point flmsg_seen;   // flmsg's last call; online for 5 s after it
	bool flmsg_online() const;

	bool web_noted = false;     // the note about a request from a web page has been given
	std::string note_text;
	double note_ms = 0;
	bool note_problem = false;
	std::string published;      // the last "nbems" event, as written
};
#endif
