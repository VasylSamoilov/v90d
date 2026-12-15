#!/usr/bin/env python3
"""Turn a capture of the probe's serial dump back into its files.

The probe of an HT802 on the DVF9919 (fw/probe/probe.sh, issue #115) sends
its factory device tree, its kernel log and a few system facts out on the
serial port as base64 between lines of the form

    v90d-dump BEGIN NAME LENGTH SHA256
    v90d-dump END NAME

    python3 fw/tools/probedump.py CAPTURE [DIR]

writes each file into DIR (default: the current one) when its length and
SHA-256 are those its BEGIN line gives, and otherwise as NAME.bad. Lines that
are not base64 (kernel messages, the shell) are left out; a line ending in a
carriage return is taken as without it. Exit status 0 when at least one file
was found and every file checked, 1 otherwise. Ours; written for this
project.
"""
import base64
import binascii
import hashlib
import os
import re
import sys

BEGIN = re.compile(r'v90d-dump BEGIN (\S+) (\d+) ([0-9a-f]{64})$')
END = re.compile(r'v90d-dump END (\S+)$')
B64 = re.compile(r'[A-Za-z0-9+/]+={0,2}$')
# a file name and nothing more: no folder, no way out of DIR
NAME = re.compile(r'[A-Za-z0-9][A-Za-z0-9._-]*$')


class Block:
    def __init__(self, name, length, sha256):
        self.name, self.length, self.sha256 = name, length, sha256
        self.lines = []
        self.ended = False

    def check(self):
        """(octets, None) when the block is whole and right, else (octets or b'', why)."""
        if not self.ended:
            return b'', 'no END line: the capture stops inside it'
        try:
            data = base64.b64decode(''.join(self.lines), validate=True)
        except binascii.Error as e:
            return b'', 'not base64 (%s)' % e
        if len(data) != self.length:
            return data, '%d octets, %d expected' % (len(data), self.length)
        if hashlib.sha256(data).hexdigest() != self.sha256:
            return data, 'SHA-256 does not match'
        return data, None


def parse(text):
    """The blocks of a capture, in order; a name that is not a plain file
    name is reported and its block left out."""
    blocks, cur, refused = [], None, []
    for raw in text.splitlines():
        line = raw.rstrip('\r')
        m = BEGIN.match(line)
        if m:
            if cur is not None:
                blocks.append(cur)          # a BEGIN before the last one ended
            name = m.group(1)
            if not NAME.match(name):
                refused.append(name)
                cur = None
                continue
            cur = Block(name, int(m.group(2)), m.group(3))
            continue
        m = END.match(line)
        if m:
            if cur is not None and m.group(1) == cur.name:
                cur.ended = True
                blocks.append(cur)
                cur = None
            continue
        if cur is not None and B64.match(line):
            cur.lines.append(line)
    if cur is not None:
        blocks.append(cur)
    return blocks, refused


def main(argv):
    if len(argv) not in (2, 3):
        print(__doc__.strip().split('\n\n')[2], file=sys.stderr)
        return 2
    with open(argv[1], 'rb') as f:
        text = f.read().decode('ascii', errors='replace')
    out = argv[2] if len(argv) == 3 else '.'
    os.makedirs(out, exist_ok=True)
    blocks, refused = parse(text)
    good = True
    for name in refused:
        print('%s: BAD (not a plain file name; not written)' % name)
        good = False
    for b in blocks:
        data, why = b.check()
        if why is None:
            with open(os.path.join(out, b.name), 'wb') as f:
                f.write(data)
            print('%s: %d octets, SHA-256 good' % (b.name, len(data)))
        else:
            with open(os.path.join(out, b.name + '.bad'), 'wb') as f:
                f.write(data)
            print('%s: BAD (%s)' % (b.name, why))
            good = False
    if not blocks and not refused:
        print('no dump in %s' % argv[1])
    return 0 if good and blocks else 1


if __name__ == '__main__':
    sys.exit(main(sys.argv))
