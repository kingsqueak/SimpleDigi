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
		std::string input, output;      // device names; empty: the system's default
		std::string ptt = "vox";        // vox, rigctld (CAT through rig control), rts, dtr
		std::string ptt_port;           // the serial port for rts and dtr
		std::string rig_control = "none"; // none, hamlib, rigctld, flrig
		int rig_hamlib_model = 0;       // Hamlib rig number (rigctld -l); 0: none chosen
		std::string rig_serial_port;    // serial port for managed rigctld
		int rig_baud = 115200;          // baud rate for managed rigctld
		std::string rig_hamlib_conf;    // extra -C options for managed rigctld
		std::string rigctld_path;       // custom path to rigctld; empty: auto-find
		std::string pid_file;           // rigctld.pid sibling to settings file
		std::string rig_host = "127.0.0.1";
		int rig_port = 4532;
		std::string flrig_host = "127.0.0.1";
		int flrig_port = 12345;
		int rx_ppm = 0, tx_ppm = 0;     // sample-rate correction
		int ptt_delay_ms = 50;          // from PTT on to the first audio
	};

	SoundCard(Host &host, EventQueue &events);
	~SoundCard();

	// Opens the devices (and the serial port) at once, so that a wrong name
	// is the command's error, then starts the threads. Network thread.
	bool open(const Config &cfg, std::string &code, std::string &message);
	void close();
	bool is_open() const { return ctl_thread.joinable(); }
	// Apply updated rig control / PTT settings live without dropping audio.
	// Applied on the control thread once not keyed and in RX. Any thread.
	void reconfigure_rig(const Config &cfg, bool immediate = false);
	// Ask the radio, through rig control, for a frequency (hz > 0) and/or a mode
	// (TCI's names, digu and the like, or hamlib's). False with a message
	// when there is no rig control or too many requests wait. Any thread.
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
	std::atomic<bool> has_rig_control{false};
	struct Dev;
	Dev *dev = 0;
	unsigned source = 0;

	std::mutex reconfig_m;
	bool reconfig_pending = false;
	bool reconfig_immediate = false;
	Config reconfig_cfg;

	std::mutex req_m;
	struct Request { unsigned long long hz; std::string mode; };
	std::deque<Request> requests;
};

// The engine is crashing or stopping: if this engine keyed the radio through
// rigctld or a serial line, unkey it. Only calls that are safe in a signal
// handler. (soundcard.cxx)
void soundcard_emergency_unkey();
#endif
