// jtty_fec.cxx -- JTTY's channel coding (see jtty_fec.h).
#include "jtty_fec.h"
#include <algorithm>
#include <cstring>

namespace jtty {

const int SYNC_TONES[NSYNC] = { 0, 2, 2, 3, 0, 0, 3, 2, 1, 3, 1, 2, 0 };

namespace {

const int NU = 9, NSTATES = 512, STATE_MASK = 0x1FF, REG_MASK = 0x3FF;
const int G0 = 01167, G1 = 01545, CRC_POLY = 0x80F;
const int WIDTH = 4, WRAPS = 2;
const int ORIGIN_BITS = 11;
const uint64_t VALID = 1ull << (INFO_BITS + ORIGIN_BITS);
const double NEGATIVE = -1.7976931348623157e308;

inline int parity(int v) { return __builtin_popcount((unsigned)v) & 1; }

inline void transition(int state, int bit, int &next, int &tone)
{
	const int reg = ((state << 1) | bit) & REG_MASK;
	const int b0 = parity(reg & G0), b1 = parity(reg & G1);
	tone = 2 * b0 + (b0 ^ b1);
	next = reg & STATE_MASK;
}

inline bool valid(uint64_t key) { return key & VALID; }

// packed_survivor_precedes: the larger metric, then the smaller key
inline bool precedes(double am, uint64_t ak, double bm, uint64_t bk)
{
	if (am > bm) return true;
	if (am < bm) return false;
	return ak < bk;
}

} // namespace

int crc12(const int *bits, int n)
{
	int reg = 0;
	for (int i = 0; i < n; i++) {
		reg ^= (bits[i] & 1) << (CRC_BITS - 1);
		reg = (reg & 0x800) ? ((reg << 1) ^ CRC_POLY) : (reg << 1);
		reg &= 0xFFF;
	}
	return reg;
}

bool crc_valid(const int bits[INFO_BITS]) { return crc12(bits, INFO_BITS) == 0; }

void tbcc_encode(const int payload[PAYLOAD_BITS], int tones[NDATA])
{
	int info[INFO_BITS];
	memcpy(info, payload, sizeof(int) * PAYLOAD_BITS);
	const int crc = crc12(payload, PAYLOAD_BITS);
	for (int i = 0; i < CRC_BITS; i++) info[PAYLOAD_BITS + i] = (crc >> (CRC_BITS - 1 - i)) & 1;
	int state = 0;   // tail-biting: start where the last nu bits leave the register
	for (int t = INFO_BITS - NU; t < INFO_BITS; t++) state = ((state << 1) | info[t]) & STATE_MASK;
	for (int t = 0; t < INFO_BITS; t++) transition(state, info[t], state, tones[t]);
}

void frame_tones(Frame f, int tones[NSYM])
{
	int bits[FRAME_BITS];
	frame_to_bits(f, bits);
	memcpy(tones, SYNC_TONES, sizeof SYNC_TONES);
	tbcc_encode(bits, tones + NSYNC);
}

// ---- the list decoder ------------------------------------------------------

ListDecoder::ListDecoder(int coherent_length) : L(coherent_length)
{
	blocks = (INFO_BITS + L - 1) / L;
	block_start.resize(blocks);
	block_len.resize(blocks);
	energy_offset.resize(blocks);
	branch_identity.assign(blocks * 16, 0);
	end_state.assign(blocks * NSTATES * 16, 0);
	seq_index.assign(blocks * NSTATES * 16, 0);
	int ecount = 0;
	for (int b = 0; b < blocks; b++) {
		block_start[b] = b * L;
		block_len[b] = std::min(L, INFO_BITS - block_start[b]);
		energy_offset[b] = ecount;
		ecount += 1 << (2 * block_len[b]);
		const int n = block_len[b];
		for (int word = 0; word < (1 << n); word++) {
			uint64_t id = 0;
			for (int k = 0; k < n; k++)
				if ((word >> (n - 1 - k)) & 1) id |= 1ull << (INFO_BITS - 1 - (block_start[b] + k));
			branch_identity[b * 16 + word] = id;
			for (int s = 0; s < NSTATES; s++) {
				int st = s, tw = 0, tone;
				for (int k = 0; k < n; k++) {
					transition(st, (word >> (n - 1 - k)) & 1, st, tone);
					tw = 4 * tw + tone;
				}
				end_state[idx(b, s, word)] = st;
				seq_index[idx(b, s, word)] = energy_offset[b] + tw;
			}
		}
	}
	energy.resize(ecount);
	prev.resize(NSTATES * WIDTH);
	cur.resize(NSTATES * WIDTH);
	pool.reserve(NSTATES * WIDTH);
	hash_index.resize(4096);
}

// precompute_sequence_energies: |sum of a block's correlations|^2 / L for every
// tone sequence, the sum in single precision as WSJT-X does it
void ListDecoder::energies(const Corr4 *corr)
{
	for (int b = 0; b < blocks; b++) {
		const int n = block_len[b], s0 = block_start[b];
		const double norm = 1.0 / n;
		const int prefixes = 1 << (2 * (n - 1));
		for (int pw = 0; pw < prefixes; pw++) {
			std::complex<float> p(0, 0);
			for (int k = 0; k < n - 1; k++) p += corr[s0 + k][(pw >> (2 * (n - 2 - k))) & 3];
			const Corr4 &last = corr[s0 + n - 1];
			for (int t = 0; t < 4; t++) {
				const float re = p.real() + last[t].real(), im = p.imag() + last[t].imag();
				const float e = re * re + im * im;
				energy[energy_offset[b] + 4 * pw + t] = (double)e * norm;
			}
		}
	}
}

void ListDecoder::advance(int b)
{
	const int n = block_len[b], bc = 1 << n, stride = NSTATES / bc;
	const bool prune_block = block_start[b] <= RESERVED_BIT - 1 && block_start[b] + n > RESERVED_BIT - 1;
	const bool dedupe = b == 0;
	for (int es = 0; es < NSTATES; es++) {
		Survivor *sel = &cur[es * WIDTH];
		for (int r = 0; r < WIDTH; r++) sel[r] = Survivor{ NEGATIVE, 0 };
		const int word = es & (bc - 1);
		const uint64_t bid = branch_identity[b * 16 + word];
		if (prune_block && ((bid >> (INFO_BITS - RESERVED_BIT)) & 1)) continue;
		for (int s = es / bc; s < NSTATES; s += stride) {
			const double bm = energy[seq_index[idx(b, s, word)]];
			const Survivor *ps = &prev[s * WIDTH];
			for (int r = 0; r < WIDTH; r++) {
				if (!valid(ps[r].key)) continue;
				const double m = ps[r].metric + bm;
				if (valid(sel[WIDTH - 1].key) && m < sel[WIDTH - 1].metric) break;   // ranks are sorted
				const uint64_t key = ps[r].key | bid;
				// insert_packed_survivor
				if (dedupe) {
					bool drop = false;
					for (int k = 0; k < WIDTH; k++) {
						if (!valid(sel[k].key) || sel[k].key != key) continue;
						if (m <= sel[k].metric) { drop = true; break; }
						for (int j = k; j < WIDTH - 1; j++) sel[j] = sel[j + 1];
						sel[WIDTH - 1].key = 0;
						break;
					}
					if (drop) continue;
				}
				int slot = WIDTH;
				for (int k = 0; k < WIDTH; k++)
					if (!valid(sel[k].key) || precedes(m, key, sel[k].metric, sel[k].key)) { slot = k; break; }
				if (slot == WIDTH) continue;
				for (int k = WIDTH - 1; k > slot; k--) sel[k] = sel[k - 1];
				sel[slot] = Survivor{ m, key };
			}
		}
	}
}

// score_planned_identity: the clean single-frame metric of a complete word
double ListDecoder::score(uint64_t id, bool &closed) const
{
	int start = 0;
	for (int i = INFO_BITS - NU; i < INFO_BITS; i++) start = ((start << 1) | (int)((id >> i) & 1)) & STATE_MASK;
	int st = start;
	double m = 0;
	for (int b = 0; b < blocks; b++) {
		int word = 0;
		for (int k = 0; k < block_len[b]; k++) word = 2 * word + (int)((id >> (block_start[b] + k)) & 1);
		m += energy[seq_index[idx(b, st, word)]];
		st = end_state[idx(b, st, word)];
	}
	closed = st == start;
	return m;
}

int ListDecoder::decode(const Corr4 *corr, int bits[][INFO_BITS], bool crc_ok[], double clean_metric[],
                        int *pool_count)
{
	energies(corr);
	for (int s = 0; s < NSTATES; s++) {
		for (int r = 0; r < WIDTH; r++) prev[s * WIDTH + r] = Survivor{ NEGATIVE, 0 };
		prev[s * WIDTH] = Survivor{ 0.0, VALID | ((uint64_t)s << INFO_BITS) };
	}
	for (int w = 0; w < WRAPS; w++) {
		for (int s = 0; s < NSTATES; s++)   // reset_packed_frame_identity
			for (int r = 0; r < WIDTH; r++)
				if (valid(prev[s * WIDTH + r].key)) prev[s * WIDTH + r].key = VALID | ((uint64_t)s << INFO_BITS);
		for (int b = 0; b < blocks; b++) {
			advance(b);
			prev.swap(cur);
		}
	}

	// the pool: closed paths, one entry per 46-bit word
	pool.clear();
	std::fill(hash_index.begin(), hash_index.end(), -1);
	const uint64_t mask46 = (1ull << INFO_BITS) - 1;
	for (int s = 0; s < NSTATES; s++) {
		for (int r = 0; r < WIDTH; r++) {
			const Survivor &sv = prev[s * WIDTH + r];
			if (!valid(sv.key)) continue;
			if ((int)((sv.key >> INFO_BITS) & ((1u << ORIGIN_BITS) - 1)) != s) continue;
			uint64_t id = 0;   // reverse_identity: bit p-1 holds information bit p
			const uint64_t k = sv.key & mask46;
			for (int i = 0; i < INFO_BITS; i++) if ((k >> i) & 1) id |= 1ull << (INFO_BITS - 1 - i);
			int h = (int)(id % hash_index.size());
			while (hash_index[h] >= 0 && pool[hash_index[h]].identity != id) h = (h + 1) % (int)hash_index.size();
			if (hash_index[h] >= 0) {
				PoolEntry &p = pool[hash_index[h]];
				if (sv.metric > p.wava || (!(sv.metric < p.wava) && s < p.start_state)) {
					p.wava = sv.metric;
					p.start_state = s;
				}
				continue;
			}
			hash_index[h] = (int)pool.size();
			bool closed;
			const double clean = score(id, closed);
			pool.push_back(PoolEntry{ id, s, clean, sv.metric });
		}
	}
	if (pool_count) *pool_count = (int)pool.size();
	auto before = [](const PoolEntry &a, const PoolEntry &b) {
		if (a.clean > b.clean) return true;
		if (a.clean < b.clean) return false;
		if (a.identity != b.identity) return a.identity < b.identity;
		if (a.start_state != b.start_state) return a.start_state < b.start_state;
		return a.wava > b.wava;
	};
	const int count = std::min((int)pool.size(), (int)MAX_HYPOTHESES);
	std::partial_sort(pool.begin(), pool.begin() + count, pool.end(), before);
	for (int h = 0; h < count; h++) {
		for (int i = 0; i < INFO_BITS; i++) bits[h][i] = (int)((pool[h].identity >> i) & 1);
		crc_ok[h] = crc_valid(bits[h]);
		clean_metric[h] = pool[h].clean;
	}
	return count;
}

// ---- the ladder --------------------------------------------------------------

bool FrameDecoder::rung(ListDecoder &d, const Corr4 *corr, int payload[PAYLOAD_BITS], DecodeResult &r)
{
	int bits[MAX_HYPOTHESES][INFO_BITS];
	bool ok[MAX_HYPOTHESES];
	double metric[MAX_HYPOTHESES];
	int pool = 0;
	const int n = d.decode(corr, bits, ok, metric, &pool);
	r.candidates = n;
	r.pool = pool;
	for (int h = 0; h < n; h++) {
		if (!ok[h]) continue;
		bool zero = true;
		for (int i = 0; i < PAYLOAD_BITS && zero; i++) zero = bits[h][i] == 0;
		if (zero) return false;   // the all-zero sentinel ends the rung
		memcpy(payload, bits[h], sizeof(int) * PAYLOAD_BITS);
		r.rank = h + 1;
		r.metric = metric[h];
		return true;
	}
	return false;
}

bool FrameDecoder::decode(const Corr4 *corr, const Corr4 *half, int payload[PAYLOAD_BITS], DecodeResult *result)
{
	DecodeResult r;
	ListDecoder *rungs[3] = { &l1, &l2, &l4 };
	const int lengths[3] = { 1, 2, 4 };
	memset(payload, 0, sizeof(int) * PAYLOAD_BITS);
	for (int i = 0; i < 3; i++) {
		r.coherent_length = lengths[i];
		r.rungs = i + 1;
		if (rung(*rungs[i], corr, payload, r)) {
			if (result) *result = r;
			return true;
		}
	}
	r.coherent_length = 1;
	const bool ok = rung(l1, half, payload, r);
	if (!ok) {
		memset(payload, 0, sizeof(int) * PAYLOAD_BITS);
		r = DecodeResult();   // as WSJT-X: a failed ladder reports only the rungs tried
	}
	r.rungs = 4;
	r.half_symbol = ok;
	if (result) *result = r;
	return ok;
}

} // namespace jtty
