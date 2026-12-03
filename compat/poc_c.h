// poc_c.h -- what the Group C hooks (compat/shim_c.cxx) keep for modem_decode
// when no engine is listening: Hell columns, FSQ/IFKP protocol messages,
// and the call counts of the Group C hooks.
#ifndef POC_C_H
#define POC_C_H
#include <string>
#include <vector>
namespace poc {
	// Hell: every received column (the new column only, first-received pixel
	// first), at most max_hell_columns of them.
	struct hell_rx { int len = 0; std::vector<std::vector<unsigned char> > columns; };
	extern hell_rx hell;
	extern size_t max_hell_columns;
	// Messages a modem's own protocol produced (FSQ directed frames, heard
	// lists, IFKP ...): kind, then text. modem_decode -v prints them.
	struct proto_msg { std::string kind, text; };
	extern std::vector<proto_msg> proto_msgs;
	enum { N_HOOKS_C = 32 };
	extern int calls_c[N_HOOKS_C];
	extern const char *hook_names_c[N_HOOKS_C];
}
// Hell's received columns, from the modernised modem's events through the
// bridge (compat/bridge.cxx): to the engine's hook sink when there is one,
// else into poc::hell (compat/shim_c.cxx).
void hell_image_start(int width);
void hell_image_row(int row, int width, const unsigned char *col);
void hell_image_end(int rows);
bool hell_image_active();
// WEFAX's fax lines, the same way: to the engine's hook sink when there is
// one, else into the last picture (compat/shim_c.cxx); the end is put_image_end.
void fax_image_start(int width);
void fax_image_row(int row, int width, const unsigned char *grey);
// Receive text in the control or alert style (FSQ's monitor markers), from
// a modernised modem through the bridge: to the engine's hook sink when there
// is one, else printed with -v, a line at a time (compat/shim_c.cxx). The
// flush ends a line not yet printed.
void rx_styled_char(unsigned int c, int style);
void rx_styled_flush();
// tools/hell_ocr.cxx: read received Hell columns back as text with the font
// the modem sends (feld::get_font_data), for scoring against the corpus.
namespace simpledigi { class Modem; }
std::string hell_ocr(const poc::hell_rx &h, const simpledigi::Modem *m);
#endif
