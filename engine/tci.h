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
	// iq: take the receiver's IQ stream (a 9 kHz window cut out of it, at
	// first around the radio's DDC centre, docs/INTERFACE.md section 3b)
	// instead of its demodulated audio.
	void open(const std::string &host, int port, int receiver, bool iq = false);
	void close();
	bool is_open() const { return thread.joinable(); }
	// Ask the radio to change frequency (hz > 0) and/or mode (not empty). Any
	// thread. False when no server is connected or too many requests wait.
	// A frequency outside the radio's receive window (if_limits around its
	// DDC centre) moves the DDC centre first, keeping the VFO's offset in the
	// window (ExpertSDR3 ignores a VFO it cannot reach).
	bool set_rig(unsigned long long hz, const std::string &modulation);
	// Move the IQ window inside the radio's IQ stream: no command goes to the
	// radio. hz must lie where the stream reaches (window_range); otherwise
	// false with code and message for the client. Any thread.
	bool set_center(unsigned long long hz, std::string &code, std::string &message);
	// The receive filter to ask the radio for when it is opened, Hz wide
	// (0 to 9000 on USB, mirrored on LSB); 0 leaves the radio's filter alone.
	// Any thread; until it is given, nothing is asked.
	void set_filter_wanted(int hz) { filter_want = hz; }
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
	std::atomic<int> filter_want{-1};
	// The IQ window's centre the user asked for (0: the stream's centre), and
	// where it may go: the stream's centre +- what the decimator takes clean
	// (0, 0 until the stream has started). Written by the TCI thread.
	std::atomic<unsigned long long> window_want{0};
	std::atomic<long long> window_min{0}, window_max{0};
	std::mutex id_m;
	std::string ident;
	std::mutex req_m;
	// Rig commands waiting for the TCI thread, 16 at most, each with the radio
	// session it was accepted for: one from an earlier connection is never sent.
	// hz: the VFO asked for (it is also in cmds), 0 none.
	struct Request { std::string cmds; unsigned gen; unsigned long long hz; };
	std::deque<Request> requests;
};
#endif
