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
ok "! site HTTP_HOST=10.1.1.5"                      # neither header: refused, as by the daemon
ok "! site"
ok "site HTTP_HOST=10.1.1.5 HTTP_ORIGIN=http://10.1.1.5"
ok "site HTTP_HOST=[FE80::1]:80 HTTP_ORIGIN=HTTP://[fe80::1]:80"   # apart from case
ok "site HTTP_HOST=[fe80::a] HTTP_REFERER=Http://[FE80::A]/x?y"
ok "site HTTP_HOST=10.1.1.5 HTTP_REFERER=http://10.1.1.5?q"
ok "site HTTP_HOST=10.1.1.5 HTTP_REFERER=http://10.1.1.5#f"
ok "! site HTTP_HOST=10.1.1.5 HTTP_ORIGIN= HTTP_REFERER=http://10.1.1.5/"  # an Origin, even empty, decides
ok "! site HTTP_HOST=10.1.1.5 HTTP_ORIGIN=http://10.1.1.5/"         # an Origin is the host and nothing more
ok "! site HTTP_HOST=10.1.1.5 HTTP_ORIGIN=http://10.1.1.5:80"
ok "! site HTTP_HOST=10.1.1.5 HTTP_REFERER=10.1.1.5/"               # a Referer needs its scheme
ok "! site HTTP_HOST=10.1.1.5 HTTP_REFERER=h-1://10.1.1.5/"         # of letters
ok "! site HTTP_HOST=10.1.1.5 HTTP_REFERER=http://10.1.1.5.evil.example/"
ok "! site HTTP_HOST= HTTP_ORIGIN=http://"
ok "site HTTP_HOST=10.1.1.5:8080 HTTP_ORIGIN=http://10.1.1.5:8080"
ok "site HTTP_HOST=10.1.1.5 HTTP_REFERER=http://10.1.1.5/firmware/"
ok "! site HTTP_HOST=10.1.1.5 HTTP_ORIGIN=http://evil.example"
ok "! site HTTP_HOST=10.1.1.5 HTTP_REFERER=http://evil.example/10.1.1.5"
ok "! site HTTP_HOST=10.1.1.5 HTTP_ORIGIN=null"
ok "! site HTTP_ORIGIN=http://10.1.1.5"              # an origin and no host to hold it against
ok "! site HTTP_HOST=10.1.1.5 HTTP_ORIGIN=http://evil.example HTTP_REFERER=http://10.1.1.5/"   # the origin decides

# --- sent to the box by its address (DNS rebinding)?
byaddr() { env -u HTTP_HOST "$@" $SH -c ". $P/probelib.sh; probe_host_is_address"; }
for h in 192.168.1.2 192.168.1.2:80 169.254.90.1:8080 1.2.3.4 '[::1]' '[fe80::1]:80' '[::ffff:192.168.1.2]' '[FE80::A]'; do
    ok "byaddr HTTP_HOST='$h'"
done
for h in '' evil.example evil.example:80 192.168.1.2.evil.example 192.168.1 1.2.3.4.5 1234.1.1.1 192.168.1.2: \
         '192.168.1.2:8a' ':80' '[::1' '::1' '[fe80::1%eth0]' '[1.2.3.4]' 'a.1.2.3' '192.168.1.2 ' "$(printf '1.2.3.4\n5.6.7.8')"; do
    ok "! byaddr HTTP_HOST='$h'"
done
ok "! byaddr"                                        # no Host at all

# --- the whole chip's MTD device
printf 'dev:    size   erasesize  name\nmtd0: 01000000 00010000 "all"\nmtd1: 00010000 00010000 "v90d-conf"\n' > $d/mtd
ok "[ \"\$(lib 'probe_mtd $d/mtd')\" = /dev/mtd0 ]"
printf 'dev:    size   erasesize  name\nmtd3: 00010000 00010000 "v90d-conf"\nmtd12: 01000000 00010000 "all"\n' > $d/mtd
ok "[ \"\$(lib 'probe_mtd $d/mtd')\" = /dev/mtd12 ]"
printf 'dev:    size   erasesize  name\nmtd0: 00010000 00010000 "v90d-conf"\n' > $d/mtd
ok "[ -z \"\$(lib 'probe_mtd $d/mtd')\" ] && ! lib 'probe_mtd $d/mtd'"

# --- the factory device tree off the flash (0x8000, to the factory
# partition's end at 0x10000: 32 KiB at most)
flash() {   # flash FILE [TREE]: 96 KiB of 0xFF with TREE at 0x8000
    head -c 98304 /dev/zero | tr '\0' '\377' > "$1"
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
ok "[ \$(wc -c < $d/out) -eq 32768 ]"                # no tree there: the 32 KiB as they are
dd if=$d/flash bs=1024 skip=32 count=32 2>/dev/null > $d/part
ok "cmp -s $d/out $d/part"                           # and those are flash 0x8000 to 0x10000
# the owner's tree (issue #115): its header says 18371, more than 16 KiB
printf '\320\015\376\355\000\000\107\303' > $d/big; head -c 18363 /dev/urandom >> $d/big
flash $d/flash $d/big
lib "probe_tree $d/flash" > $d/out
ok "cmp -s $d/out $d/big"                            # all of it
printf '\320\015\376\355\000\000\200\001' > $d/huge; head -c 100 /dev/zero >> $d/huge
flash $d/flash $d/huge
lib "probe_tree $d/flash" > $d/out
ok "[ \$(wc -c < $d/out) -eq 32768 ]"                # a header that says more than the partition: not believed
printf '\320\015\376\355\000\000\000\010' > $d/small; head -c 100 /dev/zero >> $d/small
flash $d/flash $d/small
lib "probe_tree $d/flash" > $d/out
ok "[ \$(wc -c < $d/out) -eq 32768 ]"                # nor one that says less than a header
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
ok "[ $r -eq 0 ] && [ -z '$out' ]"                   # empty (the probe then asks the factory login)
cr() { lib "probe_conf_raw $d/conf $1 $2"; }
printf '[status]\n  listen  =  "lan" \nport = 080\n' > $d/conf
ok "[ \"\$(cr status listen)\" = '\"lan\"' ] && [ \"\$(cr status port)\" = 080 ]"   # as written: not unquoted
cr status admin_password >/dev/null; ok "[ $? -eq 3 ]"
ok "[ \"\$(lib 'probe_conf_raw $fw/v90d.conf status listen')\" = lan ]"

# --- the process and socket facts the start script goes by
printf '  sl  local_address rem_address   st\n   0: 015AFEA9:0050 00000000:0000 0A 0\n   1: 1401A8C0:1F90 00000000:0000 01 0\n' > $d/tcp
lst() { env PROBE_NETTCP=$d/tcp $SH -c ". $P/probelib.sh; probe_listening $1 $2"; }
ok "lst 169.254.90.1 80"
ok "! lst 169.254.90.1 8080 && ! lst 169.254.90.2 80 && ! lst 0.0.0.0 80"
ok "! lst 192.168.1.20 8080"                          # that socket is not listening
ok "! lst '' 80 && ! lst 1.2.3 80"
ok "lib 'probe_alive \$\$'"
sleep 0 & z=$!; wait $z
ok "! lib 'probe_alive $z' && ! lib 'probe_alive 999999999'"
( sleep 0 & echo $! > $d/zpid; exec sleep 2 ) & sleep 0.5
ok "kill -0 \$(cat $d/zpid) && ! lib \"probe_alive \$(cat $d/zpid)\""   # ended, not waited for: not running
printf '#!/bin/sh\nprintf "eth0  Link encap:Ethernet\\n      inet addr:192.168.1.20  Bcast:192.168.1.255\\n"\n' > $d/ifc1
printf '#!/bin/sh\nprintf "eth0: flags=4163\\n        inet 10.0.0.7  netmask 255.0.0.0\\n"\n' > $d/ifc2
printf '#!/bin/sh\nprintf "eth0  Link encap:Ethernet\\n      inet6 addr: fe80::1/64\\n"\n' > $d/ifc3
chmod 755 $d/ifc1 $d/ifc2 $d/ifc3
ok "[ \"\$(env PROBE_IFCONFIG=$d/ifc1 $SH -c '. $P/probelib.sh; probe_if_addr eth0')\" = 192.168.1.20 ]"   # busybox
ok "[ \"\$(env PROBE_IFCONFIG=$d/ifc2 $SH -c '. $P/probelib.sh; probe_if_addr eth0')\" = 10.0.0.7 ]"       # net-tools
ok "[ -z \"\$(env PROBE_IFCONFIG=$d/ifc3 $SH -c '. $P/probelib.sh; probe_if_addr eth0')\" ]"              # no IPv4 address yet

# --- the image: one more inittab line, and only with DVF9919=1
strip() { grep -v '^#' "$1" | grep -v -e '^::once:/etc/init.d/probe$' -e '^ttyS0::respawn:/etc/init.d/probe console$'; }
ok "[ \"\$(strip $fw/inittab)\" = \"\$(strip $P/inittab)\" ]"
ok "grep -qx '::once:/etc/init.d/probe' $P/inittab"
ok "grep -qx 'ttyS0::respawn:/etc/init.d/probe console' $P/inittab"   # the serial port's shell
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
cgi() { (cd $P/www/cgi-bin && env -u HTTP_ORIGIN -u HTTP_REFERER PROBE_LIB=$P/probelib.sh PROBE_RUN=$d/run PROBE_WHERE=$d/where HTTP_HOST=10.1.1.5 "$@"); }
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

# every page, on a name instead of an address (DNS rebinding): 403 and nothing else
rm -f $d/run/seen
for h in evil.example 10.1.1.5.evil.example ''; do
    for c in index.cgi tree log facts; do
        cgi HTTP_HOST="$h" REMOTE_ADDR=192.168.1.9 PROBE_MTD=$d/flash PROBE_DMESG='echo kernel says hello' \
            PROBE_ROOT=$d/root PROBE_IFCONFIG=true $SH ./$c > $d/resp
        ok "head -n 1 $d/resp | grep -q '^Status: 403' && ! grep -q -e 'probe</title>' -e hello -e 'Linux version' $d/resp && [ \$(wc -c < $d/resp) -lt 300 ]"
    done
done
ok "[ ! -e $d/run/seen ]"                             # nor does it count as the page gone to the network
cgi HTTP_HOST='[fe80::1]:80' REMOTE_ADDR=127.0.0.1 $SH ./index.cgi > $d/page
ok "grep -q 'probe</title>' $d/page"                  # an IPv6 address will do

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
post HTTP_HOST=10.1.1.5 > $d/resp
ok "[ ! -e $d/v90nv.calls ] && grep -q '^Status: 403' $d/resp"     # says nowhere where it comes from: refused
post HTTP_HOST=10.1.1.5 HTTP_REFERER=http://10.1.1.5/ > $d/resp
ok "[ -e $d/v90nv.calls ]"; rm -f $d/v90nv.calls                   # a Referer stands in for the Origin
post HTTP_HOST=evil.example HTTP_ORIGIN=http://evil.example > $d/resp
ok "[ ! -e $d/v90nv.calls ] && grep -q '^Status: 403' $d/resp"     # same site, but a rebound name
printf '' | cgi V90NV=$d/v90nv REQUEST_METHOD=GET $SH ./stock > $d/resp
ok "[ ! -e $d/v90nv.calls ] && grep -q '^Status: 405' $d/resp"
printf 'x' | cgi V90NV=$d/v90nv REQUEST_METHOD=POST CONTENT_LENGTH='1;reboot' HTTP_ORIGIN=http://10.1.1.5 $SH ./stock > $d/resp
ok "[ ! -e $d/v90nv.calls ] && grep -q '^Status: 400' $d/resp"

# --- the start script
# A web server that says it listens where it is told (in $d/tcp, read as
# /proc/net/tcp) and runs until it is stopped.
cat > $d/httpd <<EOF
#!/bin/sh
if [ "\$1" = -m ]; then echo "\\\$1\\\$salt\\\$hash-of-\$2"; exit 0; fi
echo "\$*" >> $d/httpd.args
[ -f $d/httpd.fails ] && exit 1
echo "\$3" | awk -F'[.:]' '{ printf "   0: %02X%02X%02X%02X:%04X 00000000:0000 0A\n", \$4, \$3, \$2, \$1, \$5 }' >> $d/tcp
while :; do sleep 1; done
EOF
chmod 755 $d/httpd
cat > $d/ifconfig <<EOF
#!/bin/sh
[ -s $d/lanaddr ] && printf 'eth0  Link encap:Ethernet\n      inet addr:%s  Bcast:0.0.0.0\n' "\$(cat $d/lanaddr)"
exit 0
EOF
chmod 755 $d/ifconfig
stop() {    # everything a start left running
    for f in $d/run/confirm.pid $d/run/watch.pid; do [ -f $f ] && kill $(cat $f) 2>/dev/null; done
    sleep 0.1
    for f in $d/run/httpd.*.pid; do [ -f "$f" ] && kill $(cat "$f") 2>/dev/null; done
    pkill -f "$d/httpd" 2>/dev/null
    rm -f $d/run/*.pid
    return 0
}
start() {   # start [VAR=value...]: the probe's start script against this box
    stop; rm -rf $d/run $d/httpd.args $d/v90nv.calls $d/console; : > $d/kmsg; : > $d/tcp; echo 4 > $d/printk
    env PROBE_LIB=$P/probelib.sh PROBE_DT=$d/dt PROBE_WHERE=$d/where PROBE_CONF=$d/conf PROBE_RUN=$d/run \
        PROBE_WWW=$P/www PROBE_HTTPD=$d/httpd V90NV=$d/v90nv PROBE_LINE=$d/noline PROBE_KMSG=$d/kmsg \
        PROBE_CMDLINE=$d/cmdline PROBE_DELAY=0 PROBE_POLL=0.1 PROBE_NETTCP=$d/tcp PROBE_IFCONFIG=$d/ifconfig \
        PROBE_WATCH=0.2 PROBE_CONSOLE=$d/console PROBE_PRINTK=$d/printk PROBE_PACE=0 PROBE_MTD=$d/flash \
        PROBE_DMESG='echo kernel says hello' PROBE_ROOT=$d/root "$@" $SH $P/probe.sh
}
waitfor() { i=0; while [ $i -lt 50 ]; do eval "$1" && return 0; sleep 0.1; i=$((i+1)); done; return 1; }
srv() { echo "-f -p $1 -h $P/www -c $d/run/httpd.conf -r v90d"; }   # the arguments of a server on $1
cp $fw/v90d.conf $d/conf; echo 'console=ttyS0,115200' > $d/cmdline; : > $d/lanaddr

printf 'grandstream,ht802\0dspg,dvf9918\0dspg,dvf99\0' > $d/dt/compatible
start; ok "[ $? -eq 0 ] && [ ! -e $d/httpd.args ] && [ ! -e $d/run ] && [ ! -s $d/kmsg ]"   # any other box: nothing at all
ok "[ ! -e $d/console ] && [ \"\$(cat $d/printk)\" = 4 ]"     # not a word on its serial port, its console as quiet
printf 'grandstream,ht802\0dspg,dvf9919\0dspg,dvf99\0' > $d/dt/compatible
start PROBE_LINE=/dev/null; ok "[ ! -e $d/httpd.args ] && [ ! -e $d/run ] && [ ! -e $d/console ]"   # a line: the daemon's start

# where the daemon listens: the rescue address at once, the LAN port's own
# address once it has one, never every address
start
ok "[ \"\$(head -n 1 $d/httpd.args)\" = \"\$(srv 169.254.90.1:80)\" ]"
cp $d/console $d/capture

# the serial dump, out before the page: whether or not the network works,
# the same three files on the serial port, and then the console's kernel
# messages back (no line, no calls to keep quiet for)
ok "[ \"\$(head -n 1 $d/capture | cut -c1-16)\" = 'v90d-dump START:' ] && [ \"\$(tail -n 1 $d/capture)\" = 'v90d-dump DONE' ]"
ok "[ \$(grep -c '^v90d-dump BEGIN ht802-9610003730A-' $d/capture) -eq 3 ] && [ \$(grep -c '^v90d-dump END ' $d/capture) -eq 3 ]"
ok "grep -qx \"v90d-dump BEGIN ht802-9610003730A-factory.dtb \$(wc -c < $d/t.dtb | tr -d ' ') \$(sha256sum < $d/t.dtb | cut -d' ' -f1)\" $d/capture"
ok "! awk 'length(\$0) > 76 && !/^v90d-dump/' $d/capture | grep -q ."   # base64 in lines of 76
ok "[ -e $d/run/dumped ] && [ \"\$(cat $d/printk)\" = 7 ]"
ok "[ -z \"\$(ls $d/run | grep '^d\\.')\" ]"                    # its files gone again
dec() { python3 $here/probedump.py "$@" > $d/dec.out 2>&1; }
rm -rf $d/dec; dec $d/capture $d/dec; ok "[ $? -eq 0 ]"
ok "cmp -s $d/dec/ht802-9610003730A-factory.dtb $d/t.dtb"
ok "[ \"\$(cat $d/dec/ht802-9610003730A-kernel-log.txt)\" = 'kernel says hello' ]"
ok "grep -q '^board=9610003730A known' $d/dec/ht802-9610003730A-facts.txt && grep -q '^Linux version 6.6.63' $d/dec/ht802-9610003730A-facts.txt"
# a kernel message in the middle of the dump, and a CR at every line end
awk '/BEGIN .*factory/ { print; print "[   12.345] stmmaceth eth0: Link is Up"; next } { print }' $d/capture | sed 's/$/\r/' > $d/cap2
rm -rf $d/dec; dec $d/cap2 $d/dec; ok "[ $? -eq 0 ] && cmp -s $d/dec/ht802-9610003730A-factory.dtb $d/t.dtb"
# one octet wrong: that file is not given as good, the others are
awk 'f == 1 && !d { d = 1; $0 = (substr($0, 1, 1) == "A" ? "B" : "A") substr($0, 2) } /BEGIN .*factory/ { f = 1 } { print }' $d/capture > $d/cap3
rm -rf $d/dec; dec $d/cap3 $d/dec; ok "[ $? -eq 1 ] && [ ! -e $d/dec/ht802-9610003730A-factory.dtb ] && [ -e $d/dec/ht802-9610003730A-factory.dtb.bad ]"
ok "grep -q 'factory.dtb: BAD' $d/dec.out && [ -e $d/dec/ht802-9610003730A-kernel-log.txt ]"
sed '/^v90d-dump END ht802-9610003730A-facts/,$d' $d/capture > $d/cap4   # the capture cut short
rm -rf $d/dec; dec $d/cap4 $d/dec; ok "[ $? -eq 1 ] && grep -q 'facts.txt: BAD' $d/dec.out"
printf 'v90d-dump BEGIN ../x 0 e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855\nv90d-dump END ../x\n' > $d/cap5
rm -rf $d/dec; dec $d/cap5 $d/dec; ok "[ $? -eq 1 ] && [ ! -e $d/x ] && [ ! -e $d/x.bad ]"   # no name that leaves the folder
: > $d/cap6; dec $d/cap6 $d/dec; ok "[ $? -eq 1 ]"   # nothing in it: not a success
ok "grep -q 'page on http://169.254.90.1:80/' $d/kmsg"
ok "[ \"\$(cat $d/run/httpd.conf)\" = '/:admin:\$1\$salt\$hash-of-admin' ]"     # the daemon's login, hashed
ok "[ \$(stat -c %a $d/run) = 700 ] && [ \$(stat -c %a $d/run/httpd.conf) = 600 ]"
ok "! grep -q -e '-p [0-9]*\$' -e '-p [0-9]* ' -e '-p 0.0.0.0' -e '-p \[' $d/httpd.args"   # no wildcard
echo 192.168.1.20 > $d/lanaddr                       # DHCP answers
ok "waitfor 'grep -qx -- \"\$(srv 192.168.1.20:80)\" $d/httpd.args' && waitfor 'grep -q \"page on http://192.168.1.20:80/\" $d/kmsg'"
ok "[ -f $d/run/httpd.192.168.1.20.pid ] && kill -0 \$(cat $d/run/httpd.192.168.1.20.pid)"
old=$(cat $d/run/httpd.192.168.1.20.pid)
echo 192.168.1.21 > $d/lanaddr                       # a new lease, a new address
ok "waitfor 'grep -qx -- \"\$(srv 192.168.1.21:80)\" $d/httpd.args'"
ok "waitfor '! kill -0 $old 2>/dev/null' && [ ! -e $d/run/httpd.192.168.1.20.pid ]"   # off the old one
kill $(cat $d/run/httpd.169.254.90.1.pid)            # a server that ends is started again
ok "waitfor '[ \$(grep -cx -- \"\$(srv 169.254.90.1:80)\" $d/httpd.args) -eq 2 ]'"
echo 169.254.90.1 > $d/lanaddr                       # only the rescue address: one server for it
sleep 0.6
ok "[ \$(grep -cx -- \"\$(srv 169.254.90.1:80)\" $d/httpd.args) -eq 2 ] && [ ! -e $d/run/httpd.192.168.1.21.pid ]"
: > $d/lanaddr

sleep 0.3
ok "[ ! -e $d/v90nv.calls ]"                         # nobody has had the page: no confirm
cgi REMOTE_ADDR=127.0.0.1 $SH ./index.cgi > /dev/null; sleep 0.3
ok "[ ! -e $d/v90nv.calls ]"                         # the box itself does not count
cgi REMOTE_ADDR=192.168.1.9 HTTP_HOST=evil.example $SH ./index.cgi > /dev/null; sleep 0.3
ok "[ ! -e $d/v90nv.calls ]"                         # nor a rebound name
cgi REMOTE_ADDR=192.168.1.9 $SH ./index.cgi > /dev/null
ok "waitfor '[ -s $d/v90nv.calls ]' && [ \"\$(head -n 1 $d/v90nv.calls)\" = confirm ]"
ok "waitfor 'grep -q \"start confirmed: the page went to 192.168.1.9\" $d/kmsg'"
ok "waitfor 'grep -qx where $d/v90nv.calls'"         # where is read again for the page

# the serial port's root shell (inittab: ttyS0::respawn:/etc/init.d/probe
# console), on this board only, once the dump is out; elsewhere it waits
# for ever without a word
con() { env PROBE_LIB=$P/probelib.sh PROBE_DT=$d/dt PROBE_WHERE=$d/where PROBE_RUN=$d/run PROBE_LINE=$d/noline \
        PROBE_IDLE='echo idle' PROBE_SHELL='echo shell' PROBE_DUMPWAIT=1 "$@" $SH $P/probe.sh console; }
echo | con > $d/con
ok "grep -q 'press Enter for a root shell' $d/con && [ \"\$(tail -n 1 $d/con)\" = shell ]"
ok "[ \"\$(echo | con PROBE_LINE=/dev/null)\" = idle ]"                      # a line: the daemon's box
printf 'grandstream,ht802\0dspg,dvf9918\0dspg,dvf99\0' > $d/dt/compatible
ok "[ \"\$(echo | con)\" = idle ]"                                            # a DVF9918: nothing
printf 'grandstream,ht802\0dspg,dvf9919\0dspg,dvf99\0' > $d/dt/compatible
ok "[ \"\$(con < /dev/null | tail -n 1)\" != shell ]"                          # no Enter, no shell
rm $d/run/dumped; t0=$(date +%s); echo | con > $d/con
ok "[ \$((\$(date +%s) - t0)) -ge 1 ] && [ \"\$(tail -n 1 $d/con)\" = shell ]"   # waits for the dump, not for ever
# the dump again, from that shell
rm -f $d/console
env PROBE_LIB=$P/probelib.sh PROBE_WHERE=$d/where PROBE_RUN=$d/run PROBE_CONSOLE=$d/console PROBE_PACE=0 \
    PROBE_MTD=$d/flash PROBE_DMESG='echo kernel says hello' PROBE_ROOT=$d/root PROBE_IFCONFIG=true $SH $P/probe.sh dump
rm -rf $d/dec; dec $d/console $d/dec; ok "[ $? -eq 0 ] && cmp -s $d/dec/ht802-9610003730A-factory.dtb $d/t.dtb"

# [status] listen, port and admin_password, as the daemon takes them
printf '[status]\nlisten = off\n' > $d/conf
start; ok "[ ! -e $d/httpd.args ] && [ ! -e $d/run/watch.pid ] && grep -q 'listen = off: no page' $d/kmsg"
for v in '"lan"' LAN 'lan x' on ''; do
    printf '[status]\nlisten = %s\n' "$v" > $d/conf
    start; ok "[ ! -e $d/httpd.args ] && grep -q 'listen is not lan or off' $d/kmsg"   # the daemon refuses it
done
printf '[network]\nlisten = off\n[status]\nport = 8080\nadmin_password = ""\n' > $d/conf
start                                                # listen not there: lan
ok "[ \"\$(head -n 1 $d/httpd.args)\" = \"\$(srv 169.254.90.1:8080)\" ]"
ok "[ \"\$(cat $d/run/httpd.conf)\" = '/:admin:\$1\$salt\$hash-of-admin' ]"     # no password: the factory login, never none
printf '[status]\nlisten =  lan \n' > $d/conf
start; ok "grep -qx -- \"\$(srv 169.254.90.1:80)\" $d/httpd.args && [ \"\$(cat $d/run/httpd.conf)\" = '/:admin:\$1\$salt\$hash-of-admin' ]"
for v in 99999 0 080 -80 '"80"' 8o ''; do
    printf '[status]\nport = %s\n' "$v" > $d/conf
    start; ok "[ ! -e $d/httpd.args ] && grep -q 'port is not a port' $d/kmsg"
done
printf '[status]\nport = 65535\nadmin_password = s3cret\n' > $d/conf
start; ok "grep -qx -- \"\$(srv 169.254.90.1:65535)\" $d/httpd.args && [ \"\$(cat $d/run/httpd.conf)\" = '/:admin:\$1\$salt\$hash-of-s3cret' ]"
printf '[status]\nadmin_password = "\\q"\n' > $d/conf
start; ok "[ ! -e $d/httpd.args ] && grep -q 'not understood' $d/kmsg"          # never open pages by mistake
cp $fw/v90d.conf $d/conf

: > $d/httpd.fails                                   # the address cannot be had
start PROBE_WATCH=0.1; sleep 0.8
ok "[ \$(grep -c . $d/httpd.args) -ge 3 ] && [ \$(grep -c 'cannot listen on 169.254.90.1:80' $d/kmsg) -eq 1 ]"   # tried again, told once
ok "[ ! -e $d/run/httpd.169.254.90.1.pid ]"
rm -f $d/httpd.fails
ok "waitfor 'grep -q \"page on http://169.254.90.1:80/\" $d/kmsg'"            # and then it can
stop; rm -f $d/run/seen

printf 'scheme=none\nboard=9610003730A known\n' > $d/where
start; mkdir -p $d/run; echo 192.168.1.9 > $d/run/seen; sleep 0.5
ok "[ -e $d/httpd.args ] && [ ! -e $d/v90nv.calls ] && grep -q 'nothing to confirm' $d/kmsg"
w19; echo 'console=ttyS0 v90d.noflash' > $d/cmdline
start; mkdir -p $d/run; echo 192.168.1.9 > $d/run/seen; sleep 0.5
ok "[ -e $d/httpd.args ] && [ ! -e $d/v90nv.calls ]"     # bring-up: no flash writes
echo 'console=ttyS0,115200' > $d/cmdline
stop

# --- all of it behind a real busybox httpd and wget, on loopback
if command -v "${BB%% *}" >/dev/null 2>&1 && $BB httpd --help 2>&1 | grep -q 'httpd \[' && $BB wget --help >/dev/null 2>&1; then
    port=$((20000 + $$ % 20000))
    printf '#!/bin/sh\nexec %s httpd "$@"\n' "$BB" > $d/bbhttpd
    chmod 755 $d/bbhttpd
    rm -rf $d/w; cp -r $P/www $d/w; mkdir -p $d/w/firmware
    real() {    # real [VAR=value...]: the start script with the real web server, on 127.0.0.1
        start PROBE_HTTPD=$d/bbhttpd PROBE_WWW=$d/w PROBE_MTD=$d/flash PROBE_RESCUE=127.0.0.1 \
            PROBE_NETTCP=/proc/net/tcp PROBE_WATCH=1 "$@"
    }
    printf '[status]\nport = %s\nadmin_password = "pa:ss\\\\w"\n' $port > $d/conf
    real
    u=http://127.0.0.1:$port
    good="Authorization: Basic $(printf '%s' 'admin:pa:ss\w' | base64)"
    bad="Authorization: Basic $(printf '%s' 'admin:admin' | base64)"
    here="Origin: http://127.0.0.1:$port"
    wg() { $BB wget -q -T 5 "$@" 2>/dev/null; }
    ok "grep -q 'page on http://127.0.0.1:$port/' $d/kmsg"
    ok "! wg -O $d/g0 $u/"                                                 # no login: refused
    ok "! wg -O $d/g0 --header '$bad' $u/"
    ok "wg -O $d/g1 --header '$good' $u/ && grep -q 'probe</title>' $d/g1"
    ok "! wg -O $d/g0 --header '$good' http://127.0.0.2:$port/"           # one address, not every one
    ok "! wg -O $d/g0 --header '$good' --header 'Host: evil.example' $u/"  # a rebound name: refused
    ok "! wg -O $d/g0 --header '$good' --header 'Host: evil.example:$port' $u/cgi-bin/tree"
    ok "wg -O $d/g2 --header '$good' $u/firmware && grep -q 'probe</title>' $d/g2"
    ok "[ ! -e $d/run/seen ]"                                               # loopback
    ok "wg -O $d/g3 --header '$good' $u/cgi-bin/tree && cmp -s $d/g3 $d/t.dtb"
    ok "wg -O $d/g6 --header '$good' $u/cgi-bin/facts && grep -q '^board=9610003730A known' $d/g6"
    rm -f $d/v90nv.calls $d/v90nv.body
    ok "wg -O $d/g4 --header '$good' --header '$here' --post-data confirm=stock $u/cgi-bin/stock && grep -q 'to stock' $d/g4"
    ok "[ \"\$(cat $d/v90nv.body)\" = confirm=stock ]"
    rm -f $d/v90nv.calls
    ok "! wg -O $d/g5 --header '$good' --header 'Origin: http://evil.example' --post-data confirm=stock $u/cgi-bin/stock"
    ok "! wg -O $d/g5 --header '$good' --post-data confirm=stock $u/cgi-bin/stock"     # no Origin, no Referer
    ok "[ ! -e $d/v90nv.calls ]"
    ok "! wg -O $d/g7 --header '$here' --post-data confirm=stock $u/cgi-bin/stock && [ ! -e $d/v90nv.calls ]"   # no login: not even the button
    printf '[status]\nport = %s\nadmin_password = ""\n' $port > $d/conf
    real                                                                    # no password set
    ok "! wg -O $d/g0 $u/"                                                 # still a login
    ok "wg -O $d/g8 --header '$bad' $u/ && grep -q 'probe</title>' $d/g8"   # the factory one, admin
    printf '[status]\nport = %s\nlisten = off\n' $port > $d/conf
    real
    ok "! wg -O $d/g0 --header '$bad' $u/"                                 # listen = off: nothing listens
    stop
else
    echo "  (no busybox with httpd and wget: the part behind a real web server is skipped)"
fi

stop
rm -rf $d
echo "probe ($SH): $n checks, $fail failures"
[ $fail -eq 0 ]
