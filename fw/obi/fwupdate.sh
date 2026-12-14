#!/bin/sh
# Install the v90d release named by $1 (a version like 0.11.0) on the OBi200:
# download our own release file for this box and hand it to the flash tool
# (obinv), as the Firmware page's upload does; obinv writes what differs and
# restarts the box. The daemon runs this for the Firmware page's Install
# button, only after the owner clicked, and only with a version it found on
# GitHub itself. Only our own release URL is fetched, and the version is
# checked here too. FWUPDATE_TMP names another place for the download
# (tests). The HT802 has fw/fwupdate.sh. Ours; written for this image.
set -e
ver="$1"
repo="${V90D_REPO:-v9x-labs/v90d}"
obinv="${OBINV:-/usr/sbin/obinv}"
case "$ver" in
    '' | *[!0-9.]*) echo "fwupdate: bad version '$ver'" >&2; exit 2 ;;
esac
url="https://github.com/$repo/releases/download/v$ver/v90d-obi200.fw"
tmp="${FWUPDATE_TMP:-/tmp/v90d-update.fw}"
max=16777216            # FILE_MAX (obinv.c): the largest file obinv takes
trap 'rm -f "$tmp" "$tmp.ok"' EXIT
rm -f "$tmp" "$tmp.ok"
echo "fwupdate: fetching $url"
# at most one octet more than the largest firmware, so that /tmp (in RAM)
# cannot be filled; a file that long is refused, never cut short and written.
# The note says wget finished (its status is lost in the pipe).
{ wget -q -T 60 -O - "$url" && : > "$tmp.ok"; } | head -c $((max + 1)) > "$tmp"
if [ $(wc -c < "$tmp") -gt $max ]; then
    echo "fwupdate: the file is larger than $max octets, too large to be a firmware for this box" >&2; exit 1
fi
[ -e "$tmp.ok" ] || { echo "fwupdate: the download failed" >&2; exit 1; }
"$obinv" check "$tmp"
echo "fwupdate: writing the flash"
# obinv takes the file as the Firmware page's upload gives it, and restarts
# the box once it is written (OBINV_FLASH and the rest come from /obi/obi)
"$obinv" serve-upgrade "$(wc -c < "$tmp")" < "$tmp" > /dev/null
rm -f "$tmp"
echo "fwupdate: done"
