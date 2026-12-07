// simpledigi-engine -- the modem engine process. No UI: clients connect over
// a WebSocket (docs/PROTOCOL.md).
//
//   simpledigi-engine [--config FILE] [--port N] [--bind loopback|lan|ADDRESS]
//                     [--token-file FILE] [--allow-origin ORIGIN]... [--verbose]
//   simpledigi-engine [--config FILE] --import-fldigi [PATH] [--dry-run]
//
// --import-fldigi takes the settings an operator chose in fldigi or TCIdigi
// (fldigi_def.xml; without PATH the usual places), saves them in the
// settings file, says what changed and exits (engine/fldigi_import.h).
// --port and --bind override the settings file for this run and are not saved.
// --port 0 takes any free port; the first line on stdout says which, the
// second where the token is: the file a client reads to be allowed to send
// commands (engine/auth.h). A new token is made at every start.
#include "net.h"
#include "server.h"
#include "host.h"
#include "settings.h"
#include "auth.h"
#include "fldigi_import.h"
#include "soundcard.h"

#include <atomic>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

static std::atomic<bool> stop_flag{false};
static void on_signal(int) { stop_flag = true; }

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>   // CommandLineToArgvW
// Windows has no SIGTERM, and SIGINT covers only Ctrl+C. Ctrl+Break, the
// console window closing, a logoff and a shutdown come here, on a thread of
// their own. All stop the engine cleanly (the radio unkeyed, the settings
// saved). For the last three Windows ends the process when this returns (5
// seconds at most), so this waits for main() a little (main() returning ends
// the process, this thread with it) and, if it is not done by then, unkeys
// the radio itself. taskkill /F gives a process no chance at all: the
// installer and the smoke test close the program's window first.
static BOOL WINAPI on_console(DWORD ev)
{
	stop_flag = true;
	if (ev == CTRL_C_EVENT || ev == CTRL_BREAK_EVENT) return TRUE;
	for (int i = 0; i < 40; i++) Sleep(100);
	tci_emergency_unkey();
	soundcard_emergency_unkey();
	return TRUE;
}
#endif

// The engine is crashing. If it has keyed the radio, unkey it (one send() of
// a frame made in advance, and a shutdown() of the socket: both are allowed
// in a signal handler), then let the crash go on as it would have.
static void on_crash(int sig)
{
	tci_emergency_unkey();
	soundcard_emergency_unkey();
	signal(sig, SIG_DFL);
	raise(sig);
}

// --import-fldigi: no engine, no network; the settings file and nothing else.
static int import_fldigi(const std::string &config, std::string from, bool dry_run)
{
	std::string err;
	if (!settings::load(config, err)) { fprintf(stderr, "simpledigi-engine: %s\n", err.c_str()); return 1; }
	if (from.empty()) from = fldigi_import::find_default();
	if (from.empty()) {
		fprintf(stderr, "simpledigi-engine: no settings of fldigi or TCIdigi found; looked for:\n");
		for (const std::string &p : fldigi_import::default_paths()) fprintf(stderr, "  %s\n", p.c_str());
		return 1;
	}
	fldigi_import::Plan plan;
	if (!fldigi_import::plan(from, plan, err)) { fprintf(stderr, "simpledigi-engine: %s\n", err.c_str()); return 1; }
	fputs(fldigi_import::to_text(plan).c_str(), stdout);
	if (dry_run || plan.changes.empty()) {
		if (dry_run) printf("dry run: %s not changed\n", config.c_str());
		return 0;
	}
	for (const fldigi_import::Change &c : plan.changes)
		if (!settings::set(c.key, c.to, err)) { fprintf(stderr, "simpledigi-engine: %s: %s\n", c.key.c_str(), err.c_str()); return 1; }
	if (!settings::save(config, err)) { fprintf(stderr, "simpledigi-engine: %s\n", err.c_str()); return 1; }
	printf("saved in %s\n", config.c_str());
	return 0;
}

int main(int argc, char **argv_given)
{
	// The arguments as UTF-8, as every path inside the engine is (settings.h).
	// Windows gives char arguments in the ANSI code page, which cannot hold
	// every user's name: they are read again from the UTF-16 command line.
	std::vector<std::string> args(argv_given, argv_given + argc);
#ifdef _WIN32
	{
		int n = 0;
		if (LPWSTR *w = CommandLineToArgvW(GetCommandLineW(), &n)) {
			if (n == argc) for (int i = 0; i < n; i++) args[i] = settings::utf8_of(w[i]);
			LocalFree(w);
		}
	}
#endif
	std::vector<const char *> argv_utf8;
	for (const std::string &a : args) argv_utf8.push_back(a.c_str());
	const char *const *argv = argv_utf8.data();
	std::string config = settings::default_path(), bind, token_file;
	std::vector<std::string> origins;
	int port = -1;
	bool verbose = false, import = false, dry_run = false;
	std::string import_path;
	for (int i = 1; i < argc; i++) {
		std::string a = argv[i];
		if (a == "--config" && i + 1 < argc) config = argv[++i];
		else if (a == "--import-fldigi") {
			import = true;
			if (i + 1 < argc && argv[i + 1][0] != '-') import_path = argv[++i];
		}
		else if (a == "--dry-run") dry_run = true;
		else if (a == "--port" && i + 1 < argc) port = atoi(argv[++i]);
		else if (a == "--bind" && i + 1 < argc) bind = argv[++i];
		else if (a == "--token-file" && i + 1 < argc) token_file = argv[++i];
		else if (a == "--allow-origin" && i + 1 < argc) origins.push_back(argv[++i]);
		else if (a == "--verbose" || a == "-v") verbose = true;
		else if (a == "--version") { printf("simpledigi-engine %s, protocol %d\n", SIMPLEDIGI_ENGINE_VERSION, SIMPLEDIGI_PROTOCOL_VERSION); return 0; }
		else {
			fprintf(a == "--help" || a == "-h" ? stdout : stderr,
				"usage: simpledigi-engine [--config FILE] [--port N] [--bind loopback|lan|ADDRESS]\n"
				"                         [--token-file FILE] [--allow-origin ORIGIN]... [--verbose]\n"
				"       simpledigi-engine [--config FILE] --import-fldigi [PATH] [--dry-run]\n"
				"settings file: %s\n"
				"token file:    %s (made new at every start; a client needs it to send commands)\n",
				settings::default_path().c_str(), auth::token_path(settings::default_path()).c_str());
			return a == "--help" || a == "-h" ? 0 : 2;
		}
	}

	if (import) return import_fldigi(config, import_path, dry_run);

	net::init();
	// Code copied from fldigi may still call exit() (NAVTEX's self-test does).
	// Whatever ends the process: unkey first.
	atexit(tci_emergency_unkey);
	atexit(soundcard_emergency_unkey);
	signal(SIGINT, on_signal);
	signal(SIGTERM, on_signal);
#ifdef _WIN32
	SetConsoleCtrlHandler(on_console, TRUE);
#endif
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

	std::string err;
	ServerOptions opt;
	opt.verbose = verbose;
	// The token: new at every start, in a file only this user can read. Without
	// it nobody can command the engine, so without the file the engine does
	// not start. No option switches it off (docs/PROTOCOL.md, "Who may connect").
	if (token_file.empty()) token_file = auth::token_path(config);
	opt.token = auth::make_token();
	opt.token_file = token_file;
	if (opt.token.size() != 64) {
		fprintf(stderr, "simpledigi-engine: no random numbers from the system: cannot make a token\n");
		return 1;
	}
	if (!auth::write_token_file(token_file, opt.token, err)) {
		fprintf(stderr, "simpledigi-engine: %s\n", err.c_str());
		return 1;
	}

	EventQueue events;
	// Test only (engine/tests/e2e.py): SIMPLEDIGI_TEST_LIMITS="queue=N" makes
	// the event queue hold N events, "control=B", "rows=B", "bulk=B" set what
	// may wait for one client in bytes, "stall=MS" makes the network thread
	// sleep on a ping with the id "stall". Several with commas.
	if (const char *lim = getenv("SIMPLEDIGI_TEST_LIMITS")) {
		size_t out[3] = { 4u << 20, 8u << 20, 1u << 20 };
		auto value = [lim](const char *key, size_t &v) {
			const char *p = strstr(lim, key);
			if (p) v = (size_t)strtoul(p + strlen(key), 0, 10);
		};
		size_t q = 0;
		value("queue=", q);
		if (q) events.set_limits(q, 32u << 20, 256);
		value("control=", out[0]); value("rows=", out[1]); value("bulk=", out[2]);
		size_t stall = 0;
		value("stall=", stall);
		server_test_limits(out[0], out[1], out[2], (int)stall);
	}
	Host host(events, config, verbose);
	if (!host.start(err)) {
		fprintf(stderr, "simpledigi-engine: %s\n", err.c_str());
		return 1;
	}

	opt.origins = auth::split_origins(host.startup().allowedOrigins);
	for (const std::string &o : origins)
		for (const std::string &one : auth::split_origins(o)) opt.origins.push_back(one);
	opt.port = port >= 0 ? port : host.startup().port;
	if (bind.empty()) bind = host.startup().bind;
	opt.bind = bind == "loopback" ? "127.0.0.1" : bind == "lan" ? "0.0.0.0" : bind;
	return run_server(host, events, opt, stop_flag);
}
