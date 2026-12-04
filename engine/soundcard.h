// soundcard.h -- a sound card as the audio source (docs/ENGINE-PLAN.md
// section 2b): receive audio from a PortAudio input, transmit audio to a
// PortAudio output, PTT by VOX, through hamlib's rigctld, or on a serial
// port's RTS or DTR line, and the radio's VFO and mode through rigctld.
//
// Two threads. The receive thread reads the input and hands it to the host.
// The control thread is the only one that keys the radio, writes transmit
// audio or talks to rigctld; it follows TxControl (tx.h) by the same rules
// as the TCI thread: it keys only for a transmission asked for on this
// radio session, while the lock is open, and unkeys as soon as that is no
// longer so, on its own clock (time limit, a card that stops taking audio).
#ifndef SIMPLEDIGI_SOUNDCARD_H
#define SIMPLEDIGI_SOUNDCARD_H
#include <atomic>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include "json.h"

class Host;
class EventQueue;

class SoundCard {
public:
	struct Config {
		std::string input, output;   // device names; empty: the system's default
		std::string ptt = "vox";     // vox, rigctld, rts, dtr
		std::string ptt_port;        // the serial port for rts and dtr
		bool rigctld = false;        // read and set the VFO and mode through rigctld (also done with ptt rigctld)
		std::string rig_host = "127.0.0.1";
		int rig_port = 4532;
		int rx_ppm = 0, tx_ppm = 0;  // sample-rate correction
		int ptt_delay_ms = 50;       // from PTT on to the first audio
	};

	SoundCard(Host &host, EventQueue &events);
	~SoundCard();

	// Opens the devices (and the serial port) at once, so that a wrong name
	// is the command's error, then starts the threads. Network thread.
	bool open(const Config &cfg, std::string &code, std::string &message);
	void close();
	bool is_open() const { return ctl_thread.joinable(); }
	// Ask the radio, through rigctld, for a frequency (hz > 0) and/or a mode
	// (TCI's names, digu and the like, or hamlib's). False with a message
	// when there is no rigctld or too many requests wait. Any thread.
	bool set_rig(unsigned long long hz, const std::string &modulation, std::string &message);
	// Sample-rate correction, from the next block on. Any thread.
	void set_ppm(int rx, int tx) { rx_ppm = rx; tx_ppm = tx; }

	// [{name, input, output, defaultInput, defaultOutput, api}] for audio.devices.
	// Any thread; fresh unless a sound card is open (PortAudio reads the
	// list when it starts).
	static bool devices(Json &out, std::string &err);

private:
	struct Ctl;
	void rx_run();
	void ctl_run();

	Host &host;
	EventQueue &events;
	Config cfg;
	std::thread rx_thread, ctl_thread;
	std::atomic<bool> quit{false};
	std::atomic<int> rx_ppm{0}, tx_ppm{0};
	struct Dev;
	Dev *dev = 0;
	unsigned source = 0;

	std::mutex req_m;
	struct Request { unsigned long long hz; std::string mode; };
	std::deque<Request> requests;
};

// The engine is crashing or stopping: if this engine keyed the radio through
// rigctld or a serial line, unkey it. Only calls that are safe in a signal
// handler. (soundcard.cxx)
void soundcard_emergency_unkey();
#endif
