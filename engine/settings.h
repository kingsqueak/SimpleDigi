// settings.h -- the engine's one settings file.
//
// Two groups of keys:
//   engine.NAME  the engine's own (EngineSettings below)
//   modem.NAME   the modem settings: every setting of the store modem()
//                (host/settings_table.inc, names as fldigi had them)
// The file is JSON and holds only the modem values that differ from their
// defaults; a key it has that the engine does not know is skipped. All calls
// must come from the modem thread (or before it starts): the store is what
// the modems, RSID and SigID read.
#ifndef SIMPLEDIGI_SETTINGS_H
#define SIMPLEDIGI_SETTINGS_H
#include <string>
#include "json.h"

struct EngineSettings {
	int         port = 52701;
	std::string bind = "loopback";      // or "lan"
	std::string allowedOrigins;         // web origins that may connect, comma separated; empty: none
	std::string mode = "BPSK31";
	int         carrierHz = 1000;
	bool        afc = true;
	bool        squelch = true;
	double      squelchLevel = 5.0;
	bool        reverse = false;
	double      gainDb = 0.0;
	std::string audioSource = "none";   // none, tci, soundcard, wav: opened when the engine starts
	std::string tciHost = "127.0.0.1";
	int         tciPort = 50001;
	int         tciReceiver = 0;
	std::string tciKind = "audio";      // audio: the receiver's audio; iq: its IQ window (docs/INTERFACE.md section 3b)
	// TCI servers whose I/Q is swapped, "host:port/device" separated by ';'.
	// Set with audio.set iqSwap while connected; applied whenever that server is opened.
	std::string iqSwapServers;
	// The noise blanker on an IQ source's stream (engine/iq.h IqBlanker),
	// and how far a click stands above the stream's average power.
	bool        iqBlanker = false;
	double      iqBlankerDb = 15.0;
	std::string wavPath;
	// A sound card (docs/ENGINE-PLAN.md section 2b): devices by name, empty
	// for the system's default; sample-rate correction in ppm, as fldigi's.
	std::string soundInput;
	std::string soundOutput;
	int         rxPpm = 0;
	int         txPpm = 0;
	// PTT with a sound card: vox, rigctld, rts or dtr (pttPort the serial port).
	std::string pttMethod = "vox";
	std::string pttPort;
	int         pttDelayMs = 50;
	// Receive gain and transmit level while a sound card is the source, kept
	// apart from gainDb and txLevelDb: a radio's USB input is often far hotter.
	double      soundGainDb = 0.0;
	double      soundTxLevelDb = -30.0;
	// The radio's VFO and mode with a sound card: none, hamlib (rigctld started
	// here), rigctld (already running), or flrig (XML-RPC).
	std::string rigControl = "none";
	int         rigHamlibModel = 0;
	std::string rigSerialPort;
	int         rigBaud = 115200;
	std::string rigHamlibConf;
	std::string rigctldPath;
	std::string rigctldHost = "127.0.0.1";
	int         rigctldPort = 4532;
	std::string flrigHost = "127.0.0.1";
	int         flrigPort = 12345;
	// Transmit. The two limits are read each time a transmission starts and
	// are cut to TxControl::MAX_SECONDS / MAX_TUNE_SECONDS (engine/tx.h).
	int         txMaxSeconds = 300;
	int         txTuneMaxSeconds = 30;
	double      txLevelDb = -6.0;
	// With an IQ source the VFO is moved so that the transmitted tone is at
	// this audio frequency and the signal goes out on the frequency received on.
	int         txAudioHz = 1500;
	int         tciFilterHz = 9000;
	// flmsg, flamp and flarq (engine/nbems.h): fldigi's ARQ socket and XML-RPC
	// interface, on this computer only. Off unless the operator turns it on.
	bool        nbems = false;
	int         nbemsArqPort = 7322;
	int         nbemsXmlrpcPort = 7362;
	// The station, for PSK Reporter (the call is modem.myCall).
	std::string locator;
	std::string antenna;
	std::string rig;
	// Report the stations heard to PSK Reporter (engine/pskreporter.h). Off unless turned on.
	bool        pskReporter = false;
	bool        pskReporterBrowser = false;
	std::string pskReporterServer = "report.pskreporter.info:4739";
	// The audio monitor (engine/monitor.h): the receive audio on a sound card
	// output, by name (empty: the system's default). Off unless turned on.
	bool        monitor = false;
	std::string monitorOutput;
	double      monitorLevelDb = -12.0;
};

namespace simpledigi { class SettingsStore; }

namespace settings {

extern EngineSettings engine;
// The modem settings; what a modem gets as its SettingsSource.
simpledigi::SettingsStore &modem();

std::string default_path();
// Paths inside the engine are UTF-8 on every system. On Windows these read
// what the system gives in UTF-16 (the environment, the command line), so a
// user name outside the ANSI code page does not break the settings path.
std::string env(const char *name);                            // "" when not set
std::string utf8_of(const wchar_t *w);                        // Windows only: UTF-16 to UTF-8
// A missing file is not an error (first run). False + err on a file that cannot be read or parsed.
bool load(const std::string &path, std::string &err);
bool save(const std::string &path, std::string &err);

// key is "engine.x" or "modem.x". False when there is no such key, the value has
// the wrong type ("wrong type: ...") or is outside the setting's limits or
// choices ("out of range: ...").
bool get(const std::string &key, Json &value);
bool set(const std::string &key, const Json &value, std::string &err);
// As set(), without changing anything: whether set() would take this value.
bool check(const std::string &key, const Json &value, std::string &err);
// "bool", "int", "double" or "string"; empty for no such key.
std::string type_of(const std::string &key);
// The setting's label (a few words for a person); empty for no such key.
std::string label_of(const std::string &key);
// [{key, type, value, default, label, doc, group, choices?, min?, max?, common?, unit?}],
// keys starting with prefix.
// group: the settings page ("engine", a modem's, "general"), or "unused" for a
// setting no code in the engine reads (tools/settings_groups.py; none should be).
Json list(const std::string &prefix);
// [{id, title}]: the pages, in the order to show them
Json pages();

}
#endif
