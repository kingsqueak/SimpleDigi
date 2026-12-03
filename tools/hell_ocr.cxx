// hell_ocr.cxx -- read received Hellschreiber columns back as text.
//
// Hell sends pictures of characters, not codes, so a decoder has no text to
// score. This puts the received columns back in time order (each column is
// one pass from the first pixel sent to the last), samples them at the 14
// symbols a column the transmitter sends, and fits the transmitter's own font
// (feld::get_font_data, the font in the modem's feldfontnbr setting) to the result
// by dynamic programming: each step either skips one blank column or places
// one character. Gaps of five or more blank columns between characters are a
// space (the transmitter sends 2 between characters, 7 around a space).
// Every vertical phase of the column is tried; the best fit wins.
//
// A test tool (modem_decode -ocr): it lets the corpus check score Hell the way
// it scores the text modes. It is not part of the modem.
#include <cmath>
#include <string>
#include <vector>
#include "feld.h"
#include "poc_c.h"

namespace {
struct glyph { char c; int w; std::vector<int> cols; };
}

std::string hell_ocr(const poc::hell_rx &h, const simpledigi::Modem *m)
{
	const feld *f = dynamic_cast<const feld *>(m);
	const int L = h.len, N = (int)h.columns.size();
	if (!f || L < 7 || N < 4) return "";

	std::vector<glyph> font;
	for (int c = '!'; c <= '~'; c++) {
		glyph g; g.c = (char)c;
		for (int k = 0; k < 16; k++) {
			int bits = f->get_font_data((unsigned char)c, k);
			if (bits < 0) break;
			g.cols.push_back(bits);
		}
		g.w = (int)g.cols.size();
		if (g.w > 0) font.push_back(g);
	}

	// darkness 0..1 in time order (the modem draws signal as dark)
	std::vector<float> d((size_t)N * L);
	for (int n = 0; n < N; n++)
		for (int i = 0; i < L; i++) d[(size_t)n * L + i] = 1.0f - h.columns[n][i] / 255.0f;

	const float PENALTY = 0.5f;   // per character placed: no cheap fits in noise
	std::string best_text;
	double best_cost = 1e300;
	for (int p = 0; p < L; p++) {
		const int M = (int)((d.size() - p) / L);   // whole columns at this phase
		if (M < 4) continue;
		std::vector<float> G((size_t)M * 14), blank(M);
		for (int j = 0; j < M * 14; j++) {
			size_t pos = p + (size_t)((j + 0.5) * L / 14.0);
			G[j] = pos < d.size() ? d[pos] : 0.0f;
		}
		for (int x = 0; x < M; x++) {
			float s = 0;
			for (int r = 0; r < 14; r++) s += G[x * 14 + r];
			blank[x] = s;
		}
		std::vector<double> cost(M + 1, 1e300);
		std::vector<int> from(M + 1, -1), what(M + 1, -1);   // what: glyph index, -1 = blank column
		cost[0] = 0;
		for (int x = 0; x < M; x++) {
			if (cost[x] >= 1e299) continue;
			if (cost[x] + blank[x] < cost[x + 1]) { cost[x + 1] = cost[x] + blank[x]; from[x + 1] = x; what[x + 1] = -1; }
			for (size_t gi = 0; gi < font.size(); gi++) {
				const glyph &g = font[gi];
				if (x + g.w > M) continue;
				double c = cost[x] + PENALTY;
				for (int k = 0; k < g.w && c < cost[x + g.w]; k++) {
					const float *col = &G[(size_t)(x + k) * 14];
					int bits = g.cols[k];
					for (int r = 0; r < 14; r++) c += ((bits >> r) & 1) ? 1.0f - col[r] : col[r];
				}
				if (c < cost[x + g.w]) { cost[x + g.w] = c; from[x + g.w] = x; what[x + g.w] = (int)gi; }
			}
		}
		if (cost[M] >= best_cost) continue;
		best_cost = cost[M];
		// walk back, then read forward: characters, and spaces where the gap is wide
		std::vector<int> seq;
		for (int x = M; x > 0; x = from[x]) seq.push_back(what[x]);
		std::string text;
		int gap = 0;
		bool any = false;
		for (auto it = seq.rbegin(); it != seq.rend(); ++it) {
			if (*it < 0) { gap++; continue; }
			if (any && gap >= 5) text += ' ';
			text += font[*it].c;
			any = true;
			gap = 0;
		}
		best_text = text;
	}
	return best_text;
}
