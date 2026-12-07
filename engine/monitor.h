// monitor.h -- the audio monitor (docs/ENGINE-PLAN.md section 5, S5h): the
// receive audio decoder 0 hears, played on a sound card output so the
// operator can listen to it, as fldigi's "monitor" did.
//
// The modem thread hands it 8 kHz blocks (feed); a thread of its own
// resamples them to the output's rate and writes them to PortAudio. It is
// only a listener: it never holds the modem thread up (feed takes a mutex
// for a copy, nothing more), and when the output falls behind or the input
// comes faster than real time (a recording played fast) it drops audio
// rather than wait.
//
// Test only (engine/tests/e2e.py): SIMPLEDIGI_TEST_MONITOR=FILE.wav gives a
// device named "test" that writes what it would play to FILE.wav (48 kHz,
// float), as fast as it comes.
#ifndef SIMPLEDIGI_MONITOR_H
#define SIMPLEDIGI_MONITOR_H
#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "json.h"

// PortAudio's set-up is not safe from two threads at once: its initialise,
// terminate, device list, and opening and closing a stream are done under
// this lock, by the monitor (modem thread) and the sound card source
// (network thread) alike. Recursive: a failed open closes under it.
std::recursive_mutex &portaudio_lock();

class Monitor {
public:
	enum { IN_RATE = 8000, MAX_HELD_MS = 600 };
	Monitor();
	~Monitor();

	// Opens the output (device by name, empty for the system's default) and
	// starts playing, or closes it (on false). A device already open with
	// the same name stays open. False with a message when it cannot be
	// opened; the monitor is then off. Any one thread at a time.
	bool configure(bool on, const std::string &device, double level_db, std::string &err);
	void set_level(double db);
	void close();
	// 8 kHz mono, full scale 1.0. Modem thread; cheap.
	void feed(const double *s, int n);
	bool running() const { return thread.joinable(); }
	const std::string &device_name() const { return dev_name; }
	int rate() const { return out_rate; }

private:
	void run();
	struct Out;
	Out *out = 0;
	std::thread thread;
	std::mutex m;
	std::condition_variable cv;
	std::deque<float> held;
	bool quit = false;
	std::atomic<double> gain{1.0};
	std::string dev_name, asked;
	int out_rate = 48000;
};
#endif
