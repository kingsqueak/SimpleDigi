// auth.cxx -- see auth.h
#include "auth.h"

#include <cctype>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <random>

#ifdef _WIN32
#  include <io.h>
#else
#  include <cerrno>
#  include <fcntl.h>
#  include <sys/stat.h>
#  include <unistd.h>
#endif

namespace auth {

static std::string random_hex(int bytes)
{
	std::string out;
	try {
		// /dev/urandom or getentropy on Linux and macOS, the system's
		// generator on Windows (MinGW-w64: rand_s). Not a seeded sequence.
		std::random_device rd;
		static const char H[] = "0123456789abcdef";
		for (int i = 0; i < bytes; i += 4) {
			unsigned v = rd();
			for (int k = 0; k < 4 && i + k < bytes; k++) {
				unsigned b = (v >> (8 * k)) & 0xFF;
				out += H[b >> 4];
				out += H[b & 15];
			}
		}
	} catch (...) {
		return "";
	}
	return out;
}

std::string make_token() { return random_hex(32); }
std::string make_id() { return random_hex(16); }

std::string token_path(const std::string &settings_path)
{
	std::string p = settings_path;
	if (p.size() > 5 && p.compare(p.size() - 5, 5, ".json") == 0) p.erase(p.size() - 5);
	return p + ".token";
}

bool write_token_file(const std::string &path, const std::string &token, std::string &err)
{
	const std::string body = token + "\n";
	std::filesystem::path fp;   // the path is UTF-8 (settings.h, env)
	try { fp = std::filesystem::u8path(path); }
	catch (const std::exception &) { err = "cannot write " + path + ": not a valid path"; return false; }
	{
		std::error_code ec;   // first run: the settings folder may not be there yet
		if (fp.has_parent_path()) std::filesystem::create_directories(fp.parent_path(), ec);
	}
#ifdef _WIN32
	// The file inherits the access list of the user's own profile folder.
	FILE *f = _wfopen(fp.wstring().c_str(), L"wb");
	if (!f) { err = "cannot write " + path; return false; }
	bool ok = fwrite(body.data(), 1, body.size(), f) == body.size();
	ok = fclose(f) == 0 && ok;
	if (!ok) err = "cannot write " + path;
	return ok;
#else
	// Never write into a file someone else made or can read: remove what is
	// there and make a new one that only this user can open.
	unlink(path.c_str());
	int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL
#ifdef O_NOFOLLOW
		| O_NOFOLLOW
#endif
		, 0600);
	if (fd < 0) { err = "cannot write " + path + ": " + strerror(errno); return false; }
	bool ok = fchmod(fd, 0600) == 0;   // whatever the umask said
	size_t off = 0;
	while (ok && off < body.size()) {
		ssize_t r = write(fd, body.data() + off, body.size() - off);
		if (r <= 0) ok = false; else off += (size_t)r;
	}
	if (close(fd) != 0) ok = false;
	if (!ok) { err = "cannot write " + path + ": " + strerror(errno); unlink(path.c_str()); }
	return ok;
#endif
}

bool same(const std::string &a, const std::string &b)
{
	unsigned char diff = (unsigned char)(a.size() != b.size());
	const size_t n = b.size();
	for (size_t i = 0; i < n; i++) diff |= (unsigned char)((i < a.size() ? a[i] : 0) ^ b[i]);
	return diff == 0;
}

static std::string tidy(std::string s)
{
	size_t a = 0, b = s.size();
	while (a < b && isspace((unsigned char)s[a])) a++;
	while (b > a && (isspace((unsigned char)s[b - 1]) || s[b - 1] == '/')) b--;
	s = s.substr(a, b - a);
	for (char &c : s) c = (char)tolower((unsigned char)c);
	return s;
}

std::vector<std::string> split_origins(const std::string &list)
{
	std::vector<std::string> out;
	size_t at = 0;
	while (at <= list.size()) {
		size_t comma = list.find(',', at);
		if (comma == std::string::npos) comma = list.size();
		std::string one = tidy(list.substr(at, comma - at));
		if (!one.empty()) out.push_back(one);
		at = comma + 1;
	}
	return out;
}

bool origin_allowed(const std::string &origin, const std::vector<std::string> &allowed)
{
	const std::string o = tidy(origin);
	for (const std::string &a : allowed) if (a == o) return true;
	return false;
}

}
