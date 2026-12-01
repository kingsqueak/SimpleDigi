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
// MFSK, THOR: enable or disable the "send picture" menu item
extern void activate_mfsk_image_item(bool b);
extern void activate_thor_image_item(bool b);
#endif
