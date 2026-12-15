# The probe of an HT802 on the DVF9919 (board 9610003730A, issue #115):
# what its start script (fw/probe/probe.sh) and its pages (fw/probe/*.cgi)
# share. Sourced; tested on the host by fw/tools/test_probe.sh. Only in an
# image built with DVF9919=1 (fw/mkinitramfs.sh). Ours; written for this
# image.

PROBE_BOARD=9610003730A

# Is this start the probe's?   probe_wanted DTBASE WHEREFILE LINEDEV
# Only under the device tree that our DVF9919 loader puts in place of the
# HT802's (compatible "dspg,dvf9919": no DVF9918 box is ever started with
# it), only on the board it was built for, and only while there is no
# telephone line: once a line driver gives one, the daemon's start (fw/rcS)
# is the whole of it.
probe_wanted() {
    [ -c "$3" ] && return 1
    [ -r "$1/compatible" ] || return 1
    tr '\0' '\n' < "$1/compatible" | grep -qx 'dspg,dvf9919' || return 1
    grep -q "^board=$PROBE_BOARD " "$2" 2>/dev/null
}

# Did a page go to somebody on the network?   probe_remote REMOTE_ADDR
# busybox httpd gives the peer as 1.2.3.4, or [::ffff:1.2.3.4] / [::1] on
# its IPv6 socket. The box's own loopback, or nothing, is not the network.
probe_remote() {
    _a=${1#"["}; _a=${_a%"]"}; _a=${_a#::ffff:}; _a=${_a#::FFFF:}
    case "$_a" in
    ''|127.*|::1|0:0:0:0:0:0:0:1) return 1 ;;
    esac
    return 0
}

# Text in lower case (ASCII), as the daemon compares hosts.   probe_lower TEXT
probe_lower() {
    printf '%s' "$1" | tr 'ABCDEFGHIJKLMNOPQRSTUVWXYZ' 'abcdefghijklmnopqrstuvwxyz'
}

# A POST that came from one of this box's own pages?   probe_same_site
# The daemon's rule (cfg/httpd.c, where_from and cross_site): an Origin
# header, when there is one, decides: what follows its first "://" must be
# the Host header, apart from case ("null", or empty, is another site).
# Without an Origin a Referer stands in: a scheme of letters, "://", and up
# to the first '/', '?' or '#' the Host, apart from case. With neither the
# post cannot be told from a forged one: refused. No Host: refused.
probe_same_site() {
    _h=$(probe_lower "$HTTP_HOST")
    [ -n "$_h" ] || return 1
    if [ -n "${HTTP_ORIGIN+set}" ]; then
        case "$HTTP_ORIGIN" in *://*) ;; *) return 1 ;; esac
        [ "$(probe_lower "${HTTP_ORIGIN#*://}")" = "$_h" ]
        return
    fi
    [ -n "${HTTP_REFERER+set}" ] || return 1
    case "$HTTP_REFERER" in [A-Za-z]*://*) ;; *) return 1 ;; esac
    _s=${HTTP_REFERER%%://*}
    case "$_s" in *[!A-Za-z]*) return 1 ;; esac
    _r=${HTTP_REFERER#*://}; _r=${_r%%[/?#]*}
    [ "$(probe_lower "$_r")" = "$_h" ]
}

# Was this request sent to the box by its address?   probe_host_is_address
# Against DNS rebinding (a site whose name has been pointed at the box's
# address is the same origin to the browser, and its page could then read
# these pages and post the form; Host carries that name): the Host header
# must be a literal IPv4 address (as the daemon takes it: four groups of
# one to three digits) or an IPv6 address in brackets, either with an
# optional port. Every page asks it, whatever the password. Unlike the
# daemon's settings page, which lets a request with no Host through, the
# probe refuses one: every browser sends a Host.
probe_host_is_address() {
    case "$HTTP_HOST" in *"
"*) return 1 ;; esac
    printf '%s\n' "$HTTP_HOST" | grep -Eqx '([0-9]{1,3}\.){3}[0-9]{1,3}(:[0-9]+)?|\[[0-9A-Fa-f.]*:[0-9A-Fa-f:.]*\](:[0-9]+)?'
}

# The first lines of every page: refused with 403 unless the request was
# sent to the box by its address (probe_host_is_address).
probe_require_address() {
    probe_host_is_address && return 0
    probe_fail "403 Forbidden" "Open this page by the address of the box, for example http://192.168.1.2/."
    exit 0
}

# The IPv4 address of an interface, or nothing.   probe_if_addr IFNAME
# (busybox ifconfig says "inet addr:A.B.C.D", net-tools "inet A.B.C.D")
probe_if_addr() {
    ${PROBE_IFCONFIG:-ifconfig} "$1" 2>/dev/null |
        sed -n 's/.*inet \(addr:\)\{0,1\}\([0-9][0-9]*\.[0-9][0-9]*\.[0-9][0-9]*\.[0-9][0-9]*\).*/\2/p' | head -n 1
}

# Is the process still running (not ended, nor ended and not yet waited
# for)?   probe_alive PID
probe_alive() {
    kill -0 "$1" 2>/dev/null || return 1
    case "$(sed 's/.*) //' "/proc/$1/stat" 2>/dev/null)" in Z*|X*|x*|'') return 1 ;; esac
}

# Is a TCP socket listening on exactly this IPv4 address and port?
#   probe_listening ADDR PORT
# /proc/net/tcp gives the address as the 32-bit word in the machine's own
# order: little-endian here (the DVF9919's ARM926 and the hosts it is
# tested on), so 169.254.90.1 port 80 is 015AFEA9:0050.
probe_listening() {
    _w=$(echo "$1" | awk -F. -v p="$2" 'NF == 4 { printf "%02X%02X%02X%02X:%04X", $4, $3, $2, $1, p }')
    [ -n "$_w" ] && awk -v w="$_w" '$2 == w && $4 == "0A" { f = 1 } END { exit !f }' "${PROBE_NETTCP:-/proc/net/tcp}"
}

# One value of the daemon's settings as it stands in the file, not
# unquoted: what the daemon matches an enumerated value against
# (cfg/config.c, do_line and set_enum: the text after = with the blanks
# around it taken off).   probe_conf_raw FILE SECTION KEY
# 0: printed; 3: the key is not there (nor the file).
probe_conf_raw() {
    [ -r "$1" ] || return 3
    LC_ALL=C awk -v want_s="$2" -v want_k="$3" '
    function trim(s) { sub(/^[ \t]+/, "", s); sub(/[ \t\r]+$/, "", s); return s }
    BEGIN { result = 3 }
    {
        l = trim($0)
        if (l == "" || l ~ /^[#;]/) next
        if (l ~ /^\[/) { s = l; sub(/^\[[ \t]*/, "", s); sub(/[ \t]*\]$/, "", s); sec = s; next }
        e = index(l, "="); if (!e) next
        if (sec != want_s || trim(substr(l, 1, e - 1)) != want_k) next
        print trim(substr(l, e + 1)); result = 0; exit
    }
    END { exit result }' "$1"
}

# The MTD character device of the whole chip ("all", the device tree's
# first partition), or nothing.   probe_mtd [PROC_MTD]
probe_mtd() {
    _n=$(sed -n 's/^mtd\([0-9][0-9]*\):.*"all"$/\1/p' "${1:-/proc/mtd}" 2>/dev/null | head -n 1)
    [ -n "$_n" ] && echo "/dev/mtd$_n"
}

# The device tree in the factory partition to standard output: it starts
# at flash 0x8000 (factory offset 0x4000) and may run to the partition's
# end at 0x10000, the 32 KiB U-Boot copies for the kernel (HARDWARE.md).
# As long as its own header says, when that header is there and says 32
# KiB or less, else the 32 KiB as they are.   probe_tree DEV
probe_tree() {
    _h=$(dd if="$1" bs=1024 skip=32 count=1 2>/dev/null | head -c 8 | od -An -tx1 | tr -d ' \n')
    _n=32768
    case "$_h" in
    d00dfeed????????)
        _s=$((0x${_h#d00dfeed}))
        [ "$_s" -ge 40 ] && [ "$_s" -le 32768 ] && _n=$_s ;;
    esac
    dd if="$1" bs=1024 skip=32 count=32 2>/dev/null | head -c "$_n"
}

# What the running system can say about this board, as text: for the work
# on its SLIC and its Ethernet (issue #115). Read only.   probe_facts
probe_facts() {
    _r=${PROBE_ROOT:-}
    echo "== v90d where"; cat "${PROBE_WHERE:-/tmp/v90d.where}" 2>&1; echo
    for _f in /proc/version /proc/cmdline /proc/cpuinfo /proc/meminfo /proc/iomem /proc/interrupts \
              /proc/mtd /sys/class/net/eth0/address /sys/class/net/eth0/carrier /sys/class/net/eth0/operstate \
              /sys/class/net/eth0/speed /sys/class/net/eth0/duplex; do
        echo "== $_f"; cat "$_r$_f" 2>&1; echo
    done
    echo "== device tree in force: model"; tr '\0' '\n' < "$_r/sys/firmware/devicetree/base/model" 2>&1; echo
    for _s in rx_packets rx_errors rx_crc_errors tx_packets tx_errors tx_carrier_errors; do
        echo "== eth0 $_s"; cat "$_r/sys/class/net/eth0/statistics/$_s" 2>&1; echo
    done
    echo "== MDIO devices (phy_id)"
    for _d in "$_r"/sys/bus/mdio_bus/devices/*; do
        [ -e "$_d" ] || continue
        echo "${_d##*/} $(cat "$_d/phy_id" 2>/dev/null)"
    done
    echo
    echo "== addresses"; ${PROBE_IFCONFIG:-ifconfig} 2>&1
}

# The serial dump, for a box whose network does not come up (issue #115):
# what the page offers, on the serial port. The factory device tree, the
# kernel log and the system facts, each as base64 (lines of 76) between a
# BEGIN line (name, length, SHA-256) and an END line, with a pause of
# PROBE_PACE seconds after every line for whatever captures it.
# fw/tools/probedump.py turns a capture back into the files and checks
# them.   probe_dump DIR (where its files are made for the while)
probe_dump() {
    echo "v90d-dump START: fw/tools/probedump.py turns this back into files"
    : > "$1/d.tree"
    _m=${PROBE_MTD:-$(probe_mtd)}
    [ -n "$_m" ] && probe_tree "$_m" > "$1/d.tree" 2>/dev/null
    ${PROBE_DMESG:-dmesg} > "$1/d.log" 2>&1
    probe_facts > "$1/d.facts" 2>&1
    for _f in tree:factory.dtb log:kernel-log.txt facts:facts.txt; do
        _p=$1/d.${_f%%:*} _n=ht802-$PROBE_BOARD-${_f#*:}
        _s=$(sha256sum < "$_p")
        echo "v90d-dump BEGIN $_n $(wc -c < "$_p" | tr -d ' ') ${_s%% *}"
        base64 < "$_p" | while read -r _l; do echo "$_l"; sleep "${PROBE_PACE:-0.02}"; done
        echo "v90d-dump END $_n"
    done
    rm -f "$1/d.tree" "$1/d.log" "$1/d.facts"
    echo "v90d-dump DONE"
}

# One value of the daemon's settings file, unquoted as the daemon reads it
# (cfg/config.c: bare word, or "..." with \\, \" and \xHH; # or ; starts a
# comment line).   probe_conf_value FILE SECTION KEY
# 0: the value is printed; 3: the key is not there (nor the file);
# 1: it is there in a form the daemon would not take (nothing printed).
probe_conf_value() {
    [ -r "$1" ] || return 3
    LC_ALL=C awk -v want_s="$2" -v want_k="$3" '
    function trim(s) { sub(/^[ \t]+/, "", s); sub(/[ \t\r]+$/, "", s); return s }
    function hexv(c) { return index("0123456789abcdef", tolower(c)) - 1 }
    function bad() { result = 1; exit }
    BEGIN { result = 3; for (i = 1; i < 256; i++) chr[i] = sprintf("%c", i) }
    {
        l = trim($0)
        if (l == "" || l ~ /^[#;]/) next
        if (l ~ /^\[/) { s = l; sub(/^\[[ \t]*/, "", s); sub(/[ \t]*\]$/, "", s); sec = s; next }
        e = index(l, "="); if (!e) next
        if (sec != want_s || trim(substr(l, 1, e - 1)) != want_k) next
        v = trim(substr(l, e + 1)); out = ""
        if (substr(v, 1, 1) != "\"") {
            if (v ~ /[ \t"\\]/) bad()
            out = v; result = 0; exit
        }
        for (i = 2; i <= length(v); i++) {
            c = substr(v, i, 1)
            if (c == "\"") { if (i != length(v)) bad(); result = 0; exit }
            if (c == "\\") {
                n = substr(v, i + 1, 1)
                if (n == "\\" || n == "\"") { out = out n; i++; continue }
                if (n == "x") {
                    hi = hexv(substr(v, i + 2, 1)); lo = hexv(substr(v, i + 3, 1))
                    if (hi < 0 || lo < 0 || hi + lo == 0) bad()
                    out = out chr[hi * 16 + lo]; i += 3; continue
                }
                bad()
            }
            out = out c
        }
        bad()
    }
    END { if (result == 0) print out; exit result }' "$1"
}

# Text made safe for HTML.   probe_html TEXT
probe_html() {
    printf '%s' "$1" | sed -e 's/&/\&amp;/g' -e 's/</\&lt;/g' -e 's/>/\&gt;/g' -e 's/"/\&quot;/g'
}

# A download: the CGI headers, then the file.   probe_send FILE NAME TYPE
probe_send() {
    printf 'Content-Type: %s\r\nContent-Disposition: attachment; filename="%s"\r\n' "$3" "$2"
    printf 'Content-Length: %s\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\n\r\n' \
        "$(wc -c < "$1" | tr -d ' ')"
    cat "$1"
}

# A short error page.   probe_fail STATUS TEXT
probe_fail() {
    printf 'Status: %s\r\nContent-Type: text/plain; charset=utf-8\r\nCache-Control: no-store\r\n\r\n%s\n' "$1" "$2"
}
