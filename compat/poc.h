#ifndef POC_H
#define POC_H
#include <string>
#include <vector>
namespace poc {
	enum { N_HOOKS = 38, MAX_VIEW = 128 };
	extern std::string rx_text, tx_text;
	extern size_t tx_pos;
	extern std::vector<double> tx_audio;
	extern bool verbose;
	extern double last_metric, last_freq;
	extern int calls[N_HOOKS];
	extern int view_freq[MAX_VIEW];
	extern std::string view_text[MAX_VIEW];
	extern const char *hook_names[N_HOOKS];
}
#endif
