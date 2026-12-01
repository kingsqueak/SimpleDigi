// Stand-in for fldigi's kmlserver.h: a KML placemark feed for Google Earth.
// The engine has no such feed; Broadcast does nothing.
#ifndef KMLSERVER_H
#define KMLSERVER_H
#include <string>
#include <vector>
#include <sstream>
#include <coordinate.h>

class KmlServer {
public:
	class CustomDataT {
	public:
		template<class T> void Push(const std::string &, const T &) {}
	};
	static KmlServer *GetInstance() { static KmlServer s; return &s; }
	void Broadcast(const std::string &, int, const CoordinateT::Pair &, int,
		       const std::string &, const std::string &, const std::string &,
		       const CustomDataT &) {}
};
#endif
