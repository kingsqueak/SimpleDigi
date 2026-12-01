// Stand-in for fldigi's record_loader.h. The real one downloads and caches a
// station list and shows progress dialogs. Here the loader finds nothing, so
// the NAVTEX station lookup (only used for logging) is skipped.
#ifndef RECORD_LOADER_H
#define RECORD_LOADER_H
#include <iosfwd>
#include <string>

class RecordLoaderInterface
{
public:
	RecordLoaderInterface() {}
	virtual void Clear() = 0;
	virtual bool ReadRecord(std::istream &) = 0;
	// number of records loaded, or -1: nothing can be loaded here
	int LoadAndRegister() { return -1; }
	std::string ContentSize() const { return ""; }
	virtual ~RecordLoaderInterface() {}
	virtual std::string base_filename() const { return ""; }
	std::pair<std::string, bool> storage_filename(bool = false) const { return std::make_pair(std::string(), false); }
	virtual const char *Url() const { return 0; }
	virtual const char *Description() const = 0;
	std::string Timestamp() const { return ""; }
	static void SetDataDir(const std::string &) {}
};

template< class Catalog >
class RecordLoaderSingleton
{
	static Catalog s_cata_inst;
public:
	static Catalog &InstCatalog() { return s_cata_inst; }
};
template<class Catalog> Catalog RecordLoaderSingleton<Catalog>::s_cata_inst = Catalog();

template< class Catalog >
struct RecordLoader : public RecordLoaderInterface, public RecordLoaderSingleton<Catalog> {};
#endif
