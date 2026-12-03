// settings_store.h -- the modem settings of a host: every setting of
// settings_table.inc, by name, with its value and its default.
//
// This is what fldigi's global `progdefaults` was. A host owns one store and
// hands it to its modems as their SettingsSource (modems/base/context.h); the
// host itself, RSID and SigID read it by name. Nothing here is global, and no
// fldigi header is included.
//
// Not thread-safe: a host reads and changes it from one thread (the engine's
// modem thread), as it did progdefaults.
#ifndef SIMPLEDIGI_SETTINGS_STORE_H
#define SIMPLEDIGI_SETTINGS_STORE_H
#include <string>
#include <unordered_map>
#include <vector>
#include "context.h"

namespace simpledigi {

class SettingsStore : public SettingsSource {
public:
	// One of the values a setting can take, with its name for a person.
	struct Choice { double value; std::string label; };

	struct Entry {
		const char       *name;
		SettingDecl::Type type;
		const char       *label;    // a few words: what it is ("Shift (Hz)")
		const char       *doc;      // a sentence or three: what it does and when to change it
		// SD_LIMITS: what the program takes (a value outside is refused by
		// allowed()) and what most operators use (a client hints outside it).
		// NAN where there is none. A unit for a person, "Hz", or empty.
		double      min, max, low, high;
		std::string unit;
		std::vector<Choice> choices;   // SD_CHOICES: the setting is one of these
		// the value now and the default, in the member of the entry's type
		bool        b = false, b0 = false;
		int         i = 0, i0 = 0;
		double      d = 0, d0 = 0;
		std::string s, s0;
		bool is_default() const;
	};

	SettingsStore();   // every setting at its default

	// SettingsSource: false for a name the store does not have, or of another type.
	bool get(const char *name, bool &v) const override;
	bool get(const char *name, int &v) const override;
	bool get(const char *name, double &v) const override;
	bool get(const char *name, std::string &v) const override;

	// Change one: false (nothing changed) for an unknown name or another type.
	bool set(const char *name, bool v);
	bool set(const char *name, int v);
	bool set(const char *name, double v);
	bool set(const char *name, const std::string &v);
	// From text, as a command line gives it: 0/1/true/false, a number, a string.
	// False: no such setting, or the text is not a value of its type.
	bool set_text(const char *name, const char *text);
	void reset();      // every setting back to its default

	// Whether a value from outside (a client, a settings file, a command line)
	// may be set: within min and max, and one of the choices when the setting
	// has them. Empty when it may, else a sentence saying what is allowed.
	// set() itself does not check: the program's own writes (RSID) are trusted.
	static std::string refuse(const Entry &e, double v);

	// For code that knows the setting is there (a host reading its own
	// settings): the value, or a message and abort() when the name or type is
	// wrong, which is a mistake in the program, not in the user's settings.
	bool               get_bool(const char *name) const;
	int                get_int(const char *name) const;
	double             get_double(const char *name) const;
	const std::string &get_string(const char *name) const;

	const std::vector<Entry> &entries() const { return list; }
	const Entry *find(const char *name) const;

private:
	Entry *find_mut(const char *name, SettingDecl::Type type);
	const Entry &must(const char *name, SettingDecl::Type type) const;
	std::vector<Entry> list;
	std::unordered_map<std::string, size_t> index;
};

} // namespace simpledigi
#endif
