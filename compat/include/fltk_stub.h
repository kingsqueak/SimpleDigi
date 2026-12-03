// PoC: the handful of FLTK names that leak into non-UI headers.
#ifndef FLTK_STUB_H
#define FLTK_STUB_H
typedef unsigned char uchar;
typedef int Fl_Font;
typedef unsigned int Fl_Color;
enum { FL_HELVETICA = 0, FL_COURIER = 4, FL_NORMAL_SIZE = 14 };
enum { FL_BLACK = 56, FL_RED = 88, FL_GREEN = 63, FL_BLUE = 216, FL_WHITE = 255 };
// A widget nobody sees: never visible, value 0.
// show() and hide() are remembered, so code that checks visible() after
// opening a window (THOR's picture send) sees it open.
struct PocWidget {
	bool shown_ = false;
	bool visible() const { return shown_; } bool shown() const { return shown_; } double value() const { return 0; }
	void show() { shown_ = true; } void hide() { shown_ = false; } void redraw() {} void activate() {} void deactivate() {}
};
typedef PocWidget Fl_Double_Window;
typedef PocWidget Fl_Widget;
typedef PocWidget Fl_Button;
typedef PocWidget Fl_Check_Button;
typedef PocWidget Fl_Counter;
typedef PocWidget Fl_Group;
// Fl:: static calls the modems make (all no-ops here).
struct Fl { static void awake() {} static void awake(void (*)(void *), void * = 0) {} };   // callbacks are UI updates: dropped
#endif
