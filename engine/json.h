// json.h -- a small JSON value: parse, build, write. Enough for the client
// protocol and the settings file; no dependency to install on three systems.
//
//   Json j = Json::object();  j["event"] = "mode";  j["bandwidthHz"] = 31.25;
//   std::string s = j.dump();
//   Json in;  std::string err;  if (!Json::parse(text, in, err)) ...
//   in["mode"].str()   in["carrierHz"].num(1000)   in.has("afc")
//
// Objects keep their keys in the order they were added.
#ifndef SIMPLEDIGI_JSON_H
#define SIMPLEDIGI_JSON_H
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

class Json {
public:
	enum Type { NUL, BOOL, NUM, STR, ARR, OBJ };

	Json() : t(NUL), b(false), n(0) {}
	Json(bool v) : t(BOOL), b(v), n(0) {}
	Json(int v) : t(NUM), b(false), n(v) {}
	Json(long v) : t(NUM), b(false), n((double)v) {}
	Json(long long v) : t(NUM), b(false), n((double)v) {}
	Json(unsigned long long v) : t(NUM), b(false), n((double)v) {}
	Json(double v) : t(NUM), b(false), n(v) {}
	Json(const char *v) : t(STR), b(false), n(0), s(v ? v : "") {}
	Json(const std::string &v) : t(STR), b(false), n(0), s(v) {}
	static Json object() { Json j; j.t = OBJ; return j; }
	static Json array() { Json j; j.t = ARR; return j; }

	Type type() const { return t; }
	bool is_null() const { return t == NUL; }
	bool is_bool() const { return t == BOOL; }
	bool is_num() const { return t == NUM; }
	bool is_str() const { return t == STR; }
	bool is_obj() const { return t == OBJ; }
	bool is_arr() const { return t == ARR; }

	bool boolean(bool dflt = false) const { return t == BOOL ? b : dflt; }
	double num(double dflt = 0) const { return t == NUM ? n : dflt; }
	const std::string &str() const { return s; }
	std::string str(const std::string &dflt) const { return t == STR ? s : dflt; }

	// object access; a missing key reads as null
	bool has(const std::string &k) const { return find(k) != 0; }
	const Json &operator[](const std::string &k) const { const Json *p = find(k); return p ? *p : null(); }
	const Json &operator[](const char *k) const { return (*this)[std::string(k)]; }
	Json &operator[](const std::string &k)
	{
		if (t != OBJ) { *this = object(); }
		for (auto &kv : o) if (kv.first == k) return kv.second;
		o.push_back(std::make_pair(k, Json()));
		return o.back().second;
	}
	Json &operator[](const char *k) { return (*this)[std::string(k)]; }
	const std::vector<std::pair<std::string, Json> > &items() const { return o; }

	// array access
	void push(const Json &v) { if (t != ARR) *this = array(); a.push_back(v); }
	const std::vector<Json> &elems() const { return a; }

	std::string dump(int indent = -1) const { std::string out; write(out, indent, 0); return out; }

	// max_keys: the keys one object may have; max_values: the values in the
	// whole text (0: no limit). For text from the network: a key is looked
	// up among those before it, so many keys would cost time by their square.
	static bool parse(const std::string &text, Json &out, std::string &err, size_t max_keys = 0, size_t max_values = 0)
	{
		const char *p = text.c_str(), *end = p + text.size();
		Limits lim{ max_keys, max_values, 0 };
		if (!value(p, end, out, err, 0, lim)) return false;
		ws(p, end);
		if (p != end) { err = "text after the JSON value"; return false; }
		return true;
	}

	static void quote(std::string &out, const std::string &v)
	{
		out += '"';
		for (unsigned char c : v) {
			switch (c) {
			case '"': out += "\\\""; break;
			case '\\': out += "\\\\"; break;
			case '\n': out += "\\n"; break;
			case '\r': out += "\\r"; break;
			case '\t': out += "\\t"; break;
			default:
				if (c < 0x20) { char u[8]; snprintf(u, sizeof u, "\\u%04x", c); out += u; }
				else out += (char)c;
			}
		}
		out += '"';
	}

private:
	Type t;
	bool b;
	double n;
	std::string s;
	std::vector<Json> a;
	std::vector<std::pair<std::string, Json> > o;

	static const Json &null() { static const Json j; return j; }
	const Json *find(const std::string &k) const
	{
		if (t != OBJ) return 0;
		for (const auto &kv : o) if (kv.first == k) return &kv.second;
		return 0;
	}

	void write(std::string &out, int indent, int depth) const
	{
		switch (t) {
		case NUL: out += "null"; break;
		case BOOL: out += b ? "true" : "false"; break;
		case NUM: {
			char buf[40];
			if (!std::isfinite(n)) { out += "null"; break; }
			if (n == std::floor(n) && std::fabs(n) < 9.0e15) snprintf(buf, sizeof buf, "%.0f", n);
			else {
				// The shortest form that reads back as the same number: 31.25
				// stays 31.25, and a time in milliseconds keeps all its digits
				// (ten significant digits cut it to whole seconds).
				snprintf(buf, sizeof buf, "%.15g", n);
				if (strtod(buf, 0) != n) snprintf(buf, sizeof buf, "%.17g", n);
			}
			out += buf;
			break;
		}
		case STR: quote(out, s); break;
		case ARR:
			out += '[';
			for (size_t i = 0; i < a.size(); i++) {
				if (i) out += ',';
				nl(out, indent, depth + 1);
				a[i].write(out, indent, depth + 1);
			}
			if (!a.empty()) nl(out, indent, depth);
			out += ']';
			break;
		case OBJ:
			out += '{';
			for (size_t i = 0; i < o.size(); i++) {
				if (i) out += ',';
				nl(out, indent, depth + 1);
				quote(out, o[i].first);
				out += indent >= 0 ? ": " : ":";
				o[i].second.write(out, indent, depth + 1);
			}
			if (!o.empty()) nl(out, indent, depth);
			out += '}';
			break;
		}
	}
	static void nl(std::string &out, int indent, int depth)
	{
		if (indent < 0) return;
		out += '\n';
		out.append((size_t)indent * depth, ' ');
	}

	static void ws(const char *&p, const char *end)
	{
		while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) p++;
	}
	static void utf8(std::string &out, unsigned cp)
	{
		if (cp < 0x80) out += (char)cp;
		else if (cp < 0x800) { out += (char)(0xC0 | (cp >> 6)); out += (char)(0x80 | (cp & 0x3F)); }
		else if (cp < 0x10000) {
			out += (char)(0xE0 | (cp >> 12)); out += (char)(0x80 | ((cp >> 6) & 0x3F)); out += (char)(0x80 | (cp & 0x3F));
		} else {
			out += (char)(0xF0 | (cp >> 18)); out += (char)(0x80 | ((cp >> 12) & 0x3F));
			out += (char)(0x80 | ((cp >> 6) & 0x3F)); out += (char)(0x80 | (cp & 0x3F));
		}
	}
	static bool hex4(const char *&p, const char *end, unsigned &v)
	{
		if (end - p < 4) return false;
		v = 0;
		for (int i = 0; i < 4; i++) {
			char c = *p++;
			v <<= 4;
			if (c >= '0' && c <= '9') v |= c - '0';
			else if (c >= 'a' && c <= 'f') v |= c - 'a' + 10;
			else if (c >= 'A' && c <= 'F') v |= c - 'A' + 10;
			else return false;
		}
		return true;
	}
	// A string, strictly: what comes out is valid UTF-8 or the text is
	// refused. No raw control characters, no escapes JSON does not have, no
	// bytes that are not UTF-8 (overlong forms and encoded surrogates
	// included), no \u surrogate without its other half.
	static bool string(const char *&p, const char *end, std::string &out, std::string &err)
	{
		p++;   // opening quote
		while (p < end && *p != '"') {
			unsigned char u = (unsigned char)*p;
			if (u < 0x20) { err = "control character in a string"; return false; }
			if (u >= 0x80) {
				int n = u >= 0xC2 && u <= 0xDF ? 1 : u >= 0xE0 && u <= 0xEF ? 2 : u >= 0xF0 && u <= 0xF4 ? 3 : 0;
				if (n == 0 || end - p <= n) { err = "not UTF-8"; return false; }
				unsigned cp = n == 1 ? u & 0x1Fu : n == 2 ? u & 0x0Fu : u & 0x07u;
				for (int i = 1; i <= n; i++) {
					unsigned char c = (unsigned char)p[i];
					if ((c & 0xC0) != 0x80) { err = "not UTF-8"; return false; }
					cp = (cp << 6) | (c & 0x3Fu);
				}
				if ((n == 2 && cp < 0x800) || (n == 3 && cp < 0x10000) || cp > 0x10FFFF || (cp >= 0xD800 && cp < 0xE000)) {
					err = "not UTF-8"; return false;
				}
				out.append(p, (size_t)n + 1);
				p += n + 1;
				continue;
			}
			if (*p != '\\') { out += *p++; continue; }
			if (++p >= end) break;
			char c = *p++;
			switch (c) {
			case 'n': out += '\n'; break;
			case 't': out += '\t'; break;
			case 'r': out += '\r'; break;
			case 'b': out += '\b'; break;
			case 'f': out += '\f'; break;
			case '"': case '\\': case '/': out += c; break;
			case 'u': {
				unsigned cp;
				if (!hex4(p, end, cp)) { err = "bad \\u escape"; return false; }
				if (cp >= 0xDC00 && cp < 0xE000) { err = "half a surrogate pair in a \\u escape"; return false; }
				if (cp >= 0xD800 && cp < 0xDC00) {
					unsigned lo = 0;
					if (end - p < 6 || p[0] != '\\' || p[1] != 'u') { err = "half a surrogate pair in a \\u escape"; return false; }
					p += 2;
					if (!hex4(p, end, lo) || lo < 0xDC00 || lo >= 0xE000) { err = "half a surrogate pair in a \\u escape"; return false; }
					cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
				}
				utf8(out, cp);
				break;
			}
			default: err = "unknown escape in a string"; return false;
			}
		}
		if (p >= end) { err = "string not closed"; return false; }
		p++;
		return true;
	}
	struct Limits { size_t keys, values, seen; };
	static bool value(const char *&p, const char *end, Json &out, std::string &err, int depth, Limits &lim)
	{
		if (depth > 64) { err = "nested too deep"; return false; }
		if (lim.values && ++lim.seen > lim.values) { err = "more than " + std::to_string(lim.values) + " values"; return false; }
		ws(p, end);
		if (p >= end) { err = "empty"; return false; }
		if (*p == '{') {
			out = object();
			p++; ws(p, end);
			if (p < end && *p == '}') { p++; return true; }
			for (;;) {
				ws(p, end);
				if (p >= end || *p != '"') { err = "expected a key"; return false; }
				std::string k;
				if (!string(p, end, k, err)) return false;
				ws(p, end);
				if (p >= end || *p != ':') { err = "expected ':'"; return false; }
				p++;
				if (lim.keys && out.o.size() >= lim.keys && !out.find(k)) { err = "an object with more than " + std::to_string(lim.keys) + " keys"; return false; }
				Json v;
				if (!value(p, end, v, err, depth + 1, lim)) return false;
				out[k] = std::move(v);
				ws(p, end);
				if (p < end && *p == ',') { p++; continue; }
				if (p < end && *p == '}') { p++; return true; }
				err = "expected ',' or '}'"; return false;
			}
		}
		if (*p == '[') {
			out = array();
			p++; ws(p, end);
			if (p < end && *p == ']') { p++; return true; }
			for (;;) {
				Json v;
				if (!value(p, end, v, err, depth + 1, lim)) return false;
				out.a.push_back(std::move(v));
				ws(p, end);
				if (p < end && *p == ',') { p++; continue; }
				if (p < end && *p == ']') { p++; return true; }
				err = "expected ',' or ']'"; return false;
			}
		}
		if (*p == '"') {
			std::string v;
			if (!string(p, end, v, err)) return false;
			out = Json(v);
			return true;
		}
		if (end - p >= 4 && !strncmp(p, "true", 4)) { p += 4; out = Json(true); return true; }
		if (end - p >= 5 && !strncmp(p, "false", 5)) { p += 5; out = Json(false); return true; }
		if (end - p >= 4 && !strncmp(p, "null", 4)) { p += 4; out = Json(); return true; }
		if (*p == '-' || (*p >= '0' && *p <= '9')) {
			std::string num;
			while (p < end && (strchr("+-.eE", *p) || (*p >= '0' && *p <= '9'))) num += *p++;
			{	// JSON's own grammar, which is narrower than strtod's: -?(0|[1-9]d*)(.d+)?([eE][+-]?d+)?
				const char *q = num.c_str();
				auto digits = [&q]() { const char *a = q; while (*q >= '0' && *q <= '9') q++; return q > a; };
				if (*q == '-') q++;
				bool ok = true;
				if (*q == '0') q++; else ok = digits();
				if (ok && *q == '.') { q++; ok = digits(); }
				if (ok && (*q == 'e' || *q == 'E')) { q++; if (*q == '+' || *q == '-') q++; ok = digits(); }
				if (!ok || *q) { err = "bad number"; return false; }
			}
			char *stop = 0;
			double v = strtod(num.c_str(), &stop);
			if (!stop || *stop || !std::isfinite(v)) { err = "bad number"; return false; }
			out = Json(v);
			return true;
		}
		err = "unexpected character";
		return false;
	}
};
#endif
