#!/bin/sh
# /etc/init.d/probe: the probe of an HT802 on the DVF9919 (board
# 9610003730A, issue #115; refs/dvf9919-facts.md). Started once by init
# after fw/rcS (fw/probe/inittab), in images built with DVF9919=1 only.
#
# On every other box, and on this one as soon as a telephone line exists,
# it ends at once and changes nothing. On this board, until v90d knows how
# its SLIC is wired, rcS brings up the network as everywhere and then waits
# for a line that never comes: no daemon, so no pages and no confirmed
# start, and after three starts the loader gives the box back to the stock
# firmware. The probe adds what such a box can do without a line: a web
# page (busybox httpd, fw/probe/*.cgi) with the factory device tree, the
# kernel log and a few system facts to download, and "Back to the stock
# firmware". A start is confirmed once that page has gone to somebody on
# the network (fw/probe/index.cgi): then the box is known to be reachable
# both ways, and the button is the way back. Before that, three starts
# still end in the stock firmware.
#
# Paths and programs can be changed for the host test (fw/tools/test_probe.sh).
# Ours; written for this image.

PROBE_LIB=${PROBE_LIB:-/etc/probe/probelib.sh}
. "$PROBE_LIB"
DT=${PROBE_DT:-/sys/firmware/devicetree/base}
WHERE=${PROBE_WHERE:-/tmp/v90d.where}
CONF=${PROBE_CONF:-/tmp/v90d.conf}
RUN=${PROBE_RUN:-/tmp/probe}
WWW=${PROBE_WWW:-/etc/probe/www}
HTTPD=${PROBE_HTTPD:-httpd}
V90NV=${V90NV:-v90nv}
say() { echo "probe: $*" > "${PROBE_KMSG:-/dev/kmsg}"; }

probe_wanted "$DT" "$WHERE" "${PROBE_LINE:-/dev/v90line}" || exit 0
say "an HT802 on the DVF9919 with no telephone line: the probe's page instead of the daemon's"

mkdir -p "$RUN" && chmod 700 "$RUN" || { say "no room for the probe's files: no page"; exit 0; }
rm -f "$RUN/seen" "$RUN/seen.new"
export PROBE_LIB PROBE_RUN="$RUN" PROBE_WHERE="$WHERE" V90NV

# the port and the login of the daemon's pages ([status] in the settings
# rcS put in force, which the daemon has checked)
port=$(probe_conf_value "$CONF" status port)
case "$port" in ''|*[!0-9]*) port=80 ;; esac
[ "$port" -ge 1 ] && [ "$port" -le 65535 ] || port=80
pw=$(probe_conf_value "$CONF" status admin_password); r=$?
case $r in
0) if [ -n "$pw" ]; then
       hash=$("$HTTPD" -m "$pw") && [ -n "$hash" ] || { say "the password could not be prepared: no page"; exit 0; }
       (umask 077; echo "/:admin:$hash" > "$RUN/httpd.conf")
   else
       (umask 077; : > "$RUN/httpd.conf")
   fi ;;
3) (umask 077; : > "$RUN/httpd.conf") ;;
*) say "the password in the settings is not understood: no page (three starts and the box is back on stock)"; exit 0 ;;
esac

if "$HTTPD" -p "$port" -h "$WWW" -c "$RUN/httpd.conf" -r v90d; then
    say "page on port $port"
else
    say "the web server did not start: no page (three starts and the box is back on stock)"
    exit 0
fi

# confirm (the loader's count of starts nobody confirmed begins again)
# once the page has gone to the network, and not before the start is a
# minute old, as rcS does for the daemon
scheme=$(sed -n 's/^scheme=//p' "$WHERE" 2>/dev/null)
if [ "$scheme" = none ] || [ -z "$scheme" ] || grep -q v90d.noflash "${PROBE_CMDLINE:-/proc/cmdline}" 2>/dev/null; then
    say "nothing to confirm (scheme ${scheme:-unknown})"
    exit 0
fi
( sleep "${PROBE_DELAY:-60}"
  until [ -s "$RUN/seen" ]; do sleep "${PROBE_POLL:-5}"; done
  if "$V90NV" confirm >/dev/null 2>&1; then say "start confirmed: the page went to $(cat "$RUN/seen")"
  else say "start NOT confirmed: v90nv confirm failed"; fi
  "$V90NV" where > "$WHERE.new" 2>/dev/null && mv "$WHERE.new" "$WHERE" ) &
echo $! > "$RUN/confirm.pid"
exit 0
