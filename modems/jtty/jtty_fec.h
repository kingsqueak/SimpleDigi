// jtty_fec.h -- JTTY's channel coding: CRC-12, the K=10 tail-biting
// convolutional code, the 13-symbol sync and the list decoder.
//
// A C++ port of WSJT-X's lib/jtty/tbcc.f90 (tbcc_encode, encode_crc12),
// jtty_fec_mod.f90, jtty_tbcc_list_decoder.f90 (the packed WAVA list decoder,
// jtty_tbcc_list_wava_optimized) and jtty_tbcc_decoder.f90 (the decode
// ladder). Followed: WSJT-X v3.3.0-beta11 (see jtty_codec.h).
//
// Copyright (C) 2026 the WSJT-X authors (the Fortran) and the SimpleDigi
// authors (this port). GNU General Public License, version 3 or later.
#ifndef SIMPLEDIGI_JTTY_FEC_H
#define SIMPLEDIGI_JTTY_FEC_H
#include <complex>
#include <cstdint>
#include <vector>
#include "jtty_codec.h"

namespace jtty {

enum {
	PAYLOAD_BITS = 34, CRC_BITS = 12, INFO_BITS = 46,   // 34 + CRC-12, one tone each
	NSYNC = 13, NDATA = 46, NSYM = 59,                 // a frame's channel symbols
	RESERVED_BIT = 33,                                 // 1-based, always 0
	MAX_HYPOTHESES = 4
};

// The sync tones, sent before the data of every frame.
extern const int SYNC_TONES[NSYNC];

// CRC-12 (polynomial 0x80F) of n bits, first bit first.
int crc12(const int *bits, int n);
// A 46-bit word whose CRC-12 checks.
bool crc_valid(const int bits[INFO_BITS]);

// The 46 data tones for a 34-bit payload (CRC appended, tail-biting encode).
void tbcc_encode(const int payload[PAYLOAD_BITS], int tones[NDATA]);
// A frame's 59 channel tones: sync, then data.
void frame_tones(Frame f, int tones[NSYM]);

typedef std::complex<float> Corr4[4];   // one symbol's correlation with each tone

// What the decode ladder did (jtty_tbcc_decode_result).
struct DecodeResult {
	int rank = 0;               // the accepted hypothesis, 1-based
	int candidates = 0;         // hypotheses returned by the accepting rung
	int pool = 0;               // closed paths in that rung's pool
	int coherent_length = 0;    // 1, 2 or 4
	int rungs = 0;              // rungs tried (4: the half-symbol rung)
	double metric = 0;
	bool half_symbol = false;
};

// One coherent length's list decoder: its trellis tables and scratch space.
// Not shared between threads.
class ListDecoder {
public:
	explicit ListDecoder(int coherent_length);
	// The list of up to MAX_HYPOTHESES closed codewords, best first.
	// Returns how many; bits[h] is hypothesis h's 46 bits.
	int decode(const Corr4 *corr, int bits[][INFO_BITS], bool crc_ok[], double clean_metric[],
	           int *pool_count = 0);
private:
	struct Survivor { double metric; uint64_t key; };
	struct PoolEntry { uint64_t identity; int start_state; double clean, wava; };
	int L, blocks;
	std::vector<int> block_start, block_len;                  // 0-based starts
	std::vector<uint64_t> branch_identity;                    // [block][word]
	std::vector<int> end_state, seq_index;                    // [block][state][word]
	std::vector<int> energy_offset;
	std::vector<double> energy;
	std::vector<Survivor> prev, cur;                          // [state][4]
	std::vector<PoolEntry> pool;
	std::vector<int> hash_index;
	void energies(const Corr4 *corr);
	void advance(int block);
	double score(uint64_t identity, bool &closed) const;
	int idx(int block, int state, int word) const { return (block * 512 + state) * 16 + word; }
};

// The decode ladder: coherent lengths 1, 2 and 4 on the symbol correlations,
// then length 1 on the half-symbol energies (their real parts). The first
// rung whose best CRC-valid hypothesis is not all zero wins.
class FrameDecoder {
public:
	FrameDecoder() : l1(1), l2(2), l4(4) {}
	bool decode(const Corr4 *corr, const Corr4 *half, int payload[PAYLOAD_BITS], DecodeResult *result = 0);
private:
	ListDecoder l1, l2, l4;
	bool rung(ListDecoder &d, const Corr4 *corr, int payload[PAYLOAD_BITS], DecodeResult &r);
};

} // namespace jtty
#endif
