// server.h -- the WebSocket server and the command handler: the client
// protocol of docs/PROTOCOL.md. Runs on the thread that calls run().
#ifndef SIMPLEDIGI_SERVER_H
#define SIMPLEDIGI_SERVER_H
#include <atomic>
#include <string>
#include <vector>

class Host;
class EventQueue;

struct ServerOptions {
	std::string bind = "127.0.0.1";
	int port = 52701;        // 0 = any free port
	bool verbose = false;
	std::string token_file;             // where the token was written (told on stdout)
	std::string token;                  // what a client must present to command the engine; never empty
	std::vector<std::string> origins;   // web origins that may connect (auth::split_origins)
};

// Returns the process exit status. stop is set by a signal handler.
int run_server(Host &host, EventQueue &events, const ServerOptions &opt, std::atomic<bool> &stop);

#define SIMPLEDIGI_ENGINE_VERSION "0.1.0"
#define SIMPLEDIGI_PROTOCOL_VERSION 1
#endif
