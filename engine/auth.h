// auth.h -- who may command the engine (docs/PROTOCOL.md, "Who may connect").
//
// The engine makes a new random token every time it starts and writes it to
// a file only the user can read, beside the settings file. A client that
// presents the token may send every command; one that does not is a monitor:
// it receives everything and may stop a transmission, and nothing else.
// There is no option that turns the token off, on loopback or on a LAN.
#ifndef SIMPLEDIGI_AUTH_H
#define SIMPLEDIGI_AUTH_H
#include <string>
#include <vector>

namespace auth {

// 64 hex digits (256 bits) from the system's random source. "" if there is none.
std::string make_token();
// 32 hex digits, for the engine's sessionId.
std::string make_id();

// Where the token goes for a settings file: engine.json -> engine.token.
std::string token_path(const std::string &settings_path);

// Writes the token (and a newline), replacing any file there. On POSIX the
// file is made new with mode 0600. False + err when it cannot be written.
bool write_token_file(const std::string &path, const std::string &token, std::string &err);

// Comparison whose time does not depend on where the strings differ.
bool same(const std::string &a, const std::string &b);

// "a, b ,c" -> {"a","b","c"}, lower case, without a trailing slash.
std::vector<std::string> split_origins(const std::string &list);
// An Origin header value against the list. An origin is scheme://host[:port].
bool origin_allowed(const std::string &origin, const std::vector<std::string> &allowed);

}
#endif
