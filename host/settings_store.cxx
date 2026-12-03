// settings_store.cxx -- see settings_store.h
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

SettingsStore::Entry row(const char *name, const char *doc, bool v)
{
	SettingsStore::Entry e; e.name = name; e.type = SettingDecl::BOOL; e.doc = doc; e.b = e.b0 = v; return e;
}
SettingsStore::Entry row(const char *name, const char *doc, int v)
{
	SettingsStore::Entry e; e.name = name; e.type = SettingDecl::INT; e.doc = doc; e.i = e.i0 = v; return e;
}
SettingsStore::Entry row(const char *name, const char *doc, double v)
{
	SettingsStore::Entry e; e.name = name; e.type = SettingDecl::DOUBLE; e.doc = doc; e.d = e.d0 = v; return e;
}
SettingsStore::Entry row(const char *name, const char *doc, const char *v)
{
	SettingsStore::Entry e; e.name = name; e.type = SettingDecl::STRING; e.doc = doc; e.s = e.s0 = v; return e;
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
#define SD_ROW(type_, name_, default_, doc_) list.push_back(row(#name_, doc_, (type_##_t)(default_)));
#include "settings_table.inc"
#undef SD_ROW
	for (size_t n = 0; n < list.size(); n++) index[list[n].name] = n;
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
		return set(name, (int)v);
	}
	case SettingDecl::DOUBLE: {
		double v = strtod(text, &end);
		if (!*text || *end) return false;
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
