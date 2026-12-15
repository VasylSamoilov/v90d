#!/bin/sh
# The probe's page (fw/probe/probe.sh), at / and at /firmware: busybox
# httpd runs this for a directory with no index.html. The first time it
# goes to an address on the network, that address is noted: the start
# script then confirms the start. Ours; written for this image.
. "${PROBE_LIB:-/etc/probe/probelib.sh}"
probe_require_address
RUN=${PROBE_RUN:-/tmp/probe}
WHERE=${PROBE_WHERE:-/tmp/v90d.where}

if probe_remote "$REMOTE_ADDR" && [ ! -s "$RUN/seen" ]; then
    echo "$REMOTE_ADDR" > "$RUN/seen.new" && mv "$RUN/seen.new" "$RUN/seen"
fi

w() { probe_html "$(sed -n "s/^$1=//p" "$WHERE" 2>/dev/null | head -n 1)"; }
board=$(w board); set=$(w set); scheme=$(sed -n 's/^scheme=//p' "$WHERE" 2>/dev/null | head -n 1)
tries=$(w unconfirmed); stock=$(w stock)
if [ -s "$RUN/seen" ]; then start="confirmed, or will be within a minute of the start (the page went to $(probe_html "$(cat "$RUN/seen")"))"
else start="not confirmed yet (starts nobody confirmed: ${tries:-?} of 3)"; fi

printf 'Content-Type: text/html; charset=utf-8\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\n'
printf '%s\r\n\r\n' "Content-Security-Policy: default-src 'none'; style-src 'unsafe-inline'; form-action 'self'; frame-ancestors 'none'"
cat <<EOF
<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8"><title>v90d probe</title>
<meta name="viewport" content="width=device-width, initial-scale=1">
<style>
body{font:15px/1.5 system-ui,sans-serif;max-width:46em;margin:2em auto;padding:0 1em;color:#222}
h1{font-size:1.4em}h2{font-size:1.1em;margin-top:2em}
th{text-align:left;padding-right:1em;vertical-align:top}td{vertical-align:top}
.b{display:inline-block;padding:.1em .6em;border-radius:1em;background:#e8eef8}
</style></head><body>
<h1>v90d on this HT802 (DVF9919): probe</h1>
<p><span class="b">no telephone line</span> This box runs v90d without its telephone lines:
v90d does not know yet how the SLIC of this board (part number 9610003730A) is wired, and
the maker's device tree in the box says it. This page lets you take that tree and the
kernel's log off the box, for issue #115. Nothing on this page writes to the flash but
the button at the bottom.</p>
<table>
<tr><th>Board</th><td>$board</td></tr>
<tr><th>Running from</th><td>set ${set:-?}</td></tr>
<tr><th>This start</th><td>$start</td></tr>
</table>
<p>A start counts as a good one only when this page has been opened from the network during it. So the box
also goes back to the stock firmware by itself: after three starts in a row in which nobody opened this page,
the next start is the stock firmware's (switching it off and on four times is always enough).</p>

<h2>Downloads</h2>
<table>
<tr><th><a href="/cgi-bin/tree">Factory device tree</a></th><td>From the flash at 0x8000, as long as its header says (16 KiB at most).
Only read, never written.</td></tr>
<tr><th><a href="/cgi-bin/log">Kernel log</a></th><td>What Linux said while it started on this processor.</td></tr>
<tr><th><a href="/cgi-bin/facts">System facts</a></th><td>Processor, memory map, interrupts, flash partitions, the Ethernet port and where v90d runs from.</td></tr>
</table>
EOF

if [ "$scheme" = loader ]; then
cat <<EOF
<form method="post" action="/cgi-bin/stock">
<h2>Back to the stock firmware</h2>
<table>
<tr><th>In the flash</th><td>Four octets are written: the mark by which the boot loader knows the v90d set is
taken away. The boot loader then starts the other set, the stock firmware, which was never written to. This is
the same thing the v90d loader does by itself after three starts that nobody confirmed.</td></tr>
<tr><th>Then</th><td>The box restarts, at once.</td></tr>
<tr><th>After that</th><td>The box runs the stock firmware with the settings, the address and the password it had
when it last ran it. This page is gone.</td></tr>
<tr><th>Stock firmware now</th><td>in set ${stock:-?}. It is checked once more before anything is written. If it
does not check, nothing is changed.</td></tr>
</table>
<p><label><input type="checkbox" name="confirm" value="stock" required> Yes, put this box back on the stock firmware</label></p>
<p><input type="submit" value="Back to stock and restart"></p>
</form>
EOF
else
    echo "<h2>Back to the stock firmware</h2><p>Not from here: this system was not started by the v90d loader. Restart the box; it starts what is in its flash.</p>"
fi
echo "</body></html>"
