// settings.h -- the engine's one settings file.
//
// Two groups of keys:
//   engine.NAME  the engine's own (EngineSettings below)
//   modem.NAME   every bool, int, double and string in fldigi's progdefaults,
//                by its variable name; the list, the defaults and the
//                descriptions come from the CONFIG_LIST macro in
//                configuration.h, so nothing is listed by hand.
// The file is JSON and holds only the modem values that differ from their
// defaults. All calls must come from the modem thread (or before it starts):
// progdefaults is what the modems read.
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
	std::string audioSource = "none";   // none, tci, wav: opened when the engine starts
	std::string tciHost = "127.0.0.1";
	int         tciPort = 50001;
	int         tciReceiver = 0;
	std::string tciKind = "audio";      // audio: the receiver's audio; iq: its IQ window (docs/INTERFACE.md section 3b)
	// TCI servers whose I/Q is swapped, "host:port/device" separated by ';'.
	// Set with audio.set iqSwap while connected; applied whenever that server is opened.
	std::string iqSwapServers;
	std::string wavPath;
	// Transmit. The two limits are read each time a transmission starts and
	// are cut to TxControl::MAX_SECONDS / MAX_TUNE_SECONDS (engine/tx.h).
	int         txMaxSeconds = 300;
	int         txTuneMaxSeconds = 30;
	double      txLevelDb = -6.0;
	// With an IQ source the VFO is moved so that the transmitted tone is at
	// this audio frequency and the signal goes out on the frequency received on.
	int         txAudioHz = 1500;
	int         tciFilterHz = 9000;
};

namespace settings {

extern EngineSettings engine;

std::string default_path();
// A missing file is not an error (first run). False + err on a file that cannot be read or parsed.
bool load(const std::string &path, std::string &err);
bool save(const std::string &path, std::string &err);

// key is "engine.x" or "modem.x". False when there is no such key, or the value has the wrong type.
bool get(const std::string &key, Json &value);
bool set(const std::string &key, const Json &value, std::string &err);
// [{key, type, value, default, doc, group, choices?}], keys starting with prefix.
// group: the settings page ("engine", a modem's, "general"), or "unused" for a
// fldigi setting no code in the engine reads.
Json list(const std::string &prefix);
// [{id, title}]: the pages, in the order to show them
Json pages();

}
#endif
