// PoC: what the modems actually call in the UI layer. In an engine these
// become events sent to whatever UI is attached.
#ifndef FL_DIGI_H
#define FL_DIGI_H
#include <string>
#include "fltk_stub.h"
#include "globals.h"
#include "complex.h"
#include "digiscope.h"
#include "waterfall.h"
#include "re.h"   // as fldigi's fl_digi.h (IFKP relies on it)

struct FTextBase { enum { RECV, XMIT, CTRL, SKIP, ALTR, FSQ_TX, FSQ_DIR, FSQ_UND, NATTR }; };
enum status_timeout { STATUS_CLEAR, STATUS_DIM, STATUS_NUM };

// received and transmitted text
extern void put_rx_char(unsigned int data, int style = FTextBase::RECV);
extern void put_echo_char(unsigned int data, int style = FTextBase::XMIT);
extern void put_sec_char(char chr);
extern void start_tx();
extern int  get_tx_char();
#define GET_TX_CHAR_NODATA -1
#define GET_TX_CHAR_ETX    -3

// status lines
extern void put_status(const char *msg, double timeout = 0.0, status_timeout action = STATUS_CLEAR);
extern void put_Status1(const char *msg, double timeout = 0.0, status_timeout action = STATUS_CLEAR);
extern void put_Status2(const char *msg, double timeout = 0.0, status_timeout action = STATUS_CLEAR);
extern void put_MODEstatus(const char *fmt, ...);
extern void put_MODEstatus(trx_mode mode);
extern void put_cwRcvWPM(double wpm);

// scope and meters
extern void set_scope_mode(Digiscope::scope_mode md);
extern void set_scope(double *data, int len, bool autoscale = true);
extern void set_phase(double phase, double quality, bool highlight);
extern void set_rtty(double, double, double);
extern void set_video(double *, int, bool = true);
extern void set_zdata(cmplx *, int);
extern void set_scope_clear_axis();
extern void global_display_metric(double);
extern void put_freq(double frequency);
extern void put_Bandwidth(int bandwidth);

// Keying a rig's FSK input from RTTY: through FLRIG, a nanoIO or Navigator
// interface, or a serial port (rtty.cxx, fsk.cxx). The engine has no such
// outputs yet; these are no-ops that count as hooks.
class Cserial;
extern Cserial rigio;
extern void flrig_fskio_send_text(std::string s);
extern void flrig_get_idles();
extern void flrig_get_stopbits();
extern void flrig_get_baud();
extern void start_deadman();
extern void stop_deadman();
extern void nano_send_char(int c);
extern bool use_Nav;
extern void Nav_send_char(int c);
extern void WKFSK_send_char(int ch);   // WinKeyer FSK (winkeyer.h)
// Olivia, Contestia: show the mode's tones and bandwidth on the settings tab.
// Not only UI: they also set the FEC integration depth (see compat/shim.cxx).
extern void set_olivia_tab_widgets();
extern void set_olivia_default_integ();
extern void set_contestia_tab_widgets();
extern void set_contestia_default_integ();
// RSID: what fldigi's program does when an RSID is heard (switch modem, squelch,
// mark the frequency), and the settings tabs it refreshes
extern void init_modem(trx_mode mode, int freq = 0);
extern void init_modem_squelch(trx_mode mode, int freq = 0);
extern void rsid_eot_squelch();
extern void toggleRSID();
extern void note_qrg(bool no_dup = true, const char* prefix = " ", const char* suffix = " ",
	      trx_mode mode = NUM_MODES, unsigned long long rfc = 0ULL, int afreq = 0);
extern void set_rtty_tab_widgets();
extern void set_dominoex_tab_widgets();
// CW
extern void set_CWwpm();                      // show the speed on the main window's slider
extern void set_scope_xaxis_1(double y1);     // CW: the decoder threshold line on the scope
extern void flrig_cwio_send_text(std::string);   // CW keying through FLRIG: left out
extern const unsigned long zmsec(void);       // wall clock in ms (CW keying calibration)
// MFSK, THOR: enable or disable the "send picture" menu item
extern void activate_mfsk_image_item(bool b);
extern void activate_thor_image_item(bool b);
// Hell (feld.cxx): the receive raster. put_rx_data gets 2 x column length
// values, the previous column then the new one (compat/shim_c.cxx).
struct Raster { void set_marquee(bool) {} };   // the scrolling display: not here
extern Raster *FHdisp;
extern void put_rx_data(int *data, int len);
// FSQ and IFKP: their receive panes, transmit queue line, SELCAL button
// (compat/shim_c.cxx). Text reaching these becomes events.
extern void display_fsq_rx_text(std::string text, int style = FTextBase::FSQ_DIR);
extern void display_fsq_mon_text(std::string text, int style = FTextBase::RECV);
extern void write_fsq_que(std::string s);
extern void fsq_que_clear();
extern void enableSELCAL();
struct PocSwitch : PocWidget { int v = 1; int value() const { return v; } void value(int x) { v = x; } };
extern PocSwitch *btn_SELCAL;   // FSQ "ACTIVE/ASLEEP": value() 1 = answer directed messages
extern const char *zdate(void);   // UTC "YYYYMMDD"
extern const char *ztime(void);   // UTC "HHMMSS"
extern const char *zshowtime(void);   // UTC "HHMM"
extern void activate_ifkp_image_item(bool b);   // IFKP: the "send picture" menu item
// A message from a modem's own protocol or bookkeeping (FSQ, IFKP, WEFAX):
// kind, text, then key/value pairs (compat/shim_c.cxx, HookSink::message).
#include <vector>
void proto_message(const char *kind, const std::string &text, const std::vector<std::string> &fields);
extern void activate_wefax_image_item(bool b);   // WEFAX: the picture menu items
#endif
