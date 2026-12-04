// jtty_codec.h -- JTTY's source coding: the 34-bit frame payload and its atoms.
//
// A C++ port of WSJT-X's lib/jtty/jtty_source_codec.f90 and jtty_mod.f90
// (pack_jtty, unpack_jtty, normalize_jtty_message), with the parts of
// lib/77bit/packjt77.f90 a JTTY call atom uses (the standard-call region of
// the 28-bit call field, chkcall, callok) and the ARRL section list of
// packjt77_grammar.f90. The specification is lib/jtty/jtty_source_encoding.txt.
//
// Followed: WSJT-X v3.3.0-beta11 (JTTY_WSJTX_TAG). The protocol is in beta and
// has changed between betas; re-check against each new tag.
//
// Copyright (C) 2026 the WSJT-X authors (the Fortran) and the SimpleDigi
// authors (this port). GNU General Public License, version 3 or later.
#ifndef SIMPLEDIGI_JTTY_CODEC_H
#define SIMPLEDIGI_JTTY_CODEC_H
#include <cstdint>
#include <string>
#include <vector>

#define JTTY_WSJTX_TAG "v3.3.0-beta11"

namespace jtty {

// The 34 source bits of a frame as an integer: bit 1 of the specification
// (the first sent) is bit 33 of the integer, bit 34 (end of message) bit 0.
typedef uint64_t Frame;
enum { FRAME_BITS = 34, MAX_FRAMES = 16, MESSAGE_LEN = 80 };

enum AtomKind { ATOM_CALL = 0, ATOM_EXCH_NUM, ATOM_EXCH_LOC, ATOM_EXCH_PAIR,
                ATOM_EXCH_NUM_TIME, ATOM_CONTROL, ATOM_GRID4, ATOM_TEXT5 };
enum CallAction { CALL_CQ = 0, CALL_CALL, CALL_TU_CQ, CALL_CALL_TU, CALL_CALL_AGN, CALL_TU_NOW };
enum Role { ROLE_FIELD_ONLY = 0, ROLE_FULL = 1 };
enum NumberKind { NUM_SERIAL = 0, NUM_CQ_ZONE, NUM_ITU_ZONE, NUM_AGE, NUM_POWER, NUM_CHECK,
                  NUM_LICENSE_YEAR, NUM_GENERIC };
enum LocationKind { LOC_STATE_PROVINCE = 0, LOC_SECTION, LOC_COUNTRY_PREFIX, LOC_QTH, LOC_ADMIN_CODE };
enum PairSchema { PAIR_ZONE_LOC3 = 0, PAIR_CLASS_SECTION = 1 };
enum ExchangeProfile { EXCHANGE_UNKNOWN = 0, EXCHANGE_FIELD_DAY = 1, EXCHANGE_RTTY = 2 };

// One source atom (jtty_source_atom). text holds a call, a location token, a
// class letter, a grid or five TEXT5 characters, as the kind needs.
struct Atom {
	int kind = -1, subtype = 0, role = ROLE_FIELD_ONLY, value = 0, value2 = 0;
	std::string text;
};

// The 64 characters a TEXT5 atom carries, in index order.
extern const char ALPHABET[65];
// The CONTROL phrases, by id (0 to 17).
extern const char *const CONTROL_TEXT[18];
// The ARRL/RAC sections, index 1 to 86 (entry 0 is empty).
extern const char *const ARRL_SECTIONS[87];
int arrl_section_index(const std::string &s);   // 0 when not one

// Atoms -> frames and back. pack: false when the atom is not valid.
bool pack_atom(const Atom &a, bool eom, Frame &f);
// false: not a valid frame (reserved bit set, all-zero grammar word, an
// unassigned type, an out-of-range field, a call that is not a standard call)
bool unpack_atom(Frame f, Atom &a, bool &eom);
// The canonical text of an atom (TEXT5: its five characters, spaces kept).
bool render_atom(const Atom &a, std::string &text);

// The 28-bit call field (packjt77), for standard calls only.
bool pack28(const std::string &call, int &n28);        // false: not a standard call
bool unpack28(int n28, std::string &call);             // false: not a standard call
bool standard_call(const std::string &call);           // safe in a JTTY call atom

// Typed text folded to JTTY's alphabet: upper case, single spaces, none at
// either end, anything else '#' (normalize_jtty_message). At most 80 characters in.
std::string normalize_message(const std::string &raw);

// pack_jtty: the fewest frames for a message (after normalising it, and under
// the RTTY Roundup profile its serials). message is replaced by what will be
// sent. final false: the last frame does not carry end of message. Returns
// the number of frames, 0 for an empty message, -1 when it cannot be sent.
int pack_message(std::string &message, std::vector<Frame> &frames, int profile = EXCHANGE_UNKNOWN,
                 bool final = true, std::vector<int> *frame_starts = 0);

// unpack_jtty for one frame, as the decoder uses it: the frame's text as it
// goes into a received line (TEXT5's spaces as '~'), whether a structured atom
// leaves a separator column after it, and its end-of-message bit. false: the
// frame is not a valid source word.
bool unpack_frame(Frame f, std::string &decoded, bool &trailing_sep, bool &eom);

// unpack_jtty for a whole message: the text a person reads.
std::string unpack_message(const std::vector<Frame> &frames);

// A frame's 34 bits, first sent first, as 0/1 (the FEC's payload) and back.
void frame_to_bits(Frame f, int bits[FRAME_BITS]);
Frame bits_to_frame(const int bits[FRAME_BITS]);

} // namespace jtty
#endif
