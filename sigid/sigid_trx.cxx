// ----------------------------------------------------------------------------
//
//	sigid_trx.cxx -- SigID in the receiver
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

// SigID in a receiver: the one SigID file that knows of a host. The host's
// receive loop feeds audio here; once a second the signals SigID has named
// are checked, and each new one is reported (EventSink::sigid; fldigi wrote
// a clickable mark in the receive pane). The same signals are published as
// waterfall labels, which a display reads with labels(). The host's log also
// gets the list whenever it changes. What fldigi kept in file statics and
// the global SigID is the receiver's own (SigIdReceiver::impl).
#include <config.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "settings_store.h"
#include "listener.h"
#include "modem_api.h"
#include "sigid.h"
#include "trials.h"

namespace {

// Log at most this often, and only when the list has changed.
const double LOG_EVERY_S = 5.0;
// Look for new signals to mark this often.
const double MARK_EVERY_S = 1.0;
// Labels older than this mean the receiver has stopped feeding SigID.
const double LABELS_STALE_S = 3.0;

// A mark already written: which track, what it said, where and when.
struct marked {
	int id;
	std::string label;
	double freq;
	double bandwidth;
	double when;
};

// The label a mark shows: the mode, or both look-alikes while undecided.
std::string label_of(const sigid_candidate &c)
{
	std::string label = c.name;
	if (c.ambiguous && *c.alternate_name)
		label += std::string(" or ") + c.alternate_name;
	return label;
}

} // namespace

struct SigIdReceiver::impl {
	const simpledigi::SettingsStore &cfg;
	const simpledigi::ListenerContext &lc;
	SigId *sigid = 0;
	// Decoders tried on look-alikes SigID cannot tell apart (trials.h);
	// none when the host makes no modems for it.
	SigIdTrials *trials = 0;

	double last_log_s = -LOG_EVERY_S;
	std::string last_logged;
	double last_mark_s = -MARK_EVERY_S;
	std::vector<marked> marks;

	// The waterfall labels, rebuilt on the receiving thread and read by any.
	std::mutex labels_mutex;
	std::atomic<bool> enabled{false};	// the setting, for labels()
	std::vector<sigid_label> labels;
	std::chrono::steady_clock::time_point labels_time;

	// The kept decoders' text sent so far: station serial -> its characters
	// sent (station::total when last sent).
	std::map<int, unsigned long> sent;
	std::vector<SigIdTrials::station> stations;

	impl(const simpledigi::SettingsStore &s, const simpledigi::ListenerContext &l) : cfg(s), lc(l) {}
	~impl() { delete trials; delete sigid; }

	// A trial's verdict goes to the log: SigID's name for the signal changes
	// with it, and is marked again as such.
	static void trial_outcome(const SigIdTrials::outcome &o, void *arg)
	{
		impl *me = static_cast<impl *>(arg);
		if (!me->lc.events)
			return;
		char line[512];
		if (!strcmp(o.stopped, "ended"))
			snprintf(line, sizeof(line), "SigID: stopped decoding %s at %.0f Hz: the signal is gone (%.0f s)",
				o.winner_name, o.freq, o.seconds);
		else if (*o.stopped)
			return;
		else if (o.winner != NUM_MODES)
			snprintf(line, sizeof(line), "SigID: decoding shows the signal at %.0f Hz is %s (%.0f s; %s)",
				o.freq, o.winner_name, o.seconds, o.detail.c_str());
		else
			snprintf(line, sizeof(line), "SigID: decoding could not tell which mode the signal at %.0f Hz is (%.0f s; %s)",
				o.freq, o.seconds, o.detail.c_str());
		me->lc.events->log(simpledigi::EventSink::LOG_INFO, "trials", line);
	}

	// Each kept decoder's new text goes to the host; one gone is ended.
	void send_text()
	{
		if (trials)
			trials->stations(stations);
		else
			stations.clear();
		std::map<int, unsigned long> now;
		for (size_t i = 0; i < stations.size(); i++) {
			const SigIdTrials::station &st = stations[i];
			std::map<int, unsigned long>::const_iterator was = sent.find(st.serial);
			unsigned long fresh = st.total - (was == sent.end() ? 0 : was->second);
			size_t from = st.text.size() > fresh ? st.text.size() - fresh : 0;
			std::string out;
			for (size_t k = from; k < st.text.size(); k++) {
				unsigned char ch = (unsigned char)st.text[k];
				if (ch == '\n' || (ch >= 32 && ch != 127 && (ch < 128 || ch >= 160)))
					out += (char)ch;
			}
			// a station begins with its first character worth showing
			if (out.empty() && was == sent.end())
				continue;
			now[st.serial] = st.total;
			if (!out.empty() && lc.events)
				lc.events->sigid_text(st.serial, (int)st.mode, st.freq, out.c_str());
		}
		for (std::map<int, unsigned long>::const_iterator it = sent.begin(); it != sent.end(); ++it)
			if (!now.count(it->first) && lc.events)
				lc.events->sigid_text_end(it->first);
		sent.swap(now);
	}

	void publish_labels(const std::vector<sigid_label> &now)
	{
		std::lock_guard<std::mutex> lock(labels_mutex);
		labels = now;
		labels_time = std::chrono::steady_clock::now();
	}

	void forget()
	{
		last_log_s = -LOG_EVERY_S;
		last_logged.clear();
		last_mark_s = -MARK_EVERY_S;
		marks.clear();
		publish_labels(std::vector<sigid_label>());
	}

	// Whether a candidate is worth showing, as a mark or a label: an answer
	// that has held for a few passes (a new or changing signal is often named
	// wrongly at first), confident enough, and not a signal already being
	// received in that mode or (while undecided) its look-alike.
	bool worth_showing(const sigid_candidate &c) const
	{
		if (!*c.name || c.mode >= NUM_MODES || !c.stable)
			return false;
		if (100 * c.confidence < cfg.get_int("sigid_min_conf"))
			return false;
		if (c.ambiguous && !cfg.get_bool("sigid_ambiguous"))
			return false;
		double nearby = std::max(25.0, (c.hi - c.lo) / 2);
		if (lc.modem && fabs(lc.modem->get_freq() - c.center) < nearby) {
			trx_mode now = lc.modem->get_mode();
			if (now == c.mode || (c.ambiguous && now == c.alternate))
				return false;
		}
		return true;
	}

	void update_labels(const sigid_candidate *c, size_t n)
	{
		std::vector<sigid_label> now;
		{   // (the setting sigid_wf_labels, always on, went in S4h: no client shows these labels yet)
			for (size_t i = 0; i < n; i++) {
				if (!worth_showing(c[i]))
					continue;
				sigid_label l;
				l.mode = c[i].mode;
				l.lo = c[i].lo;
				l.hi = c[i].hi;
				l.center = c[i].center;
				// Short: "THOR22", or "THOR22/DOMX22" while undecided.
				std::string text = c[i].name;
				if (c[i].ambiguous && *c[i].alternate_name)
					text += std::string("/") + c[i].alternate_name;
				snprintf(l.text, sizeof(l.text), "%s", text.c_str());
				now.push_back(l);
			}
		}
		publish_labels(now);
	}

	void mark_new_signals(const sigid_candidate *c, size_t n, double now)
	{
		// Forget marks old enough to be repeated.
		for (size_t i = marks.size(); i-- > 0;)
			if (now - marks[i].when > cfg.get_int("sigid_repeat_s"))
				marks.erase(marks.begin() + i);

		for (size_t i = 0; i < n; i++) {
			if (!worth_showing(c[i]))
				continue;
			double bw = c[i].hi - c[i].lo;
			double nearby = std::max(25.0, bw / 2);
			std::string label = label_of(c[i]);
			bool seen = false;
			for (size_t k = 0; k < marks.size(); k++) {
				marked &m = marks[k];
				// The same track saying the same thing, or the same mode
				// marked here recently (a track that came back).
				if ((m.id == c[i].id && m.label == label)
				    || (m.label == label && fabs(m.freq - c[i].center) < std::max(nearby, m.bandwidth / 2))) {
					seen = true;
					break;
				}
			}
			if (seen)
				continue;
			marked m = { c[i].id, label, c[i].center, bw, now };
			marks.push_back(m);
			if (lc.events)
				lc.events->sigid((int)c[i].mode, label.c_str(), c[i].center, (int)floor(100 * c[i].confidence + 0.5));
		}
	}

	void log_changes()
	{
		sigid_candidate c[32];
		size_t n = std::min(sigid->candidates(c, 32), (size_t)32);
		std::string text;
		char one[96];
		for (size_t i = 0; i < n; i++) {
			// Round so small wobbles do not count as a change.
			snprintf(one, sizeof(one), " %s %.0f", c[i].name, (c[i].lo + c[i].hi) / 20);
			text += one;
		}
		if (text == last_logged)
			return;
		last_logged = text;
		text.clear();
		for (size_t i = 0; i < n; i++) {
			std::string name = *c[i].name ? c[i].name : "?";
			if (c[i].ambiguous && *c[i].alternate_name)
				name += std::string("/") + c[i].alternate_name;
			snprintf(one, sizeof(one), " [%s %.0f Hz, %.0f wide, %+.0f dB, %.0f%%]",
				name.c_str(), c[i].center, c[i].hi - c[i].lo,
				c[i].snr, 100 * c[i].confidence);
			text += one;
		}
		if (!lc.events)
			return;
		std::string line = "SigID: " + std::to_string(n) + (n == 1 ? " signal" : " signals") + text;
		lc.events->log(simpledigi::EventSink::LOG_INFO, "log_changes", line.c_str());
	}
};

SigIdReceiver::SigIdReceiver(const simpledigi::SettingsStore &settings, const simpledigi::ListenerContext &listener)
	: p(new impl(settings, listener)) {}

SigIdReceiver::~SigIdReceiver() { delete p; }

void SigIdReceiver::start()
{
	if (!p->sigid)
		p->sigid = new SigId;
	p->sigid->reset();
	if (!p->trials && p->lc.make_modem)
		p->trials = new SigIdTrials(p->lc.make_modem, &p->cfg, impl::trial_outcome, p);
	if (p->trials)
		p->trials->reset();
	p->send_text();
	p->forget();
}

void SigIdReceiver::stop()
{
	if (p->trials)
		p->trials->reset();
	p->send_text();
}

size_t SigIdReceiver::labels(sigid_label *out, size_t max)
{
	if (!p->enabled)
		return 0;
	std::lock_guard<std::mutex> lock(p->labels_mutex);
	std::chrono::duration<double> age = std::chrono::steady_clock::now() - p->labels_time;
	if (age.count() > LABELS_STALE_S)
		return 0;
	size_t n = std::min(max, p->labels.size());
	for (size_t i = 0; i < n; i++)
		out[i] = p->labels[i];
	return n;
}

void SigIdReceiver::receive(const float *buf, size_t len, int samplerate)
{
	p->enabled = p->cfg.get_bool("sigid");
	if (!p->sigid)
		return;
	p->sigid->receive(buf, len, samplerate);

	double now = (double)p->sigid->samples_seen() / SigId::analysis_rate;
	if (now - p->last_mark_s >= MARK_EVERY_S) {
		p->last_mark_s = now;
		if (p->trials) {
			if (p->cfg.get_bool("sigid_trials"))
				p->trials->update(*p->sigid);
			else if (p->trials->running() || p->trials->kept_running())
				p->trials->reset();
			p->send_text();
		}
		sigid_candidate c[32];
		size_t n = std::min(p->sigid->candidates(c, 32), (size_t)32);
		p->update_labels(c, n);
		if (p->cfg.get_bool("sigid_marks"))
			p->mark_new_signals(c, n, now);
	}
	if (now - p->last_log_s >= LOG_EVERY_S) {
		p->last_log_s = now;
		p->log_changes();
	}
}
