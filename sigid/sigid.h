// ----------------------------------------------------------------------------
//
//	sigid.h -- automatic signal identification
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

// SigID finds signals in the receive passband and names their mode without
// a TXID or RsID. The core has no FLTK or Qt in it: it takes audio and
// reports hits through a callback, so the receiver, the user interface and
// the offline test tool (sigid-scan) all use the same code.

#ifndef SIGID_H
#define SIGID_H

#include <stddef.h>

#include <string>
#include <vector>

#include "globals.h"

struct sigid_hit {
	// The modem to switch to, or NUM_MODES for a signal with no modem here.
	trx_mode mode;
	// Signature name, for display. Never null.
	const char *name;
	// Center of the signal's energy in the audio passband, Hz. For every
	// native modem this is the value get_freq() wants.
	double freq;
	double bandwidth;
	// Estimated SNR in the signal's own bandwidth, dB.
	double snr;
	// 0 to 1.
	double confidence;
	// The runner-up when it scored close to the winner, else NUM_MODES.
	trx_mode alternate;
};

// One occupied part of the passband that has lasted long enough to be a
// signal. Phase 1 output; classification turns these into hits.
struct sigid_candidate {
	int id;
	// Edges and center of the occupied band, Hz.
	double lo;
	double hi;
	double center;
	// Mean power over the band relative to the noise floor there, dB.
	double snr;
	// Seconds since first seen.
	double age;
	// How many separate spectral pieces were joined to make it: FSK and
	// MFSK tones, or the carriers of a multi-carrier PSK mode.
	int parts;
	// Best match so far: the modem, or NUM_MODES when there is none yet;
	// its name ("" when none); how far it leads, 0..1; and the best other
	// member of its look-alike group (NUM_MODES when none).
	trx_mode mode;
	const char *name;
	double confidence;
	trx_mode alternate;
	// 1 while the mode is one of a look-alike group (THOR / DominoEX,
	// Olivia / Contestia, ...) that decoding has not yet told apart: show
	// it as "mode or alternate".
	int ambiguous;
	const char *alternate_name;
	// 1 once the same mode has come back from several classification
	// passes in a row: worth showing to the operator.
	int stable;
};

struct sigid_impl;

class SigId {
public:
	typedef void (*hit_callback)(const sigid_hit &hit, void *arg);

	SigId(hit_callback cb = 0, void *arg = 0);
	~SigId();

	// Forget every candidate, as after a band change.
	void reset();
	// Mono audio at any sample rate. Converted to the analysis rate inside.
	void receive(const float *buf, size_t len, int samplerate);

	// Copies up to max current candidates into out and returns how many
	// there are in all.
	size_t candidates(sigid_candidate *out, size_t max) const;

	// The best-scoring signatures for candidate id, highest first: up to
	// max names and scores. Returns how many were written.
	size_t top_matches(int id, const char **names, double *scores, size_t max) const;

	// Samples taken in at the analysis rate.
	unsigned long long samples_seen() const;

	// The last n samples of audio at the analysis rate (at most the 20 s
	// kept), oldest first: what SigID's trial decoders hear (trials.h).
	void recent_audio(size_t n, std::vector<float> &out) const;

	// The modes candidate id may still be while it is one of a look-alike
	// group that SigID has not told apart (the candidate's "mode or
	// alternate"): up to max into out, returning how many. 0 when the
	// candidate is settled, not of such a group, or gone.
	size_t lookalikes(int id, trx_mode *out, size_t max) const;

	// Decoding has shown candidate id to be mode, one of its look-alikes:
	// SigID names it so from now on, as long as its spectrum keeps it in
	// that group. False when there is no such candidate or mode.
	bool settle(int id, trx_mode mode);

	static const int analysis_rate = 8000;

private:
	hit_callback callback;
	void *callback_arg;
	sigid_impl *impl;

	SigId(const SigId &);
	SigId &operator=(const SigId &);
};

// A label for the waterfall: a signal SigID has named, where it is, and
// the short text to show.
struct sigid_label {
	trx_mode mode;
	double lo;
	double hi;
	double center;
	char text[48];
};

namespace simpledigi { class SettingsStore; struct ListenerContext; }

// SigID in a receiver (sigid_trx.cxx): fed the audio a decoder hears, from
// the host's receive loop while the setting sigid is on. Once a second the
// signals SigID has named are checked, and each new one is reported to the
// host (EventSink::sigid; fldigi: a clickable mark in the receive pane),
// and so is the text of each look-alike its trial decoders settled
// (EventSink::sigid_text);
// the same signals are kept as waterfall labels (labels()). The host's log
// gets the list whenever it changes. A host has one for each decoder it
// wants identification beside (fldigi: the global SigID, beside its modem).
class SigIdReceiver {
public:
	// The settings SigID reads (sigid_marks, sigid_min_conf, ...) and the
	// listener's context (the modem beside it, where marks and log lines go):
	// the host's, which must outlive this.
	SigIdReceiver(const simpledigi::SettingsStore &settings, const simpledigi::ListenerContext &listener);
	~SigIdReceiver();
	// Begin, or begin again: every signal, mark and label is forgotten.
	void start();
	// SigID is turned off, or the host is done with this receiver: the
	// decoders it runs stop, and each station whose text was sent is ended
	// (EventSink::sigid_text_end). start() begins again.
	void stop();
	// Mono audio at the modem's rate. Nothing happens before start().
	void receive(const float *buf, size_t len, int samplerate);
	// The labels to show now: up to max into out, returning how many. Empty
	// when SigID or its labels are off, or when the receiver has not fed it
	// for a few seconds (while transmitting). Any thread.
	size_t labels(sigid_label *out, size_t max);

private:
	struct impl;
	impl *p;
	SigIdReceiver(const SigIdReceiver &);
	SigIdReceiver &operator=(const SigIdReceiver &);
};

#endif // SIGID_H
