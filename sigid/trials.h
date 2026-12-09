// ----------------------------------------------------------------------------
//
//	trials.h -- SigID's trial decoders
//
// Copyright (C) 2026
//		Chris, KC2RGW
//
// This file is part of fldigi.
//
// Fldigi is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// Fldigi is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with fldigi.  If not, see <http://www.gnu.org/licenses/>.
// ----------------------------------------------------------------------------

// SigID names a signal from its look, and settles most look-alike groups
// with short tests of its own (verify.cxx). Some it cannot settle: slow
// Olivia and Contestia, MFSK16 against Contestia 16/250, MFSK64 against
// MFSK64L, THOR against DominoEX at the slow speeds, weak signals. For
// those of three families (Olivia / Contestia, MFSK, THOR / DominoEX) this
// runs the real decoder of each mode the signal may be, on the audio SigID
// hears, for a while, and keeps the one whose text reads as text: SigID
// then names the signal by it (SigId::settle). A few decoders run at once
// in the whole program; a signal whose trials find nothing is tried again
// later.
//
// Code review 2026-12-07, stage 9 item 2 (IQ#6) step 2. How the text is
// judged (judge_text) is a first cut: step 3 is to do it better.

#ifndef SIGID_TRIALS_H
#define SIGID_TRIALS_H

#include <stddef.h>

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "globals.h"

class SigId;
namespace simpledigi { class Modem; struct ModemContext; class SettingsSource; }

class SigIdTrials {
public:
	// Makes a modem of a mode (simpledigi::ListenerContext::make_modem).
	typedef simpledigi::Modem *(*maker)(int mode, const simpledigi::ModemContext &ctx);

	// What one signal's trials came to.
	struct outcome {
		int id;                 // SigID's candidate
		double freq;            // where the decoders listened, Hz of SigID's audio
		trx_mode winner;        // NUM_MODES: none was clearly right
		const char *winner_name;   // "" for none
		// "" when judged; else why the trials stopped unjudged ("gone",
		// "moved", "settled by SigID").
		const char *stopped;
		double seconds;         // of audio heard, from the oldest given to the decoders
		int tried;              // how many decoders ran
		std::string detail;     // each decoder's text score, for a log line
		std::string text;       // the winner's text so far
		// Every decoder's mode name and text, for a test tool.
		std::vector<std::pair<const char *, std::string> > texts;
	};
	typedef void (*outcome_callback)(const outcome &o, void *arg);

	// settings: what the decoders are made with (the host's modem settings).
	SigIdTrials(maker make, const simpledigi::SettingsSource *settings,
	            outcome_callback cb = 0, void *arg = 0);
	~SigIdTrials();

	// Stop every trial and forget every signal, as when SigID starts again.
	void reset();

	// Once a second or so, after SigID has had its audio: hand the decoders
	// what SigID heard since the last call, judge their text, settle the
	// signals that have a winner, stop trials that are done, and start
	// trials for signals SigID has left undecided.
	void update(SigId &sid);

	// The audio has ended (a test tool's file): judge every trial now.
	void judge_all(SigId &sid);

	// Decoders running now, here and in the whole program.
	int running() const;
	static int running_everywhere();

	// For a test tool: try these modes at freq (Hz of SigID's audio) from
	// now on, whatever SigID makes of the audio. id is the caller's; the
	// outcome carries it. False when the decoders cannot be made.
	bool start(int id, double freq, const trx_mode *modes, int n, SigId &sid);

	// Tuning, for a test tool: the squelch the decoders run with (off: every
	// character they make is judged; on: what the squelch passes at level).
	void set_squelch(bool on, double level) { squelch = on; squelch_level = level; }

	struct decoder;
	struct trial_set;

private:
	maker make;
	const simpledigi::SettingsSource *settings;
	outcome_callback callback;
	void *callback_arg;
	bool squelch = false;
	double squelch_level = 5.0;
	unsigned long long last_seen = 0;
	std::vector<std::unique_ptr<trial_set> > sets;
	std::map<int, double> retry_at;   // candidate id -> when it may be tried again
	// Candidate id -> its look-alikes at the last call, and for how many calls.
	struct held { std::string key; int calls = 0; };
	std::map<int, held> holding;

	bool begin(int id, double freq, const trx_mode *modes, int n, double prime_s,
	           bool forced, SigId &sid);
	// stopped: why the trials end unjudged, or 0 to judge them.
	void finish(size_t i, const char *stopped, SigId &sid);

	SigIdTrials(const SigIdTrials &);
	SigIdTrials &operator=(const SigIdTrials &);
};

#endif // SIGID_TRIALS_H
