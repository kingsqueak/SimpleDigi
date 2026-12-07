// ws.cxx -- see ws.h
#include "ws.h"
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>

namespace ws {

static const char *GUID = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";

static uint32_t rol(uint32_t v, int n) { return (v << n) | (v >> (32 - n)); }

std::string sha1(const std::string &data)
{
	uint32_t h[5] = { 0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u };
	std::string m = data;
	uint64_t bits = (uint64_t)data.size() * 8;
	m += (char)0x80;
	while (m.size() % 64 != 56) m += (char)0;
	for (int i = 7; i >= 0; i--) m += (char)((bits >> (i * 8)) & 0xFF);
	for (size_t off = 0; off < m.size(); off += 64) {
		uint32_t w[80];
		for (int i = 0; i < 16; i++) {
			const unsigned char *p = (const unsigned char *)m.data() + off + i * 4;
			w[i] = ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
		}
		for (int i = 16; i < 80; i++) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
		uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
		for (int i = 0; i < 80; i++) {
			uint32_t f, k;
			if (i < 20) { f = (b & c) | (~b & d); k = 0x5A827999u; }
			else if (i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1u; }
			else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDCu; }
			else { f = b ^ c ^ d; k = 0xCA62C1D6u; }
			uint32_t t = rol(a, 5) + f + e + k + w[i];
			e = d; d = c; c = rol(b, 30); b = a; a = t;
		}
		h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
	}
	std::string out;
	for (int i = 0; i < 5; i++)
		for (int s = 24; s >= 0; s -= 8) out += (char)((h[i] >> s) & 0xFF);
	return out;
}

std::string base64(const std::string &data)
{
	static const char T[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	std::string out;
	size_t i = 0;
	const unsigned char *p = (const unsigned char *)data.data();
	for (; i + 2 < data.size(); i += 3) {
		out += T[p[i] >> 2];
		out += T[((p[i] & 3) << 4) | (p[i + 1] >> 4)];
		out += T[((p[i + 1] & 15) << 2) | (p[i + 2] >> 6)];
		out += T[p[i + 2] & 63];
	}
	if (i + 1 == data.size()) {
		out += T[p[i] >> 2];
		out += T[(p[i] & 3) << 4];
		out += "==";
	} else if (i + 2 == data.size()) {
		out += T[p[i] >> 2];
		out += T[((p[i] & 3) << 4) | (p[i + 1] >> 4)];
		out += T[(p[i + 1] & 15) << 2];
		out += '=';
	}
	return out;
}

bool base64_decode(const std::string &in, std::vector<unsigned char> &out)
{
	struct Table {
		signed char v[256];
		Table()
		{
			for (int k = 0; k < 256; k++) v[k] = -1;
			const char *T = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
			for (int k = 0; k < 64; k++) v[(unsigned char)T[k]] = (signed char)k;
		}
	};
	static const Table table;   // made once, thread-safe
	const signed char *V = table.v;
	const size_t n = in.size();
	out.clear();
	if (n % 4) return false;
	if (n == 0) return true;
	const size_t pad = in[n - 1] != '=' ? 0 : in[n - 2] != '=' ? 1 : 2;
	out.reserve(n / 4 * 3);
	const unsigned char *p = (const unsigned char *)in.data();
	for (size_t i = 0; i < n; i += 4) {
		const bool last = i + 4 == n;
		int a = V[p[i]], b = V[p[i + 1]];
		int c = last && pad >= 2 ? 0 : V[p[i + 2]];
		int d = last && pad >= 1 ? 0 : V[p[i + 3]];
		if (a < 0 || b < 0 || c < 0 || d < 0) return false;
		unsigned v = (unsigned)a << 18 | (unsigned)b << 12 | (unsigned)c << 6 | (unsigned)d;
		out.push_back((unsigned char)(v >> 16));
		if (!(last && pad >= 2)) out.push_back((unsigned char)(v >> 8));
		if (!(last && pad >= 1)) out.push_back((unsigned char)v);
		// the bits a padded group leaves over must be zero (one encoding per value)
		if (last && pad == 2 && (b & 15)) return false;
		if (last && pad == 1 && (c & 3)) return false;
	}
	return true;
}

static std::mt19937 &rng()
{
	static std::mt19937 g((std::random_device())());
	return g;
}

void encode(std::string &out, int opcode, const void *data, size_t len, bool mask)
{
	out += (char)(0x80 | (opcode & 0x0F));
	unsigned char m = mask ? 0x80 : 0;
	if (len < 126) out += (char)(m | len);
	else if (len <= 0xFFFF) {
		out += (char)(m | 126);
		out += (char)(len >> 8);
		out += (char)(len & 0xFF);
	} else {
		out += (char)(m | 127);
		for (int i = 7; i >= 0; i--) out += (char)(((uint64_t)len >> (i * 8)) & 0xFF);
	}
	const char *p = (const char *)data;
	if (!mask) { out.append(p, len); return; }
	uint32_t r = rng()();
	char key[4] = { (char)r, (char)(r >> 8), (char)(r >> 16), (char)(r >> 24) };
	out.append(key, 4);
	size_t at = out.size();
	out.append(p, len);
	for (size_t i = 0; i < len; i++) out[at + i] ^= key[i & 3];
}

int Parser::next(std::string &buf, int &opcode, std::string &payload)
{
	for (;;) {
		if (buf.size() < 2) return 0;
		const unsigned char *b = (const unsigned char *)buf.data();
		size_t hlen = 2;
		uint64_t plen = b[1] & 0x7F;
		if (plen == 126) {
			if (buf.size() < 4) return 0;
			plen = ((uint64_t)b[2] << 8) | b[3];
			hlen = 4;
		} else if (plen == 127) {
			if (buf.size() < 10) return 0;
			plen = 0;
			for (int i = 0; i < 8; i++) plen = (plen << 8) | b[2 + i];
			hlen = 10;
		}
		bool masked = (b[1] & 0x80) != 0;
		int op0 = b[0] & 0x0F;
		if (b[0] & 0x70) return -1;                                   // reserved bits: no extensions here
		if (!(op0 <= 2 || (op0 >= 8 && op0 <= 10))) return -1;         // unknown opcode
		if (op0 >= 8 && (plen > 125 || !(b[0] & 0x80))) return -1;     // control frames are short and whole
		if (masked != client) return -1;                              // clients mask, servers do not
		if (masked) hlen += 4;
		if (plen > limit) return -2;
		if (op0 == OP_CONT && frag_op >= 0 && frag.size() + plen > limit) return -2;   // known before the body arrives
		if (buf.size() < hlen + plen) return 0;
		int op = b[0] & 0x0F;
		bool fin = (b[0] & 0x80) != 0;
		std::string data = buf.substr(hlen, (size_t)plen);
		if (masked) {
			const char *key = buf.data() + hlen - 4;
			char k[4] = { key[0], key[1], key[2], key[3] };
			for (size_t i = 0; i < data.size(); i++) data[i] ^= k[i & 3];
		}
		buf.erase(0, hlen + (size_t)plen);

		if (op >= 8) {             // control frames are never fragmented
			opcode = op;
			payload.swap(data);
			return 1;
		}
		if (op == OP_CONT) {
			if (frag_op < 0) return -1;
			if (frag.size() + data.size() > limit) return -2;
			frag += data;
			if (!fin) continue;
			opcode = frag_op;
			payload.swap(frag);
			frag.clear();
			frag_op = -1;
			return 1;
		}
		if (frag_op >= 0) return -1;   // a new message inside an unfinished one
		if (!fin) {                // first piece of a fragmented message
			frag_op = op;
			frag.swap(data);
			continue;
		}
		opcode = op;
		payload.swap(data);
		return 1;
	}
}

std::string header_value(const std::string &head, const char *name)
{
	std::string lower;
	for (char c : head) lower += (char)tolower((unsigned char)c);
	std::string key = std::string("\r\n") + name + ":";
	size_t at = lower.find(key);
	if (at == std::string::npos) return "";
	at += key.size();
	size_t end = head.find("\r\n", at);
	if (end == std::string::npos) end = head.size();
	std::string v = head.substr(at, end - at);
	while (!v.empty() && (v[0] == ' ' || v[0] == '\t')) v.erase(0, 1);
	while (!v.empty() && (v.back() == ' ' || v.back() == '\t')) v.pop_back();
	return v;
}

std::string server_handshake(const std::string &request, const std::string &subprotocol)
{
	if (request.compare(0, 4, "GET ") != 0) return "";
	std::string up = header_value(request, "upgrade");
	for (char &c : up) c = (char)tolower((unsigned char)c);
	if (up != "websocket" || header_value(request, "sec-websocket-version") != "13") return "";
	std::string key = header_value(request, "sec-websocket-key");
	if (key.size() != 24) return "";   // 16 bytes in base64
	std::string accept = base64(sha1(key + GUID));
	return "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
	       "Sec-WebSocket-Accept: " + accept + "\r\n" +
	       (subprotocol.empty() ? "" : "Sec-WebSocket-Protocol: " + subprotocol + "\r\n") + "\r\n";
}

std::string client_request(const std::string &host, int port, std::string &key_out)
{
	std::string raw;
	for (int i = 0; i < 16; i++) raw += (char)(rng()() & 0xFF);
	key_out = base64(raw);
	char hp[300];
	snprintf(hp, sizeof hp, "%s:%d", host.c_str(), port);
	return std::string("GET / HTTP/1.1\r\nHost: ") + hp + "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
	       "Sec-WebSocket-Key: " + key_out + "\r\nSec-WebSocket-Version: 13\r\n\r\n";
}

bool client_check(const std::string &head, const std::string &key)
{
	size_t eol = head.find("\r\n");
	if (eol == std::string::npos || head.substr(0, eol).find(" 101") == std::string::npos) return false;
	return header_value(head, "sec-websocket-accept") == base64(sha1(key + GUID));
}

}
