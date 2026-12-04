// jtty_codec.cxx -- JTTY's source coding (see jtty_codec.h).
//
// A port of WSJT-X v3.3.0-beta11 lib/jtty/jtty_source_codec.f90, jtty_mod.f90
// and the standard-call parts of lib/77bit/packjt77.f90. Where the Fortran
// works on blank-padded strings, this code works on the trimmed text and pads
// where a padded comparison matters.
#include "jtty_codec.h"
#include <cstdio>
#include <cstring>

namespace jtty {

const char ALPHABET[65] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ +-./?!\"#$%,&*()_'=[]{}<>|:;";

const char *const CONTROL_TEXT[18] = {
	"AGN?", "CALL?", "AGN CALL", "NR?", "AGN NR", "EXCH?", "STATE?", "SECTION?",
	"ZONE?", "GRID?", "RPRT?", "QSL TU", "TU", "QRZ?", "QSO B4", "WAIT", "NIL?", "OK?" };

const char *const ARRL_SECTIONS[87] = { "",
	"AB", "AK", "AL", "AR", "AZ", "BC", "CO", "CT", "DE", "EB",
	"EMA", "ENY", "EPA", "EWA", "GA", "GH", "IA", "ID", "IL", "IN",
	"KS", "KY", "LA", "LAX", "NS", "MB", "MDC", "ME", "MI", "MN",
	"MO", "MS", "MT", "NC", "ND", "NE", "NFL", "NH", "NL", "NLI",
	"NM", "NNJ", "NNY", "TER", "NTX", "NV", "OH", "OK", "ONE", "ONN",
	"ONS", "OR", "ORG", "PAC", "PR", "QC", "RI", "SB", "SC", "SCV",
	"SD", "SDG", "SF", "SFL", "SJV", "SK", "SNJ", "STX", "SV", "TN",
	"UT", "VA", "VI", "VT", "WCF", "WI", "WMA", "WNY", "WPA", "WTX",
	"WV", "WWA", "WY", "DX", "PE", "NB" };
enum { NSEC = 86 };

namespace {

const char BASE36[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
const int NTOKENS = 2063592, MAX22 = 4194304;

bool is_digit(char c) { return c >= '0' && c <= '9'; }
bool is_upper(char c) { return c >= 'A' && c <= 'Z'; }
bool is_alnum(char c) { return is_digit(c) || is_upper(c); }

std::string rtrim(const std::string &s)
{
	size_t n = s.size();
	while (n > 0 && s[n - 1] == ' ') n--;
	return s.substr(0, n);
}
// Fortran's s(i:i) on a blank-padded string, 1-based
char at(const std::string &s, size_t i) { return i >= 1 && i <= s.size() ? s[i - 1] : ' '; }

int source_index(char c)
{
	const char *p = c ? strchr(ALPHABET, c) : 0;
	return p ? (int)(p - ALPHABET) : -1;
}

bool valid_role(int r) { return r == ROLE_FIELD_ONLY || r == ROLE_FULL; }

bool valid_number(int kind, int value)
{
	bool ok = kind >= 0 && kind <= 7 && value >= 0 && value <= 131071;
	if (!ok) return false;
	if (kind == NUM_CQ_ZONE) ok = value >= 1 && value <= 40;
	if (kind == NUM_ITU_ZONE) ok = value >= 1 && value <= 90;
	if (kind == NUM_LICENSE_YEAR) ok = value <= 9999;
	return ok;
}

bool pack_base36(const std::string &tok, uint64_t &v)
{
	v = 0;
	if (tok.size() != 2 && tok.size() != 3) return false;
	for (char c : tok) {
		const char *p = c ? strchr(BASE36, c) : 0;
		if (!p) return false;
		v = 36 * v + (uint64_t)(p - BASE36);
	}
	return !(tok.size() == 3 && v < 36 * 36);
}

std::string unpack_base36(uint64_t v, int n)
{
	std::string t(n, ' ');
	for (int i = n - 1; i >= 0; i--) { t[i] = BASE36[v % 36]; v /= 36; }
	return t;
}

bool grid4_to_index(const std::string &g, int &idx)
{
	idx = 0;
	if (rtrim(g).size() != 4) return false;
	const int a = g[0] - 'A', b = g[1] - 'A', c = g[2] - '0', d = g[3] - '0';
	if (!(a >= 0 && a < 18 && b >= 0 && b < 18 && c >= 0 && c < 10 && d >= 0 && d < 10)) return false;
	idx = ((a * 18 + b) * 10 + c) * 10 + d;
	return true;
}

std::string index_to_grid4(int idx)
{
	const int d = idx % 10; idx /= 10;
	const int c = idx % 10; idx /= 10;
	const int b = idx % 18, a = idx / 18;
	return std::string{ (char)('A' + a), (char)('A' + b), (char)('0' + c), (char)('0' + d) };
}

std::string render_number(int kind, int value)
{
	char b[24];
	switch (kind) {
	case NUM_SERIAL: snprintf(b, sizeof b, value < 1000 ? "%03d" : "%d", value); break;
	case NUM_CQ_ZONE: case NUM_ITU_ZONE: case NUM_CHECK:
		snprintf(b, sizeof b, value < 100 ? "%02d" : "%d", value); break;
	case NUM_LICENSE_YEAR: snprintf(b, sizeof b, "%04d", value); break;
	default: snprintf(b, sizeof b, "%d", value);
	}
	return b;
}

std::string render_role(int role, const std::string &field) { return role == ROLE_FULL ? "599 " + field : field; }

uint64_t finish_struct(uint64_t body, int family) { return 4 * (8 * body + (uint64_t)family) + 2; }
uint64_t ibits(uint64_t v, int pos, int len) { return (v >> pos) & ((1ull << len) - 1); }

// ---- packjt77's call checks ------------------------------------------------

// chkcall: could w be a standard or compound callsign
bool chkcall(const std::string &w0)
{
	const std::string w = rtrim(w0);
	const int n1 = (int)w.size();
	if (n1 > 11) return false;
	if (w.find_first_of(".+-?") != std::string::npos) return false;
	const size_t slash = w.find('/');
	const int i0 = slash == std::string::npos ? 0 : (int)slash + 1;
	if (n1 > 6 && i0 == 0) return false;
	if (std::max(i0 - 1, n1 - i0) > 6) return false;
	std::string bc = w.substr(0, 6);
	if (i0 >= 2 && i0 <= n1 - 1) bc = (i0 - 1 <= n1 - i0) ? w.substr(i0) : w.substr(0, i0 - 1);
	bc = rtrim(bc);
	const int nbc = (int)bc.size();
	if (nbc > 6) return false;
	if (!is_upper(at(bc, 1)) && !is_upper(at(bc, 2))) return false;
	if (at(bc, 1) == 'Q' && (bc + "     ").substr(0, 5) != "QU1RK") return false;
	int i1 = 0;
	if (is_digit(at(bc, 2))) i1 = 2;
	if (is_digit(at(bc, 3))) i1 = 3;
	if (i1 == 0 || i1 == nbc) return false;
	int n = 0;
	for (int i = i1 + 1; i <= nbc; i++) {
		if (!is_upper(at(bc, i))) return false;
		n++;
	}
	return n >= 1 && n <= 3;
}

bool callok(const std::string &w)
{
	auto islet = [](char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); };
	const int n = (int)rtrim(w).size();
	if (n < 3 || w[0] == 'Q') return false;
	int i0 = n;
	while (i0 >= 1 && !is_digit(at(w, i0))) i0--;
	if (i0 != 2 && i0 != 3) return false;
	const std::string pfx = rtrim(w.substr(0, i0 - 1));
	int nlp = 0, ndp = 0;
	for (char c : pfx) { if (is_digit(c)) ndp++; if (islet(c)) nlp++; }
	if (nlp + ndp != (int)pfx.size() || nlp == 0) return false;
	const int ns = n - i0;
	if (ns < 1 || ns > 3) return false;
	int nls = 0;
	for (int i = i0 + 1; i <= n; i++) if (islet(at(w, i))) nls++;
	return nls >= ns;
}

bool c28_standard_shape(const std::string &tok)
{
	const int n = (int)rtrim(tok).size();
	if (n < 3 || n > 6) return false;
	for (int i = 1; i <= n; i++) if (!is_alnum(at(tok, i))) return false;
	int iarea = 0;
	for (int i = n; i >= 2; i--) if (is_digit(at(tok, i))) { iarea = i; break; }
	if (iarea != 2 && iarea != 3) return false;
	int npdig = 0, nplet = 0;
	for (int i = 1; i <= iarea - 1; i++) {
		if (is_digit(at(tok, i))) npdig++;
		else if (is_upper(at(tok, i))) nplet++;
		else return false;
	}
	if (nplet == 0 || npdig >= iarea - 1) return false;
	int nslet = 0;
	for (int i = iarea + 1; i <= n; i++) {
		if (is_upper(at(tok, i))) nslet++;
		else return false;
	}
	return nslet <= 3;
}

const char A1[] = " 0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
const char A2[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
const char A3[] = "0123456789";
const char A4[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ";
int idx_in(const char *set, char c) { const char *p = c ? strchr(set, c) : 0; return p ? (int)(p - set) : -1; }

} // namespace

int arrl_section_index(const std::string &s)
{
	const std::string k = rtrim((s + "   ").substr(0, 3));
	for (int i = 1; i <= NSEC; i++) if (k == ARRL_SECTIONS[i]) return i;
	return 0;
}

bool pack28(const std::string &call0, int &n28)
{
	const std::string call = rtrim(call0);
	n28 = -1;
	if (!c28_standard_shape(call)) return false;
	const int n = (int)call.size();
	int iarea = n;
	while (iarea >= 2 && !is_digit(at(call, iarea))) iarea--;
	std::string cs = iarea == 2 ? " " + call.substr(0, 5) : call.substr(0, 6);
	cs = (cs + "      ").substr(0, 6);
	const int i1 = idx_in(A1, cs[0]), i2 = idx_in(A2, cs[1]), i3 = idx_in(A3, cs[2]);
	const int i4 = idx_in(A4, cs[3]), i5 = idx_in(A4, cs[4]), i6 = idx_in(A4, cs[5]);
	if (i1 < 0 || i2 < 0 || i3 < 0 || i4 < 0 || i5 < 0 || i6 < 0) return false;
	n28 = 36 * 10 * 27 * 27 * 27 * i1 + 10 * 27 * 27 * 27 * i2 + 27 * 27 * 27 * i3 + 27 * 27 * i4 + 27 * i5 + i6
	      + NTOKENS + MAX22;
	return true;
}

bool unpack28(int n28, std::string &call)
{
	call.clear();
	if (n28 < NTOKENS + MAX22 || n28 >= (1 << 28)) return false;   // a token or a hash: never a JTTY call
	int n = n28 - NTOKENS - MAX22;
	const int i1 = n / (36 * 10 * 27 * 27 * 27); n -= 36 * 10 * 27 * 27 * 27 * i1;
	const int i2 = n / (10 * 27 * 27 * 27);      n -= 10 * 27 * 27 * 27 * i2;
	const int i3 = n / (27 * 27 * 27);           n -= 27 * 27 * 27 * i3;
	const int i4 = n / (27 * 27);                n -= 27 * 27 * i4;
	const int i5 = n / 27, i6 = n - 27 * i5;
	if (i1 > 36) return false;
	std::string c = { A1[i1], A2[i2], A3[i3], A4[i4], A4[i5], A4[i6] };
	const size_t f = c.find_first_not_of(' ');
	c = f == std::string::npos ? "" : c.substr(f);   // adjustl
	if (!callok(rtrim(c))) return false;
	const size_t sp = c.find(' ');
	if (sp != std::string::npos && sp + 1 < rtrim(c).size()) return false;   // a space inside
	call = rtrim(c);
	return true;
}

bool standard_call(const std::string &call0)
{
	const std::string call = rtrim(call0);
	if (call.empty() || !chkcall(call) || call.find('/') != std::string::npos || call[0] == 'Q') return false;
	for (char c : call) if (!is_alnum(c)) return false;
	int n28;
	std::string back;
	return pack28(call, n28) && unpack28(n28, back) && back == call;
}

// ---- atoms -----------------------------------------------------------------

bool pack_atom(const Atom &a, bool eom, Frame &f)
{
	uint64_t n32 = 0;
	f = 0;
	switch (a.kind) {
	case ATOM_CALL: {
		if (a.subtype < 0 || a.subtype > 5) return false;
		const std::string call = rtrim(a.text);
		if (!standard_call(call)) return false;
		int n28;
		std::string back;
		if (!pack28(call, n28) || !unpack28(n28, back) || back != call) return false;
		const int i2 = a.subtype <= 3 ? 0 : 1, n2 = a.subtype <= 3 ? a.subtype : a.subtype - 4;
		n32 = ((uint64_t)n28 << 4) + 4 * (uint64_t)n2 + (uint64_t)i2;
		break;
	}
	case ATOM_EXCH_NUM:
		if (!valid_role(a.role) || !valid_number(a.subtype, a.value)) return false;
		n32 = finish_struct(((uint64_t)a.role << 26) + ((uint64_t)a.subtype << 22) + ((uint64_t)a.value << 5), 0);
		break;
	case ATOM_EXCH_LOC: {
		if (!valid_role(a.role) || a.subtype < 0 || a.subtype > 4) return false;
		const std::string t = rtrim(a.text);
		uint64_t tv;
		if ((t.size() != 2 && t.size() != 3) || !pack_base36(t, tv)) return false;
		n32 = finish_struct(((uint64_t)a.role << 26) + ((uint64_t)a.subtype << 22)
		                    + ((uint64_t)(t.size() - 2) << 21) + (tv << 5), 1);
		break;
	}
	case ATOM_EXCH_PAIR: {
		uint64_t pd;
		if (a.subtype == PAIR_ZONE_LOC3) {
			if (a.value < 1 || a.value > 40) return false;
			const std::string t = rtrim(a.text);
			uint64_t tv;
			if ((t.size() != 2 && t.size() != 3) || !pack_base36(t, tv)) return false;
			pd = ((uint64_t)a.value << 17) + ((uint64_t)(t.size() - 2) << 16) + tv;
		}
		else if (a.subtype == PAIR_CLASS_SECTION) {
			if (a.value < 1 || a.value > 32) return false;
			if (a.value2 < 1 || a.value2 > NSEC || rtrim(a.text).size() != 1) return false;
			const int cls = a.text[0] - 'A';
			if (cls < 0 || cls > 5) return false;
			pd = ((uint64_t)a.value << 17) + ((uint64_t)cls << 14) + ((uint64_t)a.value2 << 7);
		}
		else return false;
		n32 = finish_struct(((uint64_t)a.subtype << 24) + (pd << 1), 2);
		break;
	}
	case ATOM_EXCH_NUM_TIME:
		if (!valid_role(a.role) || a.value < 0 || a.value > 16383 || a.value2 < 0 || a.value2 > 1439) return false;
		n32 = finish_struct(((uint64_t)a.role << 26) + ((uint64_t)a.value << 12) + ((uint64_t)a.value2 << 1), 3);
		break;
	case ATOM_CONTROL:
		if (a.subtype < 0 || a.subtype > 17) return false;
		n32 = finish_struct(((uint64_t)0 << 23) + ((uint64_t)a.subtype << 16), 4);
		break;
	case ATOM_GRID4: {
		int gi;
		if (!valid_role(a.role) || !grid4_to_index(a.text, gi)) return false;
		n32 = finish_struct(((uint64_t)1 << 23) + ((uint64_t)a.role << 22) + ((uint64_t)gi << 7), 4);
		break;
	}
	case ATOM_TEXT5: {
		const std::string t = (a.text + "     ").substr(0, 5);
		uint64_t top30 = 0;
		for (char c : t) {
			const int i = source_index(c);
			if (i < 0) return false;
			top30 = 64 * top30 + (uint64_t)i;
		}
		n32 = 4 * top30 + 3;
		break;
	}
	default: return false;
	}
	f = (n32 << 2) | (eom ? 1 : 0);   // bit 33 (reserved) zero
	return true;
}

bool unpack_atom(Frame f, Atom &a, bool &eom)
{
	a = Atom();
	eom = false;
	if (f >> FRAME_BITS) return false;
	if ((f >> 1) & 1) return false;                // reserved bit
	const uint64_t n32 = f >> 2;
	if (n32 == 0) return false;                     // the invalid sentinel
	const uint64_t top30 = n32 >> 2;
	const int i2 = (int)(n32 & 3);
	switch (i2) {
	case 0: case 1: {
		const int n28 = (int)(n32 >> 4), n2 = (int)((n32 >> 2) & 3);
		if (i2 == 1 && n2 > 1) return false;
		std::string call;
		if (!unpack28(n28, call) || !standard_call(call)) return false;
		a.kind = ATOM_CALL;
		a.subtype = i2 == 0 ? n2 : n2 + 4;
		a.text = call;
		break;
	}
	case 2: {
		const int family = (int)(top30 & 7);
		const uint64_t body = top30 >> 3;
		switch (family) {
		case 0:
			a.kind = ATOM_EXCH_NUM; a.role = (int)ibits(body, 26, 1);
			a.subtype = (int)ibits(body, 22, 4); a.value = (int)ibits(body, 5, 17);
			if (ibits(body, 0, 5) != 0 || !valid_number(a.subtype, a.value)) return false;
			break;
		case 1: {
			a.kind = ATOM_EXCH_LOC; a.role = (int)ibits(body, 26, 1);
			a.subtype = (int)ibits(body, 22, 4);
			const int n = (int)ibits(body, 21, 1) + 2;
			const uint64_t tv = ibits(body, 5, 16);
			if (ibits(body, 0, 5) != 0 || a.subtype > 4 || tv >= (n == 2 ? 36u * 36 : 36u * 36 * 36)) return false;
			if (n == 3 && tv < 36 * 36) return false;
			a.text = unpack_base36(tv, n);
			break;
		}
		case 2: {
			a.kind = ATOM_EXCH_PAIR; a.subtype = (int)ibits(body, 24, 3);
			const uint64_t pd = ibits(body, 1, 23);
			if (ibits(body, 0, 1) != 0) return false;
			if (a.subtype == PAIR_ZONE_LOC3) {
				a.value = (int)ibits(pd, 17, 6);
				const int n = (int)ibits(pd, 16, 1) + 2;
				const uint64_t tv = ibits(pd, 0, 16);
				if (a.value < 1 || a.value > 40 || tv >= (n == 2 ? 36u * 36 : 36u * 36 * 36)) return false;
				if (n == 3 && tv < 36 * 36) return false;
				a.text = unpack_base36(tv, n);
			}
			else if (a.subtype == PAIR_CLASS_SECTION) {
				a.value = (int)ibits(pd, 17, 6);
				const int cls = (int)ibits(pd, 14, 3);
				a.value2 = (int)ibits(pd, 7, 7);
				if (a.value < 1 || a.value > 32 || cls > 5) return false;
				if (a.value2 < 1 || a.value2 > NSEC || ibits(pd, 0, 7) != 0) return false;
				a.text = std::string(1, (char)('A' + cls));
			}
			else return false;
			break;
		}
		case 3:
			a.kind = ATOM_EXCH_NUM_TIME; a.role = (int)ibits(body, 26, 1);
			a.value = (int)ibits(body, 12, 14); a.value2 = (int)ibits(body, 1, 11);
			if (ibits(body, 0, 1) != 0 || a.value2 > 1439) return false;
			break;
		case 4: {
			const int sub = (int)ibits(body, 23, 4);
			const uint64_t data = ibits(body, 0, 23);
			if (sub == 0) {
				a.kind = ATOM_CONTROL; a.subtype = (int)ibits(data, 16, 7);
				if (ibits(data, 0, 16) != 0 || a.subtype > 17) return false;
			}
			else if (sub == 1) {
				a.kind = ATOM_GRID4; a.role = (int)ibits(data, 22, 1);
				const int gi = (int)ibits(data, 7, 15);
				if (ibits(data, 0, 7) != 0 || gi >= 32400) return false;
				a.text = index_to_grid4(gi);
			}
			else return false;
			break;
		}
		default: return false;
		}
		break;
	}
	case 3:
		a.kind = ATOM_TEXT5;
		a.text.resize(5);
		for (int i = 0; i < 5; i++) a.text[i] = ALPHABET[(top30 >> (6 * (4 - i))) & 63];
		break;
	}
	eom = f & 1;
	return true;
}

bool render_atom(const Atom &a, std::string &text)
{
	text.clear();
	switch (a.kind) {
	case ATOM_CALL: {
		const std::string c = rtrim(a.text);
		switch (a.subtype) {
		case CALL_CQ: text = "CQ " + c + " CQ"; break;
		case CALL_CALL: text = c; break;
		case CALL_TU_CQ: text = "TU " + c + " CQ"; break;
		case CALL_CALL_TU: text = c + " TU"; break;
		case CALL_CALL_AGN: text = c + " AGN?"; break;
		case CALL_TU_NOW: text = "TU NOW " + c; break;
		default: return false;
		}
		return true;
	}
	case ATOM_EXCH_NUM:
		if (!valid_role(a.role) || !valid_number(a.subtype, a.value)) return false;
		text = render_role(a.role, render_number(a.subtype, a.value));
		return true;
	case ATOM_EXCH_LOC:
		if (a.subtype < 0 || a.subtype > 4) return false;
		text = render_role(a.role, rtrim(a.text));
		return true;
	case ATOM_EXCH_PAIR:
		if (a.subtype == PAIR_ZONE_LOC3) {
			char b[8];
			snprintf(b, sizeof b, "%02d", a.value);
			text = std::string("599 ") + b + " " + rtrim(a.text);
			return true;
		}
		if (a.subtype == PAIR_CLASS_SECTION) {
			if (a.value2 < 1 || a.value2 > NSEC) return false;
			text = std::to_string(a.value) + a.text.substr(0, 1) + " " + ARRL_SECTIONS[a.value2];
			return true;
		}
		return false;
	case ATOM_EXCH_NUM_TIME: {
		if (!valid_role(a.role) || a.value < 0 || a.value > 16383 || a.value2 < 0 || a.value2 > 1439) return false;
		char b[8];
		snprintf(b, sizeof b, "%02d%02d", a.value2 / 60, a.value2 % 60);
		text = render_role(a.role, render_number(NUM_SERIAL, a.value) + " " + b);
		return true;
	}
	case ATOM_CONTROL:
		if (a.subtype < 0 || a.subtype > 17) return false;
		text = CONTROL_TEXT[a.subtype];
		return true;
	case ATOM_GRID4:
		text = render_role(a.role, (a.text + "    ").substr(0, 4));
		return true;
	case ATOM_TEXT5:
		text = (a.text + "     ").substr(0, 5);
		return true;
	}
	return false;
}

// ---- messages --------------------------------------------------------------

std::string normalize_message(const std::string &raw)
{
	std::string out;
	bool last_space = true;
	for (size_t i = 0; i < raw.size() && i < MESSAGE_LEN; i++) {
		char c = raw[i];
		if (c == 0 || c == '~') c = ' ';   // the decoder shows '~' for a space; never a source symbol
		if (c >= 'a' && c <= 'z') c = (char)(c - 32);
		if (source_index(c) < 0) c = '#';
		if (c == ' ') {
			if (last_space) continue;
			out += ' ';
			last_space = true;
		}
		else { out += c; last_space = false; }
	}
	return rtrim(out);
}

namespace {

bool decimal_value(const std::string &t, int &value)
{
	value = 0;
	if (t.size() < 1 || t.size() > 6) return false;
	for (char c : t) {
		if (!is_digit(c)) return false;
		value = 10 * value + (c - '0');
	}
	return value <= 131071;
}

Atom call_atom(int action, const std::string &c) { Atom a; a.kind = ATOM_CALL; a.subtype = action; a.text = c; return a; }
Atom num_atom(int role, int kind, int v) { Atom a; a.kind = ATOM_EXCH_NUM; a.role = role; a.subtype = kind; a.value = v; return a; }
Atom loc_atom(int role, int kind, const std::string &t) { Atom a; a.kind = ATOM_EXCH_LOC; a.role = role; a.subtype = kind; a.text = t; return a; }
Atom control_atom(int id) { Atom a; a.kind = ATOM_CONTROL; a.subtype = id; return a; }
Atom grid_atom(int role, const std::string &g) { Atom a; a.kind = ATOM_GRID4; a.role = role; a.text = g; return a; }
Atom class_atom(int count, const std::string &cls, int sec)
{
	Atom a; a.kind = ATOM_EXCH_PAIR; a.subtype = PAIR_CLASS_SECTION; a.value = count; a.value2 = sec; a.text = cls;
	return a;
}
Atom text5_atom(const std::string &t) { Atom a; a.kind = ATOM_TEXT5; a.text = t.substr(0, 5); return a; }

// The words of msg from 1-based position first, as pack_jtty splits them.
std::vector<std::string> split_words(const std::string &msg, int first, int maxw)
{
	std::vector<std::string> w;
	const int n = (int)msg.size();
	while ((int)w.size() < maxw && first <= n) {
		const size_t sp = msg.find(' ', first - 1);
		const int last = sp == std::string::npos ? n : (int)sp;   // 1-based end
		w.push_back(msg.substr(first - 1, last - first + 1));
		first = last + 2;
	}
	return w;
}

// The RTTY Roundup profile: a number after a whole "599" in its serial spelling.
bool normalize_serials(std::string &msg)
{
	std::string result;
	std::vector<std::string> toks = split_words(msg, 1, 1000);
	for (size_t i = 0; i < toks.size(); i++) {
		std::string r = toks[i];
		int v;
		if (r == "599" && i + 1 < toks.size() && decimal_value(toks[i + 1], v)) {
			if (!render_atom(num_atom(ROLE_FULL, NUM_SERIAL, v), r)) return false;
			i++;
		}
		result = result.empty() ? r : result + " " + r;
		if (result.size() > MESSAGE_LEN) return false;
	}
	msg = result;
	return true;
}

} // namespace

int pack_message(std::string &message, std::vector<Frame> &frames, int profile, bool final,
                 std::vector<int> *frame_starts)
{
	frames.clear();
	if (frame_starts) frame_starts->clear();
	std::string msg = normalize_message(message);
	message = msg;
	if (profile < EXCHANGE_UNKNOWN || profile > EXCHANGE_RTTY) return -1;
	if (profile == EXCHANGE_RTTY && !normalize_serials(msg)) return -1;
	message = msg;
	const int n = (int)msg.size();
	if (n <= 0) return 0;

	// dp[i]: the fewest frames for msg(i:n), 1-based; the choice and where it leads
	const int INF = 999;
	std::vector<int> dp(n + 2, INF), successor(n + 2, 0);
	std::vector<Atom> choice(n + 2);
	dp[n + 1] = 0;
	int ipos = 0;
	auto consider = [&](const Atom &atom, int next) {
		const int cost = 1 + dp[next];
		if (cost > MAX_FRAMES || cost > dp[ipos]) return;
		const int rank = atom.kind == ATOM_TEXT5, best_rank = choice[ipos].kind == ATOM_TEXT5;
		const int key = 100 * atom.kind + 2 * atom.subtype + atom.role;
		const int best_key = 100 * choice[ipos].kind + 2 * choice[ipos].subtype + choice[ipos].role;
		if (cost == dp[ipos]) {
			if (rank > best_rank) return;
			if (rank == best_rank) {
				if (next < successor[ipos]) return;
				if (next == successor[ipos] && key >= best_key) return;
			}
		}
		dp[ipos] = cost;
		successor[ipos] = next;
		choice[ipos] = atom;
	};
	auto offer = [&](const Atom &atom) {
		Frame f;
		Atom back;
		bool eom;
		std::string r;
		if (!pack_atom(atom, false, f) || !unpack_atom(f, back, eom) || !render_atom(back, r)) return;
		r = rtrim(r);
		const int len = (int)r.size();
		if (len == 0) return;
		const int last = ipos + len - 1;
		if (last > n || msg.compare(ipos - 1, len, r) != 0) return;
		int next = n + 1;
		if (last < n) {
			if (msg[last] != ' ') return;
			next = last + 2;   // a structured frame supplies one separator column
		}
		consider(atom, next);
	};
	auto has_letter = [](const std::string &s) { for (char c : s) if (is_upper(c)) return true; return false; };

	for (ipos = n; ipos >= 1; ipos--) {
		const int inext = std::min(n + 1, ipos + 5);
		consider(text5_atom(msg.substr(ipos - 1, inext - ipos)), inext);
		if (ipos > 1 && msg[ipos - 2] != ' ') continue;
		const std::vector<std::string> words = split_words(msg, ipos, 3);
		const int nwords = (int)words.size();
		for (const std::string &w : words) {
			if (w.size() > 13) continue;
			for (int act = CALL_CQ; act <= CALL_TU_NOW; act++) offer(call_atom(act, w));
		}
		for (int j = 0; j < 18; j++) offer(control_atom(j));
		for (int role = ROLE_FIELD_ONLY; role <= ROLE_FULL; role++) {
			int field = 0;
			if (role == ROLE_FULL) {
				if (words[0] != "599" || nwords < 2) continue;
				field = 1;
			}
			const std::string &w = words[field];
			const int len = (int)w.size();
			int v;
			const bool numeric = decimal_value(w, v);
			if (numeric) offer(num_atom(role, NUM_GENERIC, v));
			if (numeric && role == ROLE_FULL && profile == EXCHANGE_RTTY) offer(num_atom(role, NUM_SERIAL, v));
			if (len == 4) offer(grid_atom(role, w.substr(0, 4)));
			if (role != ROLE_FULL || len < 2 || len > 3) continue;
			if (!has_letter(w)) continue;
			offer(loc_atom(role, LOC_QTH, w));
			if (profile == EXCHANGE_RTTY) offer(loc_atom(role, LOC_STATE_PROVINCE, w));
		}
		const int len = (int)words[0].size();
		if (nwords < 2 || len < 2 || len > 3) continue;
		int v;
		if (!decimal_value(words[0].substr(0, len - 1), v)) continue;
		offer(class_atom(v, words[0].substr(len - 1, 1), arrl_section_index(words[1])));
	}

	if (dp[1] > MAX_FRAMES) return -1;
	std::vector<Atom> atoms;
	for (int p = 1; p <= n; p = successor[p]) {
		atoms.push_back(choice[p]);
		if (frame_starts) frame_starts->push_back(p);
		if (successor[p] <= p) return -1;   // cannot happen: every choice moves on
	}
	for (size_t i = 0; i < atoms.size(); i++) {
		Frame f;
		if (!pack_atom(atoms[i], i + 1 == atoms.size() && final, f)) { frames.clear(); return -1; }
		frames.push_back(f);
	}
	return (int)frames.size();
}

bool unpack_frame(Frame f, std::string &decoded, bool &trailing_sep, bool &eom)
{
	Atom a;
	decoded.clear();
	trailing_sep = false;
	if (!unpack_atom(f, a, eom)) return false;
	std::string r;
	if (!render_atom(a, r)) return false;
	if (a.kind == ATOM_TEXT5) {
		for (char &c : r) if (c == ' ') c = '~';
		decoded = r;
	}
	else {
		decoded = rtrim(r);
		trailing_sep = true;
	}
	return true;
}

std::string unpack_message(const std::vector<Frame> &frames)
{
	std::string m;
	size_t k = 0;   // the column the next character goes in, as unpack_jtty's k
	for (Frame f : frames) {
		std::string d;
		bool sep, eom;
		if (!unpack_frame(f, d, sep, eom)) continue;
		if (m.size() < k) m.resize(k, ' ');
		m.replace(k, std::string::npos, d);
		k += d.size() + (sep ? 1 : 0);
	}
	for (char &c : m) if (c == '~') c = ' ';
	if (m.size() > MESSAGE_LEN) m.resize(MESSAGE_LEN);
	return rtrim(m);
}

void frame_to_bits(Frame f, int bits[FRAME_BITS])
{
	for (int i = 0; i < FRAME_BITS; i++) bits[i] = (int)((f >> (FRAME_BITS - 1 - i)) & 1);
}

Frame bits_to_frame(const int bits[FRAME_BITS])
{
	Frame f = 0;
	for (int i = 0; i < FRAME_BITS; i++) f = (f << 1) | (bits[i] ? 1 : 0);
	return f;
}

} // namespace jtty
