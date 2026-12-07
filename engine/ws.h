// ws.h -- WebSocket (RFC 6455) framing, for both ends: the engine's server
// and its TCI client. No extensions, no TLS. Works on byte strings; the
// caller owns the sockets.
#ifndef SIMPLEDIGI_WS_H
#define SIMPLEDIGI_WS_H
#include <cstddef>
#include <string>
#include <vector>

namespace ws {

enum { OP_CONT = 0, OP_TEXT = 1, OP_BINARY = 2, OP_CLOSE = 8, OP_PING = 9, OP_PONG = 10 };

// Appends one unfragmented frame to out. A client must mask; a server must not.
void encode(std::string &out, int opcode, const void *data, size_t len, bool mask);

// Takes whole messages out of a receive buffer, joining fragments.
class Parser {
public:
	// from_client: frames must be masked (a server reading a client). Otherwise
	// they must not be (a client reading a server).
	explicit Parser(bool from_client, size_t max_message = 16u << 20) : limit(max_message), client(from_client), frag_op(-1) {}
	// 1 = a message was removed from buf into payload; 0 = need more bytes;
	// -1 = protocol error, -2 = message larger than the limit (close the
	// connection: 1002, 1009). A message too large is seen from its first
	// frame header, before its body has arrived.
	int next(std::string &buf, int &opcode, std::string &payload);
	void set_limit(size_t max_message) { limit = max_message; }
	size_t max_message() const { return limit; }
	enum { MAX_HEADER = 14 };   // the longest frame header: 2 + 8 bytes of length + 4 of mask
private:
	size_t limit;
	bool client;
	int frag_op;
	std::string frag;
};

// Server side. request = the HTTP request up to and including the blank
// line. Returns the 101 response, or "" when it is not a WebSocket upgrade.
// subprotocol, when not empty, is sent back as Sec-WebSocket-Protocol.
std::string server_handshake(const std::string &request, const std::string &subprotocol = "");
// The value of one header in an HTTP request or response head (name in lower
// case), "" when it is not there.
std::string header_value(const std::string &head, const char *name);

// Client side.
std::string client_request(const std::string &host, int port, std::string &key_out);
bool client_check(const std::string &response_head, const std::string &key);

std::string sha1(const std::string &data);       // 20 raw bytes
std::string base64(const std::string &data);
// Strict: the standard alphabet, a length that is a multiple of 4, '=' only
// as the last one or two characters, nothing else (no spaces, no line
// breaks). False for anything else; out is then undefined.
bool base64_decode(const std::string &in, std::vector<unsigned char> &out);

}
#endif
