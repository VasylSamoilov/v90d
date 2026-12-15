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

# A POST that came from one of this box's own pages?   probe_same_site
# With HTTP_ORIGIN, or else HTTP_REFERER, its host must be HTTP_HOST. With
# neither (a browser that sends no referrer) it is let through: refusing
# would leave such a box no way back to the stock firmware but the clip.
probe_same_site() {
    _o=${HTTP_ORIGIN:-$HTTP_REFERER}
    [ -n "$_o" ] || return 0
    [ "$_o" = null ] && return 1
    _o=${_o#*://}; _o=${_o%%/*}
    [ -n "$HTTP_HOST" ] && [ "$_o" = "$HTTP_HOST" ]
}

# The MTD character device of the whole chip ("all", the device tree's
# first partition), or nothing.   probe_mtd [PROC_MTD]
probe_mtd() {
    _n=$(sed -n 's/^mtd\([0-9][0-9]*\):.*"all"$/\1/p' "${1:-/proc/mtd}" 2>/dev/null | head -n 1)
    [ -n "$_n" ] && echo "/dev/mtd$_n"
}

# The device tree in the factory partition (flash 0x8000, room for 16 KiB;
# HARDWARE.md) to standard output: as long as its own header says, when
# that header is there and says 16 KiB or less, else the 16 KiB as they
# are.   probe_tree DEV
probe_tree() {
    _h=$(dd if="$1" bs=1024 skip=32 count=1 2>/dev/null | head -c 8 | od -An -tx1 | tr -d ' \n')
    _n=16384
    case "$_h" in
    d00dfeed????????)
        _s=$((0x${_h#d00dfeed}))
        [ "$_s" -ge 40 ] && [ "$_s" -le 16384 ] && _n=$_s ;;
    esac
    dd if="$1" bs=1024 skip=32 count=16 2>/dev/null | head -c "$_n"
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
