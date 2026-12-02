// settings.cxx -- see settings.h
#include <config.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

// configuration.h's list of defaults names constants from these headers
#include <samplerate.h>
#include "configuration.h"
#include "soundconf.h"
#include "arq_io.h"
#include "macros.h"
#include "main.h"
#include "rtty.h"
#include "settings.h"

namespace {

enum Kind { K_BOOL, K_INT, K_DOUBLE, K_STRING, K_OTHER };
struct Entry { const char *name; const char *doc; Kind kind; void *ptr; void *dflt; };

// The defaults: a second copy of the struct, filled from the same list.
#undef ELEM_
#define ELEM_(type_, var_, tag_, doc_, ...) __VA_ARGS__,
configuration defaults = { CONFIG_LIST };
#undef ELEM_

Entry entry(const char *n, const char *d, bool *p, bool *q) { return { n, d, K_BOOL, p, q }; }
Entry entry(const char *n, const char *d, int *p, int *q) { return { n, d, K_INT, p, q }; }
Entry entry(const char *n, const char *d, double *p, double *q) { return { n, d, K_DOUBLE, p, q }; }
Entry entry(const char *n, const char *d, std::string *p, std::string *q) { return { n, d, K_STRING, p, q }; }
template <class T> Entry entry(const char *n, const char *d, T *p, T *q) { return { n, d, K_OTHER, p, q }; }

const std::vector<Entry> &table()
{
#define ELEM_(type_, var_, tag_, doc_, ...) entry(#var_, doc_, &progdefaults.var_, &defaults.var_),
	static const std::vector<Entry> t = { CONFIG_LIST };
#undef ELEM_
	return t;
}

const Entry *find(const std::string &name)
{
	for (const Entry &e : table())
		if (e.kind != K_OTHER && name == e.name) return &e;
	return 0;
}

Json read(Kind k, const void *p)
{
	switch (k) {
	case K_BOOL: return Json(*(const bool *)p);
	case K_INT: return Json(*(const int *)p);
	case K_DOUBLE: return Json(*(const double *)p);
	case K_STRING: return Json(*(const std::string *)p);
	default: return Json();
	}
}

bool write(const Entry &e, const Json &v)
{
	switch (e.kind) {
	case K_BOOL: if (!v.is_bool()) return false; *(bool *)e.ptr = v.boolean(); return true;
	case K_INT:
		if (!v.is_num() || v.num() != std::floor(v.num()) || std::fabs(v.num()) > 2147483647.0) return false;
		*(int *)e.ptr = (int)v.num();
		return true;
	case K_DOUBLE: if (!v.is_num()) return false; *(double *)e.ptr = v.num(); return true;
	case K_STRING: if (!v.is_str()) return false; *(std::string *)e.ptr = v.str(); return true;
	default: return false;
	}
}

// The page a modem setting goes on, from the source (tools/settings_groups.py).
struct GroupRow { const char *name, *group; };
struct PageRow { const char *id, *title; };
#define SETTING_GROUP(name_, group_) { name_, group_ },
#define SETTING_PAGE(id_, title_)
const GroupRow GROUPS[] = {
#include "settings_groups.inc"
};
#undef SETTING_GROUP
#undef SETTING_PAGE
#define SETTING_GROUP(name_, group_)
#define SETTING_PAGE(id_, title_) { id_, title_ },
const PageRow PAGES[] = {
	{ "engine", "Engine" },
#include "settings_groups.inc"
};
#undef SETTING_GROUP
#undef SETTING_PAGE

const char *group_of(const char *name)
{
	for (const GroupRow &g : GROUPS)
		if (strcmp(g.name, name) == 0) return g.group;
	return "unused";
}

// Settings that are a position in a list: the names of the positions, first
// is 0. fldigi keeps these in its dialogs, not in the settings list.
struct ChoiceRow { const char *name, *labels; };
const ChoiceRow CHOICES[] = {
	{ "rtty_shift", "23 Hz|85 Hz|160 Hz|170 Hz|182 Hz|200 Hz|240 Hz|350 Hz|425 Hz|850 Hz|Custom" },
	{ "rtty_baud", "45|45.45|50|56|75|100|110|150|200|300" },
	{ "rtty_bits", "5 (Baudot)|7 (ASCII)|8 (ASCII)" },
	{ "rtty_parity", "None|Even|Odd|Zero|One" },
	{ "rtty_stop", "1|1.5|2" },
};

Json choices_of(const char *name)
{
	for (const ChoiceRow &c : CHOICES) {
		if (strcmp(c.name, name) != 0) continue;
		Json out = Json::array();
		std::string all = c.labels;
		size_t at = 0;
		for (int value = 0; at <= all.size(); value++) {
			size_t bar = all.find('|', at);
			if (bar == std::string::npos) bar = all.size();
			Json e = Json::object();
			e["value"] = value;
			e["label"] = all.substr(at, bar - at);
			out.push(e);
			at = bar + 1;
		}
		return out;
	}
	return Json();
}

const char *kind_name(Kind k)
{
	return k == K_BOOL ? "bool" : k == K_INT ? "int" : k == K_DOUBLE ? "double" : "string";
}

// The engine's own settings, as a table of the same shape.
struct EngEntry { const char *name; const char *doc; Kind kind; void *ptr; void *dflt; };
EngineSettings engine_defaults;
const std::vector<EngEntry> &engine_table()
{
	EngineSettings &e = settings::engine, &d = engine_defaults;
	static const std::vector<EngEntry> t = {
		{ "port", "WebSocket port clients connect to (takes effect at the next start)", K_INT, &e.port, &d.port },
		{ "bind", "loopback: this machine only; lan: all interfaces (next start)", K_STRING, &e.bind, &d.bind },
		{ "allowedOrigins", "Web pages that may connect, as origins (http://localhost:5173), comma separated; empty: no web page may (next start)", K_STRING, &e.allowedOrigins, &d.allowedOrigins },
		{ "mode", "Mode the engine starts in", K_STRING, &e.mode, &d.mode },
		{ "carrierHz", "Audio carrier frequency", K_INT, &e.carrierHz, &d.carrierHz },
		{ "afc", "Automatic frequency control", K_BOOL, &e.afc, &d.afc },
		{ "squelch", "Squelch on", K_BOOL, &e.squelch, &d.squelch },
		{ "squelchLevel", "Squelch level, 0 to 100", K_DOUBLE, &e.squelchLevel, &d.squelchLevel },
		{ "reverse", "Reverse sideband sense", K_BOOL, &e.reverse, &d.reverse },
		{ "gainDb", "Gain applied to receive audio before the modem", K_DOUBLE, &e.gainDb, &d.gainDb },
		{ "audioSource", "Audio source opened at start: none, tci or wav", K_STRING, &e.audioSource, &d.audioSource },
		{ "tciHost", "TCI server host", K_STRING, &e.tciHost, &d.tciHost },
		{ "tciPort", "TCI server port", K_INT, &e.tciPort, &d.tciPort },
		{ "tciReceiver", "TCI receiver number", K_INT, &e.tciReceiver, &d.tciReceiver },
		{ "tciKind", "What to take from the TCI server: audio (the receiver's audio) or iq (a 9 kHz IQ window around its DDC centre)", K_STRING, &e.tciKind, &d.tciKind },
		{ "iqSwapServers", "TCI servers whose I/Q is swapped, host:port/device separated by ';'. Set with the I/Q swap switch while connected", K_STRING, &e.iqSwapServers, &d.iqSwapServers },
		{ "wavPath", "Recording to play when audioSource is wav", K_STRING, &e.wavPath, &d.wavPath },
		{ "txMaxSeconds", "Longest transmission, seconds: the engine unkeys after it (1 to 1800; read when a transmission starts)", K_INT, &e.txMaxSeconds, &d.txMaxSeconds },
		{ "txTuneMaxSeconds", "Longest tune carrier, seconds (1 to 120; read when a tune starts)", K_INT, &e.txTuneMaxSeconds, &d.txTuneMaxSeconds },
		{ "txLevelDb", "Level of transmit audio, dB (-60 to 0); set it with tx.set", K_DOUBLE, &e.txLevelDb, &d.txLevelDb },
		{ "tciFilterHz", "The receive filter asked of the radio when a TCI server is opened, Hz wide (0 to N on USB, mirrored on LSB; 0 leaves the radio's filter alone). A radio that keeps a narrower one gets a warning", K_INT, &e.tciFilterHz, &d.tciFilterHz },
		{ "txAudioHz", "IQ source: the audio frequency the transmitted tone is placed at, Hz (200 to 3500); the VFO is moved so the signal goes out on the frequency received on", K_INT, &e.txAudioHz, &d.txAudioHz },
	};
	return t;
}

} // namespace

namespace settings {

EngineSettings engine;

std::string default_path()
{
	std::string dir;
#if defined(_WIN32)
	const char *app = getenv("APPDATA");
	dir = std::string(app ? app : ".") + "\\SimpleDigi";
	return dir + "\\engine.json";
#elif defined(__APPLE__)
	const char *home = getenv("HOME");
	return std::string(home ? home : ".") + "/Library/Application Support/SimpleDigi/engine.json";
#else
	const char *xdg = getenv("XDG_CONFIG_HOME");
	const char *home = getenv("HOME");
	dir = (xdg && *xdg) ? std::string(xdg) : std::string(home ? home : ".") + "/.config";
	return dir + "/simpledigi/engine.json";
#endif
}

bool load(const std::string &path, std::string &err)
{
	std::ifstream in(path, std::ios::binary);
	if (!in) return true;   // first run
	std::stringstream ss;
	ss << in.rdbuf();
	Json j;
	if (!Json::parse(ss.str(), j, err)) { err = path + ": " + err; return false; }
	for (const auto &kv : j["engine"].items()) {
		std::string e;
		set("engine." + kv.first, kv.second, e);     // unknown or mistyped keys are skipped
	}
	for (const auto &kv : j["modem"].items()) {
		std::string e;
		set("modem." + kv.first, kv.second, e);
	}
	return true;
}

bool save(const std::string &path, std::string &err)
{
	Json j = Json::object();
	j["version"] = 1;
	Json eng = Json::object();
	for (const EngEntry &e : engine_table()) eng[e.name] = read(e.kind, e.ptr);
	j["engine"] = eng;
	Json mod = Json::object();
	for (const Entry &e : table()) {
		if (e.kind == K_OTHER) continue;
		Json now = read(e.kind, e.ptr), was = read(e.kind, e.dflt);
		if (now.dump() != was.dump()) mod[e.name] = now;
	}
	j["modem"] = mod;

	std::error_code ec;
	std::filesystem::path p = std::filesystem::u8path(path);
	if (p.has_parent_path()) std::filesystem::create_directories(p.parent_path(), ec);
	std::filesystem::path tmp = p;
	tmp += ".tmp";
	{
		std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
		if (!out) { err = "cannot write " + tmp.u8string(); return false; }
		out << j.dump(2) << "\n";
		if (!out.good()) { err = "cannot write " + tmp.u8string(); return false; }
	}
	std::filesystem::rename(tmp, p, ec);   // replaces the old file in one step
	if (ec) { err = "cannot replace " + path + ": " + ec.message(); return false; }
	return true;
}

bool get(const std::string &key, Json &value)
{
	if (key.compare(0, 7, "engine.") == 0) {
		for (const EngEntry &e : engine_table())
			if (key.substr(7) == e.name) { value = read(e.kind, e.ptr); return true; }
		return false;
	}
	if (key.compare(0, 6, "modem.") == 0) {
		const Entry *e = find(key.substr(6));
		if (!e) return false;
		value = read(e->kind, e->ptr);
		return true;
	}
	return false;
}

bool set(const std::string &key, const Json &value, std::string &err)
{
	if (key.compare(0, 7, "engine.") == 0) {
		for (const EngEntry &e : engine_table()) {
			if (key.substr(7) != e.name) continue;
			Entry x = { e.name, e.doc, e.kind, e.ptr, e.dflt };
			if (!write(x, value)) { err = "wrong type: " + key + " is " + kind_name(e.kind); return false; }
			return true;
		}
	} else if (key.compare(0, 6, "modem.") == 0) {
		const Entry *e = find(key.substr(6));
		if (e) {
			if (!write(*e, value)) { err = "wrong type: " + key + " is " + kind_name(e->kind); return false; }
			return true;
		}
	}
	err = "no setting named " + key;
	return false;
}

Json list(const std::string &prefix)
{
	Json out = Json::array();
	auto add = [&](const std::string &key, Kind k, const void *p, const void *d, const char *doc, const char *group, const Json &choices) {
		if (key.compare(0, prefix.size(), prefix) != 0) return;
		Json e = Json::object();
		e["key"] = key;
		e["type"] = kind_name(k);
		e["value"] = read(k, p);
		e["default"] = read(k, d);
		e["doc"] = doc;
		e["group"] = group;
		if (!choices.is_null()) e["choices"] = choices;
		out.push(e);
	};
	for (const EngEntry &e : engine_table()) add(std::string("engine.") + e.name, e.kind, e.ptr, e.dflt, e.doc, "engine", Json());
	for (const Entry &e : table())
		if (e.kind != K_OTHER) add(std::string("modem.") + e.name, e.kind, e.ptr, e.dflt, e.doc, group_of(e.name), choices_of(e.name));
	return out;
}

Json pages()
{
	Json out = Json::array();
	for (const PageRow &p : PAGES) {
		Json e = Json::object();
		e["id"] = p.id;
		e["title"] = p.title;
		out.push(e);
	}
	return out;
}

}
