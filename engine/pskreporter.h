// pskreporter.h -- reports the stations this engine hears to PSK Reporter
// (https://pskreporter.info/pskdev), as fldigi's spot/pskrep.cxx does, with
// the fields fldigi leaves out (signal-to-noise, IMD, rig, a 5-byte frequency).
//
// What is reported: calls the spotter confirmed (engine/spotter.h) on any
// decoder whose RF frequency is known, and contacts a client logs
// (spot.report). Each call is reported once a band in 30 minutes, unless the
// newer report adds the station's locator or comes from the log. Reports
// are gathered and sent every 5 minutes, counted from when reporting was
// turned on (the page asks that sends are not lined up with the clock), all
// from one UDP port; the record formats go in the first three datagrams and
// then every 30 minutes. What is waiting is sent when the engine stops.
//
// Lives in the server loop (tick); a thread of its own looks the server up
// and sends, so a slow name lookup never holds the loop.
#ifndef SIMPLEDIGI_PSKREPORTER_H
#define SIMPLEDIGI_PSKREPORTER_H
#include <condition_variable>
#include <cstdint>
#include <ctime>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "json.h"

class PskReporter {
public:
	enum { NO_VALUE = -1000 };
	enum Source { AUTOMATIC = 1, LOG = 2, MANUAL = 3 };   // informationSource
	struct Station {
		std::string call, locator, antenna, rig, software, id;   // id: persistentIdentifier
	};
	struct Report {
		std::string call, mode, locator;   // mode: ADIF MODE or SUBMODE ("PSK31", "RTTY", "OLIVIA 8/500")
		unsigned long long rf_hz = 0;
		time_t time = 0;                   // when it was heard (Unix seconds)
		int snr = NO_VALUE, imd = NO_VALUE;
		int source = AUTOMATIC;
	};

	// The datagrams, apart from any socket: what a test checks byte for byte.
	struct Encoder {
		uint32_t domain = 0;        // observationDomainId: random, the same for the whole session
		uint32_t sequence = 0;      // records sent before this datagram (the page: it counts reports)
		int with_templates = 3;     // datagrams still to carry the record formats
		time_t last_templates = 0;
		enum { MAX_DATAGRAM = 1400, RECEIVER_ID = 0x5344, SENDER_ID = 0x5345 };   // SENDER_ID +1: with sNR, +2: with sNR and iMD
		// One datagram from the front of reports; those it took are removed.
		std::string next(const Station &st, std::deque<Report> &reports, time_t now);
		static void put_string(std::string &o, const std::string &s);
	};

	// publish: the "pskreporter" event's fields, each time they change.
	PskReporter(std::function<void(const Json &)> publish, bool verbose);
	~PskReporter();

	// server: "host:port". The state says why nothing is sent (problem) when on
	// but the call or the locator is missing.
	void configure(bool on, const Station &st, const std::string &server);
	// False, with why, when it is not taken (off, no frequency, a repeat).
	bool add(const Report &r, std::string &why);
	void tick();
	// Sends what is waiting (at most 2 s), then stops the sending thread.
	void close();
	Json state() const { return st_json; }

	static bool valid_locator(const std::string &s);
	static bool valid_call(const std::string &s);
	// A band's number (160 m and up), from the frequency, for "once a band"; 0: not a band.
	static int band(unsigned long long hz);

private:
	std::function<void(const Json &)> publish;
	bool verbose;
	bool on = false;
	Station station;
	std::string server, problem;
	std::deque<Report> queue;
	struct Last { time_t time; bool locator; int source; };
	std::map<std::pair<std::string, int>, Last> last;   // (call, band) -> the latest report taken
	Encoder enc;
	time_t next_send = 0;
	int interval = 300;
	unsigned long long sent = 0;
	double last_send_ms = 0;
	std::string send_error;
	Json st_json;

	// The sending thread and what it shares. Held by the thread too: a
	// thread stuck in a name lookup at close() is let go (detached), and what
	// it touches stays valid until it ends.
	struct Shared {
		std::mutex m;
		std::condition_variable cv;
		std::deque<std::pair<std::string, std::string>> outbox;   // (server, datagram)
		bool quitting = false;
		bool done = false;          // the thread has ended
		std::string worker_error;   // the last send's error, "" after a good one
		bool worker_news = false;
		bool verbose = false;
	};
	std::shared_ptr<Shared> sh = std::make_shared<Shared>();
	std::thread worker;
	static void run(std::shared_ptr<Shared> sh);

	void send_now(time_t now);
	void update();
};

#endif
