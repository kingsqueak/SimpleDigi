// Stand-in for fldigi's kmlserver.h: a KML placemark feed for Google Earth.
// The engine has no such feed; the interface is the real one but Broadcast
// does nothing. NAVTEX and SYNOP (in RTTY) call it.
#ifndef KMLSERVER_H
#define KMLSERVER_H
#include <limits.h>
#include <time.h>
#include <string>
#include <vector>
#include <sstream>
#include <coordinate.h>

class KmlServer {
public:
	struct CustomDataT : public std::vector< std::pair< std::string, std::string > > {
		void Push(const char *k, const std::string &v) { push_back(std::make_pair(std::string(k), v)); }
		void Push(const char *k, const char *v) { Push(k, std::string(v)); }
		template< class Type >
		void Push(const char *k, const Type &v) { std::stringstream strm; strm << v; Push(k, strm.str()); }
	};
	static const time_t UniqueEvent = INT_MAX;
	static KmlServer *GetInstance() { static KmlServer s; return &s; }
	void Broadcast(const std::string &, time_t, const CoordinateT::Pair &, double,
		       const std::string &, const std::string &, const std::string &,
		       const CustomDataT &) {}
	static std::string Tm2Time(time_t tim) {
		char b[32]; struct tm t;
#ifdef _WIN32
		gmtime_s(&t, &tim);
#else
		gmtime_r(&tim, &t);
#endif
		strftime(b, sizeof b, "%Y-%m-%dT%H:%M:%SZ", &t);
		return b;
	}
	static std::string Tm2Time(void) { return Tm2Time(time(0)); }
};
#endif
