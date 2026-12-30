// rig_control.cxx -- see rig_control.h
#include "net.h"
#include "rig_control.h"
#include "settings.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

#ifdef _WIN32
#  ifndef NOMINMAX
#  define NOMINMAX
#  endif
#  include <windows.h>
#  include <winreg.h>
#else
#  include <dirent.h>
#  include <fcntl.h>
#  include <signal.h>
#  include <sys/stat.h>
#  include <sys/types.h>
#  include <sys/wait.h>
#  include <unistd.h>
#  ifdef __APPLE__
#    include <libproc.h>
#  endif
#endif

namespace rig_control {

namespace {

using clk = std::chrono::steady_clock;

std::string trim(const std::string &s)
{
	size_t a = 0, b = s.size();
	while (a < b && isspace((unsigned char)s[a])) a++;
	while (b > a && isspace((unsigned char)s[b - 1])) b--;
	return s.substr(a, b - a);
}

std::string lower(std::string s)
{
	for (char &c : s) c = (char)tolower((unsigned char)c);
	return s;
}

bool starts_with(const std::string &s, const char *prefix)
{
	size_t n = strlen(prefix);
	return s.size() >= n && s.compare(0, n, prefix) == 0;
}

bool ends_with(const std::string &s, const char *suffix)
{
	size_t n = strlen(suffix);
	return s.size() >= n && s.compare(s.size() - n, n, suffix) == 0;
}

std::string basename_of(const std::string &path)
{
	size_t slash = path.find_last_of("/\\");
	return slash == std::string::npos ? path : path.substr(slash + 1);
}

bool is_executable_file(const std::string &path)
{
#ifdef _WIN32
	DWORD attrs = GetFileAttributesA(path.c_str());
	return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0;
#else
	struct stat st;
	if (stat(path.c_str(), &st) != 0) return false;
	if (!S_ISREG(st.st_mode)) return false;
	return access(path.c_str(), X_OK) == 0;
#endif
}

std::string not_found_message()
{
#if defined(__APPLE__)
	return "rigctld was not found. Install Hamlib (Homebrew: brew install hamlib), or give rigctld's path in Settings \xe2\x86\x92 Rig Control.";
#elif defined(_WIN32)
	return "rigctld was not found. Install Hamlib (from hamlib.github.io), or give rigctld's path in Settings \xe2\x86\x92 Rig Control.";
#else
	return "rigctld was not found. Install Hamlib (Debian, Ubuntu, Raspberry Pi OS: sudo apt install libhamlib-utils), or give rigctld's path in Settings \xe2\x86\x92 Rig Control.";
#endif
}

#ifdef _WIN32
std::wstring utf8_to_wide(const std::string &s)
{
	if (s.empty()) return std::wstring();
	int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
	std::wstring w((size_t)n, L'\0');
	MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), w.data(), n);
	return w;
}

std::wstring quote_arg_win(const std::string &arg)
{
	std::wstring w = utf8_to_wide(arg);
	if (w.find_first_of(L" \t\"") == std::wstring::npos) return w;
	std::wstring out = L"\"";
	size_t bs = 0;
	for (wchar_t c : w) {
		if (c == L'\\') { bs++; continue; }
		if (c == L'"') { out.append(bs * 2 + 1, L'\\'); out += L'"'; bs = 0; continue; }
		out.append(bs, L'\\'); bs = 0;
		out += c;
	}
	out.append(bs * 2, L'\\');
	out += L'"';
	return out;
}
#endif

// Run an executable directly (no shell) and capture stdout with a timeout.
bool run_capture(const std::string &exe, const std::vector<std::string> &args, int timeout_ms, std::string &out, std::string &err)
{
	out.clear();
#ifdef _WIN32
	SECURITY_ATTRIBUTES sa;
	memset(&sa, 0, sizeof sa);
	sa.nLength = sizeof sa;
	sa.bInheritHandle = TRUE;
	HANDLE rd = INVALID_HANDLE_VALUE, wr = INVALID_HANDLE_VALUE;
	if (!CreatePipe(&rd, &wr, &sa, 0)) { err = "cannot create pipe"; return false; }
	SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);

	HANDLE nul = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
	STARTUPINFOW si;
	memset(&si, 0, sizeof si);
	si.cb = sizeof si;
	si.dwFlags = STARTF_USESTDHANDLES;
	si.hStdOutput = wr;
	si.hStdError = nul != INVALID_HANDLE_VALUE ? nul : wr;
	si.hStdInput = INVALID_HANDLE_VALUE;

	std::wstring cmd = quote_arg_win(exe);
	for (const std::string &a : args) { cmd += L' '; cmd += quote_arg_win(a); }
	std::vector<wchar_t> cmdbuf(cmd.begin(), cmd.end());
	cmdbuf.push_back(L'\0');

	PROCESS_INFORMATION pi;
	memset(&pi, 0, sizeof pi);
	BOOL ok = CreateProcessW(utf8_to_wide(exe).c_str(), cmdbuf.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
	CloseHandle(wr);
	if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
	if (!ok) { CloseHandle(rd); err = "could not start " + exe; return false; }

	const auto deadline = clk::now() + std::chrono::milliseconds(timeout_ms);
	char buf[4096];
	for (;;) {
		DWORD avail = 0;
		if (PeekNamedPipe(rd, nullptr, 0, nullptr, &avail, nullptr) && avail > 0) {
			DWORD got = 0;
			if (ReadFile(rd, buf, (DWORD)std::min<DWORD>(avail, sizeof buf), &got, nullptr) && got > 0)
				out.append(buf, got);
			continue;
		}
		DWORD wr_res = WaitForSingleObject(pi.hProcess, 20);
		if (wr_res == WAIT_OBJECT_0) {
			DWORD got = 0;
			while (ReadFile(rd, buf, sizeof buf, &got, nullptr) && got > 0) out.append(buf, got);
			break;
		}
		if (clk::now() >= deadline) {
			TerminateProcess(pi.hProcess, 1);
			CloseHandle(pi.hProcess);
			CloseHandle(pi.hThread);
			CloseHandle(rd);
			err = exe + " timed out";
			return false;
		}
	}
	CloseHandle(pi.hProcess);
	CloseHandle(pi.hThread);
	CloseHandle(rd);
	return true;
#else
	int pfd[2];
	if (pipe(pfd) != 0) { err = "cannot create pipe"; return false; }
	pid_t child = fork();
	if (child < 0) {
		close(pfd[0]);
		close(pfd[1]);
		err = "fork failed";
		return false;
	}
	if (child == 0) {
		int devnull_in = open("/dev/null", O_RDONLY);
		if (devnull_in >= 0) { dup2(devnull_in, STDIN_FILENO); close(devnull_in); }
		dup2(pfd[1], STDOUT_FILENO);
		int devnull_err = open("/dev/null", O_WRONLY);
		if (devnull_err >= 0) { dup2(devnull_err, STDERR_FILENO); close(devnull_err); }
		close(pfd[0]);
		close(pfd[1]);
		long maxfd = sysconf(_SC_OPEN_MAX);
		if (maxfd < 0 || maxfd > 1024) maxfd = 1024;
		for (int fd = 3; fd < maxfd; fd++) close(fd);
		std::vector<char *> argv;
		argv.push_back(const_cast<char *>(exe.c_str()));
		for (const std::string &a : args) argv.push_back(const_cast<char *>(a.c_str()));
		argv.push_back(nullptr);
		execv(exe.c_str(), argv.data());
		_exit(127);
	}
	close(pfd[1]);
	int flags = fcntl(pfd[0], F_GETFL, 0);
	fcntl(pfd[0], F_SETFL, flags | O_NONBLOCK);

	const auto deadline = clk::now() + std::chrono::milliseconds(timeout_ms);
	char buf[4096];
	bool eof = false;
	while (!eof) {
		auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - clk::now()).count();
		if (left <= 0) {
			kill(child, SIGKILL);
			waitpid(child, nullptr, 0);
			close(pfd[0]);
			err = exe + " timed out";
			return false;
		}
		fd_set rfds;
		FD_ZERO(&rfds);
		FD_SET(pfd[0], &rfds);
		timeval tv;
		tv.tv_sec = (long)(std::min<long long>(left, 200) / 1000);
		tv.tv_usec = (int)((std::min<long long>(left, 200) % 1000) * 1000);
		int r = select(pfd[0] + 1, &rfds, nullptr, nullptr, &tv);
		if (r > 0 && FD_ISSET(pfd[0], &rfds)) {
			for (;;) {
				ssize_t n = read(pfd[0], buf, sizeof buf);
				if (n > 0) out.append(buf, (size_t)n);
				else if (n == 0) { eof = true; break; }
				else if (errno == EAGAIN || errno == EWOULDBLOCK) break;
				else if (errno == EINTR) continue;
				else { eof = true; break; }
			}
		}
	}
	close(pfd[0]);
	int status = 0;
	waitpid(child, &status, 0);
	if (WIFEXITED(status) && WEXITSTATUS(status) == 127) {
		err = exe + " could not be executed";
		return false;
	}
	return true;
#endif
}

std::vector<HamlibModel> parse_rigctld_list(const std::string &text)
{
	std::vector<HamlibModel> models;
	size_t mfg_col = std::string::npos, model_col = std::string::npos;
	size_t ver_col = std::string::npos, status_col = std::string::npos;
	std::istringstream iss(text);
	std::string line;
	while (std::getline(iss, line)) {
		if (!line.empty() && line.back() == '\r') line.pop_back();
		if (mfg_col == std::string::npos) {
			if (line.find("Mfg") != std::string::npos && line.find("Model") != std::string::npos) {
				mfg_col = line.find("Mfg");
				model_col = line.find("Model", mfg_col);
				ver_col = line.find("Version", model_col);
				status_col = line.find("Status", ver_col != std::string::npos ? ver_col : model_col);
			}
			continue;
		}
		if (model_col == std::string::npos || line.size() <= model_col) continue;
		std::string id_s = trim(line.substr(0, mfg_col));
		if (id_s.empty()) continue;
		char *endp = nullptr;
		long id = strtol(id_s.c_str(), &endp, 10);
		if (endp == id_s.c_str() || *endp != '\0' || id <= 0) continue;
		auto col = [&](size_t from, size_t to) -> std::string {
			if (from == std::string::npos || from >= line.size()) return "";
			size_t len = (to == std::string::npos || to > line.size()) ? line.size() - from : (to > from ? to - from : 0);
			return trim(line.substr(from, len));
		};
		HamlibModel m;
		m.id = (int)id;
		m.mfg = col(mfg_col, model_col);
		m.model = col(model_col, ver_col);
		std::string st_all = col(status_col, std::string::npos);
		size_t sp = st_all.find(' ');
		m.status = sp == std::string::npos ? st_all : st_all.substr(0, sp);
		models.push_back(std::move(m));
	}
	return models;
}

std::string process_name_of(long long pid)
{
	if (pid <= 0) return "";
#if defined(__APPLE__)
	char name[PROC_PIDPATHINFO_MAXSIZE];
	memset(name, 0, sizeof name);
	if (proc_name((int)pid, name, (uint32_t)sizeof name) > 0) return name;
	return "";
#elif defined(__linux__)
	std::ifstream in("/proc/" + std::to_string(pid) + "/comm");
	std::string name;
	if (std::getline(in, name)) return trim(name);
	return "";
#elif defined(_WIN32)
	HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, (DWORD)pid);
	if (!h) return "";
	wchar_t path[MAX_PATH];
	DWORD sz = MAX_PATH;
	std::string res;
	if (QueryFullProcessImageNameW(h, 0, path, &sz)) {
		res = basename_of(settings::utf8_of(path));
	}
	CloseHandle(h);
	return res;
#else
	return "";
#endif
}

std::string read_pid_file(const std::string &path)
{
	if (path.empty()) return "";
	std::ifstream in(path);
	std::string s;
	if (!std::getline(in, s)) return "";
	return trim(s);
}

std::string format_host(const std::string &host)
{
	if (host.find(':') != std::string::npos && (host.empty() || host.front() != '['))
		return "[" + host + "]";
	return host;
}

std::string xml_escape(const std::string &s)
{
	std::string out;
	out.reserve(s.size());
	for (char c : s) {
		switch (c) {
		case '&': out += "&amp;"; break;
		case '<': out += "&lt;"; break;
		case '>': out += "&gt;"; break;
		case '"': out += "&quot;"; break;
		case '\'': out += "&apos;"; break;
		default: out += c; break;
		}
	}
	return out;
}

std::string xml_unescape(const std::string &s)
{
	std::string out;
	out.reserve(s.size());
	for (size_t i = 0; i < s.size(); i++) {
		if (s[i] != '&') { out += s[i]; continue; }
		size_t semi = s.find(';', i);
		if (semi == std::string::npos || semi - i > 10) { out += s[i]; continue; }
		std::string ent = s.substr(i + 1, semi - i - 1);
		if (ent == "amp") out += '&';
		else if (ent == "lt") out += '<';
		else if (ent == "gt") out += '>';
		else if (ent == "quot") out += '"';
		else if (ent == "apos") out += '\'';
		else if (ent.size() > 1 && ent[0] == '#') {
			long code = strtol(ent.c_str() + 1, nullptr, 10);
			if (code > 0 && code < 128) out += (char)code;
		} else {
			out += s.substr(i, semi - i + 1);
		}
		i = semi;
	}
	return out;
}

// Extract inner text of first <value>...</value> (unwrapping nested type tag if present).
std::string xml_value_text(const std::string &xml, size_t from, size_t to)
{
	size_t vs = xml.find("<value>", from);
	if (vs == std::string::npos || vs >= to) return "";
	vs += 7;
	size_t ve = xml.find("</value>", vs);
	if (ve == std::string::npos || ve > to) return "";
	std::string inner = trim(xml.substr(vs, ve - vs));
	// Unwrap scalar tag like <string>...</string>, <double>...</double>, <i4>...</i4>, <int>...</int>
	if (!inner.empty() && inner.front() == '<') {
		size_t gt = inner.find('>');
		if (gt != std::string::npos && inner.substr(0, 2) != "</") {
			if (gt > 0 && inner[gt - 1] == '/') return ""; // self-closing empty tag like <string/>
			std::string tag = inner.substr(1, gt - 1);
			size_t sp = tag.find(' ');
			if (sp != std::string::npos) tag = tag.substr(0, sp);
			std::string close_tag = "</" + tag + ">";
			size_t ce = inner.rfind(close_tag);
			if (ce != std::string::npos && ce >= gt + 1)
				return trim(xml_unescape(inner.substr(gt + 1, ce - gt - 1)));
		}
	}
	return trim(xml_unescape(inner));
}

bool xml_rpc_call(const std::string &host, int port, const std::string &method, const std::string &param_xml, std::string &body_out, std::string &err)
{
	if (host.empty() || port < 1 || port > 65535) {
		err = "invalid flrig address";
		return false;
	}
	std::string xml = "<?xml version=\"1.0\"?><methodCall><methodName>" + method + "</methodName><params>" + param_xml + "</params></methodCall>";
	std::string req = "POST /RPC2 HTTP/1.1\r\n"
		"Host: " + format_host(host) + ":" + std::to_string(port) + "\r\n"
		"Content-Type: text/xml\r\n"
		"Content-Length: " + std::to_string(xml.size()) + "\r\n"
		"Connection: close\r\n\r\n" + xml;

	sock_t s = net::connect_tcp(host, port, 3000, err);
	if (s == SOCK_NONE) return false;
	if (!net::send_all(s, req.data(), req.size(), 1500)) {
		net::close(s);
		err = "cannot send to flrig";
		return false;
	}
	const auto deadline = clk::now() + std::chrono::milliseconds(3000);
	std::string resp;
	char buf[4096];
	for (;;) {
		int left = (int)std::chrono::duration_cast<std::chrono::milliseconds>(deadline - clk::now()).count();
		if (left <= 0) { net::close(s); err = "flrig did not answer " + method + " in time"; return false; }
		if (!net::wait_readable(s, std::min(left, 200))) continue;
		int n = net::recv_some(s, buf, sizeof buf);
		if (n == 0) break;
		if (n == -2) continue;
		if (n < 0) { net::close(s); err = "flrig connection failed"; return false; }
		resp.append(buf, (size_t)n);
		if (resp.size() > 262144) { net::close(s); err = "flrig reply too large"; return false; }
	}
	net::close(s);
	size_t hdr_end = resp.find("\r\n\r\n");
	if (hdr_end == std::string::npos) { err = "invalid HTTP reply from flrig"; return false; }
	std::string status_line = resp.substr(0, resp.find("\r\n"));
	if (status_line.find(" 200") == std::string::npos) {
		err = "flrig returned " + status_line;
		return false;
	}
	body_out = resp.substr(hdr_end + 4);
	if (body_out.find("<fault>") != std::string::npos) {
		size_t fs = body_out.find("faultString");
		std::string reason = fs != std::string::npos ? xml_value_text(body_out, fs, body_out.size()) : "fault";
		err = method + ": " + (reason.empty() ? "fault" : reason);
		return false;
	}
	return true;
}

// Port of SimpleHPSDR's FlrigModes::Classify.
enum class RigMode { Unknown, Lsb, Usb, Cw, CwR, Fsk, FskR, Am, Fm, DataLsb, DataUsb, DataFm, DataAm };

RigMode classify_flrig_mode(const std::string &name)
{
	std::string n;
	for (char c : name) {
		if (c != ' ' && c != '\t') n += (char)toupper((unsigned char)c);
	}
	if (n.empty()) return RigMode::Unknown;
	if (n == "C4FM" || n == "DV" || n == "DV-R" || n == "DSB" || n == "DRM" || n == "SPEC" || n == "SSB" || n == "NONE" || n == "N/A" || n == "PSK" || n == "PKT")
		return RigMode::Unknown;
	if (starts_with(n, "CW") || n == "LCW" || n == "UCW" || n == "A1A") {
		bool rev = n == "LCW" || starts_with(n, "CWR") || starts_with(n, "CWL") ||
			n.find("-R") != std::string::npos || ends_with(n, "NR") ||
			n.find("-L") != std::string::npos || n.find("LSB") != std::string::npos;
		return rev ? RigMode::CwR : RigMode::Cw;
	}
	if (starts_with(n, "RTTY") || starts_with(n, "FSK")) {
		bool rev = n.find("-R") != std::string::npos || n.find("-U") != std::string::npos || n.find("(U)") != std::string::npos;
		return rev ? RigMode::FskR : RigMode::Fsk;
	}
	bool dash_d = false;
	size_t dd = n.find("-D");
	if (dd != std::string::npos) {
		size_t after = dd + 2;
		dash_d = (after == n.size()) || (after + 1 == n.size() && isdigit((unsigned char)n[after]));
	}
	bool data = n.find("DATA") != std::string::npos || n.find("PKT") != std::string::npos ||
		starts_with(n, "DIG") || starts_with(n, "USER") || starts_with(n, "PSK") ||
		starts_with(n, "D-") || dash_d;
	if (data) {
		if (n.find("FM") != std::string::npos) return RigMode::DataFm;
		if (n.find("AM") != std::string::npos) return RigMode::DataAm;
		bool is_lsb = n.find("LSB") != std::string::npos || ends_with(n, "-L") ||
			n.find("(L)") != std::string::npos || n == "DIGL" || ends_with(n, "-R");
		return is_lsb ? RigMode::DataLsb : RigMode::DataUsb;
	}
	if (starts_with(n, "LSB")) return RigMode::Lsb;
	if (starts_with(n, "USB")) return RigMode::Usb;
	if (n.find("FM") != std::string::npos) return RigMode::Fm;
	if (n.find("AM") != std::string::npos || n == "SAH" || n == "SAL" || n == "H3E") return RigMode::Am;
	return RigMode::Unknown;
}

RigMode want_to_rig_mode(const std::string &want)
{
	std::string s = lower(trim(want));
	if (s == "digu" || s == "pktusb" || s == "usb-d" || s == "data-u") return RigMode::DataUsb;
	if (s == "digl" || s == "pktlsb" || s == "lsb-d" || s == "data-l") return RigMode::DataLsb;
	if (s == "cwu" || s == "cw") return RigMode::Cw;
	if (s == "cwl" || s == "cwr") return RigMode::CwR;
	if (s == "rtty" || s == "fsk") return RigMode::Fsk;
	if (s == "rttyr" || s == "fskr") return RigMode::FskR;
	if (s == "usb") return RigMode::Usb;
	if (s == "lsb") return RigMode::Lsb;
	if (s == "am") return RigMode::Am;
	if (s == "fm") return RigMode::Fm;
	if (s == "pktfm") return RigMode::DataFm;
	if (s == "pktam") return RigMode::DataAm;
	return classify_flrig_mode(want);
}

RigMode plain_mode(RigMode m)
{
	switch (m) {
	case RigMode::DataLsb: return RigMode::Lsb;
	case RigMode::DataUsb: return RigMode::Usb;
	case RigMode::DataFm: return RigMode::Fm;
	case RigMode::DataAm: return RigMode::Am;
	default: return m;
	}
}

std::string pick_exact(RigMode m, const std::vector<std::string> &offered)
{
	std::string best;
	for (const std::string &cand : offered) {
		if (classify_flrig_mode(cand) == m && (best.empty() || cand.size() < best.size()))
			best = cand;
	}
	return best;
}

// Cache for hamlib_info
std::mutex g_info_mutex;
bool g_info_cached = false;
std::string g_info_setting;
HamlibInfo g_info;

} // namespace

std::vector<std::string> list_serial_ports()
{
	std::set<std::string> found;
#if defined(__APPLE__)
	if (DIR *d = opendir("/dev")) {
		while (dirent *ent = readdir(d)) {
			if (strncmp(ent->d_name, "cu.", 3) == 0)
				found.insert(std::string("/dev/") + ent->d_name);
		}
		closedir(d);
	}
#elif defined(__linux__)
	if (DIR *d = opendir("/dev")) {
		while (dirent *ent = readdir(d)) {
			std::string name = ent->d_name;
			if (starts_with(name, "ttyUSB") || starts_with(name, "ttyACM") ||
				starts_with(name, "ttyAMA") || starts_with(name, "rfcomm")) {
				found.insert("/dev/" + name);
			}
			std::string full = "/dev/" + name;
			struct stat st;
			if (lstat(full.c_str(), &st) == 0 && S_ISLNK(st.st_mode)) {
				char real[4096];
				if (realpath(full.c_str(), real)) {
					std::string base = basename_of(real);
					if (starts_with(base, "tty") || starts_with(base, "cu"))
						found.insert(full);
				}
			}
		}
		closedir(d);
	}
	for (const char *dir : { "/dev/serial/by-id", "/dev/serial/by-path" }) {
		if (DIR *d = opendir(dir)) {
			while (dirent *ent = readdir(d)) {
				if (ent->d_name[0] == '.') continue;
				found.insert(std::string(dir) + "/" + ent->d_name);
			}
			closedir(d);
		}
	}
#elif defined(_WIN32)
	HKEY key = nullptr;
	if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "HARDWARE\\DEVICEMAP\\SERIALCOMM", 0, KEY_READ, &key) == ERROR_SUCCESS) {
		DWORD index = 0;
		for (;;) {
			char name[256];
			BYTE data[256];
			DWORD name_len = sizeof name, data_len = sizeof data, type = 0;
			LONG rc = RegEnumValueA(key, index++, name, &name_len, nullptr, &type, data, &data_len);
			if (rc != ERROR_SUCCESS) break;
			if (type == REG_SZ && data_len > 0) {
				std::string val((const char *)data, strnlen((const char *)data, data_len));
				if (!val.empty()) found.insert(val);
			}
		}
		RegCloseKey(key);
	}
#endif
	return std::vector<std::string>(found.begin(), found.end());
}

bool is_valid_rigctld_path(const std::string &path)
{
	std::string p = trim(path);
	if (p.empty()) return true;
	std::string base = basename_of(p);
	return base == "rigctld" || base == "rigctld.exe";
}

bool is_valid_hamlib_conf(const std::string &conf)
{
	std::string s = trim(conf);
	if (s.empty()) return true;
	if (s.size() > 200) return false;
	size_t pos = 0;
	while (pos <= s.size()) {
		size_t comma = s.find(',', pos);
		std::string pair = s.substr(pos, comma == std::string::npos ? std::string::npos : comma - pos);
		size_t eq = pair.find('=');
		if (eq == std::string::npos || eq == 0 || eq + 1 >= pair.size()) return false;
		std::string name = pair.substr(0, eq);
		std::string val = pair.substr(eq + 1);
		if (!(isalpha((unsigned char)name[0]) || name[0] == '_')) return false;
		for (char c : name) {
			if (!(isalnum((unsigned char)c) || c == '_')) return false;
		}
		for (char c : val) {
			if (!(isalnum((unsigned char)c) || c == '_' || c == '.' || c == ':' || c == '/' || c == '-')) return false;
		}
		std::string lname = lower(name);
		if (starts_with(lname, "dtr") || starts_with(lname, "rts") || starts_with(lname, "ptt") || starts_with(lname, "dcd"))
			return false;
		if (comma == std::string::npos) break;
		pos = comma + 1;
	}
	return true;
}

std::string find_rigctld(const std::string &custom_path)
{
	std::string custom = trim(custom_path);
	if (!custom.empty()) {
		if (!is_valid_rigctld_path(custom)) return "";
		return is_executable_file(custom) ? custom : "";
	}
#ifdef _WIN32
	const char *exe = "rigctld.exe";
	const char sep = ';';
#else
	const char *exe = "rigctld";
	const char sep = ':';
#endif
	std::vector<std::string> dirs;
	std::string path_env = settings::env("PATH");
	size_t at = 0;
	while (at <= path_env.size()) {
		size_t next = path_env.find(sep, at);
		std::string d = trim(path_env.substr(at, next == std::string::npos ? std::string::npos : next - at));
		if (!d.empty()) dirs.push_back(d);
		if (next == std::string::npos) break;
		at = next + 1;
	}
#ifdef _WIN32
	for (const char *var : { "ProgramFiles", "ProgramFiles(x86)" }) {
		std::string root = settings::env(var);
		if (root.empty()) continue;
		std::error_code ec;
		std::vector<std::string> matches;
		for (const auto &entry : std::filesystem::directory_iterator(std::filesystem::u8path(root), ec)) {
			if (!entry.is_directory(ec)) continue;
			std::string name = lower(entry.path().filename().u8string());
			if (starts_with(name, "hamlib")) matches.push_back(entry.path().u8string());
		}
		std::sort(matches.begin(), matches.end(), std::greater<std::string>());
		for (const std::string &m : matches) dirs.push_back(m + "\\bin");
	}
#else
	for (const char *d : { "/opt/homebrew/bin", "/usr/local/bin", "/usr/bin", "/opt/local/bin", "/snap/bin" })
		dirs.push_back(d);
#endif
	for (const std::string &d : dirs) {
#ifdef _WIN32
		std::string full = d + "\\" + exe;
#else
		std::string full = d + "/" + exe;
#endif
		if (is_executable_file(full)) return full;
	}
	return "";
}

HamlibInfo hamlib_info(const std::string &custom_path, bool refresh)
{
	std::string key = trim(custom_path);
	std::lock_guard<std::mutex> lock(g_info_mutex);
	if (!refresh && g_info_cached && g_info_setting == key) return g_info;

	HamlibInfo info;
	std::string exe = find_rigctld(key);
	if (exe.empty()) {
		info.found = false;
		info.message = not_found_message();
	} else {
		std::string ver_out, list_out, err;
		if (!run_capture(exe, { "--version" }, 10000, ver_out, err)) {
			info.found = false;
			info.path = exe;
			info.message = exe + " could not be run: " + err;
		} else if (!run_capture(exe, { "-l" }, 10000, list_out, err)) {
			info.found = false;
			info.path = exe;
			info.message = exe + " could not list rigs: " + err;
		} else {
			std::string ver = trim(ver_out);
			if (starts_with(lower(ver), "rigctld")) ver = trim(ver.substr(7));
			size_t nl = ver.find('\n');
			if (nl != std::string::npos) ver = trim(ver.substr(0, nl));
			info.found = true;
			info.path = exe;
			info.version = ver;
			info.models = parse_rigctld_list(list_out);
		}
	}
	g_info_cached = true;
	g_info_setting = key;
	g_info = info;
	return info;
}

std::string model_label(int model_id, const std::string &custom_path)
{
	if (model_id <= 0) return "";
	std::string key = trim(custom_path);
	std::lock_guard<std::mutex> lock(g_info_mutex);
	if (!g_info_cached || g_info_setting != key) return "";
	for (const HamlibModel &m : g_info.models) {
		if (m.id == model_id) {
			if (!m.mfg.empty() && !m.model.empty() && !starts_with(lower(m.model), lower(m.mfg).c_str()))
				return m.mfg + " " + m.model;
			return !m.model.empty() ? m.model : m.mfg;
		}
	}
	return "";
}

std::string pid_file_for(const std::string &settings_path)
{
	size_t slash = settings_path.find_last_of("/\\");
	if (slash == std::string::npos) return "rigctld.pid";
	return settings_path.substr(0, slash + 1) + "rigctld.pid";
}

// ---- RigctldProcess -------------------------------------------------------

RigctldProcess::~RigctldProcess() { stop(); }

void RigctldProcess::record_line(const std::string &line)
{
	std::string t = trim(line);
	if (t.empty()) return;
	std::lock_guard<std::mutex> lock(m);
	lines.push_back(std::move(t));
	while (lines.size() > 40) lines.pop_front();
}

void RigctldProcess::reader_loop(long long fd_or_handle)
{
	std::string acc;
	char buf[1024];
	for (;;) {
#ifdef _WIN32
		HANDLE h = (HANDLE)(intptr_t)fd_or_handle;
		DWORD got = 0;
		if (!ReadFile(h, buf, sizeof buf, &got, nullptr) || got == 0) break;
		acc.append(buf, got);
#else
		ssize_t n = read((int)fd_or_handle, buf, sizeof buf);
		if (n < 0) {
			if (errno == EINTR) continue;
			break;
		}
		if (n == 0) break;
		acc.append(buf, (size_t)n);
#endif
		size_t nl;
		while ((nl = acc.find('\n')) != std::string::npos) {
			record_line(acc.substr(0, nl));
			acc.erase(0, nl + 1);
		}
	}
	if (!acc.empty()) record_line(acc);
#ifdef _WIN32
	CloseHandle((HANDLE)(intptr_t)fd_or_handle);
#else
	close((int)fd_or_handle);
#endif
}

void RigctldProcess::write_pid(long long p)
{
	if (pid_file.empty() || p <= 0) return;
	std::ofstream out(pid_file, std::ios::trunc);
	if (out) out << p << "\n";
}

void RigctldProcess::delete_pid(long long only_pid)
{
	if (pid_file.empty()) return;
	if (only_pid > 0) {
		std::string cur = read_pid_file(pid_file);
		if (cur != std::to_string(only_pid)) return;
	}
	std::error_code ec;
	std::filesystem::remove(std::filesystem::u8path(pid_file), ec);
}

void RigctldProcess::stop_stale(const std::string &pf)
{
	if (pf.empty()) return;
	std::string s = read_pid_file(pf);
	if (s.empty()) return;
	char *endp = nullptr;
	long long old_pid = strtoll(s.c_str(), &endp, 10);
	if (endp == s.c_str() || *endp != '\0' || old_pid <= 0) {
		std::error_code ec;
		std::filesystem::remove(std::filesystem::u8path(pf), ec);
		return;
	}
	std::string pname = lower(process_name_of(old_pid));
	if (starts_with(pname, "rigctld")) {
		fprintf(stderr, "simpledigi-engine: stopping stale rigctld (pid %lld)\n", old_pid);
#ifdef _WIN32
		HANDLE h = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, (DWORD)old_pid);
		if (h) {
			TerminateProcess(h, 0);
			WaitForSingleObject(h, 2000);
			CloseHandle(h);
		}
#else
		kill((pid_t)old_pid, SIGTERM);
		for (int i = 0; i < 20; i++) {
			if (kill((pid_t)old_pid, 0) != 0) break;
			std::this_thread::sleep_for(std::chrono::milliseconds(50));
		}
		if (kill((pid_t)old_pid, 0) == 0) {
			kill((pid_t)old_pid, SIGKILL);
			std::this_thread::sleep_for(std::chrono::milliseconds(100));
		}
#endif
	}
	std::error_code ec;
	std::filesystem::remove(std::filesystem::u8path(pf), ec);
}

bool RigctldProcess::start(const Options &opt, int &listen_port, std::string &err)
{
	stop();
	if (opt.model <= 0) { err = "no Hamlib rig model selected"; return false; }
	if (!is_valid_rigctld_path(opt.rigctld_path)) { err = "rigctld path must point to rigctld"; return false; }
	if (!is_valid_hamlib_conf(opt.conf)) { err = "invalid Hamlib options"; return false; }
	std::string exe = find_rigctld(opt.rigctld_path);
	if (exe.empty()) { err = not_found_message(); return false; }

	stop_stale(opt.pid_file);

	// Pick a free loopback port.
	int port = 0;
	sock_t probe = net::listen_tcp("127.0.0.1", port, err);
	if (probe == SOCK_NONE) { err = "cannot pick a local port for rigctld: " + err; return false; }
	net::close(probe);

	std::vector<std::string> args;
	args.push_back("-m");
	args.push_back(std::to_string(opt.model));
	std::string confs;
	std::string extra = trim(opt.conf);
	if (!extra.empty()) confs = extra;
	if (opt.model != 1 && !opt.serial_port.empty()) {
		args.push_back("-r");
		args.push_back(opt.serial_port);
		args.push_back("-s");
		args.push_back(std::to_string(opt.baud > 0 ? opt.baud : 115200));
		// Always last: DTR can be the rig's CW/FSK key line.
		if (!confs.empty()) confs += ",";
		confs += "dtr_state=OFF";
	}
	if (!confs.empty()) {
		args.push_back("-C");
		args.push_back(confs);
	}
	args.push_back("-T");
	args.push_back("127.0.0.1");
	args.push_back("-t");
	args.push_back(std::to_string(port));

	{
		std::lock_guard<std::mutex> lock(m);
		lines.clear();
		have_exit = false;
		exit_code = 0;
		pid_file = opt.pid_file;
	}

#ifdef _WIN32
	SECURITY_ATTRIBUTES sa;
	memset(&sa, 0, sizeof sa);
	sa.nLength = sizeof sa;
	sa.bInheritHandle = TRUE;
	HANDLE rd = INVALID_HANDLE_VALUE, wr = INVALID_HANDLE_VALUE;
	if (!CreatePipe(&rd, &wr, &sa, 0)) { err = "cannot create pipe for rigctld"; return false; }
	SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);

	STARTUPINFOW si;
	memset(&si, 0, sizeof si);
	si.cb = sizeof si;
	si.dwFlags = STARTF_USESTDHANDLES;
	si.hStdOutput = wr;
	si.hStdError = wr;
	si.hStdInput = INVALID_HANDLE_VALUE;

	std::wstring cmd = quote_arg_win(exe);
	for (const std::string &a : args) { cmd += L' '; cmd += quote_arg_win(a); }
	std::vector<wchar_t> cmdbuf(cmd.begin(), cmd.end());
	cmdbuf.push_back(L'\0');

	PROCESS_INFORMATION pi;
	memset(&pi, 0, sizeof pi);
	BOOL ok = CreateProcessW(utf8_to_wide(exe).c_str(), cmdbuf.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
	CloseHandle(wr);
	if (!ok) { CloseHandle(rd); err = "rigctld (" + exe + ") could not be started"; return false; }
	CloseHandle(pi.hThread);
	{
		std::lock_guard<std::mutex> lock(m);
		pid = (long long)pi.dwProcessId;
		win_proc = pi.hProcess;
		write_pid(pid);
	}
	reader = std::thread([this, rd] { reader_loop((long long)(intptr_t)rd); });
#else
	int pfd[2];
	if (pipe(pfd) != 0) { err = "cannot create pipe for rigctld"; return false; }
	pid_t child = fork();
	if (child < 0) {
		close(pfd[0]);
		close(pfd[1]);
		err = "cannot fork for rigctld";
		return false;
	}
	if (child == 0) {
		int devnull = open("/dev/null", O_RDONLY);
		if (devnull >= 0) { dup2(devnull, STDIN_FILENO); close(devnull); }
		dup2(pfd[1], STDOUT_FILENO);
		dup2(pfd[1], STDERR_FILENO);
		close(pfd[0]);
		close(pfd[1]);
		long maxfd = sysconf(_SC_OPEN_MAX);
		if (maxfd < 0 || maxfd > 1024) maxfd = 1024;
		for (int fd = 3; fd < maxfd; fd++) close(fd);
		std::vector<char *> argv;
		argv.push_back(const_cast<char *>(exe.c_str()));
		for (const std::string &a : args) argv.push_back(const_cast<char *>(a.c_str()));
		argv.push_back(nullptr);
		execv(exe.c_str(), argv.data());
		_exit(127);
	}
	close(pfd[1]);
	{
		std::lock_guard<std::mutex> lock(m);
		pid = (long long)child;
		write_pid(pid);
	}
	int rd_fd = pfd[0];
	reader = std::thread([this, rd_fd] { reader_loop((long long)rd_fd); });
#endif

	listen_port = port;
	std::string arg_line;
	for (const std::string &a : args) { arg_line += " "; arg_line += a; }
	fprintf(stderr, "simpledigi-engine: rigctld started: %s%s\n", exe.c_str(), arg_line.c_str());
	return true;
}

bool RigctldProcess::is_running()
{
	std::lock_guard<std::mutex> lock(m);
	if (pid <= 0 || have_exit) return false;
#ifdef _WIN32
	if (!win_proc) { have_exit = true; return false; }
	DWORD rc = WaitForSingleObject((HANDLE)win_proc, 0);
	if (rc == WAIT_OBJECT_0) {
		DWORD code = 0;
		GetExitCodeProcess((HANDLE)win_proc, &code);
		exit_code = (int)code;
		have_exit = true;
		return false;
	}
	return true;
#else
	int status = 0;
	pid_t r = waitpid((pid_t)pid, &status, WNOHANG);
	if (r == (pid_t)pid) {
		have_exit = true;
		exit_code = WIFEXITED(status) ? WEXITSTATUS(status) : (WIFSIGNALED(status) ? -WTERMSIG(status) : -1);
		return false;
	}
	return true;
#endif
}

std::string RigctldProcess::last_words()
{
	std::lock_guard<std::mutex> lock(m);
	for (auto it = lines.rbegin(); it != lines.rend(); ++it) {
		if (!starts_with(*it, "Terminating") &&
			it->find(" called") == std::string::npos &&
			it->find("returning") == std::string::npos)
			return *it;
	}
	return "";
}

std::string RigctldProcess::why_stopped()
{
	std::string words = last_words();
	bool he;
	int code;
	{
		std::lock_guard<std::mutex> lock(m);
		he = have_exit;
		code = exit_code;
	}
	std::string msg = "rigctld stopped";
	if (he) msg += " (exit " + std::to_string(code) + ")";
	if (!words.empty()) msg += ": " + words;
	else msg += ".";
	return msg;
}

void RigctldProcess::stop()
{
	long long my_pid = -1;
#ifdef _WIN32
	void *my_win = nullptr;
#endif
	bool already_exited = false;
	{
		std::lock_guard<std::mutex> lock(m);
		my_pid = pid;
#ifdef _WIN32
		my_win = win_proc;
#endif
		already_exited = have_exit;
		pid = -1;
		win_proc = nullptr;
	}
	if (my_pid > 0 && !already_exited) {
#ifdef _WIN32
		if (my_win) {
			TerminateProcess((HANDLE)my_win, 0);
			WaitForSingleObject((HANDLE)my_win, 1500);
		}
#else
		kill((pid_t)my_pid, SIGTERM);
		int status = 0;
		bool exited = false;
		for (int i = 0; i < 30; i++) {
			pid_t r = waitpid((pid_t)my_pid, &status, WNOHANG);
			if (r == (pid_t)my_pid || r < 0) { exited = true; break; }
			std::this_thread::sleep_for(std::chrono::milliseconds(50));
		}
		if (!exited) {
			kill((pid_t)my_pid, SIGKILL);
			waitpid((pid_t)my_pid, &status, 0);
		}
#endif
	}
#ifdef _WIN32
	if (my_win) CloseHandle((HANDLE)my_win);
#endif
	if (reader.joinable()) reader.join();
	if (my_pid > 0) {
		delete_pid(my_pid);
		fprintf(stderr, "simpledigi-engine: rigctld stopped\n");
	}
}

// ---- FlrigClient ----------------------------------------------------------

bool FlrigClient::get_xcvr(const std::string &host, int port, std::string &name, std::string &err)
{
	std::string body;
	if (!xml_rpc_call(host, port, "rig.get_xcvr", "", body, err)) return false;
	name = xml_value_text(body, 0, body.size());
	return true;
}

bool FlrigClient::get_modes(const std::string &host, int port, std::vector<std::string> &modes, std::string &err)
{
	modes.clear();
	std::string body;
	if (!xml_rpc_call(host, port, "rig.get_modes", "", body, err)) return false;
	size_t data = body.find("<data>");
	if (data == std::string::npos) return true;
	size_t end = body.find("</data>", data);
	if (end == std::string::npos) end = body.size();
	size_t pos = data;
	while (pos < end) {
		size_t vs = body.find("<value>", pos);
		if (vs == std::string::npos || vs >= end) break;
		size_t ve = body.find("</value>", vs);
		if (ve == std::string::npos || ve > end) break;
		std::string s = xml_value_text(body, vs, ve + 8);
		if (!s.empty()) modes.push_back(s);
		pos = ve + 8;
	}
	return true;
}

bool FlrigClient::get_vfo(const std::string &host, int port, unsigned long long &hz, std::string &err)
{
	std::string body;
	if (!xml_rpc_call(host, port, "rig.get_vfo", "", body, err)) return false;
	std::string s = xml_value_text(body, 0, body.size());
	if (s.empty()) { hz = 0; return true; }
	char *endp = nullptr;
	double v = strtod(s.c_str(), &endp);
	hz = (endp != s.c_str() && v > 0) ? (unsigned long long)(v + 0.5) : 0;
	return true;
}

bool FlrigClient::get_mode(const std::string &host, int port, std::string &mode, std::string &err)
{
	std::string body;
	if (!xml_rpc_call(host, port, "rig.get_mode", "", body, err)) return false;
	mode = xml_value_text(body, 0, body.size());
	return true;
}

bool FlrigClient::set_vfo(const std::string &host, int port, unsigned long long hz, std::string &err)
{
	char num[32];
	snprintf(num, sizeof num, "%llu", hz);
	std::string param = std::string("<param><value><double>") + num + "</double></value></param>";
	std::string body;
	return xml_rpc_call(host, port, "rig.set_vfo", param, body, err);
}

bool FlrigClient::set_mode(const std::string &host, int port, const std::string &mode, std::string &err)
{
	if (mode.empty() || mode.size() > 16) { err = "invalid mode name"; return false; }
	for (char c : mode) {
		if (c < ' ' || c > '~') { err = "invalid mode name"; return false; }
	}
	std::string param = "<param><value><string>" + xml_escape(mode) + "</string></value></param>";
	std::string body;
	return xml_rpc_call(host, port, "rig.set_mode", param, body, err);
}

bool FlrigClient::set_ptt(const std::string &host, int port, bool on, std::string &err)
{
	std::string param = std::string("<param><value><i4>") + (on ? "1" : "0") + "</i4></value></param>";
	std::string body;
	return xml_rpc_call(host, port, "rig.set_ptt", param, body, err);
}

bool flrig_mode_is_lsb(const std::string &mode)
{
	RigMode m = classify_flrig_mode(mode);
	return m == RigMode::Lsb || m == RigMode::DataLsb || m == RigMode::CwR || m == RigMode::Fsk;
}

std::string flrig_pick_mode(const std::string &want, const std::vector<std::string> &offered)
{
	RigMode m = want_to_rig_mode(want);
	if (m == RigMode::Unknown) return "";
	if (offered.empty()) {
		switch (m) {
		case RigMode::Lsb: return "LSB";
		case RigMode::Usb: return "USB";
		case RigMode::Cw: return "CW";
		case RigMode::Am: return "AM";
		case RigMode::Fm: return "FM";
		default: return "";
		}
	}
	std::string best = pick_exact(m, offered);
	if (!best.empty()) return best;
	if (m == RigMode::DataLsb || m == RigMode::DataUsb || m == RigMode::DataFm || m == RigMode::DataAm)
		return pick_exact(plain_mode(m), offered);
	if (m == RigMode::CwR)
		return pick_exact(RigMode::Cw, offered);
	return "";
}

} // namespace rig_control
