// modes.h -- the modes the engine can run, and how to make a modem for one.
// No fldigi types here, so the network side can include it.
#ifndef SIMPLEDIGI_MODES_H
#define SIMPLEDIGI_MODES_H
#include <string>
#include <vector>

class modem;

struct ModeInfo {
	const char *name;      // "BPSK31"
	int         mode;      // fldigi mode number
	double      flush_s;   // silence to feed after a recording ends
	modem    *(*make)(int mode);
};

const std::vector<ModeInfo> &all_modes();
const ModeInfo *find_mode(const std::string &name);   // case ignored
#endif
