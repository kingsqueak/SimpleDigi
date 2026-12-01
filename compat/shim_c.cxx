// shim_c.cxx -- the UI hooks of the Group C modems (Hell, FSQ, IFKP, WEFAX).
//
// Kept apart from compat/shim.cxx so that work on the engine host and on
// these modems does not touch the same file. Same rules as there: each hook
// calls the engine's sink when one is installed (compat/hooksink.h), and
// otherwise keeps what modem_decode needs, bounded.
#include <config.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "configuration.h"
#include "fl_digi.h"
#include "confdialog.h"
#include "poc.h"
#include "poc_c.h"
#include "hooksink.h"

namespace poc {
	hell_rx hell;
	size_t max_hell_columns = 200000;   // about 3 hours of Feld Hell, 20 minutes of Hell X9
	std::vector<proto_msg> proto_msgs;
	int calls_c[N_HOOKS_C];
	const char *hook_names_c[N_HOOKS_C] = { "put_rx_data", "set_HellBW/marquee" };
}
using namespace poc;
#define HOOK_C(n) calls_c[n]++

// ---- Hell -----------------------------------------------------------------------
// feld.cxx calls put_rx_data once a received column (SimpleDigi change; fldigi
// called it HellRcvWidth times to widen the picture). data holds the previous
// column, then the new one: fldigi stacks the two so that a character cut by
// the column phase is still seen whole. Only the new column leaves here; a
// display can stack it with the one before.
static Raster raster;
Raster *FHdisp = &raster;
static PocValuator w_sldrHellBW;
Fl_Value_Slider2 *sldrHellBW = &w_sldrHellBW;

void put_rx_data(int *data, int len)
{
	HOOK_C(0);
	int n = len / 2;
	if (n < 1 || n > 4096) return;
	unsigned char col[4096];
	for (int i = 0; i < n; i++) {
		int v = data[n + i];
		col[i] = (unsigned char)(v < 0 ? 0 : v > 255 ? 255 : v);
	}
	if (simpledigi::hook_sink) {
		static int width = 0, row = 0;
		if (width != n) {   // first column, or the column height setting changed
			if (width) simpledigi::hook_sink->image_end(row, 0);
			width = n; row = 0;
			simpledigi::hook_sink->image_start_kind(simpledigi::HookSink::IMAGE_HELL, n, 0);
		}
		simpledigi::hook_sink->image_row_grey(row++, n, col);
		return;
	}
	if (hell.len != n) { hell.columns.clear(); hell.len = n; }
	if (hell.columns.size() >= max_hell_columns) return;   // bounded: keep the first ones
	hell.columns.emplace_back(col, col + n);
}
