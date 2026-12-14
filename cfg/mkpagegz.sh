#!/bin/sh
# The pages' style sheet and script (page.h: PAGE_STYLE, PAGE_JS) gzipped,
# as C: mkpagegz.sh CC DIR > OUT.h
# The initramfs that holds the daemon is not compressed, so every octet of
# its rodata is RAM for good: /ui.css and /ui.js are kept and served as gzip
# (httpd.c), about 11 KB in place of 35. CC is the build machine's compiler
# (a small program of DIR prints the texts); gzip -9 -n, no name and no
# time, so that the same sources always give the same header. Ours.
set -e
cc=$1
dir=$2
here=$(dirname "$0")
cat > "$dir/pagetext.c" <<'C'
#include <stdio.h>
#include <string.h>
#include "page.h"
int main(int argc, char **argv)
{
    const char *t = argc > 1 && strcmp(argv[1], "js") == 0 ? PAGE_JS : PAGE_STYLE;
    return fwrite(t, 1, strlen(t), stdout) == strlen(t) ? 0 : 1;
}
C
$cc -I"$here" -o "$dir/pagetext" "$dir/pagetext.c"
echo "/* made by mkpagegz.sh from page.h: do not edit */"
for t in style js; do
    "$dir/pagetext" $t > "$dir/page_$t.txt"
    echo "static const unsigned char page_${t}_gz[] = {"
    gzip -9 -n -c < "$dir/page_$t.txt" | od -An -v -tx1 | sed -e 's/ \([0-9a-f][0-9a-f]\)/0x\1,/g' -e 's/^/   /'
    echo "};"
done
rm -f "$dir/pagetext" "$dir/pagetext.c" "$dir/page_style.txt" "$dir/page_js.txt"
