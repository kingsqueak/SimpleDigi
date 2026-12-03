/*
 *    morse.h  --  morse code tables
 *
 *    Copyright (C) 2017
 *
 *    Fldigi is free software: you can redistribute it and/or modify
 *    it under the terms of the GNU General Public License as published by
 *    the Free Software Foundation, either version 3 of the License, or
 *    (at your option) any later version.
 *
 *    Fldigi is distributed in the hope that it will be useful,
 *    but WITHOUT ANY WARRANTY; without even the implied warranty of
 *    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *    GNU General Public License for more details.
 *
 *    You should have received a copy of the GNU General Public License
 *    along with fldigi.  If not, see <http://www.gnu.org/licenses/>.
 *
 */

#ifndef _MORSE_H
#define _MORSE_H

#include <string>
#include <vector>

#include "cw_settings.h"

#define	MorseTableSize	256
 
#define	CW_DOT_REPRESENTATION	'.'
#define	CW_DASH_REPRESENTATION	'-'

struct CWstruct {
	bool			enabled;	// true if character is active
	std::string		chr;		// utf-8 string representation of character
	std::string		prt;		// utf-8 printable representation
	std::string		rpr;		// Dot-dash code representation
};

// The table is each cMorse's own: init() sets the prosign characters and
// switches characters on and off from the settings it was given, which may
// differ between two CW modems (fldigi's table was one for the program).
class cMorse {
private:
	static const CWstruct	cw_table_default[];
	std::vector<CWstruct>	cw_table;
	CwSettings		defaults;	// read when no settings were given
	const CwSettings	*cfg;
	std::string utf8;
	std::string toprint;
	int ptr;
public:
	// The settings are read at each init(); they must outlive the table.
	// Without any, the defaults (fldigi's base class makes one for its CW ID).
	explicit cMorse(const CwSettings *settings = 0);
	~cMorse() {
	}
	void init();
	void enable(std::string, bool);
	std::string		rx_lookup(std::string);
	std::string		tx_lookup(int);
	std::string		tx_print() { return toprint; }
	int  tx_length(int);
};

#endif
