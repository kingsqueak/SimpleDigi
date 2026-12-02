// ----------------------------------------------------------------------------
// Copyright (C) 2014
//              David Freese, W1HKJ
//              Remi Chateauneu
//
// This file is part of fldigi
//
// fldigi is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation; either version 3 of the License, or
// (at your option) any later version.
//
// fldigi is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.
// ----------------------------------------------------------------------------

#ifndef _NAVTEX_H
#define _NAVTEX_H

/// Forward definition.
class navtex_implementation ;

#include <string>

#include "globals.h"
#include "modem_base.h"
#include "navtex_settings.h"

class navtex : public simpledigi::ModemBase {
	// The decoder and encoder; it reaches the context through this class.
	friend class navtex_implementation ;
	navtex_implementation * m_impl ;

	NavtexSettings cfg;
	// The carrier the host set with set_freq() (AFC moves the modem from it,
	// and searches around it).
	double m_tuned_hz = 1000;
	void afc_set_freq( double );

	/// Non-copiable object.
	navtex();
	navtex(const navtex *);
	navtex & operator=(const navtex *);
public:
	navtex (trx_mode md, const simpledigi::ModemContext &context);
	virtual ~navtex();
	void rx_init();
	void tx_init();
	void restart();
	int  rx_process(const double *buf, int len);
	int  tx_process();
	void set_freq( double );

	// fldigi's get_message() and send_message() (for XML-RPC: a queue of the
	// messages received, and a message to send that started a transmission
	// by itself) are gone: the host has the text, and transmits.
protected:
	void own_settings(const simpledigi::SettingDecl *&decls, int &n, void *&obj) override;
	/// True when Abort (or anything else) ended the transmission.
	bool tx_aborted() const { return ctx.tx_audio && ctx.tx_audio->aborted(); }
};
#endif
