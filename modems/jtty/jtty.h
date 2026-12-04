// jtty.h -- the JTTY modem (WSJT-X 3.3's keyboard mode): receive.
//
// JTTY sends text a 1.888 s frame at a time (4-GFSK, 31.25 baud, 125 Hz
// wide), each frame one "source atom" of a message. There are no T/R
// periods: like RTTY, a transmission starts when the operator keys.
//
// Receive decodes every signal from jtty_low_hz to jtty_high_hz
// (jtty::Receiver, a port of WSJT-X's decoder). What it hears goes three
// ways:
// - every message, each time it grows a frame, as an rx.message (protocol
//   "jtty", kind "text"; docs/PROTOCOL.md "JTTY"), each replacing the last
//   for the same message: WSJT-X's "All decodes";
// - the same text in the signal browser, one row per signal;
// - the messages at the QSO frequency (the carrier, plus or minus
//   jtty_ftol_hz) as receive text, a line each: WSJT-X's "QSO frequency".
//
// Transmit (S6b) sends the text as WSJT-X's JTTY window does with PTT on
// (lib/jtty/jtty_gui.md): a 1.888 s frame at a time, back to back with no
// gap. Each time the audio queued runs out the modem takes the text that has
// arrived since; of it, the complete words go now, a word still being typed
// after 1.5 s without a keystroke, and everything at the end of the text
// (ETX: tx.start with stopWhenEmpty, or tx.stop afterQueue), when the last
// frame ends the message. With nothing to send it sends diddle frames
// ("<<<<<", which receivers hide), and gives up after 32 in a row, as WSJT-X
// drops PTT. tx.stop without afterQueue ends after the frame going out.
// The text is cut into frames by jtty::Over (jtty_tx.h), which keeps every
// message within the 80 columns a receiver keeps. The echo is what a
// receiver shows of it, a line per message.
//
// Follows WSJT-X v3.3.0-beta11 (JTTY_WSJTX_TAG, jtty_codec.h).
#ifndef SIMPLEDIGI_JTTY_H
#define SIMPLEDIGI_JTTY_H

#include <chrono>
#include <deque>
#include <map>
#include <string>
#include <vector>

#include "modem_base.h"
#include "globals.h"
#include "jtty_rx.h"
#include "jtty_tx.h"
#include "jtty_settings.h"

class jtty_modem : public simpledigi::ModemBase {
public:
	jtty_modem(trx_mode mode, const simpledigi::ModemContext &context);

	void init() override;
	void rx_init() override;
	void tx_init() override;
	void restart() override {}
	int  rx_process(const double *buf, int len) override;
	void rx_flush() override;
	int  tx_process() override;

protected:
	JttySettings cfg;
	void own_settings(const simpledigi::SettingDecl *&decls, int &n, void *&obj) override;

private:
	jtty::SearchParams params() const;
	void deliver();
	void to_rx_text(const jtty::Update &u);
	void to_browser(const jtty::Update &u);

	jtty::Receiver rx;
	std::vector<int16_t> pcm;
	int64_t samples = 0;                 // received since the modem was made, at 12 kHz

	// receive text: the messages at the QSO frequency, a line each
	std::map<int64_t, size_t> qso_shown; // message -> characters of it written
	int64_t qso_line = 0;                // the message the current line belongs to (0: none)

	// the signal browser: a row (channel) per signal
	struct Lane { int channel; float hz; int64_t id; size_t shown; int64_t last; bool active; };   // active: its message is growing
	std::vector<Lane> lanes;

	// transmit
	struct TxSegment { std::vector<jtty::Frame> frames; std::vector<float> wave; };
	void tx_refill();
	void tx_queue(const jtty::Segment &s);
	void tx_echo(jtty::Frame f);
	void tx_echo_end();
	jtty::Over over;
	std::deque<TxSegment> txq;           // rendered, not yet sent
	size_t tx_frame = 0;                 // the next frame of txq.front()
	std::string uncommitted;             // text taken from the host, not yet framed
	bool after_word = true;              // what was framed so far ended at a word's end
	bool text_ended = false, tx_ending = false;
	int diddles = 0;                     // diddle frames in a row
	std::chrono::steady_clock::time_point last_char;
	jtty::ReceivedLine echo_line;        // the message as the far end has it
	std::string echoed;                  // what of it is echoed
};

#endif
