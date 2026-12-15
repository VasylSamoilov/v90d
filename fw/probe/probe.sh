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
# firmware. The probe adds what such a box can do without a line:
# - first, on the serial port, the factory device tree, the kernel log and
#   a few system facts (probelib.sh, probe_dump), whether or not the
#   network works; then the kernel's messages on that port again (rcS
#   keeps them off it for the sake of calls, and there are none here);
# - a web page (busybox httpd, fw/probe/*.cgi) with the same three files
#   to download, and "Back to the stock firmware". A start is confirmed
#   once that page has gone to somebody on the network
#   (fw/probe/index.cgi): then the box is known to be reachable both
#   ways, and the button is the way back. Before that, three starts still
#   end in the stock firmware.
# Two more ways it is run:
#   /etc/init.d/probe console   by init on ttyS0 (fw/probe/inittab): on
#               this board, once the dump is out, a root shell after Enter;
#               anywhere else it waits for ever and says nothing
#   /etc/init.d/probe dump      the serial dump again, from that shell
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
CONSOLE=${PROBE_CONSOLE:-/dev/console}
say() { echo "probe: $*" >> "${PROBE_KMSG:-/dev/kmsg}"; }
LINE=${PROBE_LINE:-/dev/v90line}
IDLE=${PROBE_IDLE:-sleep 2147483647}

case "$1" in
dump)
    mkdir -p "$RUN" && probe_dump "$RUN" > "$CONSOLE"
    exit ;;
console)
    # init starts this again a second after it ends: elsewhere it never does
    probe_wanted "$DT" "$WHERE" "$LINE" || exec $IDLE
    i=0
    while [ ! -e "$RUN/dumped" ] && [ $i -lt "${PROBE_DUMPWAIT:-300}" ]; do sleep 1; i=$((i + 1)); done
    printf '\nv90d probe: press Enter for a root shell (the serial dump again: /etc/init.d/probe dump)\n'
    read -r _ || exit 0
    exec ${PROBE_SHELL:-/bin/sh -l} ;;
esac

probe_wanted "$DT" "$WHERE" "$LINE" || exit 0

mkdir -p "$RUN" && chmod 700 "$RUN" || { say "no room for the probe's files: no dump, no page"; exit 0; }
rm -f "$RUN/seen" "$RUN/seen.new" "$RUN/dumped"
probe_dump "$RUN" > "$CONSOLE" 2>/dev/null
: > "$RUN/dumped"
echo 7 > "${PROBE_PRINTK:-/proc/sys/kernel/printk}" 2>/dev/null
say "an HT802 on the DVF9919 with no telephone line: the serial dump is out, the probe's page instead of the daemon's"
export PROBE_LIB PROBE_RUN="$RUN" PROBE_WHERE="$WHERE" V90NV

# Where and how the daemon would serve its pages, from [status] in the
# settings rcS put in force (which the daemon has checked; rcS falls back to
# the factory settings when it would refuse them). The same rules as the
# daemon's (cfg/config.c, srv/main.c), and where they would not let it
# serve, no page here either.
#   listen      "lan" (also when it is not there) or "off", exactly
#   port        1 to 65535, written as the daemon takes it (no leading 0),
#               80 when it is not there
#   admin_password  the login, always: where the daemon would ask none (no
#               password set) the probe asks its factory one, admin
no_page() { say "$*: no page (three starts and the box is back on stock)"; exit 0; }
listen=$(probe_conf_raw "$CONF" status listen); r=$?
[ $r -eq 3 ] && listen=lan
case "$listen" in
lan) ;;
off) no_page "[status] listen = off" ;;
*) no_page "[status] listen is not lan or off" ;;
esac
port=$(probe_conf_raw "$CONF" status port); r=$?
if [ $r -eq 3 ]; then port=80
else
    case "$port" in [1-9]|[1-9][0-9]|[1-9][0-9][0-9]|[1-9][0-9][0-9][0-9]|[1-9][0-9][0-9][0-9][0-9]) ;; *) port=x ;; esac
    [ "$port" != x ] && [ "$port" -le 65535 ] || no_page "[status] port is not a port"
fi
pw=$(probe_conf_value "$CONF" status admin_password); r=$?
case $r in
0|3) [ -n "$pw" ] || pw='admin' ;;
*) no_page "the password in the settings is not understood" ;;
esac
hash=$("$HTTPD" -m "$pw") && [ -n "$hash" ] || no_page "the password could not be prepared"
(umask 077; echo "/:admin:$hash" > "$RUN/httpd.conf")

# The daemon listens on IPv4, on every address of the LAN port and on
# nothing else (srv/main.c: a socket tied to the port, so also on the rescue
# address 169.254.90.1 that rcS gives it, and on that one alone while DHCP
# has not answered), and follows the port's address when it changes.
# busybox httpd takes one address: one server on the rescue address, one on
# the port's own address, that one moved when the address changes, and
# either started again should it end. Looked at every few seconds.
LANIF=${PROBE_LAN:-eth0}
RESCUE=${PROBE_RESCUE:-169.254.90.1}
pidf() { echo "$RUN/httpd.$1.pid"; }
up() { [ -f "$(pidf "$1")" ] && probe_alive "$(cat "$(pidf "$1")")"; }
down() { up "$1" && kill "$(cat "$(pidf "$1")")" 2>/dev/null; rm -f "$(pidf "$1")"; }
# serve ADDR: a server on ADDR:port; 0 once it listens there, 1 if it ended
# (the address is not the box's, or is taken) or did not listen within 5 s
serve() {
    "$HTTPD" -f -p "$1:$port" -h "$WWW" -c "$RUN/httpd.conf" -r v90d </dev/null >/dev/null 2>&1 &
    _p=$! _i=0
    while [ $_i -lt 50 ]; do
        probe_listening "$1" "$port" && probe_alive $_p && { echo $_p > "$(pidf "$1")"; return 0; }
        probe_alive $_p || break
        sleep 0.1; _i=$((_i + 1))
    done
    kill $_p 2>/dev/null; wait $_p 2>/dev/null; rm -f "$(pidf "$1")"
    return 1
}
# keep ADDR: a server on ADDR unless one is up; what happened is told once
# per address (W holds the addresses already warned about)
W=
keep() {
    up "$1" && return 0
    if serve "$1"; then say "page on http://$1:$port/"; W=$(echo "$W" | sed "s/ $1 / /")
    else case "$W" in *" $1 "*) ;; *) say "cannot listen on $1:$port (trying again)"; W="$W $1 " ;; esac; fi
}
keep "$RESCUE"
( lan=
  while :; do
      keep "$RESCUE"
      a=$(probe_if_addr "$LANIF"); [ "$a" = "$RESCUE" ] && a=
      if [ "$a" != "$lan" ]; then [ -n "$lan" ] && down "$lan"; lan=$a; fi
      [ -n "$lan" ] && keep "$lan"
      sleep "${PROBE_WATCH:-5}"
  done ) </dev/null >/dev/null 2>&1 &
echo $! > "$RUN/watch.pid"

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
  "$V90NV" where > "$WHERE.new" 2>/dev/null && mv "$WHERE.new" "$WHERE" ) </dev/null >/dev/null 2>&1 &
echo $! > "$RUN/confirm.pid"
exit 0
