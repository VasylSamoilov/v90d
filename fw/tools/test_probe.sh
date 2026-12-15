#!/bin/sh
# The probe of an HT802 on the DVF9919 (fw/probe): when it runs at all,
# what its page gives, when it confirms a start, and "Back to the stock
# firmware" handed to the flash tool. Last, the whole of it behind a real
# busybox httpd on a loopback port.
#   tools/test_probe.sh [SHELL]     (default sh; give "busybox sh" too)
#   BUSYBOX=...  the busybox whose httpd and wget serve the last part
#                (default: busybox on the PATH; that part is skipped
#                without one)
SH=${1:-sh}; here=$(cd "$(dirname "$0")" && pwd); fw=$(dirname "$here"); P=$fw/probe
d=$(mktemp -d); fail=0; n=0
ok() { n=$((n+1)); if ! eval "$1"; then echo "  FAIL: $1"; fail=$((fail+1)); fi; }
lib() { $SH -c ". $P/probelib.sh; $1"; }
BB=${BUSYBOX:-busybox}

# --- a box: device tree, where, settings, flash
mkdir -p $d/dt $d/run $d/www
printf 'grandstream,ht802\0dspg,dvf9919\0dspg,dvf99\0' > $d/dt/compatible
w19() { printf 'scheme=loader\nset=B\nboard=9610003730A known\ntried=no\ncore=0x0b0000\nunconfirmed=1\nstock=A good\n' > $d/where; }
w19

# --- is it the probe's start?
wanted() { lib "probe_wanted $d/dt $d/where ${1:-$d/noline}"; }
ok "wanted"
ok "! wanted /dev/null"                              # a line device (any character device): the daemon's start
printf 'grandstream,ht802\0dspg,dvf9918\0dspg,dvf99\0' > $d/dt/compatible
ok "! wanted"                                        # the DVF9918's tree
printf 'dspg,dvf99190\0' > $d/dt/compatible
ok "! wanted"                                        # whole entries only
rm $d/dt/compatible; ok "! wanted"
printf 'grandstream,ht802\0dspg,dvf9919\0dspg,dvf99\0' > $d/dt/compatible
printf 'scheme=loader\nboard=9610003725A known\n' > $d/where
ok "! wanted"                                        # another board
printf 'scheme=loader\nboard=9610003730AB not known\n' > $d/where
ok "! wanted"
rm $d/where; ok "! wanted"
w19

# --- the network, or the box itself?
for a in 192.168.1.9 '[::ffff:192.168.1.9]' '[fe80::1]' 10.0.0.1; do ok "lib \"probe_remote '$a'\""; done
for a in 127.0.0.1 127.1.2.3 '[::1]' '[::ffff:127.0.0.1]' ''; do ok "! lib \"probe_remote '$a'\""; done

# --- a POST from the box's own page?
site() { env -u HTTP_ORIGIN -u HTTP_REFERER -u HTTP_HOST "$@" $SH -c ". $P/probelib.sh; probe_same_site"; }
ok "site"                                            # neither header: let through
ok "site HTTP_HOST=10.1.1.5 HTTP_ORIGIN=http://10.1.1.5"
ok "site HTTP_HOST=10.1.1.5:8080 HTTP_ORIGIN=http://10.1.1.5:8080"
ok "site HTTP_HOST=10.1.1.5 HTTP_REFERER=http://10.1.1.5/firmware/"
ok "! site HTTP_HOST=10.1.1.5 HTTP_ORIGIN=http://evil.example"
ok "! site HTTP_HOST=10.1.1.5 HTTP_REFERER=http://evil.example/10.1.1.5"
ok "! site HTTP_HOST=10.1.1.5 HTTP_ORIGIN=null"
ok "! site HTTP_ORIGIN=http://10.1.1.5"              # an origin and no host to hold it against
ok "! site HTTP_HOST=10.1.1.5 HTTP_ORIGIN=http://evil.example HTTP_REFERER=http://10.1.1.5/"   # the origin decides

# --- the whole chip's MTD device
printf 'dev:    size   erasesize  name\nmtd0: 01000000 00010000 "all"\nmtd1: 00010000 00010000 "v90d-conf"\n' > $d/mtd
ok "[ \"\$(lib 'probe_mtd $d/mtd')\" = /dev/mtd0 ]"
printf 'dev:    size   erasesize  name\nmtd3: 00010000 00010000 "v90d-conf"\nmtd12: 01000000 00010000 "all"\n' > $d/mtd
ok "[ \"\$(lib 'probe_mtd $d/mtd')\" = /dev/mtd12 ]"
printf 'dev:    size   erasesize  name\nmtd0: 00010000 00010000 "v90d-conf"\n' > $d/mtd
ok "[ -z \"\$(lib 'probe_mtd $d/mtd')\" ] && ! lib 'probe_mtd $d/mtd'"

# --- the factory device tree off the flash (0x8000, 16 KiB at most)
flash() {   # flash FILE [TREE]: 64 KiB of 0xFF with TREE at 0x8000
    head -c 65536 /dev/zero | tr '\0' '\377' > "$1"
    [ -n "$2" ] && dd if="$2" of="$1" bs=1024 seek=32 conv=notrunc 2>/dev/null
    return 0
}
if command -v dtc >/dev/null 2>&1; then
    printf '/dts-v1/;\n/ { model = "probe test"; slic { cs = <10>; }; };\n' | dtc -q -I dts -O dtb -o $d/t.dtb -
else
    # a header with totalsize 0x60 and room behind it (no dtc on this machine)
    printf '\320\015\376\355\000\000\000\140' > $d/t.dtb; head -c 88 /dev/zero >> $d/t.dtb
fi
flash $d/flash $d/t.dtb
lib "probe_tree $d/flash" > $d/out
ok "cmp -s $d/out $d/t.dtb"                          # exactly the tree, as long as its header says
flash $d/flash
lib "probe_tree $d/flash" > $d/out
ok "[ \$(wc -c < $d/out) -eq 16384 ]"                # no tree there: the 16 KiB as they are
printf '\320\015\376\355\000\000\100\001' > $d/big; head -c 100 /dev/zero >> $d/big
flash $d/flash $d/big
lib "probe_tree $d/flash" > $d/out
ok "[ \$(wc -c < $d/out) -eq 16384 ]"                # a header that says more than 16 KiB: not believed
printf '\320\015\376\355\000\000\000\010' > $d/small; head -c 100 /dev/zero >> $d/small
flash $d/flash $d/small
lib "probe_tree $d/flash" > $d/out
ok "[ \$(wc -c < $d/out) -eq 16384 ]"                # nor one that says less than a header
lib "probe_tree $d/nothing" > $d/out
ok "[ ! -s $d/out ]"

# --- values of the daemon's settings
cv() { lib "probe_conf_value $d/conf $1 $2"; }
ok "[ \"\$(lib 'probe_conf_value $fw/v90d.conf status port')\" = 80 ]"
ok "[ \"\$(lib 'probe_conf_value $fw/v90d.conf status admin_password')\" = admin ]"
cat > $d/conf <<'EOF'
# a comment = with an equals sign
[network]
port = 1
admin_password = wrong
[status]
; another comment
  admin_password   =  "a b\"c\\d\x41"
port=8080
listen = lan
[log]
EOF
ok "[ \"\$(cv status port)\" = 8080 ]"
ok "[ \"\$(cv network port)\" = 1 ]"
ok "[ \"\$(cv status admin_password)\" = 'a b\"c\\dA' ]"
cv status nothing >/dev/null; ok "[ $? -eq 3 ]"
lib "probe_conf_value $d/none status port" >/dev/null; ok "[ $? -eq 3 ]"
for v in 'a\b' 'a b' '"open' '"a"b' '"\q"' '"\x00"' '"\xg1"'; do
    printf '[status]\nadmin_password = %s\n' "$v" > $d/conf
    out=$(cv status admin_password); r=$?
    ok "[ $r -eq 1 ] && [ -z '$out' ]"               # what the daemon would refuse: not understood
done
printf '[status]\nadmin_password = ""\n' > $d/conf
out=$(cv status admin_password); r=$?
ok "[ $r -eq 0 ] && [ -z '$out' ]"                   # empty: no login, as on the daemon's pages

# --- the image: one more inittab line, and only with DVF9919=1
strip() { grep -v '^#' "$1" | grep -v '^::once:/etc/init.d/probe$'; }
ok "[ \"\$(strip $fw/inittab)\" = \"\$(strip $P/inittab)\" ]"
ok "grep -qx '::once:/etc/init.d/probe' $P/inittab"
ok "! grep -q probe $fw/inittab"
ok "grep -q 'mkinitramfs.sh \$(if \$(DEBUG),debug) \$(if \$(DVF9919),dvf9919)' $fw/Makefile"
if [ -x $fw/build/busybox-1.36.1/busybox ] && [ -f $fw/build/v90d.bbs.gz ] && [ -f $fw/../arch/build/v90arch-arm ] && [ -f $fw/build/vpn/openvpn ]; then
    $fw/mkinitramfs.sh > $d/l0; $fw/mkinitramfs.sh dvf9919 > $d/l19; $fw/mkinitramfs.sh debug dvf9919 > $d/l19d
    ok "! grep -q probe $d/l0"                       # without the flag: nothing of it
    ok "grep -q '^file /etc/inittab $fw/inittab ' $d/l0"
    ok "grep -q '^file /etc/inittab $P/inittab ' $d/l19"
    ok "[ \$(grep -c '^file /etc/probe/www/cgi-bin/' $d/l19) -eq 5 ]"
    ok "grep -q '^file /etc/init.d/probe $P/probe.sh 755 ' $d/l19"
    ok "grep -q '^dir /etc/probe/www/firmware ' $d/l19"
    ok "[ \"\$(grep -v -e probe -e inittab $d/l0)\" = \"\$(grep -v -e probe -e inittab $d/l19)\" ]"   # the rest the same
    ok "grep -q debug.note $d/l19d && grep -q probe.sh $d/l19d"
    for f in $(sed -n 's/^file [^ ]* \([^ ]*probe[^ ]*\) .*/\1/p' $d/l19); do ok "[ -f $f ]"; done
    ok "! $fw/mkinitramfs.sh dvf9918 >/dev/null 2>&1"   # an unknown word is an error, not ignored
else
    echo "  (the image list is not checked: build busybox, the bbs list, v90arch and OpenVPN first)"
fi

# --- the pages, run as busybox httpd runs them
mkdir -p $d/run
cgi() { (cd $P/www/cgi-bin && env PROBE_LIB=$P/probelib.sh PROBE_RUN=$d/run PROBE_WHERE=$d/where "$@"); }
cgi REMOTE_ADDR=127.0.0.1 $SH ./index.cgi > $d/page
ok "grep -q 'v90d on this HT802 (DVF9919): probe' $d/page"
ok "[ ! -e $d/run/seen ]"                             # the box itself: not the network
ok "grep -q 'action=\"/cgi-bin/stock\"' $d/page"     # started by the loader: the way back is offered
ok "grep -q 'not confirmed yet (starts nobody confirmed: 1 of 3)' $d/page"
ok "head -n 1 $d/page | grep -q '^Content-Type: text/html'"
cgi REMOTE_ADDR='[::ffff:192.168.1.9]' $SH ./index.cgi > $d/page
ok "[ \"\$(cat $d/run/seen)\" = '[::ffff:192.168.1.9]' ]"
ok "grep -q 'the page went to \[::ffff:192.168.1.9\]' $d/page"
cgi REMOTE_ADDR=10.9.9.9 $SH ./index.cgi > /dev/null
ok "[ \"\$(cat $d/run/seen)\" = '[::ffff:192.168.1.9]' ]"   # the first address stays
printf 'scheme=none\nboard=9610003730A<b> known\n' > $d/where
cgi REMOTE_ADDR=127.0.0.1 $SH ./index.cgi > $d/page
ok "! grep -q 'action=\"/cgi-bin/stock\"' $d/page"   # not started by the loader: nothing to go back from
ok "grep -q '9610003730A&lt;b&gt; known' $d/page && ! grep -q '730A<b>' $d/page"
w19; rm -f $d/run/seen

flash $d/flash $d/t.dtb
cgi PROBE_MTD=$d/flash $SH ./tree > $d/resp
ok "grep -q 'filename=\"ht802-9610003730A-factory.dtb\"' $d/resp"
ok "grep -q \"^Content-Length: \$(wc -c < $d/t.dtb | tr -d ' ')\" $d/resp"
sed '1,/^\r$/d' $d/resp > $d/body
ok "cmp -s $d/body $d/t.dtb"
cgi PROBE_MTD=$d/nothing $SH ./tree > $d/resp
ok "grep -q '^Status: 500' $d/resp"
ok "[ -z \"\$(ls $d/run)\" ]"                         # nothing left behind
cgi PROBE_DMESG='echo kernel says hello' $SH ./log > $d/resp
ok "grep -q '^kernel says hello' $d/resp && grep -q 'kernel-log.txt' $d/resp"
mkdir -p $d/root/proc; echo 'Linux version 6.6.63' > $d/root/proc/version
cgi PROBE_ROOT=$d/root PROBE_IFCONFIG=true $SH ./facts > $d/resp
ok "grep -q '^Linux version 6.6.63' $d/resp && grep -q '^board=9610003730A known' $d/resp"

# "Back to the stock firmware": the flash tool gets the form, as from the daemon
cat > $d/v90nv <<EOF
#!/bin/sh
echo "\$*" >> $d/v90nv.calls
if [ "\$1" = serve-stock ]; then body=\$(head -c "\$2"); echo "\$body" > $d/v90nv.body
    printf 'HTTP/1.0 200 OK\r\nContent-Type: text/plain\r\n\r\nto stock\n'; fi
[ "\$1" = where ] && printf 'scheme=loader\nset=B\nboard=9610003730A known\ntried=no\nunconfirmed=0\nstock=A good\n'
exit 0
EOF
chmod 755 $d/v90nv
post() { printf 'confirm=stock' | cgi V90NV=$d/v90nv REQUEST_METHOD=POST CONTENT_LENGTH=13 "$@" $SH ./stock; }
post HTTP_HOST=10.1.1.5 HTTP_ORIGIN=http://10.1.1.5 > $d/resp
ok "[ \"\$(cat $d/v90nv.calls)\" = 'serve-stock 13' ] && [ \"\$(cat $d/v90nv.body)\" = confirm=stock ]"
ok "head -n 1 $d/resp | grep -q '^HTTP/1.0 200'"
rm -f $d/v90nv.calls
post HTTP_HOST=10.1.1.5 HTTP_ORIGIN=http://evil.example > $d/resp
ok "[ ! -e $d/v90nv.calls ] && grep -q '^Status: 403' $d/resp"     # from another site: not handed over
printf '' | cgi V90NV=$d/v90nv REQUEST_METHOD=GET $SH ./stock > $d/resp
ok "[ ! -e $d/v90nv.calls ] && grep -q '^Status: 405' $d/resp"
printf 'x' | cgi V90NV=$d/v90nv REQUEST_METHOD=POST CONTENT_LENGTH='1;reboot' $SH ./stock > $d/resp
ok "[ ! -e $d/v90nv.calls ] && grep -q '^Status: 400' $d/resp"

# --- the start script
cat > $d/httpd <<EOF
#!/bin/sh
if [ "\$1" = -m ]; then echo "\\\$1\\\$salt\\\$hash-of-\$2"; exit 0; fi
echo "\$*" > $d/httpd.args
[ -f $d/httpd.fails ] && exit 1
exit 0
EOF
chmod 755 $d/httpd
stop() { [ -f $d/run/confirm.pid ] && kill $(cat $d/run/confirm.pid) 2>/dev/null; rm -f $d/run/confirm.pid; }
start() {   # start [VAR=value...]: the probe's start script against this box
    stop; rm -rf $d/run $d/httpd.args $d/v90nv.calls; : > $d/kmsg
    env PROBE_LIB=$P/probelib.sh PROBE_DT=$d/dt PROBE_WHERE=$d/where PROBE_CONF=$d/conf PROBE_RUN=$d/run \
        PROBE_WWW=$P/www PROBE_HTTPD=$d/httpd V90NV=$d/v90nv PROBE_LINE=$d/noline PROBE_KMSG=$d/kmsg \
        PROBE_CMDLINE=$d/cmdline PROBE_DELAY=0 PROBE_POLL=0.1 "$@" $SH $P/probe.sh
}
waitfor() { i=0; while [ $i -lt 50 ]; do eval "$1" && return 0; sleep 0.1; i=$((i+1)); done; return 1; }
cp $fw/v90d.conf $d/conf; echo 'console=ttyS0,115200' > $d/cmdline

printf 'grandstream,ht802\0dspg,dvf9918\0dspg,dvf99\0' > $d/dt/compatible
start; ok "[ $? -eq 0 ] && [ ! -e $d/httpd.args ] && [ ! -e $d/run ] && [ ! -s $d/kmsg ]"   # any other box: nothing at all
printf 'grandstream,ht802\0dspg,dvf9919\0dspg,dvf99\0' > $d/dt/compatible
start PROBE_LINE=/dev/null; ok "[ ! -e $d/httpd.args ] && [ ! -e $d/run ]"      # a line: the daemon's start

start
ok "[ \"\$(cat $d/httpd.args)\" = '-p 80 -h $P/www -c $d/run/httpd.conf -r v90d' ]"
ok "[ \"\$(cat $d/run/httpd.conf)\" = '/:admin:\$1\$salt\$hash-of-admin' ]"     # the daemon's login, hashed
ok "[ \$(stat -c %a $d/run) = 700 ] && [ \$(stat -c %a $d/run/httpd.conf) = 600 ]"
sleep 0.5
ok "[ ! -e $d/v90nv.calls ]"                         # nobody has had the page: no confirm
cgi REMOTE_ADDR=127.0.0.1 $SH ./index.cgi > /dev/null; sleep 0.3
ok "[ ! -e $d/v90nv.calls ]"                         # the box itself does not count
cgi REMOTE_ADDR=192.168.1.9 $SH ./index.cgi > /dev/null
ok "waitfor '[ -s $d/v90nv.calls ]' && [ \"\$(head -n 1 $d/v90nv.calls)\" = confirm ]"
ok "waitfor 'grep -q \"start confirmed: the page went to 192.168.1.9\" $d/kmsg'"
ok "waitfor 'grep -qx where $d/v90nv.calls'"         # where is read again for the page

printf '[status]\nport = 8080\nadmin_password = ""\n' > $d/conf
start
ok "grep -q '^-p 8080 ' $d/httpd.args && [ ! -s $d/run/httpd.conf ]"            # no password: no login
printf '[status]\nport = 99999\n' > $d/conf
start; ok "grep -q '^-p 80 ' $d/httpd.args && [ ! -s $d/run/httpd.conf ]"
printf '[status]\nadmin_password = "\\q"\n' > $d/conf
start; ok "[ ! -e $d/httpd.args ] && grep -q 'not understood' $d/kmsg"          # never open pages by mistake
cp $fw/v90d.conf $d/conf

: > $d/httpd.fails
start; sleep 0.3; cgi REMOTE_ADDR=192.168.1.9 $SH ./index.cgi > /dev/null 2>&1; sleep 0.3
ok "[ ! -e $d/v90nv.calls ] && grep -q 'did not start' $d/kmsg"
rm -f $d/httpd.fails

printf 'scheme=none\nboard=9610003730A known\n' > $d/where
start; mkdir -p $d/run; echo 192.168.1.9 > $d/run/seen; sleep 0.5
ok "[ -e $d/httpd.args ] && [ ! -e $d/v90nv.calls ] && grep -q 'nothing to confirm' $d/kmsg"
w19; echo 'console=ttyS0 v90d.noflash' > $d/cmdline
start; mkdir -p $d/run; echo 192.168.1.9 > $d/run/seen; sleep 0.5
ok "[ -e $d/httpd.args ] && [ ! -e $d/v90nv.calls ]"     # bring-up: no flash writes
echo 'console=ttyS0,115200' > $d/cmdline

# --- all of it behind a real busybox httpd and wget, on loopback
if command -v "${BB%% *}" >/dev/null 2>&1 && $BB httpd --help 2>&1 | grep -q 'httpd \[' && $BB wget --help >/dev/null 2>&1; then
    port=$((20000 + $$ % 20000))
    cat > $d/bbhttpd <<EOF
#!/bin/sh
if [ "\$1" = -m ]; then exec $BB httpd "\$@"; fi
$BB httpd -f "\$@" & echo \$! > $d/httpd.pid
sleep 0.5; kill -0 \$! 2>/dev/null
EOF
    chmod 755 $d/bbhttpd
    rm -rf $d/w; cp -r $P/www $d/w; mkdir -p $d/w/firmware
    printf '[status]\nport = %s\nadmin_password = "pa:ss\\\\w"\n' $port > $d/conf
    start PROBE_HTTPD=$d/bbhttpd PROBE_WWW=$d/w PROBE_MTD=$d/flash
    u=http://127.0.0.1:$port
    good="Authorization: Basic $(printf '%s' 'admin:pa:ss\w' | base64)"
    bad="Authorization: Basic $(printf '%s' 'admin:admin' | base64)"
    wg() { $BB wget -q -T 5 "$@" 2>/dev/null; }
    ok "! wg -O $d/g0 $u/"                                                 # no login: refused
    ok "! wg -O $d/g0 --header '$bad' $u/"
    ok "wg -O $d/g1 --header '$good' $u/ && grep -q 'probe</title>' $d/g1"
    ok "wg -O $d/g2 --header '$good' $u/firmware && grep -q 'probe</title>' $d/g2"
    ok "[ ! -e $d/run/seen ]"                                               # loopback
    ok "wg -O $d/g3 --header '$good' $u/cgi-bin/tree && cmp -s $d/g3 $d/t.dtb"
    ok "wg -O $d/g6 --header '$good' $u/cgi-bin/facts && grep -q '^board=9610003730A known' $d/g6"
    rm -f $d/v90nv.calls $d/v90nv.body
    ok "wg -O $d/g4 --header '$good' --post-data confirm=stock $u/cgi-bin/stock && grep -q 'to stock' $d/g4"
    ok "[ \"\$(cat $d/v90nv.body)\" = confirm=stock ]"
    rm -f $d/v90nv.calls
    ok "! wg -O $d/g5 --header '$good' --header 'Origin: http://evil.example' --post-data confirm=stock $u/cgi-bin/stock"
    ok "[ ! -e $d/v90nv.calls ]"
    ok "! wg -O $d/g7 --post-data confirm=stock $u/cgi-bin/stock && [ ! -e $d/v90nv.calls ]"   # no login: not even the button
    kill $(cat $d/httpd.pid) 2>/dev/null
else
    echo "  (no busybox with httpd and wget: the part behind a real web server is skipped)"
fi

stop
rm -rf $d
echo "probe ($SH): $n checks, $fail failures"
[ $fail -eq 0 ]
