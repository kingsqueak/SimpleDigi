// net.h -- the few socket calls the engine uses, the same on Linux, macOS
// and Windows (MinGW). Include this before any other header that might pull
// in windows.h, and never together with fldigi headers.
#ifndef SIMPLEDIGI_NET_H
#define SIMPLEDIGI_NET_H
#include <string>

#ifdef _WIN32
#  include <winsock2.h>
#  include <ws2tcpip.h>
typedef SOCKET sock_t;
#  define SOCK_NONE INVALID_SOCKET
#else
#  include <sys/types.h>
#  include <sys/socket.h>
#  include <sys/select.h>
#  include <netinet/in.h>
#  include <netinet/tcp.h>
#  include <arpa/inet.h>
#  include <netdb.h>
#  include <unistd.h>
#  include <fcntl.h>
#  include <cerrno>
typedef int sock_t;
#  define SOCK_NONE (-1)
#endif

namespace net {

void init();                          // once, before any socket call
void close(sock_t s);
void set_nonblocking(sock_t s, bool on);
void set_nodelay(sock_t s);
void set_sndbuf(sock_t s, int bytes);   // a fixed send buffer: the kernel holds no more than this unsent
bool would_block();                   // did the last call fail only because it would block?
std::string last_error();

// TCP listener. host "" or "0.0.0.0" = all interfaces. port 0 = any free
// port; the port in use is returned through port.
sock_t listen_tcp(const std::string &host, int &port, std::string &err);

// TCP connect with a time limit. Returns a non-blocking socket.
sock_t connect_tcp(const std::string &host, int port, int timeout_ms, std::string &err);

// A pair of connected loopback UDP sockets: writing a byte to one makes the
// other readable. Used to wake a select() from another thread.
bool wake_pair(sock_t &rd, sock_t &wr);

// >0 bytes, 0 = closed by the other side, -1 = error, -2 = would block or timed out
int recv_some(sock_t s, void *buf, int cap);
int send_some(sock_t s, const void *buf, int len);
// Sends everything or gives up after timeout_ms in total. Works on blocking
// and non-blocking sockets; never waits longer than the limit.
bool send_all(sock_t s, const void *buf, size_t len, int timeout_ms);
bool wait_readable(sock_t s, int timeout_ms);
bool wait_writable(sock_t s, int timeout_ms);
// Waits until s can be read, or (if want_write) written, or the time is up.
void wait_io(sock_t s, bool want_write, int timeout_ms, bool &readable, bool &writable);
// Closes the connection at once with a TCP reset: nothing still waiting to
// be sent is delivered, and the other end learns of it without having to
// read what came before.
void reset(sock_t s);
// No more to send: the other end reads the end of the stream (what it sent meanwhile is still read).
void shutdown_send(sock_t s);

}
#endif
