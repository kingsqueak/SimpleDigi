// net.cxx -- see net.h
#include "net.h"
#include <chrono>
#include <cstdio>
#include <cstring>

namespace net {

void init()
{
#ifdef _WIN32
	WSADATA w;
	WSAStartup(MAKEWORD(2, 2), &w);
#endif
}

void close(sock_t s)
{
	if (s == SOCK_NONE) return;
#ifdef _WIN32
	closesocket(s);
#else
	::close(s);
#endif
}

void set_nonblocking(sock_t s, bool on)
{
#ifdef _WIN32
	u_long v = on ? 1 : 0;
	ioctlsocket(s, FIONBIO, &v);
#else
	int fl = fcntl(s, F_GETFL, 0);
	fcntl(s, F_SETFL, on ? (fl | O_NONBLOCK) : (fl & ~O_NONBLOCK));
#endif
}

void set_nodelay(sock_t s)
{
	int one = 1;
	setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char *)&one, sizeof one);
}

void set_sndbuf(sock_t s, int bytes)
{
	setsockopt(s, SOL_SOCKET, SO_SNDBUF, (const char *)&bytes, sizeof bytes);
}

bool would_block()
{
#ifdef _WIN32
	int e = WSAGetLastError();
	return e == WSAEWOULDBLOCK || e == WSAEINPROGRESS || e == WSAETIMEDOUT;
#else
	return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINPROGRESS || errno == EINTR;
#endif
}

std::string last_error()
{
#ifdef _WIN32
	char b[48];
	snprintf(b, sizeof b, "winsock error %d", WSAGetLastError());
	return b;
#else
	return strerror(errno);
#endif
}

sock_t listen_tcp(const std::string &host, int &port, std::string &err)
{
	sock_t s = socket(AF_INET, SOCK_STREAM, 0);
	if (s == SOCK_NONE) { err = last_error(); return SOCK_NONE; }
#ifndef _WIN32
	// On Windows SO_REUSEADDR lets a second program take the port; leave it off there.
	int one = 1;
	setsockopt(s, SOL_SOCKET, SO_REUSEADDR, (const char *)&one, sizeof one);
#endif
	sockaddr_in a;
	memset(&a, 0, sizeof a);
	a.sin_family = AF_INET;
	a.sin_port = htons((unsigned short)port);
	if (host.empty() || host == "0.0.0.0") a.sin_addr.s_addr = htonl(INADDR_ANY);
	else if (inet_pton(AF_INET, host.c_str(), &a.sin_addr) != 1) { err = "bad address " + host; close(s); return SOCK_NONE; }
	if (bind(s, (sockaddr *)&a, sizeof a) != 0 || listen(s, 8) != 0) {
		err = last_error(); close(s); return SOCK_NONE;
	}
	socklen_t len = sizeof a;
	if (getsockname(s, (sockaddr *)&a, &len) == 0) port = ntohs(a.sin_port);
	return s;
}

sock_t connect_tcp(const std::string &host, int port, int timeout_ms, std::string &err)
{
	char portstr[16];
	snprintf(portstr, sizeof portstr, "%d", port);
	addrinfo hints, *res = 0;
	memset(&hints, 0, sizeof hints);
	hints.ai_family = AF_UNSPEC;
	hints.ai_socktype = SOCK_STREAM;
	if (getaddrinfo(host.c_str(), portstr, &hints, &res) != 0 || !res) { err = "cannot resolve " + host; return SOCK_NONE; }
	sock_t s = SOCK_NONE;
	for (addrinfo *ai = res; ai; ai = ai->ai_next) {
		s = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
		if (s == SOCK_NONE) continue;
		set_nonblocking(s, true);
		int r = connect(s, ai->ai_addr, (int)ai->ai_addrlen);
		bool ok = r == 0;
		if (!ok && would_block()) {
			fd_set wr, ex;
			FD_ZERO(&wr); FD_SET(s, &wr);
			FD_ZERO(&ex); FD_SET(s, &ex);
			timeval tv = { timeout_ms / 1000, (timeout_ms % 1000) * 1000 };
			if (select((int)s + 1, 0, &wr, &ex, &tv) > 0 && FD_ISSET(s, &wr)) {
				int soerr = 0;
				socklen_t len = sizeof soerr;
				getsockopt(s, SOL_SOCKET, SO_ERROR, (char *)&soerr, &len);
				ok = soerr == 0;
			}
		}
		if (ok) break;
		close(s);
		s = SOCK_NONE;
	}
	freeaddrinfo(res);
	if (s == SOCK_NONE) { err = "cannot connect"; return SOCK_NONE; }
	set_nodelay(s);
	return s;
}

bool wake_pair(sock_t &rd, sock_t &wr)
{
	rd = socket(AF_INET, SOCK_DGRAM, 0);
	wr = socket(AF_INET, SOCK_DGRAM, 0);
	if (rd == SOCK_NONE || wr == SOCK_NONE) return false;
	sockaddr_in a;
	memset(&a, 0, sizeof a);
	a.sin_family = AF_INET;
	a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	a.sin_port = 0;
	if (bind(rd, (sockaddr *)&a, sizeof a) != 0) return false;
	socklen_t len = sizeof a;
	if (getsockname(rd, (sockaddr *)&a, &len) != 0) return false;
	if (connect(wr, (sockaddr *)&a, sizeof a) != 0) return false;
	set_nonblocking(rd, true);
	set_nonblocking(wr, true);
	return true;
}

int recv_some(sock_t s, void *buf, int cap)
{
	int r = (int)recv(s, (char *)buf, cap, 0);
	if (r > 0) return r;
	if (r == 0) return 0;
	return would_block() ? -2 : -1;
}

int send_some(sock_t s, const void *buf, int len)
{
#ifdef MSG_NOSIGNAL
	int flags = MSG_NOSIGNAL;
#else
	int flags = 0;
#endif
	int r = (int)send(s, (const char *)buf, len, flags);
	if (r >= 0) return r;
	return would_block() ? -2 : -1;
}

bool send_all(sock_t s, const void *buf, size_t len, int timeout_ms)
{
	using namespace std::chrono;
	auto until = steady_clock::now() + milliseconds(timeout_ms);
	const char *p = (const char *)buf;
	while (len > 0) {
		int left = (int)duration_cast<milliseconds>(until - steady_clock::now()).count();
		if (left <= 0) return false;
		if (!wait_writable(s, left)) return false;
		int r = send_some(s, p, (int)(len > 16384 ? 16384 : len));
		if (r == -2) continue;
		if (r <= 0) return false;
		p += r;
		len -= (size_t)r;
	}
	return true;
}

bool wait_writable(sock_t s, int timeout_ms)
{
	fd_set wr;
	FD_ZERO(&wr); FD_SET(s, &wr);
	timeval tv = { timeout_ms / 1000, (timeout_ms % 1000) * 1000 };
	return select((int)s + 1, 0, &wr, 0, &tv) > 0;
}

bool wait_readable(sock_t s, int timeout_ms)
{
	fd_set rd;
	FD_ZERO(&rd); FD_SET(s, &rd);
	timeval tv = { timeout_ms / 1000, (timeout_ms % 1000) * 1000 };
	return select((int)s + 1, &rd, 0, 0, &tv) > 0;
}

void wait_io(sock_t s, bool want_write, int timeout_ms, bool &readable, bool &writable)
{
	fd_set rd, wr;
	FD_ZERO(&rd); FD_SET(s, &rd);
	FD_ZERO(&wr); if (want_write) FD_SET(s, &wr);
	timeval tv = { timeout_ms / 1000, (timeout_ms % 1000) * 1000 };
	int n = select((int)s + 1, &rd, want_write ? &wr : 0, 0, &tv);
	readable = n > 0 && FD_ISSET(s, &rd);
	writable = n > 0 && want_write && FD_ISSET(s, &wr);
}

void shutdown_send(sock_t s)
{
	if (s == SOCK_NONE) return;
#ifdef _WIN32
	::shutdown(s, SD_SEND);
#else
	::shutdown(s, SHUT_WR);
#endif
}

void reset(sock_t s)
{
	if (s == SOCK_NONE) return;
	linger lg;
	lg.l_onoff = 1;
	lg.l_linger = 0;
	setsockopt(s, SOL_SOCKET, SO_LINGER, (const char *)&lg, sizeof lg);
	close(s);
}

}
