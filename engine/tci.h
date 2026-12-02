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
	// iq: take the receiver's IQ stream (a 9 kHz window around the radio's
	// DDC centre, docs/INTERFACE.md section 3b) instead of its demodulated audio.
	void open(const std::string &host, int port, int receiver, bool iq = false);
	void close();
	bool is_open() const { return thread.joinable(); }
	// Ask the radio to change frequency (hz > 0) and/or mode (not empty). Any
	// thread. False when no server is connected or too many requests wait.
	bool set_rig(unsigned long long hz, const std::string &modulation);
	// Ask the radio to move its DDC centre (the middle of the IQ window). The
	// same rules as set_rig: never sent while a transmission starts or runs.
	bool set_center(unsigned long long hz);
	// I/Q orientation of an IQ source: true exchanges I and Q (a source that
	// is mirrored). Any thread; applies from the next block.
	void set_swap(bool on) { swap = on; }
	bool iq() const { return iq_mode; }
	// The server as it is remembered for its I/Q swap: "host:port/device",
	// the device as the server names it. Empty until it has said.
	std::string identity();
private:
	struct Session;
	void run();
	Host &host;
	EventQueue &events;
	std::thread thread;
	std::atomic<bool> quit{false};
	std::string server;
	int port = 0, receiver = 0;
	bool iq_mode = false;
	std::atomic<bool> swap{false};
	std::mutex id_m;
	std::string ident;
	std::mutex req_m;
	// Rig commands waiting for the TCI thread, 16 at most, each with the radio
	// session it was accepted for: one from an earlier connection is never sent.
	struct Request { std::string cmds; unsigned gen; };
	std::deque<Request> requests;
};
#endif
