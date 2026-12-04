// jtty_tx.h -- JTTY transmit: text to frames, frames to audio.
//
// A C++ port of WSJT-X's transmit path (v3.3.0-beta11, JTTY_WSJTX_TAG):
// - prepare_text, next_segment_length: Jtty::Encoder::prepareTransmitText and
//   nextTransmitTextSegment (lib/jtty/JttyTransmit.cpp);
// - render_wave, render_pcm: Jtty::Encoder::renderTransmitTones, that is
//   gen_jttywave (lib/jtty/gen_jttywave.f90) through gen_ft8wave_samples and
//   render_gfsk's real-valued path (lib/waveform_kernels.f90), 4-GFSK at BT 2
//   with a raised-cosine ramp of an eighth of a symbol at each end;
// - plan_commit: Jtty::planIncrementalCommit (widgets/JttyLiveEntry.hpp),
//   the rule for which typed words go out next;
// - strip_filler: Jtty::stripJttyFillerText (lib/jtty/jtty_filler.f90), the
//   rule that hides diddle ("<<<<<") in received text.
//
// Over is the transmitting side of an over, written for SimpleDigi rather
// than ported. Text is cut into segments as WSJT-X's encodeTransmitText cuts
// it, and two things WSJT-X's GUI gets wrong are put right, both within the
// protocol, so that any JTTY receiver shows the text as typed:
// - A receiver keeps the first 80 columns of a message and drops the rest
//   (WSJT-X's lib/streaming_jtty_width.f90; jtty::Receiver the same). Over
//   follows the receiver's message as its frames go out, keeps 21 columns
//   free while it is open (WSJT-X's N1MM path does the same), and ends the
//   message at a word boundary rather than let it run past 80.
// - The encoder drops the blanks at both ends of what it packs, so two
//   pieces of text sent one after the other run together when the first
//   ends in five letters of text ("HELLO" + "WORLD" is received as
//   "HELLOWORLD"). Over puts a diddle frame between them, which receivers
//   show as a space.
#ifndef SIMPLEDIGI_JTTY_TX_H
#define SIMPLEDIGI_JTTY_TX_H

#include <cstdint>
#include <string>
#include <vector>

#include "jtty_codec.h"

namespace jtty {

enum { TX_NSPS = 384, TX_RATE = 12000 };      // samples per symbol at TX_RATE
extern const char FILLER[6];                  // "<<<<<": one diddle frame

// prepareTransmitText for UTF-8 text: NUL and '~' become a space, CR and LF a
// line break ('\n'), a character of JTTY's alphabet (lower case included)
// stays, anything else is '#' (one '#' for each UTF-16 unit, as WSJT-X counts).
std::string prepare_text(const std::string &utf8, bool *substituted = 0);

// nextTransmitTextSegment: how many characters of line from offset make the
// next segment (at most 80, cut after a space when it can be).
int next_segment_length(const std::string &line, int offset, int maximum = MESSAGE_LEN);

// gen_jttywave's real waveform of tones at rate (nsps = 384 * rate / 12000),
// lowest tone f0 Hz, unit amplitude; nsym * nsps samples.
void render_wave(const int *tones, int nsym, int rate, float f0, std::vector<float> &wave);
// renderTransmitTones: the same scaled to 16 bits, clamped, rounded as Qt does.
void render_pcm(const int *tones, int nsym, int rate, float f0, std::vector<int16_t> &pcm);

// planIncrementalCommit with no holdback: how much of uncommitted goes now.
// Without force, only up to the end of the last complete (space-terminated)
// word; a line break also ends a word here (WSJT-X's Tx box has none).
size_t plan_commit(const std::string &uncommitted, bool force);

// stripJttyFillerText: each run of "<<<<<" blocks, with the blanks around
// them, becomes one space; then trimmed, inner whitespace single spaces.
std::string strip_filler(const std::string &text);

// The receiver's message in progress, as jtty::Receiver assembles it (its
// decoded line, '~' a blank in a TEXT5 frame) and what it shows of it.
struct ReceivedLine {
	bool open = false;
	std::string raw;        // the decoded line, uncut
	bool sep = false;       // the last frame owes a separator column
	void add(Frame f);      // a frame arrives (one with end of message closes the line)
	std::string shown() const;   // display_message_text, then strip_filler
	int columns() const { return open ? (int)raw.size() + (sep ? 1 : 0) : 0; }
};

// One piece of an over: frames rendered together, ramped at both ends.
struct Segment {
	std::vector<Frame> frames;
	bool filler = false;    // diddle: nothing of the operator's
	bool final = false;     // its last frame ends the message
	std::string text;       // what the frames carry (normalised)
};

class Over {
public:
	explicit Over(int profile = EXCHANGE_UNKNOWN) : profile(profile) {}
	void set_profile(int p) { profile = p; }

	// Segments for text (prepare_text'ed; '\n' ends a message), the last
	// ending its message when final. after_word: the text goes on from a
	// complete word (a separator is due if the last frame ran on). Text that
	// cannot be encoded at all is left out, and dropped says how much.
	std::vector<Segment> commit(const std::string &text, bool final, bool after_word, size_t *dropped = 0);
	// The next diddle frame: it ends the message when the message would
	// otherwise keep too few columns free.
	Segment filler();
	// What the far end has of the message going on, from the segments made so far.
	const ReceivedLine &line() const { return planned; }
	void reset() { planned = ReceivedLine(); }

private:
	bool fits(const std::string &text, bool final, Segment &s) const;
	void take(const Segment &s) { for (Frame f : s.frames) planned.add(f); }
	int profile;
	ReceivedLine planned;
};

enum { RECEIVER_COLUMNS = 80, OPEN_RESERVE = 21 };

} // namespace jtty
#endif
