#!/usr/bin/env python3
"""The HT812's firmware file on a simulated HT812: installed by a stock
system of generation 0, started, confirmed or not, given back, upgraded.

    test_ht812.py FILE.bin SYSTEM.uimage

The models of the stock upgrader and boot loader are test_release.py's, the
loader's decision is loader/build/flash_decide_ht812, the flash tool is
$V90NV. The stock sets are made up, or taken from the stock ht81xfw.bin that
$V90D_STOCK_HT81X names. Run by make release-ht812.
"""
import os, struct, sys, unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import mkgsfw as G
import test_release as R
import test_v90nv_boot as B

DECIDE = os.path.join(HERE, '..', 'loader', 'build', 'flash_decide_ht812')
UNIT = G.Device('ht81x', '', 0, (0, 0, 0, 0x000F), 0xFD22)
UNIT_1065 = G.Device('ht81x', 'dvf9919', 1, (0, 0, 0, 0x000F), 0xFD22)
BOARDS = ('9610005015B', '9610005015A')
STOCK = os.environ.get('V90D_STOCK_HT81X')
FILE = SYSTEM = CONTAINER = None


def rd(path):
    with open(path, 'rb') as f:
        return f.read()


@B.memo
def stock_sets():
    """One set of stock partitions, and the boot loader's image."""
    if not STOCK:
        f = R.stock_like('1.0.17.5', 3)
        return {k: f[R.PARTS[k][1]:R.PARTS[k][1] + 0x2000] for k in R.PARTS}, f[R.UBOOT[1]:R.UBOOT[1] + 0x1000]
    raw = {f.name: f.open().raw for f in G.parse(rd(STOCK))[0].files}
    return {k: raw['ht81x%s.bin' % k] for k in R.PARTS}, raw['ht81xboot.bin']


@B.memo
def stock_flash(running, board=BOARDS[0]):
    parts, boot = stock_sets()
    flash = bytearray(b'\xff' * 0x1000000)
    for s in (0, 1):
        for img, off in [(parts[k], R.PARTS[k][s]) for k in parts] + [(boot, R.UBOOT[s])]:
            img = bytearray(img)
            struct.pack_into('<I', img, 0x30, 3 if s == running else 2)
            flash[off:off + len(img)] = img
    flash[0x4020:0x4020 + 12] = board.encode() + b'\0'
    return bytes(flash)


@B.memo
def installed(our_set, board=BOARDS[0]):
    return R.stock_upgrade(stock_flash(1 - our_set, board), CONTAINER, 1 - our_set, UNIT)


def own(s):
    return [(R.PARTS[k][s], R.PARTS[k][s] + R.SIZE[k]) for k in R.PARTS]


class Ht812(unittest.TestCase):
    def box(self, s, board=BOARDS[0]):
        return B.Box(self, installed(s, board), decide=DECIDE)

    def test_install_writes_the_idle_set_only(self):
        self.assertEqual([f.name for f in CONTAINER.files], ['ht81xcore.bin', 'ht81xbase.bin', 'ht81xprog.bin'])
        for dev in (UNIT, UNIT_1065):
            self.assertEqual(G.verify(CONTAINER, dev), [])
        for s in (0, 1):
            before = stock_flash(1 - s)
            self.assertEqual(R.gsboot_set(before), 1 - s)
            self.assertTrue(B.within(B.diff(before, installed(s)), own(s)))
            self.assertEqual(R.gsboot_set(installed(s)), s)

    def test_power_lost_during_install(self):
        for s in (0, 1):
            for n in (0, 1, 2):
                for kw in ({'stop_after': n}, {'cut': (n, 0)}, {'cut': (n, 0x100)}, {'cut': (n, 0x200)}):
                    f = R.stock_upgrade(stock_flash(1 - s), CONTAINER, 1 - s, UNIT, **kw)
                    self.assertEqual(R.gsboot_set(f), 1 - s, (s, kw))

    def test_known_and_started(self):
        for board in BOARDS:
            for s in (0, 1):
                b = self.box(s, board)
                w = b.where()
                self.assertEqual((w['scheme'], w['set'], w['stock']), ('loader', 'AB'[s], 'AB'[1 - s] + ' good'))
                self.assertEqual((w['board'], w['model'], w['tried']), (board + ' known', 'ht812', 'no'))
                self.assertEqual(b.start(), ('loader', s, s, B.started19(SYSTEM)))

    def test_three_starts_nobody_confirms(self):
        for s in (0, 1):
            b = self.box(s)
            for _ in range(3):
                self.assertEqual(b.start()[0], 'loader')
            self.assertEqual(b.start(), ('stock', 1 - s))
            self.assertEqual(b.start(), ('stock', 1 - s))
            self.assertTrue(B.within(B.diff(stock_flash(1 - s), b.get()), own(s)))
            b.set(installed(s))
            for _ in range(5):
                self.assertEqual(b.start()[0], 'loader')
                self.assertEqual(b.nv('confirm')[0], 0)

    def test_to_stock_and_in_again(self):
        for s in (0, 1):
            b = self.box(s)
            self.assertEqual(b.nv('to-stock')[0], 0)
            self.assertEqual(B.diff(installed(s), b.get()), [(R.PARTS['core'][s], R.PARTS['core'][s] + 4)])
            self.assertEqual(b.start(), ('stock', 1 - s))
            b.set(R.stock_upgrade(b.get(), CONTAINER, 1 - s, UNIT))
            self.assertEqual(b.start()[:2], ('loader', s))

    def test_upgrade(self):
        for s in (0, 1):
            b = self.box(s)
            before = b.get()
            for data in (FILE, SYSTEM):
                rc, out = b.nv('upgrade', b.file('fw.bin', data))
                self.assertEqual(rc, 0, out)
                base = R.PARTS['base'][s]
                self.assertTrue(B.within(B.diff(before, b.get()), [(base, base + R.SIZE['base'])]))
                self.assertEqual(b.start()[0], 'loader')
                self.assertEqual(b.nv('confirm')[0], 0)
                before = b.get()

    def test_another_models_file_is_refused(self):
        b = self.box(0)
        before = b.get()
        for data in (B.release(), B.NEW_SYS):
            self.assertEqual(b.nv('upgrade', b.file('fw.bin', data))[0], 1)
            self.assertEqual(b.get(), before)

    @unittest.skipUnless(STOCK, 'V90D_STOCK_HT81X does not name a stock ht81xfw.bin')
    def test_a_stock_install_afterwards(self):
        # the stock file from its own upgrade page, after v90d was given up
        for s in (0, 1):
            back = R.give_up(installed(s), s)
            again = R.stock_upgrade(back, G.parse(rd(STOCK))[0], 1 - s, UNIT)
            self.assertEqual(R.gsboot_set(again), s)
            for k, img in stock_sets()[0].items():
                off = R.PARTS[k][s]
                self.assertEqual(again[off + 0x200:off + len(img)], img[0x200:])


if __name__ == '__main__':
    FILE, SYSTEM = rd(sys.argv[1]), rd(sys.argv[2])
    CONTAINER = G.parse(FILE)[0]
    unittest.main(argv=sys.argv[:1])
