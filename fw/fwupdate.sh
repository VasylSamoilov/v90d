#!/bin/sh
# Install the v90d release named by $1 (a version like 0.6.0): download our own
# release image and hand it to the flash tool, which writes the inactive copy;
# then ask the init script to restart into it. The daemon runs this for the
# Firmware page's Install button, only after the owner clicked, and only with a
# version it found on GitHub itself. Only our own release URL is fetched, and
# the version is checked here too. Overridable in the daemon with -U (tests);
# FWUPDATE_TMP names another place for the download (tests).
set -e
ver="$1"
repo="${V90D_REPO:-v9x-labs/v90d}"
v90nv="${V90NV:-/usr/sbin/v90nv}"
case "$ver" in
    '' | *[!0-9.]*) echo "fwupdate: bad version '$ver'" >&2; exit 2 ;;
esac
# the release file for this box's model (`v90nv where`); HT802 if it does not say
model=$("$v90nv" where 2>/dev/null | sed -n 's/^model=//p')
case "$model" in ht801 | ht802 | ht813) ;; *) model=ht802 ;; esac
url="https://github.com/$repo/releases/download/v$ver/v90d-${model}fw.bin"
tmp="${FWUPDATE_TMP:-/tmp/v90d-update.bin}"
max=4194304             # NV_FILE_MAX (fw/tools/nv.h): the largest file v90nv upgrade reads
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
echo "fwupdate: writing the flash"
"$v90nv" upgrade "$tmp"
rm -f "$tmp"
# the same note the Restart button leaves; fw/rcS sees it and reboots into
# the copy just written.
: > /tmp/v90d.restart
echo "fwupdate: done, restarting"
