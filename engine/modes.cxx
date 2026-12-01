// modes.cxx -- the mode table.
//
// On branch engine-host this repeats the table in tools/modem_decode.cxx,
// because the mode registry (modems/base/registry.h, session S1b) was not
// merged when this was written. After the merge, replace the table below
// with a loop over simpledigi::all_modes(): the fields map one to one
// (name, mode, flush_s, make).
#include <config.h>
#include <cctype>
#include <cstring>
#include "modes.h"

#include "globals.h"
#include "psk.h"
#include "mt63.h"
#include "dominoex.h"
#include "throb.h"
#include "navtex.h"
#include "scamp.h"
#include "rtty.h"

template <class T> static modem *make(int m) { return new T((trx_mode)m); }

const std::vector<ModeInfo> &all_modes()
{
	static const std::vector<ModeInfo> table = {
		{ "BPSK31",  MODE_PSK31,   0, make<psk> },
		{ "BPSK63",  MODE_PSK63,   0, make<psk> },
		{ "QPSK31",  MODE_QPSK31,  0, make<psk> },
		{ "PSK125R", MODE_PSK125R, 0, make<psk> },
		{ "MT63-500S", MODE_MT63_500S,  8, make<mt63> },
		{ "MT63-500L", MODE_MT63_500L,  8, make<mt63> },
		{ "MT63-1KS",  MODE_MT63_1000S, 8, make<mt63> },
		{ "MT63-1KL",  MODE_MT63_1000L, 8, make<mt63> },
		{ "MT63-2KS",  MODE_MT63_2000S, 8, make<mt63> },
		{ "MT63-2KL",  MODE_MT63_2000L, 8, make<mt63> },
		{ "DOMEXM", MODE_DOMINOEXMICRO, 0, make<dominoex> },
		{ "DOMEX4", MODE_DOMINOEX4,  0, make<dominoex> },
		{ "DOMEX5", MODE_DOMINOEX5,  0, make<dominoex> },
		{ "DOMEX8", MODE_DOMINOEX8,  0, make<dominoex> },
		{ "DOMX11", MODE_DOMINOEX11, 0, make<dominoex> },
		{ "DOMX16", MODE_DOMINOEX16, 0, make<dominoex> },
		{ "DOMX22", MODE_DOMINOEX22, 0, make<dominoex> },
		{ "DOMX44", MODE_DOMINOEX44, 0, make<dominoex> },
		{ "DOMX88", MODE_DOMINOEX88, 0, make<dominoex> },
		{ "THROB1", MODE_THROB1,  0, make<throb> },
		{ "THROB2", MODE_THROB2,  0, make<throb> },
		{ "THROB4", MODE_THROB4,  0, make<throb> },
		{ "THRBX1", MODE_THROBX1, 0, make<throb> },
		{ "THRBX2", MODE_THROBX2, 0, make<throb> },
		{ "THRBX4", MODE_THROBX4, 0, make<throb> },
		{ "NAVTEX", MODE_NAVTEX, 0, make<navtex> },
		{ "SITORB", MODE_SITORB, 0, make<navtex> },
		{ "SCAMPFSK", MODE_SCAMPFSK, 0, make<scamp> },
		{ "SCAMPOOK", MODE_SCAMPOOK, 0, make<scamp> },
		{ "SCFSKFST", MODE_SCFSKFST, 0, make<scamp> },
		{ "SCFSKSLW", MODE_SCFSKSLW, 0, make<scamp> },
		{ "SCOOKSLW", MODE_SCOOKSLW, 0, make<scamp> },
		{ "SCFSKVSL", MODE_SCFSKVSL, 0, make<scamp> },
		{ "RTTY", MODE_RTTY, 0, make<rtty> },
	};
	return table;
}

const ModeInfo *find_mode(const std::string &name)
{
	for (const ModeInfo &m : all_modes()) {
		if (strlen(m.name) != name.size()) continue;
		size_t i = 0;
		for (; i < name.size(); i++)
			if (toupper((unsigned char)name[i]) != toupper((unsigned char)m.name[i])) break;
		if (i == name.size()) return &m;
	}
	return 0;
}
