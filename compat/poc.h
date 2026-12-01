#ifndef POC_H
#define POC_H
#include <string>
#include <vector>
namespace poc {
	enum { N_HOOKS = 45, MAX_VIEW = 128, H_START_TX = 21 };   // H_: index in hook_names
	extern std::string rx_text, tx_text;
	extern size_t tx_pos;
	extern std::vector<double> tx_audio;
	extern bool verbose;
	extern double last_metric, last_freq;
	extern int calls[N_HOOKS];
	extern int view_freq[MAX_VIEW];
	extern std::string view_text[MAX_VIEW];
	extern const char *hook_names[N_HOOKS];
	// the last picture received through the image-row hooks: RGB, 3 bytes a pixel
	struct image_rx { int width = 0, height = 0, rows = 0, pictures = 0; bool ended = false; std::vector<unsigned char> rgb; };
	extern image_rx image;
}
#endif
