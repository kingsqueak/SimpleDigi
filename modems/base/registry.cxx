// registry.cxx -- the mode registry, and fldigi's mode_info[] table built from it.
#include <config.h>
#include <algorithm>
#include <cctype>
#include <cstring>
#include "registry.h"

namespace simpledigi {

static std::vector<const mode_entry *> &store()
{
	static std::vector<const mode_entry *> v;   // built on first use: safe during static init
	return v;
}

// ---- mode_info -------------------------------------------------------------
// The copied modem code reads mode_info[mode].sname, .adif_name, .vid_name,
// .mode and .iface_io. mode_info is declared const in fldigi's globals.h, so
// it is constant-initialised here with pointers into writable text buffers,
// which register_modes() fills in. Static storage is zeroed before any
// initialiser runs, so registration order between files does not matter.
namespace {
struct mode_text { char sname[24], name[24], pskmail[2], adif[24], emode[16], esub[24], vid[16]; };
mode_text text[NUM_MODES];
modem *slot[NUM_MODES];

void copy(char *dst, size_t n, const char *src)
{
	if (!src) src = "";
	strncpy(dst, src, n - 1);
	dst[n - 1] = 0;
}
}

void register_modes(const mode_entry *e, int n)
{
	for (int i = 0; i < n; i++) {
		const mode_entry &m = e[i];
		store().push_back(&m);
		if (m.mode < 0 || m.mode >= NUM_MODES) continue;
		mode_text &t = text[m.mode];
		copy(t.sname, sizeof t.sname, m.name);
		copy(t.name, sizeof t.name, m.long_name);
		copy(t.adif, sizeof t.adif, m.log_name);
		copy(t.emode, sizeof t.emode, m.adif_mode);
		copy(t.esub, sizeof t.esub, m.adif_submode);
		copy(t.vid, sizeof t.vid, m.vid_name);
	}
}

const std::vector<const mode_entry *> &all_modes()
{
	std::vector<const mode_entry *> &v = store();
	std::sort(v.begin(), v.end(), [](const mode_entry *a, const mode_entry *b) { return a->mode < b->mode; });
	return v;
}

static bool same_name(const char *a, const char *b)
{
	for (; *a && *b; a++, b++) {
		char x = (char)toupper((unsigned char)*a), y = (char)toupper((unsigned char)*b);
		if (x == '_') x = '/';
		if (y == '_') y = '/';
		if (x != y) return false;
	}
	return *a == *b;
}

const mode_entry *find_mode(const char *name)
{
	for (const mode_entry *m : store()) if (same_name(m->name, name)) return m;
	return 0;
}

const mode_entry *find_mode(trx_mode mode)
{
	for (const mode_entry *m : store()) if (m->mode == mode) return m;
	return 0;
}

} // namespace simpledigi

using simpledigi::text;
using simpledigi::slot;
// iface_io (ARQ/KISS availability) is not used by the engine: 0 for every mode.
#define MI(i) { (i), &slot[i], text[i].sname, text[i].name, text[i].pskmail, text[i].adif, \
	text[i].emode, text[i].esub, text[i].vid, 0 }
#define MI10(b) MI(b), MI(b + 1), MI(b + 2), MI(b + 3), MI(b + 4), MI(b + 5), MI(b + 6), MI(b + 7), MI(b + 8), MI(b + 9)
static_assert(NUM_MODES == 169, "globals.h changed: adjust the mode_info initialiser below");
const struct mode_info_t mode_info[NUM_MODES] = {
	MI10(0), MI10(10), MI10(20), MI10(30), MI10(40), MI10(50), MI10(60), MI10(70), MI10(80), MI10(90),
	MI10(100), MI10(110), MI10(120), MI10(130), MI10(140), MI10(150),
	MI(160), MI(161), MI(162), MI(163), MI(164), MI(165), MI(166), MI(167), MI(168),
};
