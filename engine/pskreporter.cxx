// pskreporter.cxx -- see pskreporter.h. The datagram is IPFIX (RFC 5101) as
// https://pskreporter.info/pskdev describes it: enterprise 30351 (0x768F).
#include "net.h"
#include "pskreporter.h"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <random>

namespace {

void put8(std::string &o, unsigned v) { o += (char)(v & 0xFF); }
void put16(std::string &o, unsigned v) { o += (char)((v >> 8) & 0xFF); o += (char)(v & 0xFF); }
void put32(std::string &o, uint32_t v) { put16(o, v >> 16); put16(o, v & 0xFFFF); }
void set16(std::string &o, size_t at, unsigned v) { o[at] = (char)((v >> 8) & 0xFF); o[at + 1] = (char)(v & 0xFF); }
void set32(std::string &o, size_t at, uint32_t v) { set16(o, at, v >> 16); set16(o, at + 2, v & 0xFFFF); }
void pad4(std::string &o, size_t set_start) { while ((o.size() - set_start) % 4) o += '\0'; }

const uint32_t ENTERPRISE = 30351;
const unsigned VAR = 0xFFFF;
// A field specifier: an enterprise element of PSK Reporter's, or (enterprise false) an IANA one.
void field(std::string &o, unsigned id, unsigned len, bool enterprise = true)
{
	put16(o, enterprise ? (id | 0x8000) : id);
	put16(o, len);
	if (enterprise) put32(o, ENTERPRISE);
}
// PSK Reporter's elements (pskdev's table)
enum {
	SENDER_CALL = 1, RECEIVER_CALL = 2, SENDER_LOCATOR = 3, RECEIVER_LOCATOR = 4, FREQUENCY = 5,
	SNR = 6, IMD = 7, SOFTWARE = 8, ANTENNA = 9, MODE = 10, SOURCE = 11, PERSISTENT_ID = 12, RIG = 13,
	FLOW_START_SECONDS = 150   // IANA's flowStartSeconds
};

int variant(const PskReporter::Report &r) { return r.snr == PskReporter::NO_VALUE ? 0 : r.imd == PskReporter::NO_VALUE ? 1 : 2; }

size_t record_size(const PskReporter::Report &r)
{
	auto s = [](const std::string &x) { return 1 + std::min<size_t>(x.size(), 254); };
	return s(r.call) + 5 + (variant(r) >= 1 ? 1 : 0) + (variant(r) == 2 ? 1 : 0) + s(r.mode) + s(r.locator) + 1 + 4;
}

int8_t clamp8(int v) { return (int8_t)std::max(-128, std::min(127, v)); }

} // namespace

void PskReporter::Encoder::put_string(std::string &o, const std::string &s)
{
	size_t n = std::min<size_t>(s.size(), 254);   // a length byte of 255 would mean a longer length follows
	put8(o, (unsigned)n);
	o.append(s, 0, n);
}

std::string PskReporter::Encoder::next(const Station &st, std::deque<Report> &reports, time_t now)
{
	std::string o;
	// message header: version 10, length, export time, sequence number, observation domain
	put16(o, 10); put16(o, 0); put32(o, (uint32_t)now); put32(o, sequence); put32(o, domain);

	if (with_templates == 0 && now - last_templates >= 1800) with_templates = 3;
	if (with_templates > 0) {
		// the receiver's record format: an options template (set 3), scope count 1
		size_t s = o.size();
		put16(o, 3); put16(o, 0);
		put16(o, RECEIVER_ID); put16(o, 6); put16(o, 1);
		field(o, RECEIVER_CALL, VAR); field(o, RECEIVER_LOCATOR, VAR); field(o, SOFTWARE, VAR);
		field(o, ANTENNA, VAR); field(o, RIG, VAR); field(o, PERSISTENT_ID, VAR);
		pad4(o, s);
		set16(o, s + 2, (unsigned)(o.size() - s));
		// the three formats of a station heard (set 2): without a signal report, with sNR, with sNR and iMD
		s = o.size();
		put16(o, 2); put16(o, 0);
		for (int v = 0; v < 3; v++) {
			put16(o, SENDER_ID + v); put16(o, 6 + v);
			field(o, SENDER_CALL, VAR);
			field(o, FREQUENCY, 5);   // 5 bytes: up to 1 THz
			if (v >= 1) field(o, SNR, 1);
			if (v == 2) field(o, IMD, 1);
			field(o, MODE, VAR);
			field(o, SENDER_LOCATOR, VAR);
			field(o, SOURCE, 1);
			field(o, FLOW_START_SECONDS, 4, false);
		}
		pad4(o, s);
		set16(o, s + 2, (unsigned)(o.size() - s));
		with_templates--;
		last_templates = now;
	}

	// the receiver
	{
		size_t s = o.size();
		put16(o, RECEIVER_ID); put16(o, 0);
		put_string(o, st.call); put_string(o, st.locator); put_string(o, st.software);
		put_string(o, st.antenna); put_string(o, st.rig); put_string(o, st.id);
		pad4(o, s);
		set16(o, s + 2, (unsigned)(o.size() - s));
	}

	// the stations heard, as many as fit, one set for each format in use
	std::vector<Report> take;
	size_t room = MAX_DATAGRAM - o.size() - 3 * 7;   // each set: a 4-byte header and up to 3 bytes of padding
	while (!reports.empty() && record_size(reports.front()) <= room) {
		room -= record_size(reports.front());
		take.push_back(reports.front());
		reports.pop_front();
	}
	for (int v = 0; v < 3; v++) {
		size_t s = o.size();
		bool any = false;
		for (const Report &r : take) {
			if (variant(r) != v) continue;
			if (!any) { put16(o, SENDER_ID + v); put16(o, 0); any = true; }
			put_string(o, r.call);
			put8(o, (unsigned)((r.rf_hz >> 32) & 0xFF)); put32(o, (uint32_t)(r.rf_hz & 0xFFFFFFFFu));
			if (v >= 1) put8(o, (uint8_t)clamp8(r.snr));
			if (v == 2) put8(o, (uint8_t)clamp8(r.imd));
			put_string(o, r.mode);
			put_string(o, r.locator);
			put8(o, (unsigned)r.source);
			put32(o, (uint32_t)r.time);
		}
		if (!any) continue;
		pad4(o, s);
		set16(o, s + 2, (unsigned)(o.size() - s));
	}
	set16(o, 2, (unsigned)o.size());
	sequence += (uint32_t)take.size();
	return o;
}

// ---- checks ------------------------------------------------------------------------------

bool PskReporter::valid_locator(const std::string &s)
{
	auto up = [](char c) { return (char)toupper((unsigned char)c); };
	if (s.size() != 4 && s.size() != 6 && s.size() != 8) return false;
	if (up(s[0]) < 'A' || up(s[0]) > 'R' || up(s[1]) < 'A' || up(s[1]) > 'R') return false;
	if (!isdigit((unsigned char)s[2]) || !isdigit((unsigned char)s[3])) return false;
	if (s.size() >= 6 && (up(s[4]) < 'A' || up(s[4]) > 'X' || up(s[5]) < 'A' || up(s[5]) > 'X')) return false;
	if (s.size() == 8 && (!isdigit((unsigned char)s[6]) || !isdigit((unsigned char)s[7]))) return false;
	return true;
}

bool PskReporter::valid_call(const std::string &s)
{
	if (s.size() < 3 || s.size() > 15) return false;
	bool digit = false, letter = false;
	for (char c : s) {
		if (isdigit((unsigned char)c)) digit = true;
		else if (isalpha((unsigned char)c)) letter = true;
		else if (c != '/') return false;
	}
	return digit && letter;
}

int PskReporter::band(unsigned long long hz)
{
	static const struct { double lo, hi; } B[] = {
		{ 1.8e6, 2.0e6 }, { 3.5e6, 4.0e6 }, { 5.06e6, 5.45e6 }, { 7.0e6, 7.3e6 }, { 10.1e6, 10.15e6 },
		{ 14.0e6, 14.35e6 }, { 18.068e6, 18.168e6 }, { 21.0e6, 21.45e6 }, { 24.89e6, 24.99e6 },
		{ 28.0e6, 29.7e6 }, { 50e6, 54e6 }, { 70e6, 71e6 }, { 144e6, 148e6 }, { 222e6, 225e6 },
		{ 420e6, 450e6 }, { 902e6, 928e6 }, { 1240e6, 1300e6 },
	};
	for (size_t i = 0; i < sizeof B / sizeof *B; i++) if (hz >= B[i].lo && hz <= B[i].hi) return (int)i + 1;
	return 1000 + (int)(hz / 1000000);   // out of band: by the megahertz
}

// ---- reporting ---------------------------------------------------------------------------

PskReporter::PskReporter(std::function<void(const Json &)> pub, bool v) : publish(std::move(pub)), verbose(v)
{
	std::random_device rd;
	enc.domain = ((uint32_t)rd() << 16) ^ (uint32_t)rd();
	if (const char *t = getenv("SIMPLEDIGI_TEST_PSKR_INTERVAL")) interval = std::max(1, atoi(t));   // test only
	sh->verbose = verbose;
	worker = std::thread(run, sh);
	// no update() here: the owner may not be ready for its first event until it calls configure()
}

PskReporter::~PskReporter() { close(); }

void PskReporter::configure(bool want, const Station &st, const std::string &srv)
{
	const bool station_changed = st.call != station.call || st.locator != station.locator || st.antenna != station.antenna
		|| st.rig != station.rig || srv != server;
	const bool was = on && problem.empty();
	station = st;
	server = srv;
	on = want;
	problem.clear();
	if (on) {
		if (!valid_call(station.call)) problem = "Your callsign is not set (Station settings)";
		else if (!valid_locator(station.locator)) problem = "Your locator is not set: 4 or 6 characters, such as FN42 or FN42hn";
		else if (server.find(':') == std::string::npos) problem = "The PSK Reporter server is not host:port";
	}
	const bool now_on = on && problem.empty();
	if (now_on && (!was || station_changed)) {
		enc.with_templates = 3;   // a new receiver, or a new server: tell it the formats again
		if (!was) next_send = time(0) + interval;
	}
	if (!on) {
		queue.clear(); last.clear();
		std::lock_guard<std::mutex> l(sh->m);
		sh->outbox.clear();   // off means nothing more goes out, also what was about to
	}
	update();
}

bool PskReporter::add(const Report &in, std::string &why)
{
	if (!on || !problem.empty()) { why = on ? problem : "reporting is off"; return false; }
	Report r = in;
	for (char &c : r.call) c = (char)toupper((unsigned char)c);
	if (!valid_call(r.call)) { why = "not a callsign"; return false; }
	std::string own = station.call;
	for (char &c : own) c = (char)toupper((unsigned char)c);
	if (r.call == own) { why = "your own call"; return false; }
	if (r.rf_hz < 10000) { why = "the radio's frequency is not known"; return false; }
	if (r.mode.empty()) { why = "no mode"; return false; }
	if (!r.locator.empty() && !valid_locator(r.locator)) r.locator.clear();
	// PSK's IMD reading stops at minus the S/N when it has measured nothing above the noise: not a measurement
	if (r.imd != NO_VALUE && (r.snr == NO_VALUE || r.imd <= -r.snr)) r.imd = NO_VALUE;
	if (!r.time) r.time = time(0);
	auto key = std::make_pair(r.call, band(r.rf_hz));
	auto it = last.find(key);
	if (it != last.end() && r.time - it->second.time < 1800) {
		const bool more = (!r.locator.empty() && !it->second.locator) || (r.source == LOG && it->second.source != LOG);
		if (!more) { why = "already reported on this band in the last 30 minutes"; return false; }
		// a better report of one still waiting takes its place
		for (auto q = queue.begin(); q != queue.end(); ++q)
			if (q->call == r.call && band(q->rf_hz) == key.second) { queue.erase(q); break; }
	}
	last[key] = Last{ r.time, !r.locator.empty(), r.source };
	queue.push_back(r);
	if (verbose) fprintf(stderr, "PSK Reporter: queued %s %llu Hz %s%s%s\n", r.call.c_str(), r.rf_hz, r.mode.c_str(),
	                     r.locator.empty() ? "" : " ", r.locator.c_str());
	update();
	return true;
}

void PskReporter::tick()
{
	{
		std::lock_guard<std::mutex> l(sh->m);
		if (sh->worker_news) {
			sh->worker_news = false;
			send_error = sh->worker_error;
			update();
		}
	}
	if (!on || !problem.empty()) return;
	time_t now = time(0);
	if (now < next_send) return;
	next_send = now + interval;
	if (!queue.empty()) send_now(now);
	// forget what is too old to matter for repeats
	for (auto it = last.begin(); it != last.end();) {
		if (now - it->second.time >= 1800) it = last.erase(it);
		else ++it;
	}
}

void PskReporter::send_now(time_t now)
{
	size_t n = 0;
	while (!queue.empty()) {
		size_t before = queue.size();
		std::string d = enc.next(station, queue, now);
		n += before - queue.size();
		if (queue.size() == before) { queue.pop_front(); continue; }   // a report too big for a datagram: cannot be sent
		std::lock_guard<std::mutex> l(sh->m);
		sh->outbox.emplace_back(server, std::move(d));
	}
	sh->cv.notify_one();
	sent += n;
	last_send_ms = (double)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
	if (verbose) fprintf(stderr, "PSK Reporter: sending %zu report(s) to %s\n", n, server.c_str());
	update();
}

void PskReporter::close()
{
	if (!worker.joinable()) return;
	if (on && problem.empty() && !queue.empty()) send_now(time(0));
	bool done;
	{
		std::unique_lock<std::mutex> l(sh->m);
		Shared *x = sh.get();
		x->cv.wait_for(l, std::chrono::seconds(2), [x] { return x->outbox.empty(); });
		x->outbox.clear();   // not sent in 2 s: not sent
		x->quitting = true;
		x->cv.notify_all();
		// It ends at once, unless a name lookup holds it (no answer from DNS):
		// the engine does not wait for that to stop.
		done = x->cv.wait_for(l, std::chrono::seconds(1), [x] { return x->done; });
	}
	if (done) worker.join();
	else {
		fprintf(stderr, "simpledigi-engine: PSK Reporter: the sending thread is still looking up the server: not waited for\n");
		worker.detach();
	}
}

void PskReporter::update()
{
	Json j = Json::object();
	j["enabled"] = on;
	j["ready"] = on && problem.empty();
	j["problem"] = problem;
	j["server"] = server;
	j["queued"] = (double)queue.size();
	j["sent"] = (double)sent;
	if (last_send_ms > 0) j["lastSendMs"] = last_send_ms;
	j["error"] = send_error;
	if (j.dump() == st_json.dump()) return;
	st_json = j;
	if (publish) publish(j);
}

// ---- the sending thread ----------------------------------------------------------------

void PskReporter::run(std::shared_ptr<Shared> sh)
{
	std::condition_variable &cv = sh->cv;
	auto &outbox = sh->outbox;
	const bool verbose = sh->verbose;
	sock_t sock = SOCK_NONE;
	int family = 0;
	std::string resolved_for;
	sockaddr_storage to{};
	socklen_t to_len = 0;
	auto resolved_at = std::chrono::steady_clock::time_point();
	std::unique_lock<std::mutex> l(sh->m);
	for (;;) {
		cv.wait(l, [&sh] { return sh->quitting || !sh->outbox.empty(); });
		if (sh->quitting || outbox.empty()) break;
		auto job = outbox.front();
		l.unlock();
		std::string err;
		// look the server up again after an hour, or when it changed
		if (job.first != resolved_for || std::chrono::steady_clock::now() - resolved_at > std::chrono::hours(1)) {
			resolved_for.clear();
			size_t colon = job.first.rfind(':');
			std::string host = job.first.substr(0, colon), port = job.first.substr(colon + 1);
			addrinfo hints{}, *res = 0;
			hints.ai_socktype = SOCK_DGRAM;
			hints.ai_family = AF_UNSPEC;
			int rc = getaddrinfo(host.c_str(), port.c_str(), &hints, &res);
			if (rc != 0 || !res) err = std::string("cannot find ") + host + ": " + gai_strerror(rc);
			else {
				// IPv4 first: one socket for the whole session, so every datagram leaves from the same port
				addrinfo *pick = res;
				for (addrinfo *a = res; a; a = a->ai_next) if (a->ai_family == AF_INET) { pick = a; break; }
				memcpy(&to, pick->ai_addr, pick->ai_addrlen);
				to_len = (socklen_t)pick->ai_addrlen;
				if (sock == SOCK_NONE || family != pick->ai_family) {
					if (sock != SOCK_NONE) net::close(sock);
					sock = socket(pick->ai_family, SOCK_DGRAM, 0);
					family = pick->ai_family;
				}
				resolved_for = job.first;
				resolved_at = std::chrono::steady_clock::now();
				freeaddrinfo(res);
			}
		}
		if (err.empty() && sock == SOCK_NONE) {
			err = "cannot make a UDP socket: " + net::last_error();
			resolved_for.clear();   // tried again with the next datagram, not an hour later
		}
		if (err.empty()) {
			auto n = sendto(sock, job.second.data(), (int)job.second.size(), 0, (const sockaddr *)&to, to_len);
			if (n != (decltype(n))job.second.size()) {
				err = "sending failed: " + net::last_error();
				resolved_for.clear();   // the server may have moved: looked up again next time
			}
		}
		if (!err.empty() && verbose) fprintf(stderr, "PSK Reporter: %s\n", err.c_str());
		l.lock();
		if (!outbox.empty()) outbox.pop_front();   // close() or configure() may have emptied it meanwhile
		sh->worker_error = err;
		sh->worker_news = true;
		cv.notify_all();   // close() waits for the outbox to empty
	}
	sh->done = true;
	cv.notify_all();
	l.unlock();
	if (sock != SOCK_NONE) net::close(sock);
}
