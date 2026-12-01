#!/bin/bash
# What does a modem need from compat/shim.cxx and compat/shim_c.cxx (Group C)?  usage: tools/hooks_report.sh BUILD_DIR modem_dir...
#   tools/hooks_report.sh build psk mt63 rtty
# Lists the symbols the modem's object files leave undefined that the shim
# defines, the settings fields its sources read, and the spectrum/UI calls.
# Method behind compat/HOOKS.md. Header-only stand-ins (compat/include) do not
# show up in the symbol list; read those by hand.
B=${1:?build dir}; shift
O=$B/CMakeFiles/simpledigi_modems.dir
nm -g --defined-only $O/compat/shim.cxx.o $O/compat/shim_c.cxx.o | awk '{print $NF}' | sort -u > /tmp/shimdefs.$$
for d in "$@"; do
  echo "== $d"
  nm -u $O/modems/$d/*.o | awk '{print $NF}' | sort -u | grep -Fxf /tmp/shimdefs.$$ | c++filt | sed 's/^/  /'
  echo "== settings read by $d"
  grep -ho 'progdefaults\.[A-Za-z_0-9]*\|progStatus\.[A-Za-z_0-9]*' modems/$d/*.cxx | sort -u | tr '\n' ' '; echo
  echo "== wf-> / Fl:: / REQ in $d"
  grep -ho 'wf->[A-Za-z_]*\|Fl::[a-z_]*\|REQ[A-Z_]*(\|put_[A-Za-z0-9]*' modems/$d/*.cxx | sort | uniq -c | tr '\n' ' '; echo
done
rm -f /tmp/shimdefs.$$
