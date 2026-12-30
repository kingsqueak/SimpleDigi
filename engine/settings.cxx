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

#include "settings.h"
#include "settings_store.h"
#include "rig_control.h"

namespace {

using simpledigi::SettingsStore;
using simpledigi::SettingDecl;

enum Kind { K_BOOL, K_INT, K_DOUBLE, K_STRING };

// The modem settings (host/settings_table.inc): what fldigi's progdefaults
// was. Made on first use, so that it is there for any static initialiser.
SettingsStore &store_()
{
	static SettingsStore s;
	return s;
}

Kind kind_of(SettingDecl::Type t)
{
	return t == SettingDecl::BOOL ? K_BOOL : t == SettingDecl::INT ? K_INT : t == SettingDecl::DOUBLE ? K_DOUBLE : K_STRING;
}

Json now_of(const SettingsStore::Entry &e)
{
	switch (e.type) {
	case SettingDecl::BOOL: return Json(e.b);
	case SettingDecl::INT: return Json(e.i);
	case SettingDecl::DOUBLE: return Json(e.d);
	default: return Json(e.s);
	}
}

Json default_of(const SettingsStore::Entry &e)
{
	switch (e.type) {
	case SettingDecl::BOOL: return Json(e.b0);
	case SettingDecl::INT: return Json(e.i0);
	case SettingDecl::DOUBLE: return Json(e.d0);
	default: return Json(e.s0);
	}
}

Json read(Kind k, const void *p)
{
	switch (k) {
	case K_BOOL: return Json(*(const bool *)p);
	case K_INT: return Json(*(const int *)p);
	case K_DOUBLE: return Json(*(const double *)p);
	default: return Json(*(const std::string *)p);
	}
}

// The engine's own settings, as a table: as a row of settings_table.inc, with
// the limits and choices of its SD_LIMITS and SD_CHOICES (NAN: none; choices
// "value=label|...", a string setting's values as text).
struct EngEntry {
	const char *name, *label, *doc;
	Kind kind; void *ptr; void *dflt;
	double min = NAN, max = NAN, low = NAN, high = NAN;
	const char *unit = "";
	const char *choices = "";
};

bool is_int(const Json &v) { return v.is_num() && v.num() == std::floor(v.num()) && std::fabs(v.num()) <= 2147483647.0; }

bool typed(Kind k, const Json &v)
{
	return k == K_BOOL ? v.is_bool() : k == K_STRING ? v.is_str() : k == K_INT ? is_int(v) : v.is_num();
}

bool write(const EngEntry &e, const Json &v)
{
	switch (e.kind) {
	case K_BOOL: if (!v.is_bool()) return false; *(bool *)e.ptr = v.boolean(); return true;
	case K_INT: if (!is_int(v)) return false; *(int *)e.ptr = (int)v.num(); return true;
	case K_DOUBLE: if (!v.is_num()) return false; *(double *)e.ptr = v.num(); return true;
	default: if (!v.is_str()) return false; *(std::string *)e.ptr = v.str(); return true;
	}
}

bool write(const SettingsStore::Entry &e, const Json &v)
{
	switch (e.type) {
	case SettingDecl::BOOL: return v.is_bool() && store_().set(e.name, v.boolean());
	case SettingDecl::INT: return is_int(v) && store_().set(e.name, (int)v.num());
	case SettingDecl::DOUBLE: return v.is_num() && store_().set(e.name, v.num());
	default: return v.is_str() && store_().set(e.name, v.str());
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

// A setting's choices as settings.list gives them: [{value, label}].
Json choices_json(Kind k, const std::vector<simpledigi::SettingsStore::Choice> &list)
{
	if (list.empty()) return Json();
	Json out = Json::array();
	for (const auto &c : list) {
		Json e = Json::object();
		e["value"] = k == K_INT ? Json((int)c.value) : Json(c.value);
		e["label"] = c.label;
		out.push(e);
	}
	return out;
}

// An engine setting's "value=label|..." as settings.list gives it.
Json choices_json(const EngEntry &e)
{
	if (!*e.choices) return Json();
	Json out = Json::array();
	std::string all = e.choices;
	size_t at = 0;
	while (at <= all.size()) {
		size_t bar = all.find('|', at);
		if (bar == std::string::npos) bar = all.size();
		std::string one = all.substr(at, bar - at);
		size_t eq = one.find('=');
		Json c = Json::object();
		std::string v = one.substr(0, eq);
		c["value"] = e.kind == K_STRING ? Json(v) : e.kind == K_INT ? Json(atoi(v.c_str())) : Json(atof(v.c_str()));
		c["label"] = one.substr(eq + 1);
		out.push(c);
		at = bar + 1;
	}
	return out;
}

// Empty when an engine setting may take this value, else what it may take.
std::string refuse(const EngEntry &e, const Json &v)
{
	Json ch = choices_json(e);
	if (!ch.is_null()) {
		std::string all;
		for (const Json &c : ch.elems()) {
			if (c["value"].dump() == v.dump() || (v.is_num() && c["value"].is_num() && c["value"].num() == v.num())) return "";
			all += (all.empty() ? "" : ", ") + c["value"].dump();
		}
		return std::string("engine.") + e.name + " is one of " + all;
	}
	if (!v.is_num()) {
		if (strcmp(e.name, "rigHamlibConf") == 0 && !rig_control::is_valid_hamlib_conf(v.str()))
			return "engine.rigHamlibConf takes comma-separated name=value options (no spaces, max 200 chars); dtr, rts, ptt and dcd options are refused";
		if (strcmp(e.name, "rigctldPath") == 0 && !rig_control::is_valid_rigctld_path(v.str()))
			return "engine.rigctldPath must be empty or point to rigctld";
		return "";
	}
	double x = v.num();
	if ((!std::isnan(e.min) && x < e.min) || (!std::isnan(e.max) && x > e.max)) {
		char b[160];
		const char *sp = *e.unit ? " " : "";
		if (std::isnan(e.max)) snprintf(b, sizeof b, "engine.%s is at least %g%s%s", e.name, e.min, sp, e.unit);
		else if (std::isnan(e.min)) snprintf(b, sizeof b, "engine.%s is at most %g%s%s", e.name, e.max, sp, e.unit);
		else snprintf(b, sizeof b, "engine.%s is from %g to %g%s%s", e.name, e.min, e.max, sp, e.unit);
		return b;
	}
	return "";
}

const char *kind_name(Kind k)
{
	return k == K_BOOL ? "bool" : k == K_INT ? "int" : k == K_DOUBLE ? "double" : "string";
}

EngineSettings engine_defaults;
const std::vector<EngEntry> &engine_table()
{
	EngineSettings &e = settings::engine, &d = engine_defaults;
	auto E = [](const char *name, const char *label, const char *doc, Kind k, void *ptr, void *dflt) {
		EngEntry x; x.name = name; x.label = label; x.doc = doc; x.kind = k; x.ptr = ptr; x.dflt = dflt; return x;
	};
	auto L = [](EngEntry x, double min, double max, double low, double high, const char *unit) {
		x.min = min; x.max = max; x.low = low; x.high = high; x.unit = unit; return x;
	};
	auto C = [](EngEntry x, const char *choices) { x.choices = choices; return x; };
	static const std::vector<EngEntry> t = {
		L(E("port", "Network port", "The port the SimpleDigi window and other programs use to reach the engine. Change it only if another program already uses this port. Takes effect at the next start.", K_INT, &e.port, &d.port), 1, 65535, 1024, 65535, ""),
		C(E("bind", "Who can connect", "This computer only is the safe choice. Choose the local network to run the SimpleDigi window on another computer; commands still need the engine's token. Takes effect at the next start.", K_STRING, &e.bind, &d.bind), "loopback=This computer only|lan=Local network"),
		E("allowedOrigins", "Web pages allowed to connect", "Addresses of web pages that may control the engine from a browser, such as http://localhost:5173, separated by commas. Leave it empty unless you use a web-based client. Takes effect at the next start.", K_STRING, &e.allowedOrigins, &d.allowedOrigins),
		E("mode", "Mode at start", "The mode the engine starts in. It follows the last mode you used, so after the settings are saved the engine starts where you left off.", K_STRING, &e.mode, &d.mode),
		L(E("carrierHz", "Audio frequency at start", "Where on the waterfall the receiver is tuned when the engine starts. It follows where you last tuned.", K_INT, &e.carrierHz, &d.carrierHz), 0, 4000, 300, 2700, "Hz"),
		E("afc", "Follow drifting signals (AFC)", "The receiver retunes itself to stay on a signal that drifts a little. Turn it off when signals are close together and it jumps to the wrong one.", K_BOOL, &e.afc, &d.afc),
		E("squelch", "Squelch", "Stops random characters from noise being printed when no real signal is there. Turn it off to see everything the decoder makes of a very weak signal.", K_BOOL, &e.squelch, &d.squelch),
		L(E("squelchLevel", "Squelch level", "How strong a signal must be before text is printed. Raise it if noise prints rubbish between transmissions; lower it if a weak station's text is cut off.", K_DOUBLE, &e.squelchLevel, &d.squelchLevel), 0, 100, 3, 30, ""),
		E("reverse", "Swap tones (reverse)", "Turns the signal upside down. Use it when a station's tones are the other way round, for example RTTY that will not decode on USB. Usually off.", K_BOOL, &e.reverse, &d.reverse),
		L(E("gainDb", "Receive audio gain", "Raises or lowers the radio's audio before it reaches the decoders. Adjust it so the level meter sits in the middle and never shows clipping. A sound card has its own (Sound card receive gain).", K_DOUBLE, &e.gainDb, &d.gainDb), -60, 60, -20, 20, "dB"),
		C(E("audioSource", "Audio source at start", "What the engine listens to when it starts: nothing, a radio over TCI, a sound card, or a recording. Opening a TCI radio or a sound card remembers it here, and closing the audio sets it back to none.", K_STRING, &e.audioSource, &d.audioSource), "none=None|tci=Radio over TCI|soundcard=Sound card|wav=Recording (WAV file)"),
		E("tciHost", "TCI server address", "The computer running your radio's control program. Use 127.0.0.1 when it runs on this computer.", K_STRING, &e.tciHost, &d.tciHost),
		L(E("tciPort", "TCI server port", "The TCI port set in your radio's control program. The two must match.", K_INT, &e.tciPort, &d.tciPort), 1, 65535, 1024, 65535, ""),
		L(E("tciReceiver", "TCI receiver", "Which of the radio's receivers to use: 0 is the first (main) receiver, 1 the second.", K_INT, &e.tciReceiver, &d.tciReceiver), 0, 15, 0, 1, ""),
		C(E("tciKind", "What to take from the radio", "Audio takes the radio's receiver sound, like a sound card. I/Q takes a 9 kHz slice of the radio's spectrum, so you can tune across it without moving the radio, and replies go out exactly on the frequency you receive.", K_STRING, &e.tciKind, &d.tciKind), "audio=Receiver audio|iq=I/Q (9 kHz window)"),
		E("iqSwapServers", "Radios with swapped I/Q", "Radios whose I/Q signal arrives mirrored, kept by the I/Q swap switch while connected. There is no need to edit it here.", K_STRING, &e.iqSwapServers, &d.iqSwapServers),
		E("iqBlanker", "Noise blanker", "With an I/Q source: takes out clicks and crackle, such as from a car's ignition, an electric fence or a switching power supply, before the signal is filtered, so they no longer wipe out weak signals. Each click is cut out of the radio's signal for a fraction of a millisecond, strong stations included, so leave it off when there are no clicks. Has no effect on receiver audio or a sound card.", K_BOOL, &e.iqBlanker, &d.iqBlanker),
		L(E("iqBlankerDb", "Noise blanker threshold", "How far above the band's average level a click must stand to be cut out. Lower catches weaker clicks, but too low starts cutting into strong stations. 15 dB suits most bands.", K_DOUBLE, &e.iqBlankerDb, &d.iqBlankerDb), 6, 40, 10, 25, "dB"),
		E("wavPath", "Recording to play at start", "A WAV recording the engine plays when it starts, if the audio source is set to recording. Useful for testing and demonstrations.", K_STRING, &e.wavPath, &d.wavPath),
		E("soundInput", "Sound card input", "The sound device your radio's receive audio comes in on, often called USB Audio CODEC for a radio with a built-in sound card. Empty uses the computer's default input.", K_STRING, &e.soundInput, &d.soundInput),
		E("soundOutput", "Sound card output", "The sound device that carries your transmit audio to the radio. Set its level so the radio's ALC barely moves: too much makes a wide, distorted signal. Empty uses the computer's default output.", K_STRING, &e.soundOutput, &d.soundOutput),
		L(E("rxPpm", "Input clock correction", "Corrects a sound card whose clock runs a little fast or slow, in parts per million. It does not move signals on the waterfall noticeably, but it straightens slanted fax and Hell pictures. Leave it at 0 unless received pictures slant. Sound cards only.", K_INT, &e.rxPpm, &d.rxPpm), -50000, 50000, -500, 500, "ppm"),
		L(E("txPpm", "Output clock correction", "The same for the transmit side, which may be a different card with its own clock. Adjust it if other stations see your pictures slanted. Sound cards only.", K_INT, &e.txPpm, &d.txPpm), -50000, 50000, -500, 500, "ppm"),
		C(E("pttMethod", "How to key the radio", "With a sound card, how SimpleDigi switches the radio to transmit. VOX: the radio keys itself when it hears audio. CAT: through the configured rig control (Hamlib, rigctld, or flrig). RTS or DTR: a line of a serial port, as used by many interfaces.", K_STRING, &e.pttMethod, &d.pttMethod), "vox=VOX (the radio keys on the audio)|rigctld=CAT (through rig control)|rts=Serial port RTS|dtr=Serial port DTR"),
		E("pttPort", "PTT serial port", "The serial port whose RTS or DTR line keys the radio, such as /dev/cu.usbserial-1420 on a Mac, /dev/ttyUSB0 on Linux or COM3 on Windows.", K_STRING, &e.pttPort, &d.pttPort),
		L(E("soundGainDb", "Sound card receive gain", "The receive gain while a sound card is the source, kept apart from the one for TCI radios. Adjust it so the level meter sits in the middle and never shows clipping.", K_DOUBLE, &e.soundGainDb, &d.soundGainDb), -60, 60, -20, 20, "dB"),
		L(E("soundTxLevelDb", "Sound card transmit level", "How loud the audio sent to the radio through a sound card is, kept apart from the TCI level because a radio's USB input is often very sensitive. Lower it until the radio's ALC barely moves; -30 dB suits a TS-590SG.", K_DOUBLE, &e.soundTxLevelDb, &d.soundTxLevelDb), -60, 0, -50, -10, "dB"),
		L(E("pttDelayMs", "Delay before audio", "How long to wait after keying the radio before sending audio, so its relays have switched and the start of a transmission is not cut off.", K_INT, &e.pttDelayMs, &d.pttDelayMs), 0, 1000, 20, 200, "ms"),
		C(E("rigControl", "Radio control with a sound card", "Lets SimpleDigi read and set the radio's frequency and mode (and optionally key PTT) so the waterfall and log show real frequencies. Choose Hamlib to have SimpleDigi start rigctld for you, rigctld for one you already run, or flrig for flrig's XML-RPC server.", K_STRING, &e.rigControl, &d.rigControl), "none=None|hamlib=Hamlib (rigctld started here)|rigctld=rigctld already running|flrig=flrig (XML-RPC)"),
		L(E("rigHamlibModel", "Hamlib rig model", "Hamlib's model number for your radio (from rigctld -l), such as 2037 for a Kenwood TS-590SG. 0 means none chosen.", K_INT, &e.rigHamlibModel, &d.rigHamlibModel), 0, 99999, NAN, NAN, ""),
		E("rigSerialPort", "Rig serial port", "The serial port connected to your radio's CAT interface when SimpleDigi starts rigctld for you, such as /dev/cu.SLAB_USBtoUART on a Mac, /dev/ttyUSB0 on Linux or COM3 on Windows.", K_STRING, &e.rigSerialPort, &d.rigSerialPort),
		C(E("rigBaud", "Rig serial speed", "The baud rate of your radio's CAT serial port when SimpleDigi starts rigctld. Must match the radio's menu setting.", K_INT, &e.rigBaud, &d.rigBaud), "1200=1200|2400=2400|4800=4800|9600=9600|19200=19200|38400=38400|57600=57600|115200=115200"),
		E("rigHamlibConf", "Hamlib extra options", "Extra -C name=value options for rigctld, separated by commas (for example civaddr=0x94). DTR is always held low, and dtr, rts, ptt and dcd options are refused.", K_STRING, &e.rigHamlibConf, &d.rigHamlibConf),
		E("rigctldPath", "rigctld path", "Full path to rigctld if SimpleDigi cannot find it automatically. Leave empty to search PATH and standard install folders.", K_STRING, &e.rigctldPath, &d.rigctldPath),
		E("rigctldHost", "rigctld address", "The computer running rigctld. Use 127.0.0.1 when it runs on this computer.", K_STRING, &e.rigctldHost, &d.rigctldHost),
		L(E("rigctldPort", "rigctld port", "The port rigctld listens on; 4532 unless you started it with another.", K_INT, &e.rigctldPort, &d.rigctldPort), 1, 65535, 1024, 65535, ""),
		E("flrigHost", "flrig address", "The computer running flrig. Use 127.0.0.1 when it runs on this computer.", K_STRING, &e.flrigHost, &d.flrigHost),
		L(E("flrigPort", "flrig port", "flrig's XML-RPC port; 12345 unless you changed it in flrig (Config > Setup > Server).", K_INT, &e.flrigPort, &d.flrigPort), 1, 65535, 1024, 65535, ""),
		L(E("txMaxSeconds", "Longest transmission", "The engine stops transmitting after this long, in case a transmission gets stuck. Raise it for long picture or fax sends. Read at the start of each transmission; never more than 1800.", K_INT, &e.txMaxSeconds, &d.txMaxSeconds), 1, 1800, 60, 900, "s"),
		L(E("txTuneMaxSeconds", "Longest tune carrier", "The tune carrier stops by itself after this long, to protect the radio and amplifier. 10 to 30 seconds is enough for most antenna tuners. Read at the start of each tune; never more than 120.", K_INT, &e.txTuneMaxSeconds, &d.txTuneMaxSeconds), 1, 120, 5, 30, "s"),
		L(E("txLevelDb", "Transmit audio level", "How loud the audio sent to the radio is. Lower it until the radio's ALC barely moves: too much makes a wide, distorted signal that splatters over other stations. A sound card has its own (Sound card transmit level).", K_DOUBLE, &e.txLevelDb, &d.txLevelDb), -60, 0, -40, -3, "dB"),
		L(E("tciFilterHz", "Radio filter width to request", "When a TCI radio is opened, the engine asks it for a receive filter this wide and sets the transmit filter to match, so you can send wherever you see signals. 0 leaves the radio's filters as they are.", K_INT, &e.tciFilterHz, &d.tciFilterHz), 0, NAN, 3000, 9000, "Hz"),
		L(E("txAudioHz", "Transmit tone with I/Q source", "With an I/Q source, the radio's dial is moved so your signal goes out exactly on the frequency you receive, with its tone at this audio frequency. Keep it in the middle of the radio's transmit filter.", K_INT, &e.txAudioHz, &d.txAudioHz), 200, 3500, 1000, 2000, "Hz"),
		E("nbems", "Work with flmsg, flamp and flarq", "Lets the NBEMS message programs flmsg, flamp and flarq use SimpleDigi as they use fldigi, on this computer only. They can then send through your radio, but only while transmit is unlocked in SimpleDigi. Close fldigi first: the two cannot share the ports.", K_BOOL, &e.nbems, &d.nbems),
		L(E("nbemsArqPort", "ARQ port for flarq and flamp", "The port flarq, flamp and flmsg use for text to and from the radio. 7322 is what they expect unless you changed it in them.", K_INT, &e.nbemsArqPort, &d.nbemsArqPort), 1, 65535, 1024, 65535, ""),
		L(E("nbemsXmlrpcPort", "XML-RPC port for flmsg and flamp", "The port flmsg and flamp use to control the modem. 7362 is what they expect unless you changed it in them.", K_INT, &e.nbemsXmlrpcPort, &d.nbemsXmlrpcPort), 1, 65535, 1024, 65535, ""),
		E("locator", "Your locator", "Your Maidenhead grid locator, such as FN42 or FN42hn. PSK Reporter puts you on its map with it; the window also uses it for distances.", K_STRING, &e.locator, &d.locator),
		E("antenna", "Your antenna", "A few words about your antenna, such as \"Dipole at 10 m\". PSK Reporter shows it beside your reports. May be left empty.", K_STRING, &e.antenna, &d.antenna),
		E("rig", "Your radio", "Your radio, such as \"ANAN-7000\". PSK Reporter keeps it with your reports. May be left empty.", K_STRING, &e.rig, &d.rig),
		E("pskReporter", "Report stations to PSK Reporter", "Sends the calls you decode to pskreporter.info every 5 minutes, so the stations can see on its map where they are heard. Each call is reported once a band in 30 minutes, only when the radio's frequency is known, and only when a call is sent twice (\"de K2ABC K2ABC\"), as fldigi does. Needs your callsign and locator. Keeps running with the window closed.", K_BOOL, &e.pskReporter, &d.pskReporter),
		E("pskReporterBrowser", "Report the signal browser's stations too", "Also reports the calls read in the signal browser, so every PSK, RTTY or CW station it lists can be reported, not only the one you are tuned to. The same rule applies: a call must be sent twice after DE, CQ or QRZ. The browser's copy is rougher than the main decoder's, so turn this off when the band is noisy and its lines fill with nonsense. Works only while reporting to PSK Reporter is on. The switch above the signal browser is the same setting.", K_BOOL, &e.pskReporterBrowser, &d.pskReporterBrowser),
		E("pskReporterServer", "PSK Reporter server", "Where reports go, as host:port. Leave it at report.pskreporter.info:4739.", K_STRING, &e.pskReporterServer, &d.pskReporterServer),
		E("monitor", "Listen to the received audio", "Plays the audio the decoder hears on a speaker or headphones, so you can listen to the band as you watch the waterfall. Nothing is played while you transmit.", K_BOOL, &e.monitor, &d.monitor),
		E("monitorOutput", "Listen on", "The sound output to play the received audio on. Leave it empty for the computer's usual output; pick headphones or a second output to keep it apart from the radio's audio.", K_STRING, &e.monitorOutput, &d.monitorOutput),
		L(E("monitorLevelDb", "Listening volume", "How loud the received audio plays. -12 dB suits most speakers; the computer's own volume control works as well.", K_DOUBLE, &e.monitorLevelDb, &d.monitorLevelDb), -60, 0, -30, -3, "dB"),
	};
	return t;
}

} // namespace

namespace settings {

EngineSettings engine;

simpledigi::SettingsStore &modem() { return store_(); }

std::string env(const char *name)
{
#ifdef _WIN32
	std::wstring w;
	for (const char *p = name; *p; p++) w += (wchar_t)(unsigned char)*p;
	const wchar_t *v = _wgetenv(w.c_str());
	return v ? utf8_of(v) : std::string();
#else
	const char *v = getenv(name);
	return v ? v : "";
#endif
}

std::string utf8_of(const wchar_t *w)
{
	std::string out;
#ifdef _WIN32
	for (; *w; w++) {
		unsigned cp = (unsigned)*w;
		if (cp >= 0xD800 && cp < 0xDC00 && w[1] >= 0xDC00 && w[1] < 0xE000) { cp = 0x10000 + ((cp - 0xD800) << 10) + ((unsigned)w[1] - 0xDC00); w++; }
		if (cp < 0x80) out += (char)cp;
		else if (cp < 0x800) { out += (char)(0xC0 | (cp >> 6)); out += (char)(0x80 | (cp & 0x3F)); }
		else if (cp < 0x10000) { out += (char)(0xE0 | (cp >> 12)); out += (char)(0x80 | ((cp >> 6) & 0x3F)); out += (char)(0x80 | (cp & 0x3F)); }
		else { out += (char)(0xF0 | (cp >> 18)); out += (char)(0x80 | ((cp >> 12) & 0x3F)); out += (char)(0x80 | ((cp >> 6) & 0x3F)); out += (char)(0x80 | (cp & 0x3F)); }
	}
#else
	(void)w;
#endif
	return out;
}

std::string default_path()
{
	std::string dir;
#if defined(_WIN32)
	const std::string app = env("APPDATA");
	dir = (app.empty() ? std::string(".") : app) + "\\SimpleDigi";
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
	std::error_code ec;
	std::filesystem::path fp;
	try { fp = std::filesystem::u8path(path); }
	catch (const std::exception &) { err = path + ": not a valid path"; return false; }
	if (!std::filesystem::exists(fp, ec)) return true;   // first run
	std::ifstream in(fp, std::ios::binary);
	if (!in) { err = "cannot read " + path; return false; }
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

static bool save_to(const std::string &path, std::string &err);

// Never throws: a path the file system will not take is an error to report, not the end of the engine.
bool save(const std::string &path, std::string &err)
{
	try { return save_to(path, err); }
	catch (const std::exception &e) { err = "cannot write " + path + ": " + e.what(); return false; }
}

static bool save_to(const std::string &path, std::string &err)
{
	Json j = Json::object();
	j["version"] = 1;
	Json eng = Json::object();
	for (const EngEntry &e : engine_table()) eng[e.name] = read(e.kind, e.ptr);
	j["engine"] = eng;
	Json mod = Json::object();
	for (const SettingsStore::Entry &e : store_().entries())
		if (now_of(e).dump() != default_of(e).dump()) mod[e.name] = now_of(e);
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
		const SettingsStore::Entry *e = store_().find(key.substr(6).c_str());
		if (!e) return false;
		value = now_of(*e);
		return true;
	}
	return false;
}

// check() and set(): one walk, which writes only when told to.
static bool check_or_set(const std::string &key, const Json &value, std::string &err, bool do_write)
{
	if (key.compare(0, 7, "engine.") == 0) {
		for (const EngEntry &e : engine_table()) {
			if (key.substr(7) != e.name) continue;
			if (!typed(e.kind, value)) { err = "wrong type: " + key + " is " + kind_name(e.kind); return false; }
			std::string why = refuse(e, value);
			if (!why.empty()) { err = "out of range: " + why; return false; }
			if (do_write) write(e, value);
			return true;
		}
	} else if (key.compare(0, 6, "modem.") == 0) {
		const SettingsStore::Entry *e = store_().find(key.substr(6).c_str());
		if (e) {
			Kind k = kind_of(e->type);
			if (!typed(k, value)) { err = "wrong type: " + key + " is " + kind_name(k); return false; }
			std::string why = value.is_num() ? SettingsStore::refuse(*e, value.num()) : "";
			if (!why.empty()) { err = "out of range: " + why; return false; }
			if (do_write) write(*e, value);
			return true;
		}
	}
	err = "no setting named " + key;
	return false;
}

bool check(const std::string &key, const Json &value, std::string &err) { return check_or_set(key, value, err, false); }
bool set(const std::string &key, const Json &value, std::string &err) { return check_or_set(key, value, err, true); }

std::string type_of(const std::string &key)
{
	if (key.compare(0, 7, "engine.") == 0) {
		for (const EngEntry &e : engine_table())
			if (key.substr(7) == e.name) return kind_name(e.kind);
	} else if (key.compare(0, 6, "modem.") == 0) {
		if (const SettingsStore::Entry *e = store_().find(key.substr(6).c_str())) return kind_name(kind_of(e->type));
	}
	return "";
}

std::string label_of(const std::string &key)
{
	if (key.compare(0, 7, "engine.") == 0) {
		for (const EngEntry &e : engine_table())
			if (key.substr(7) == e.name) return e.label;
	} else if (key.compare(0, 6, "modem.") == 0) {
		if (const SettingsStore::Entry *e = store_().find(key.substr(6).c_str())) return e->label;
	}
	return "";
}

Json list(const std::string &prefix)
{
	Json out = Json::array();
	struct Extra { double min, max, low, high; const char *unit; };
	auto add = [&](const std::string &key, Kind k, const Json &value, const Json &dflt, const char *label, const char *doc,
	               const char *group, const Json &choices, const Extra &x) {
		if (key.compare(0, prefix.size(), prefix) != 0) return;
		Json e = Json::object();
		e["key"] = key;
		e["type"] = kind_name(k);
		e["value"] = value;
		e["default"] = dflt;
		e["label"] = label;
		e["doc"] = doc;
		e["group"] = group;
		if (!choices.is_null()) e["choices"] = choices;
		auto num = [&](double v) { return k == K_INT ? Json((int)v) : Json(v); };
		if (!std::isnan(x.min)) e["min"] = num(x.min);
		if (!std::isnan(x.max)) e["max"] = num(x.max);
		if (!std::isnan(x.low) && !std::isnan(x.high)) {
			Json c = Json::array();
			c.push(num(x.low));
			c.push(num(x.high));
			e["common"] = c;
		}
		if (x.unit && *x.unit) e["unit"] = x.unit;
		out.push(e);
	};
	for (const EngEntry &e : engine_table())
		add(std::string("engine.") + e.name, e.kind, read(e.kind, e.ptr), read(e.kind, e.dflt), e.label, e.doc, "engine",
		    choices_json(e), { e.min, e.max, e.low, e.high, e.unit });
	for (const SettingsStore::Entry &e : store_().entries())
		add(std::string("modem.") + e.name, kind_of(e.type), now_of(e), default_of(e), e.label, e.doc, group_of(e.name),
		    choices_json(kind_of(e.type), e.choices), { e.min, e.max, e.low, e.high, e.unit.c_str() });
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
