// fldigi_import.cxx -- see fldigi_import.h
#include "fldigi_import.h"
#include "settings.h"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

namespace fldigi_import {
namespace {

// One setting the import reads: its key here, its tag in fldigi_def.xml,
// fldigi's defaults (a value equal to one was not chosen by the operator),
// and a factor for a number saved in another unit.
struct Row {
	std::string key, tag;
	std::vector<std::string> defaults;
	double scale;
};

const std::vector<Row> &rows()
{
	static std::vector<Row> t;
	if (!t.empty()) return t;
#define FLDIGI_TAG(name_, tag_, default_) t.push_back({ "modem." #name_, tag_, { default_ }, 1.0 });
#define FLDIGI_ALSO(name_, default_) t.back().defaults.push_back(default_);
#include "fldigi_tags.inc"
#undef FLDIGI_TAG
#undef FLDIGI_ALSO
	// TCIdigi's own (src/include/configuration.h there): the radio and the
	// transmit time limit, which TCIdigi kept in minutes.
	t.push_back({ "engine.tciHost", "TCI_HOST", { "127.0.0.1" }, 1.0 });
	t.push_back({ "engine.tciPort", "TCI_PORT", { "40001" }, 1.0 });
	t.push_back({ "engine.tciReceiver", "TCI_RX", { "0" }, 1.0 });
	t.push_back({ "engine.txMaxSeconds", "TX_TIMEOUT", { "5" }, 60.0 });
	// The sound card (S2e): devices by name, the clock corrections, the PTT
	// port. The PTT line itself is worked out below (TTYPTT with RTSPTT or DTRPTT).
	t.push_back({ "engine.soundInput", "PORTINDEVICE", { "" }, 1.0 });
	t.push_back({ "engine.soundOutput", "PORTOUTDEVICE", { "" }, 1.0 });
	t.push_back({ "engine.rxPpm", "RXCORR", { "0" }, 1.0 });
	t.push_back({ "engine.txPpm", "TXCORR", { "0" }, 1.0 });
	t.push_back({ "engine.pttPort", "PTTDEV", { "/dev/ttyS0", "/dev/ttyd0", "/dev/tty00", "COM1", "/dev/ptt" }, 1.0 });
	return t;
}

// Settings fldigi saved whose meaning is not the same here: not taken, and
// said so when the operator had changed them.
struct Left { const char *tag, *why; };
const Left LEFT[] = {
	// fldigi moved this to the width of each Hell mode when the mode changed,
	// so the file holds the width of the mode used last; SimpleDigi's 0
	// (Auto) gives each mode its own (S4i).
	{ "HELL_BW0", "the Hell filter width: fldigi saved the width of the Hell mode used last; SimpleDigi sets each mode's width itself (Auto)" },
};

// "&amp;" and the others, and &#N; / &#xN; (as UTF-8).
std::string unescape(const std::string &s)
{
	std::string out;
	for (size_t i = 0; i < s.size(); i++) {
		if (s[i] != '&') { out += s[i]; continue; }
		size_t semi = s.find(';', i);
		if (semi == std::string::npos || semi - i > 10) { out += s[i]; continue; }
		std::string ent = s.substr(i + 1, semi - i - 1);
		long cp = -1;
		if (ent == "lt") cp = '<';
		else if (ent == "gt") cp = '>';
		else if (ent == "amp") cp = '&';
		else if (ent == "quot") cp = '"';
		else if (ent == "apos") cp = '\'';
		else if (ent.size() > 1 && ent[0] == '#')
			cp = (ent[1] == 'x' || ent[1] == 'X') ? strtol(ent.c_str() + 2, 0, 16) : strtol(ent.c_str() + 1, 0, 10);
		if (cp <= 0 || cp > 0x10FFFF) { out += s[i]; continue; }
		if (cp < 0x80) out += (char)cp;
		else if (cp < 0x800) { out += (char)(0xC0 | (cp >> 6)); out += (char)(0x80 | (cp & 0x3F)); }
		else if (cp < 0x10000) { out += (char)(0xE0 | (cp >> 12)); out += (char)(0x80 | ((cp >> 6) & 0x3F)); out += (char)(0x80 | (cp & 0x3F)); }
		else { out += (char)(0xF0 | (cp >> 18)); out += (char)(0x80 | ((cp >> 12) & 0x3F)); out += (char)(0x80 | ((cp >> 6) & 0x3F)); out += (char)(0x80 | (cp & 0x3F)); }
		i = semi;
	}
	return out;
}

// The elements inside <FLDIGI_DEFS>: tag -> text. Comments are skipped.
bool elements(const std::string &x, std::map<std::string, std::string> &out, std::string &err)
{
	size_t root = x.find("<FLDIGI_DEFS>");
	if (root == std::string::npos) { err = "not a settings file of fldigi or TCIdigi (no <FLDIGI_DEFS>)"; return false; }
	size_t p = root + 13;
	while ((p = x.find('<', p)) != std::string::npos) {
		if (x.compare(p, 4, "<!--") == 0) {
			size_t e = x.find("-->", p + 4);
			if (e == std::string::npos) break;
			p = e + 3;
			continue;
		}
		if (x.compare(p, 2, "</") == 0) { p += 2; continue; }   // </FLDIGI_DEFS>
		size_t gt = x.find('>', p);
		if (gt == std::string::npos) break;
		std::string tag = x.substr(p + 1, gt - p - 1);
		if (tag.empty() || tag.back() == '/' || tag.find_first_of(" \t\r\n") != std::string::npos) { p = gt + 1; continue; }
		std::string close = "</" + tag + ">";
		size_t end = x.find(close, gt + 1);
		if (end == std::string::npos) { p = gt + 1; continue; }
		out[tag] = unescape(x.substr(gt + 1, end - gt - 1));
		p = end + close.size();
	}
	return true;
}

std::string trim(const std::string &s)
{
	size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
	return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

// fldigi's text as a value of the setting's type; false when it is not one.
bool convert(const std::string &type, const std::string &raw, double scale, Json &v)
{
	if (type == "string") { v = Json(raw); return true; }
	std::string t = trim(raw);
	if (type == "bool") {
		if (t == "1" || t == "true") { v = Json(true); return true; }
		if (t == "0" || t == "false") { v = Json(false); return true; }
		return false;
	}
	if (t.empty()) return false;
	char *end = 0;
	double d = strtod(t.c_str(), &end);
	if (*end || !std::isfinite(d)) return false;
	d *= scale;
	if (type == "int") {
		if (d != std::floor(d) || std::fabs(d) > 2147483647.0) return false;
		v = Json((int)d);
		return true;
	}
	v = Json(d);
	return true;
}

bool equal(const Json &a, const Json &b)
{
	if (a.is_num() && b.is_num()) return a.num() == b.num();
	return a.dump() == b.dump();
}

} // namespace

std::vector<std::string> default_paths()
{
	std::vector<std::string> out;
#if defined(_WIN32)
	const std::string home = settings::env("USERPROFILE");   // UTF-8, as u8path() below reads it
	if (!home.empty()) out.push_back(home + "\\fldigi.files\\fldigi_def.xml");
#else
	const std::string home = settings::env("HOME");
	if (!home.empty()) {
		out.push_back(home + "/.tcidigi/fldigi_def.xml");
		out.push_back(home + "/.fldigi/fldigi_def.xml");
	}
#endif
	return out;
}

std::string find_default()
{
	for (const std::string &p : default_paths()) {
		std::error_code ec;
		if (std::filesystem::is_regular_file(std::filesystem::u8path(p), ec)) return p;
	}
	return "";
}

bool plan(const std::string &path, Plan &out, std::string &err)
{
	out = Plan();
	out.path = path;
	std::ifstream in(std::filesystem::u8path(path), std::ios::binary);
	if (!in) { err = "cannot read " + path; return false; }
	// fldigi_def.xml is some tens of kilobytes; a file far larger is not one,
	// and is not read whole into memory to find that out.
	const std::streamoff MAX_FILE = 16 << 20;
	in.seekg(0, std::ios::end);
	const std::streamoff size = in.tellg();
	if (size < 0 || size > MAX_FILE) { err = path + ": not a file of 16 MB at most: not an fldigi settings file"; return false; }
	in.seekg(0, std::ios::beg);
	std::string text((size_t)size, '\0');
	if (size > 0 && !in.read(&text[0], size)) { err = "cannot read " + path; return false; }
	std::map<std::string, std::string> el;
	if (!elements(text, el, err)) { err = path + ": " + err; return false; }

	for (const Row &r : rows()) {
		bool left = false;
		for (const Left &l : LEFT) left = left || r.tag == l.tag;
		if (left) continue;   // below
		auto it = el.find(r.tag);
		if (it == el.end()) { out.missing++; continue; }
		std::string type = settings::type_of(r.key);
		if (type.empty()) continue;   // a row for a setting this engine does not have
		Json v;
		if (!convert(type, it->second, r.scale, v)) {
			out.refused.push_back({ r.key, r.tag, it->second, "not a" + std::string(type == "int" ? "n int" : " " + type) });
			continue;
		}
		bool chosen = true;
		for (const std::string &d : r.defaults) {
			Json dv;
			if (convert(type, d, r.scale, dv) && equal(dv, v)) chosen = false;
		}
		if (!chosen) { out.not_chosen++; continue; }
		Json now;
		settings::get(r.key, now);
		if (equal(now, v)) { out.same++; continue; }
		std::string why;
		if (!settings::check(r.key, v, why)) { out.refused.push_back({ r.key, r.tag, it->second, why }); continue; }
		out.changes.push_back({ r.key, r.tag, now, v });
	}
	// PTT on a serial line: fldigi's "use separate serial port PTT" with RTS
	// or DTR ticked becomes engine.pttMethod rts or dtr.
	{
		auto on = [&](const char *tag) { auto it = el.find(tag); return it != el.end() && (trim(it->second) == "1" || trim(it->second) == "true"); };
		if (on("TTYPTT") && (on("RTSPTT") || on("DTRPTT"))) {
			Json v(std::string(on("RTSPTT") ? "rts" : "dtr")), now;
			settings::get("engine.pttMethod", now);
			std::string why;
			if (equal(now, v)) out.same++;
			else if (settings::check("engine.pttMethod", v, why)) out.changes.push_back({ "engine.pttMethod", on("RTSPTT") ? "RTSPTT" : "DTRPTT", now, v });
		}
	}
	for (const Left &l : LEFT) {
		auto it = el.find(l.tag);
		if (it == el.end()) continue;
		// HELL_BW0's default in fldigi is 245: only an operator's choice is worth a word
		if (strcmp(l.tag, "HELL_BW0") == 0) {
			Json v;
			if (convert("double", it->second, 1.0, v) && v.num() == 245.0) continue;
		}
		out.left.push_back(std::string(l.tag) + ": " + l.why);
	}
	return true;
}

Json to_json(const Plan &p)
{
	Json j = Json::object();
	j["path"] = p.path;
	Json ch = Json::array();
	for (const Change &c : p.changes) {
		Json e = Json::object();
		e["key"] = c.key;
		e["label"] = settings::label_of(c.key);
		e["fldigiTag"] = c.tag;
		e["from"] = c.from;
		e["to"] = c.to;
		ch.push(e);
	}
	j["changes"] = ch;
	Json rf = Json::array();
	for (const Refused &r : p.refused) {
		Json e = Json::object();
		e["key"] = r.key;
		e["label"] = settings::label_of(r.key);
		e["fldigiTag"] = r.tag;
		e["text"] = r.text;
		e["reason"] = r.why;
		rf.push(e);
	}
	j["refused"] = rf;
	Json lf = Json::array();
	for (const std::string &s : p.left) lf.push(s);
	j["notTaken"] = lf;
	j["notChosen"] = p.not_chosen;
	j["same"] = p.same;
	j["missing"] = p.missing;
	return j;
}

std::string to_text(const Plan &p)
{
	std::string s = "from " + p.path + ":\n";
	for (const Change &c : p.changes)
		s += "  " + c.key + " (" + settings::label_of(c.key) + "): " + c.from.dump() + " -> " + c.to.dump() + "\n";
	if (p.changes.empty()) s += "  nothing to change\n";
	for (const Refused &r : p.refused)
		s += "  not taken: " + r.key + " = \"" + r.text + "\": " + r.why + "\n";
	for (const std::string &l : p.left) s += "  not taken: " + l + "\n";
	char b[200];
	snprintf(b, sizeof b, "%zu to change; %d left at SimpleDigi's default (never changed in fldigi), %d already the same, %d not in the file\n",
		p.changes.size(), p.not_chosen, p.same, p.missing);
	return s + b;
}

}
