// jtty_rx.h -- JTTY receive: every signal in the passband, a frame at a time.
//
// A C++ port of WSJT-X's lib/jtty/jtty_mdecode.f90 (the multi-signal
// decoder: sync search, peak-up, the decode ladder, alias and dupe checks,
// subtraction, message assembly, retro re-sweeps), with subtract_jtty.f90,
// jtty_peakup.f90, ana64a.f90, gen_syncwave.f90,
// jtty_payload_correlators.f90, jtty_frequency_mixer.f90 and the receive
// context of jtty_receive_context.f90 (a window every quarter frame).
// Followed: WSJT-X v3.3.0-beta11 (JTTY_WSJTX_TAG in jtty_codec.h).
//
// Left out, because they only make WSJT-X faster and give the same result:
// its caches of the analytic signal and the sync surface, the chirp-Z sync
// FFT, FFTW plans. The sync search here always takes the full 8192-point FFT.
//
// Copyright (C) 2026 the WSJT-X authors (the Fortran) and the SimpleDigi
// authors (this port). GNU General Public License, version 3 or later.
#ifndef SIMPLEDIGI_JTTY_RX_H
#define SIMPLEDIGI_JTTY_RX_H
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace jtty {

enum { RX_RATE = 12000 };   // the receiver's sample rate

// What became of a message (WSJT-X's UPDATE_ constants).
enum UpdateState { UPDATE_GROWING = 0, UPDATE_COMPLETE, UPDATE_EXPIRED, UPDATE_ENDED };

// A message's line as it now reads (message_update): one per change.
struct Update {
	int64_t id = 0;              // the message, counted from 1
	float f1 = 0;                // audio Hz of its latest frame
	double start_tsync = 0;      // its first frame's sync, seconds of audio from the start
	double latest_tsync = 0;     // its latest frame's
	int snr = 0;                 // dB in 2500 Hz, of its first frame
	std::string text;            // as shown: missed frames as " ... "
	int state = UPDATE_GROWING;
};

// One frame decoded (rjtty's line, with its -ndebug detail).
struct FrameReport {
	int ichan = 0, ipass = 0, ic = 0;   // channel (0: the QSO frequency), pass, candidate (-1: a retry)
	bool interferer = false;            // in a retro re-sweep
	bool pure_dupe = false;             // already shown: rjtty prints nothing for it
	bool match = false;                 // continued an active message
	int iactive = 0, nactive = 0, ndecodes = 0;
	float f1 = 0, xdt = 0, snr = 0;
	double tsync = 0;
	int nsync = 0, nsymerrs = 0;
	std::string text;                   // the message's line so far, as shown
};

// Where to look (WSJT-X's Wide Graph range and its QSO frequency).
struct SearchParams {
	int nfa = 200, nfb = 2800;      // the search, audio Hz
	float f0 = 1500, ftol = 50;     // the QSO frequency and its tolerance
	float smin = 4.6f;              // channel 0's sync S/N gate, dB
};

class Receiver {
public:
	explicit Receiver(int nsps = 384);   // samples a symbol at 12 kHz: 384 is JTTY
	~Receiver();

	// Start receiving; first_sample names the first sample pushed.
	void begin(int64_t first_sample = 0);
	void push(const int16_t *pcm, int n);
	// Decode every quarter-frame window the samples allow, each followed by
	// its retro re-sweeps. Returns the windows decoded.
	int process(const SearchParams &p);
	// The end of the audio: one last window padded with silence (when at
	// least half a frame is in it), then end().
	void finish(const SearchParams &p);
	// Every message still growing ends (UPDATE_ENDED or UPDATE_EXPIRED).
	void end(int state = UPDATE_ENDED);

	std::vector<Update> take_updates();
	std::function<void(const FrameReport &)> on_frame;

	double frame_period() const;           // seconds
	int64_t next_window() const;           // the first sample of the next window

private:
	struct Impl;
	std::unique_ptr<Impl> d;
};

} // namespace jtty
#endif
