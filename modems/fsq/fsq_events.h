// fsq_events.h -- SimpleDigi: the FSQ protocol's events and heard list.
//
// Not a copy of an fldigi file. fldigi's FSQ talked to its own windows (the
// FSQ receive pane, the heard list widget, a notifier, a transmit queue and
// files in its temp folder). Here the protocol logic stays in the modem
// (fsq.cxx: who called, which trigger, what to answer) and everything it
// wants done outside it is an event (compat/hooksink.h, message).
#ifndef SIMPLEDIGI_FSQ_EVENTS_H
#define SIMPLEDIGI_FSQ_EVENTS_H
#include <string>

enum {
	FSQ_EV_REPLY,         // the protocol answers: text to send; b = delay in seconds
	FSQ_EV_ALERT,         // a '|' message: show it to the operator
	FSQ_EV_FILE_SAVE,     // a '#' message: text to store; a = file name, b = "append" or ""
	FSQ_EV_FILE_REQUEST,  // a '+' request: send file a back to call (b = relay station)
	FSQ_EV_IMAGE_SEND,    // a picture will follow the next transmission (text: its header)
};
// Emits one of the above as a message event ("fsq.reply", ...).
void fsq_event(int kind, const std::string &call, const std::string &text,
               const std::string &a = "", const std::string &b = "");

// The heard list (FSQ and IFKP each keep one): call, UTC time HH:MM, S/N.
// fldigi kept it in a list widget; here it is modem state, and each change is
// a "heard" message event. heard_list() gives it as FSQ's '$' answer wants it.
void add_to_heard_list(std::string call, std::string db);
std::string heard_list();
void clear_heard_list();
void age_heard_list();            // drop entries older than progdefaults.fsq_heard_aging
void fsq_heard_aging_reset();     // start the minute timer
void fsq_heard_aging_tick();      // call often: ages the list once a minute (wall time)
#endif
