// simpledigi-engine -- the modem engine process. No UI: clients connect over
// a WebSocket (docs/PROTOCOL.md).
//
//   simpledigi-engine [--config FILE] [--port N] [--bind loopback|lan|ADDRESS] [--verbose]
//
// --port and --bind override the settings file for this run and are not saved.
// --port 0 takes any free port; the first line on stdout says which.
#include "net.h"
#include "server.h"
#include "host.h"
#include "settings.h"

#include <atomic>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>

static std::atomic<bool> stop_flag{false};
static void on_signal(int) { stop_flag = true; }

// The engine is crashing. If it has keyed the radio, unkey it (one send() of
// a frame made in advance, and a shutdown() of the socket: both are allowed
// in a signal handler), then let the crash go on as it would have.
static void on_crash(int sig)
{
	tci_emergency_unkey();
	signal(sig, SIG_DFL);
	raise(sig);
}

int main(int argc, char **argv)
{
	std::string config = settings::default_path(), bind;
	int port = -1;
	bool verbose = false;
	for (int i = 1; i < argc; i++) {
		std::string a = argv[i];
		if (a == "--config" && i + 1 < argc) config = argv[++i];
		else if (a == "--port" && i + 1 < argc) port = atoi(argv[++i]);
		else if (a == "--bind" && i + 1 < argc) bind = argv[++i];
		else if (a == "--verbose" || a == "-v") verbose = true;
		else if (a == "--version") { printf("simpledigi-engine %s, protocol %d\n", SIMPLEDIGI_ENGINE_VERSION, SIMPLEDIGI_PROTOCOL_VERSION); return 0; }
		else {
			fprintf(a == "--help" || a == "-h" ? stdout : stderr,
				"usage: simpledigi-engine [--config FILE] [--port N] [--bind loopback|lan|ADDRESS] [--verbose]\n"
				"settings file: %s\n", settings::default_path().c_str());
			return a == "--help" || a == "-h" ? 0 : 2;
		}
	}

	net::init();
	// Code copied from fldigi calls exit() in a few places (WEFAX does when its
	// picture state makes no sense). Whatever ends the process: unkey first.
	atexit(tci_emergency_unkey);
	signal(SIGINT, on_signal);
	signal(SIGTERM, on_signal);
	signal(SIGSEGV, on_crash);
	signal(SIGABRT, on_crash);   // also what an uncaught C++ exception ends in
	signal(SIGFPE, on_crash);
	signal(SIGILL, on_crash);
#ifdef SIGBUS
	signal(SIGBUS, on_crash);
#endif
#ifdef SIGHUP
	signal(SIGHUP, on_signal);   // the terminal it was started from closed: stop cleanly
#endif
#ifdef SIGPIPE
	signal(SIGPIPE, SIG_IGN);
#endif

	EventQueue events;
	Host host(events, config, verbose);
	std::string err;
	if (!host.start(err)) {
		fprintf(stderr, "simpledigi-engine: %s\n", err.c_str());
		return 1;
	}

	ServerOptions opt;
	opt.verbose = verbose;
	opt.port = port >= 0 ? port : host.startup().port;
	if (bind.empty()) bind = host.startup().bind;
	opt.bind = bind == "loopback" ? "127.0.0.1" : bind == "lan" ? "0.0.0.0" : bind;
	return run_server(host, events, opt, stop_flag);
}
