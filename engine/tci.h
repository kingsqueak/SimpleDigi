// tci.h -- TCI client: receive audio and rig state from a TCI server (Zeus /
// SimpleHPSDR, ExpertSDR3). RECEIVE ONLY: see the allowlist in tci.cxx.
#ifndef SIMPLEDIGI_TCI_H
#define SIMPLEDIGI_TCI_H
#include <atomic>
#include <string>
#include <thread>

class Host;
class EventQueue;

class TciClient {
public:
	TciClient(Host &host, EventQueue &events);
	~TciClient();
	// Starts a thread that connects, and reconnects every 3 s if the link drops.
	void open(const std::string &host, int port, int receiver);
	void close();
	bool is_open() const { return thread.joinable(); }
private:
	struct Session;
	void run();
	Host &host;
	EventQueue &events;
	std::thread thread;
	std::atomic<bool> quit{false};
	std::string server;
	int port = 0, receiver = 0;
};
#endif
