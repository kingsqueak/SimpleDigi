// settings_store.cxx -- see settings_store.h
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <strings.h>
#include "settings_store.h"

namespace simpledigi {

namespace {

template <class T> struct Of;
template <> struct Of<bool>        { static constexpr SettingDecl::Type type = SettingDecl::BOOL; };
template <> struct Of<int>         { static constexpr SettingDecl::Type type = SettingDecl::INT; };
template <> struct Of<double>      { static constexpr SettingDecl::Type type = SettingDecl::DOUBLE; };
template <> struct Of<std::string> { static constexpr SettingDecl::Type type = SettingDecl::STRING; };

bool        &now(SettingsStore::Entry &e, bool *)        { return e.b; }
int         &now(SettingsStore::Entry &e, int *)         { return e.i; }
double      &now(SettingsStore::Entry &e, double *)      { return e.d; }
std::string &now(SettingsStore::Entry &e, std::string *) { return e.s; }

SettingsStore::Entry blank(const char *name, SettingDecl::Type type, const char *label, const char *doc)
{
	SettingsStore::Entry e;
	e.name = name; e.type = type; e.label = label; e.doc = doc;
	e.min = e.max = e.low = e.high = NAN;
	return e;
}
SettingsStore::Entry row(const char *name, const char *label, const char *doc, bool v)
{
	SettingsStore::Entry e = blank(name, SettingDecl::BOOL, label, doc); e.b = e.b0 = v; return e;
}
SettingsStore::Entry row(const char *name, const char *label, const char *doc, int v)
{
	SettingsStore::Entry e = blank(name, SettingDecl::INT, label, doc); e.i = e.i0 = v; return e;
}
SettingsStore::Entry row(const char *name, const char *label, const char *doc, double v)
{
	SettingsStore::Entry e = blank(name, SettingDecl::DOUBLE, label, doc); e.d = e.d0 = v; return e;
}
SettingsStore::Entry row(const char *name, const char *label, const char *doc, const char *v)
{
	SettingsStore::Entry e = blank(name, SettingDecl::STRING, label, doc); e.s = e.s0 = v; return e;
}

[[noreturn]] void table_error(const char *name, const char *what)
{
	fprintf(stderr, "settings_table.inc: %s: %s\n", name, what);
	abort();
}

// "3=170 Hz|-1=Custom": value=label, separated by |.
std::vector<SettingsStore::Choice> parse_choices(const char *name, const char *text)
{
	std::vector<SettingsStore::Choice> out;
	std::string all = text;
	size_t at = 0;
	while (at <= all.size()) {
		size_t bar = all.find('|', at);
		if (bar == std::string::npos) bar = all.size();
		std::string one = all.substr(at, bar - at);
		size_t eq = one.find('=');
		char *end = 0;
		double v = eq == std::string::npos ? 0 : strtod(one.c_str(), &end);
		if (eq == std::string::npos || end != one.c_str() + eq || eq + 1 >= one.size())
			table_error(name, "a choice is not value=label");
		out.push_back({ v, one.substr(eq + 1) });
		at = bar + 1;
	}
	return out;
}

// The table's types, so that a default of the wrong type does not compile
// into another (an int default for a double setting stays a double).
typedef bool BOOL_t;
typedef int INT_t;
typedef double DOUBLE_t;
typedef const char *STRING_t;

} // namespace

bool SettingsStore::Entry::is_default() const
{
	switch (type) {
	case SettingDecl::BOOL: return b == b0;
	case SettingDecl::INT: return i == i0;
	case SettingDecl::DOUBLE: return d == d0;
	default: return s == s0;
	}
}

SettingsStore::SettingsStore()
{
	// Two passes: the rows, then the limits and choices of the rows they name.
#define SD_ANY NAN
#define SD_ROW(type_, name_, default_, label_, doc_) list.push_back(row(#name_, label_, doc_, (type_##_t)(default_)));
#define SD_LIMITS(name_, min_, max_, low_, high_, unit_)
#define SD_CHOICES(name_, text_)
#include "settings_table.inc"
#undef SD_ROW
#undef SD_LIMITS
#undef SD_CHOICES
	for (size_t n = 0; n < list.size(); n++) {
		if (!index.emplace(list[n].name, n).second) table_error(list[n].name, "two rows");
		if (!*list[n].label) table_error(list[n].name, "no label");
	}
	auto numeric = [&](const char *name) -> Entry & {
		auto it = index.find(name);
		if (it == index.end()) table_error(name, "limits or choices for a setting with no row");
		Entry &e = list[it->second];
		if (e.type != SettingDecl::INT && e.type != SettingDecl::DOUBLE) table_error(name, "limits or choices for a setting that is not a number");
		return e;
	};
#define SD_ROW(type_, name_, default_, label_, doc_)
#define SD_LIMITS(name_, min_, max_, low_, high_, unit_) \
	{ Entry &e = numeric(#name_); e.min = (min_); e.max = (max_); e.low = (low_); e.high = (high_); e.unit = (unit_); }
#define SD_CHOICES(name_, text_) { Entry &e = numeric(#name_); e.choices = parse_choices(#name_, text_); }
#include "settings_table.inc"
#undef SD_ROW
#undef SD_LIMITS
#undef SD_CHOICES
#undef SD_ANY
	// The table must allow its own defaults.
	for (const Entry &e : list) {
		if (e.type != SettingDecl::INT && e.type != SettingDecl::DOUBLE) continue;
		double v = e.type == SettingDecl::INT ? e.i0 : e.d0;
		if (!refuse(e, v).empty()) table_error(e.name, "the default is not allowed by its own limits or choices");
		for (const Choice &c : e.choices)
			if (e.type == SettingDecl::INT && c.value != std::floor(c.value)) table_error(e.name, "a choice of a whole-number setting is not whole");
	}
}

static std::string number(double v)
{
	char b[32];
	snprintf(b, sizeof b, "%g", v);
	return b;
}

std::string SettingsStore::refuse(const Entry &e, double v)
{
	if (e.type != SettingDecl::INT && e.type != SettingDecl::DOUBLE) return "";
	if (!e.choices.empty()) {
		for (const Choice &c : e.choices)
			if (c.value == v) return "";
		std::string all;
		for (const Choice &c : e.choices) all += (all.empty() ? "" : ", ") + number(c.value) + " (" + c.label + ")";
		return std::string(e.name) + " is one of " + all;
	}
	bool lo = !std::isnan(e.min) && v < e.min, hi = !std::isnan(e.max) && v > e.max;
	if (!lo && !hi) return "";
	std::string u = e.unit.empty() ? "" : " " + e.unit;
	if (!std::isnan(e.min) && !std::isnan(e.max)) return std::string(e.name) + " is from " + number(e.min) + " to " + number(e.max) + u;
	if (lo) return std::string(e.name) + " is at least " + number(e.min) + u;
	return std::string(e.name) + " is at most " + number(e.max) + u;
}

const SettingsStore::Entry *SettingsStore::find(const char *name) const
{
	auto it = index.find(name);
	return it == index.end() ? 0 : &list[it->second];
}

SettingsStore::Entry *SettingsStore::find_mut(const char *name, SettingDecl::Type type)
{
	auto it = index.find(name);
	if (it == index.end() || list[it->second].type != type) return 0;
	return &list[it->second];
}

const SettingsStore::Entry &SettingsStore::must(const char *name, SettingDecl::Type type) const
{
	const Entry *e = find(name);
	if (!e || e->type != type) {
		fprintf(stderr, "SettingsStore: the program asked for %s, which is %s\n", name,
		        e ? "of another type" : "not a setting");
		abort();
	}
	return *e;
}

template <class T> static bool get_one(const SettingsStore &s, const char *name, T &v)
{
	const SettingsStore::Entry *e = s.find(name);
	if (!e || e->type != Of<T>::type) return false;
	v = now(const_cast<SettingsStore::Entry &>(*e), (T *)0);
	return true;
}
bool SettingsStore::get(const char *name, bool &v) const { return get_one(*this, name, v); }
bool SettingsStore::get(const char *name, int &v) const { return get_one(*this, name, v); }
bool SettingsStore::get(const char *name, double &v) const { return get_one(*this, name, v); }
bool SettingsStore::get(const char *name, std::string &v) const { return get_one(*this, name, v); }

bool SettingsStore::set(const char *name, bool v)
{
	Entry *e = find_mut(name, SettingDecl::BOOL); if (!e) return false; e->b = v; return true;
}
bool SettingsStore::set(const char *name, int v)
{
	Entry *e = find_mut(name, SettingDecl::INT); if (!e) return false; e->i = v; return true;
}
bool SettingsStore::set(const char *name, double v)
{
	Entry *e = find_mut(name, SettingDecl::DOUBLE); if (!e) return false; e->d = v; return true;
}
bool SettingsStore::set(const char *name, const std::string &v)
{
	Entry *e = find_mut(name, SettingDecl::STRING); if (!e) return false; e->s = v; return true;
}

bool SettingsStore::set_text(const char *name, const char *text)
{
	const Entry *e = find(name);
	if (!e) return false;
	char *end = 0;
	switch (e->type) {
	case SettingDecl::BOOL:
		if (!strcmp(text, "1") || !strcasecmp(text, "true")) return set(name, true);
		if (!strcmp(text, "0") || !strcasecmp(text, "false")) return set(name, false);
		return false;
	case SettingDecl::INT: {
		long v = strtol(text, &end, 10);
		if (!*text || *end) return false;
		if (!refuse(*e, (double)v).empty()) return false;
		return set(name, (int)v);
	}
	case SettingDecl::DOUBLE: {
		double v = strtod(text, &end);
		if (!*text || *end) return false;
		if (!refuse(*e, v).empty()) return false;
		return set(name, v);
	}
	default: return set(name, std::string(text));
	}
}

void SettingsStore::reset()
{
	for (Entry &e : list) { e.b = e.b0; e.i = e.i0; e.d = e.d0; e.s = e.s0; }
}

bool SettingsStore::get_bool(const char *name) const { return must(name, SettingDecl::BOOL).b; }
int SettingsStore::get_int(const char *name) const { return must(name, SettingDecl::INT).i; }
double SettingsStore::get_double(const char *name) const { return must(name, SettingDecl::DOUBLE).d; }
const std::string &SettingsStore::get_string(const char *name) const { return must(name, SettingDecl::STRING).s; }

} // namespace simpledigi
