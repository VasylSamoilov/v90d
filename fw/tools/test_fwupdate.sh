#!/bin/sh
# The update download (fw/fwupdate.sh, and the OBi200's fw/obi/fwupdate.sh),
# without the network or a flash: files made here, served by a stand-in for
# wget, handed to stand-ins for the flash tools. A file larger than the
# flash tool takes is refused before it fills /tmp, never cut short and
# written.
set -e
fw=$(cd "$(dirname "$0")/.." && pwd)
d=$(mktemp -d); trap 'rm -rf "$d"' EXIT
fail=0
check() { if [ "$2" = "$3" ]; then :; else echo "  FAIL $1"; echo "    got:  $2"; echo "    want: $3"; fail=1; fi; }

mkdir "$d/site" "$d/bin"
cat > "$d/bin/wget" <<EOF2
#!/bin/sh
# stand-in: the last argument is the URL; serve its file name from the site
# directory to the file after -O (- is standard output), failing as wget
# does when there is none
out=; prev=
for a; do [ "\$prev" = -O ] && out=\$a; prev=\$a; u=\$a; done
echo "\$u" >> "$d/asked"
f="$d/site/\${u##*/}"
[ -f "\$f" ] || exit 8
if [ "\$out" = - ]; then cat "\$f"; else cat "\$f" > "\$out"; fi
EOF2
# the flash tools: say what they were given, and write nothing (v90nv then
# fails, so that the script stops before its note for the restart)
cat > "$d/bin/v90nv" <<EOF2
#!/bin/sh
case "\$1" in
    where) echo model=ht802 ;;
    upgrade) wc -c < "\$2" | tr -d ' ' > "$d/flashed"; exit 3 ;;
esac
EOF2
cat > "$d/bin/obinv" <<EOF2
#!/bin/sh
case "\$1" in
    check) wc -c < "\$2" | tr -d ' ' > "$d/checked" ;;
    serve-upgrade) echo "\$2" > "$d/flashed"; cat > /dev/null ;;
esac
EOF2
chmod +x "$d/bin/wget" "$d/bin/v90nv" "$d/bin/obinv"
big() { head -c "$1" /dev/zero > "$d/site/$2"; }
ht() { rm -f "$d/flashed" "$d/asked"; PATH="$d/bin:$PATH" V90NV="$d/bin/v90nv" FWUPDATE_TMP="$d/tmp" sh "$fw/fwupdate.sh" 1.2.3 > "$d/out" 2>&1; }
obi() { rm -f "$d/flashed" "$d/checked" "$d/asked"; PATH="$d/bin:$PATH" OBINV="$d/bin/obinv" FWUPDATE_TMP="$d/tmp" sh "$fw/obi/fwupdate.sh" 1.2.3 > "$d/out" 2>&1; }

# the HT802: v90nv upgrade reads at most NV_FILE_MAX (fw/tools/nv.h)
max=4194304
grep -q "define NV_FILE_MAX *0x400000ul" "$fw/tools/nv.h" || { echo "  FAIL NV_FILE_MAX is no longer 4 MiB"; fail=1; }
big $max v90d-ht802fw.bin
if ht; then echo "  FAIL the stand-in v90nv refused, yet success"; fail=1; fi
check "the URL" "$(cat "$d/asked")" "https://github.com/v9x-labs/v90d/releases/download/v1.2.3/v90d-ht802fw.bin"
check "a file of exactly the largest size is written whole" "$(cat "$d/flashed" 2>/dev/null)" "$max"
[ ! -e "$d/tmp" ] || { echo "  FAIL the download is left behind"; fail=1; }
big $((max + 1)) v90d-ht802fw.bin
if ht; then echo "  FAIL a file too large, yet success"; fail=1; fi
[ ! -e "$d/flashed" ] || { echo "  FAIL a file too large was written (cut to $(cat "$d/flashed"))"; fail=1; }
grep -q "larger than" "$d/out" || { echo "  FAIL no word of the file being too large: $(cat "$d/out")"; fail=1; }
[ ! -e "$d/tmp" ] || { echo "  FAIL the download is left behind"; fail=1; }
rm "$d/site/v90d-ht802fw.bin"
if ht; then echo "  FAIL nothing fetched, yet success"; fail=1; fi
[ ! -e "$d/flashed" ] || { echo "  FAIL nothing fetched, yet written"; fail=1; }
# a download that breaks off is not written either
printf '#!/bin/sh\nhead -c 1000 /dev/zero; exit 4\n' > "$d/bin/wget"
if ht; then echo "  FAIL a download that broke off, yet success"; fail=1; fi
[ ! -e "$d/flashed" ] || { echo "  FAIL a download that broke off was written"; fail=1; }

# the OBi200: obinv takes at most FILE_MAX (fw/obi/obinv.c)
cat > "$d/bin/wget" <<EOF2
#!/bin/sh
out=; prev=
for a; do [ "\$prev" = -O ] && out=\$a; prev=\$a; u=\$a; done
echo "\$u" >> "$d/asked"
f="$d/site/\${u##*/}"
[ -f "\$f" ] || exit 8
if [ "\$out" = - ]; then cat "\$f"; else cat "\$f" > "\$out"; fi
EOF2
max=16777216
grep -q "define FILE_MAX *(16u << 20)" "$fw/obi/obinv.c" || { echo "  FAIL obinv's FILE_MAX is no longer 16 MiB"; fail=1; }
big $max v90d-obi200.fw
obi || { echo "  FAIL the OBi200's update failed: $(cat "$d/out")"; fail=1; }
check "the OBi200's URL" "$(cat "$d/asked")" "https://github.com/v9x-labs/v90d/releases/download/v1.2.3/v90d-obi200.fw"
check "the OBi200: a file of exactly the largest size is written whole" "$(cat "$d/flashed" 2>/dev/null)" "$max"
[ ! -e "$d/tmp" ] || { echo "  FAIL the OBi200's download is left behind"; fail=1; }
big $((max + 1)) v90d-obi200.fw
if obi; then echo "  FAIL the OBi200: a file too large, yet success"; fail=1; fi
[ ! -e "$d/checked" ] && [ ! -e "$d/flashed" ] || { echo "  FAIL the OBi200: a file too large was handed on"; fail=1; }
grep -q "larger than" "$d/out" || { echo "  FAIL the OBi200: no word of the file being too large"; fail=1; }
[ ! -e "$d/tmp" ] || { echo "  FAIL the OBi200's download is left behind"; fail=1; }

[ $fail = 0 ] && echo "fwupdate: all checks pass" || { echo "fwupdate: FAILED"; exit 1; }
