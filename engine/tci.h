// tci.h -- TCI client: audio and rig state from a TCI server (Zeus /
// SimpleHPSDR, ExpertSDR3), and transmit to it. This thread is the only one
// that talks to the radio. What it may send is an allowlist in tci.cxx, and
// the command that keys the radio is refused there while transmit is locked.
#ifndef SIMPLEDIGI_TCI_H
#define SIMPLEDIGI_TCI_H
#include <atomic>
#include <deque>
#include <mutex>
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
	// Ask the radio to change frequency (hz > 0) and/or mode (not empty). Any
	// thread. False when no server is connected or too many requests wait.
	bool set_rig(unsigned long long hz, const std::string &modulation);
private:
	struct Session;
	void run();
	Host &host;
	EventQueue &events;
	std::thread thread;
	std::atomic<bool> quit{false};
	std::string server;
	int port = 0, receiver = 0;
	std::mutex req_m;
	// Rig commands waiting for the TCI thread, 16 at most, each with the radio
	// session it was accepted for: one from an earlier connection is never sent.
	struct Request { std::string cmds; unsigned gen; };
	std::deque<Request> requests;
};
#endif
