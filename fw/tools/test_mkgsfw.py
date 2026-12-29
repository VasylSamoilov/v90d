#!/usr/bin/env python3
"""Tests for mkgsfw.py: the AES against the FIPS-197 examples, the reader and
the checks against a genuine stock firmware file, and the files we build
against the same checks.

    python3 fw/tools/test_mkgsfw.py

The stock files are read from recon/ at test time (nothing of them is kept
here); without them those tests are skipped and say so.
"""
import os, struct, sys, unittest, zlib

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import mkgsfw as G

TOP = os.path.dirname(os.path.dirname(HERE))
STOCK = os.path.join(TOP, 'recon', 'fw', 'x1.0.65.1', 'Release_HT802_1.0.65.1', 'ht802fw.bin')
OLD = os.path.join(TOP, 'recon', 'fw', 'x1.0.11.6', 'Release_HT802_1.0.11.6', 'ht802fw.bin')
FLASH = os.path.join(TOP, 'recon', 'backup')
def rd(path):
    with open(path, 'rb') as f:
        return f.read()

STOCK801 = os.path.join(TOP, 'Release_HT801_1.0.65.3', 'Release_HT801_1.0.65.3', 'ht801fw.bin')
# the HT802 file of the DVF9919 unit in issue #115 (Grandstream's public
# Release_HT802_1.0.33.4.zip); V90D_STOCK_1033 names it if it is elsewhere
STOCK33 = os.environ.get('V90D_STOCK_1033') or os.path.join(TOP, 'recon', 'fw', 'x1.0.33.4', 'Release_HT802_1.0.33.4', 'ht802fw.bin')
HT802 = G.Device(model='ht802', cpu='dvf9918', generation=1, required_bits=(0, 0, 0, 0))
HT801 = G.Device(model='ht801', cpu='dvf9918', generation=1, required_bits=(0, 0, 0, 0x8000), model_key=0xFD20)


class Aes(unittest.TestCase):
    def test_fips197_appendix_b(self):
        a = G.AES(bytes.fromhex('2b7e151628aed2a6abf7158809cf4f3c'))
        c = a.encrypt_block(bytes.fromhex('3243f6a8885a308d313198a2e0370734'))
        self.assertEqual(c.hex(), '3925841d02dc09fbdc118597196a0b32')
        self.assertEqual(a.decrypt_block(c).hex(), '3243f6a8885a308d313198a2e0370734')

    def test_fips197_appendix_c1(self):
        a = G.AES(bytes(range(16)))
        p = bytes.fromhex('00112233445566778899aabbccddeeff')
        c = a.encrypt_block(p)
        self.assertEqual(c.hex(), '69c4e0d86a7b0430d8cdb78070b4c55a')
        self.assertEqual(a.decrypt_block(c), p)

    def test_fips197_appendix_c3(self):
        a = G.AES(bytes(range(32)))
        p = bytes.fromhex('00112233445566778899aabbccddeeff')
        c = a.encrypt_block(p)
        self.assertEqual(c.hex(), '8ea2b7ca516745bfeafc49904b496089')
        self.assertEqual(a.decrypt_block(c), p)

    def test_cbc_sp800_38a(self):
        # NIST SP 800-38A F.2.1, first two blocks: one 32-octet unit as the
        # container uses them, only with that example's vector in place of the fixed one
        key = bytes.fromhex('2b7e151628aed2a6abf7158809cf4f3c')
        iv = bytes(range(16))
        p = bytes.fromhex('6bc1bee22e409f96e93d7e117393172a' 'ae2d8a571e03ac9c9eb76fac45af8e51')
        c = G.cbc_units(key, p, False, iv=iv)
        self.assertEqual(c.hex(), '7649abac8119b246cee98e9b12e9197d' '5086cb9b507219ee95db113a917678b2')
        self.assertEqual(G.cbc_units(key, c, True, iv=iv), p)

    def test_units_are_independent(self):
        key = bytes(range(16))
        p = bytes(range(64))
        c = G.cbc_units(key, p, False)
        self.assertEqual(c[32:], G.cbc_units(key, p[32:], False))
        self.assertEqual(G.cbc_units(key, c, True), p)
        with self.assertRaises(ValueError):
            G.cbc_units(key, bytes(40), False)

    def test_refuses_other_key_sizes(self):
        with self.assertRaises(ValueError):
            G.AES(bytes(24))


class Format(unittest.TestCase):
    def test_checksum(self):
        self.assertEqual(G.checksum(b''), 0)
        self.assertEqual(G.checksum(b'\x01\x00\x02\x00'), 0x10000 - 3)
        self.assertEqual(G.checksum(b'\xff\xff\x01\x00'), 0)
        with self.assertRaises(ValueError):
            G.checksum(b'\x01')

    def test_version_text(self):
        self.assertEqual(G.version_int('1.0.65.2'), 0x01004102)
        self.assertEqual(G.version_text(0x5A000100), '90.0.1.0')
        with self.assertRaises(ValueError):
            G.version_int('1.0.256.0')

    def test_uimage(self):
        u = G.uimage(b'abcd' * 8, name='v90d-loader', load=0xC9000000, when=0)
        self.assertEqual(len(u), 64 + 32)
        magic, hcrc, when, size, load, entry, dcrc = struct.unpack('>7I', u[:28])
        self.assertEqual((magic, size, load, entry), (0x27051956, 32, 0xC9000000, 0xC9000000))
        self.assertEqual(dcrc, zlib.crc32(b'abcd' * 8))
        self.assertEqual(hcrc, zlib.crc32(u[:4] + bytes(4) + u[8:64]))
        self.assertEqual(u[32:64].rstrip(b'\0'), b'v90d-loader')


def ours(**kw):
    files = [('core', b'\x11' * 1000), ('base', b'\x22' * 5000), ('prog', b'\x33' * 64)]
    args = dict(model='ht802', version='90.0.1.0', cpu='dvf9918', when=(2026, 11, 15, 12, 0))
    args.update(kw)
    return G.build(files, **args)


class Ours(unittest.TestCase):
    def test_passes_the_stock_checks(self):
        img = ours()
        cs = G.parse(img)
        self.assertEqual(len(cs), 1)
        c = cs[0]
        self.assertEqual([f.name for f in c.files], ['ht802core.bin', 'ht802base.bin', 'ht802prog.bin'])
        self.assertEqual(G.verify(c, HT802), [])
        self.assertEqual(len(img), 0x288 + sum(f.size for f in c.files))
        prog = c.files[2].open()
        self.assertEqual(prog.compatible, (G.version_int('90.0.1.0'),) * 2)
        self.assertEqual(prog.counter, 0)
        for f, fill in zip(c.files, (0x11, 0x22, 0x33)):
            h = f.open()
            self.assertEqual(h.size % 32, 0)
            self.assertEqual(h.payload[:60], bytes([fill]) * 60)
            self.assertEqual(h.cpu, 'dvf9918')
            self.assertEqual(h.model_key, 0xFD21)

    def test_what_the_box_would_refuse(self):
        c = G.parse(ours())[0]
        why = lambda dev: ' / '.join(G.verify(c, dev))
        self.assertIn('cpu', why(HT802._replace(cpu='dvf9919')))
        self.assertIn('name', why(HT802._replace(model='ht801')))
        self.assertIn('generation', why(HT802._replace(generation=2)))
        self.assertEqual(why(HT802._replace(required_bits=(0, 0, 0, 0x4000))), '')
        c2 = G.parse(ours(bits=(0, 0, 0, 0x0010)))[0]
        self.assertEqual(G.verify(c2, HT802._replace(required_bits=(0, 0, 0, 0x0010))), [])
        self.assertIn('bits', ' / '.join(G.verify(c2, HT802._replace(required_bits=(0, 0, 0, 0x4000)))))

    def test_damage_is_seen(self):
        img = bytearray(ours())
        img[0x288 + 0x200 + 700] ^= 1                 # one bit in the first file's body
        self.assertIn('checksum', ' / '.join(G.verify(G.parse(bytes(img))[0], HT802)))
        img = bytearray(ours())
        img[0x1C4] ^= 0x20                            # a size in the container header
        with self.assertRaises(ValueError):
            G.parse(bytes(img))
        img = bytearray(ours())
        img[0x1E0] ^= 1                               # a version in the container header
        self.assertIn('version', ' / '.join(G.verify(G.parse(bytes(img))[0], HT802)))

    def test_for_the_ht801(self):
        c = G.parse(ours(model='ht801'))[0]
        self.assertEqual([f.name for f in c.files], ['ht801core.bin', 'ht801base.bin', 'ht801prog.bin'])
        self.assertEqual(c.bits, (0, 0, 0, 0xFFFF))
        for f in c.files:
            self.assertEqual(f.open().model_key, 0xFD20)
        self.assertEqual(G.verify(c, HT801), [])
        self.assertIn('name', ' / '.join(G.verify(c, HT802)))
        self.assertIn('name', ' / '.join(G.verify(G.parse(ours())[0], HT801)))
        wrong_key = G.parse(ours(model='ht801', model_key=0xFD21))[0]
        self.assertIn('model key', ' / '.join(G.verify(wrong_key, HT801)))
        lacks_bit = G.parse(ours(model='ht801', bits=(0, 0, 0, 0x7FFF)))[0]
        self.assertIn('bits', ' / '.join(G.verify(lacks_bit, HT801)))

    def test_for_the_ht812(self):
        # one core, for the DVF9919, under the plain name; base and prog for any
        c = G.parse(ours(model='ht81x', cpu=None))[0]
        self.assertEqual([f.name for f in c.files], ['ht81xcore.bin', 'ht81xbase.bin', 'ht81xprog.bin'])
        self.assertEqual((c.bits, c.mask, c.generation), ((0, 0, 0, 0xFFFF), 1, 1))
        self.assertEqual([(f.open().model_key, f.open().cpu) for f in c.files],
                         [(0xFD22, 'dvf9919'), (0xFD22, 'any'), (0xFD22, 'any')])
        for cpu, gen in (('', 0), ('dvf9919', 1)):
            dev = G.Device(model='ht81x', cpu=cpu, generation=gen, required_bits=(0, 0, 0, 0x000F), model_key=0xFD22)
            self.assertEqual(G.verify(c, dev), [])
        self.assertIn('name', ' / '.join(G.verify(c, HT802)))

    def test_for_the_ht813(self):
        # as in the HT813's stock 1.0.19.6: model key 0xFD23, bits 0x007F, and
        # mask 0, generation 0 and no cpu text in the directory and every header
        c = G.parse(ours(model='ht813', cpu=None))[0]
        self.assertEqual([f.name for f in c.files], ['ht813core.bin', 'ht813base.bin', 'ht813prog.bin'])
        self.assertEqual((c.bits, c.mask, c.generation), ((0, 0, 0, 0x007F), 0, 0))
        for f in c.files:
            h = f.open()
            self.assertEqual((h.model_key, h.mask, h.generation, h.cpu), (0xFD23, 0, 0, ''))
        ht813 = G.Device(model='ht813', cpu='', generation=0, required_bits=(0, 0, 0, 0x0001),
                         model_key=0xFD23, mask=0)
        self.assertEqual(G.verify(c, ht813), [])
        self.assertIs(G.pick([c], ht813), c)
        self.assertIn('name', ' / '.join(G.verify(c, HT802)))
        self.assertIn('model key', ' / '.join(G.verify(G.parse(ours(model='ht813', cpu=None, model_key=0xFD21))[0], ht813)))

    def test_for_both_processors(self):
        # one HT802 file for DVF9918 and DVF9919 units: a core for each, base
        # and prog shared and marked "any", as the stock HT802 files since 1.0.33
        files = [('core', b'\x11' * 1000), ('core.dvf9919', b'\x44' * 1200), ('base', b'\x22' * 5000), ('prog', b'\x33' * 64)]
        img = G.build(files, model='ht802', version='90.0.1.0', cpu='dvf9918', when=(2026, 11, 15, 12, 0))
        c = G.parse(img)[0]
        self.assertEqual([f.name for f in c.files], ['ht802core.bin', 'ht802core.dvf9919.bin', 'ht802base.bin', 'ht802prog.bin'])
        self.assertEqual([f.open().cpu for f in c.files], ['dvf9918', 'dvf9919', 'any', 'any'])
        self.assertEqual([f.open().image_id for f in c.files], [0x0C, 0x0C, 0x0D, 0x0E])
        self.assertEqual(c.files[1].open().payload[:1200], b'\x44' * 1200)
        ht802_9919 = HT802._replace(cpu='dvf9919')
        self.assertEqual(G.verify(c, HT802), [])
        self.assertEqual(G.verify(c, ht802_9919), [])
        # which core each unit takes
        self.assertEqual(G.wanted(HT802)['core'], 'ht802core.bin')
        self.assertEqual(G.wanted(ht802_9919)['core'], 'ht802core.dvf9919.bin')
        self.assertEqual(G.wanted(ht802_9919)['base'], 'ht802base.bin')
        # the DVF9918's files are those of a file without the second core, but for "any"
        one = G.parse(ours())[0]
        for kind in ('core', 'base', 'prog'):
            a = [f for f in one.files if f.name == 'ht802%s.bin' % kind][0].open()
            b = [f for f in c.files if f.name == 'ht802%s.bin' % kind][0].open()
            self.assertEqual(a.payload, b.payload)
            self.assertEqual(a.raw[:0x34], b.raw[:0x34])
            self.assertEqual(a.raw[0x44:], b.raw[0x44:])
        # a second core damaged is seen by the DVF9919 unit only
        bad = bytearray(img)
        at = 0x288 + c.files[0].size + 0x200 + 100
        bad[at] ^= 1
        cb = G.parse(bytes(bad))[0]
        self.assertEqual(G.verify(cb, HT802), [])
        self.assertIn('checksum', ' / '.join(G.verify(cb, ht802_9919)))

    def test_without_the_second_core_a_dvf9919_is_refused(self):
        # the cause of issue #115: all files "dvf9918", the DVF9919 upgrader says no
        why = ' / '.join(G.verify(G.parse(ours())[0], HT802._replace(cpu='dvf9919')))
        self.assertIn('ht802base.bin: for cpu dvf9918, the unit is dvf9919', why)
        self.assertNotIn('ht802core.bin', why)

    def test_per_processor_only_where_it_belongs(self):
        build = lambda files, **kw: G.build(files, **dict(dict(model='ht802', version='90.0.1.0'), **kw))
        for files, kw in (([('base.dvf9919', b'x' * 64)], {}),                 # base is shared
                          ([('core.dvf9920', b'x' * 64)], {}),                 # no such processor here
                          ([('core.dvf9919', b'x' * 64)], dict(model='ht813')),  # the HT813 has its own
                          ([('core.dvf9919', b'x' * 64)], dict(cpu='dvf9919')),
                          ([('core.dvf9919', b'x' * 64), ('core.dvf9919', b'y' * 64)], {}),
                          ([('kernel', b'x' * 64)], {})):
            with self.assertRaises(ValueError, msg=repr((files[0][0], kw))):
                build(files, **kw)

    def test_too_big_for_its_partition(self):
        with self.assertRaises(ValueError):
            G.build([('core', bytes(1280 * 1024))], model='ht802', version='90.0.1.0', cpu='dvf9918')

    def test_partition_image(self):
        p = G.partition_image('base', b'\x22' * 5000, version='90.0.1.0', cpu='dvf9918', counter=7, when=(2026, 11, 15, 12, 0))
        h = G.FileHeader(p)
        self.assertEqual((h.magic, h.counter, h.image_id), (G.MAGIC, 7, 0x0D))
        self.assertEqual(G.checksum(p[0x200:0x200 + h.size]), h.checksum)
        self.assertEqual(p[0x200:0x200 + 5000], b'\x22' * 5000)


@unittest.skipUnless(os.path.exists(STOCK), 'stock firmware file not here: ' + STOCK)
class Stock(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.cs = G.parse(rd(STOCK))

    def test_lists(self):
        self.assertGreaterEqual(len(self.cs), 1)
        c = G.pick(self.cs, HT802)
        names = [f.name for f in c.files]
        for want in ('ht802boot.bin', 'ht802core.bin', 'ht802base.bin', 'ht802prog.bin'):
            self.assertIn(want, names)
        self.assertEqual(c.generation, 1)
        self.assertEqual(G.version_text(c.files[names.index('ht802core.bin')].version), '1.0.65.1')

    def test_verifies(self):
        c = G.pick(self.cs, HT802)
        self.assertEqual(G.verify(c, HT802), [])
        core = [f for f in c.files if f.name == 'ht802core.bin'][0].open()
        self.assertEqual(core.payload[:4], bytes.fromhex('27051956'))   # a U-Boot image inside
        self.assertEqual(core.cpu, 'dvf9918')

    def test_same_header_as_in_flash(self):
        # what the upgrader writes is the decrypted file, with the counter filled in
        path = os.path.join(FLASH, 'mtd_base.bin')
        if not os.path.exists(path):
            self.skipTest('no flash backup here')
        flash = rd(path)
        c = G.pick(self.cs, HT802)
        base = [f for f in c.files if f.name == 'ht802base.bin'][0].open()
        self.assertEqual(flash[:0x30], base.raw[:0x30])
        self.assertEqual(flash[0x34:0x200], base.raw[0x34:0x200])
        self.assertEqual(flash[0x200:0x200 + base.size], base.payload)

    @unittest.skipUnless(os.path.exists(OLD), 'old stock firmware file not here')
    def test_old_release_is_refused_as_on_the_unit(self):
        c = G.parse(rd(OLD))[0]
        self.assertIn('generation', ' / '.join(G.verify(c, HT802, bodies=False)))


@unittest.skipUnless(os.path.exists(STOCK33), 'stock HT802 1.0.33.4 file not here: ' + STOCK33)
class Stock1033(unittest.TestCase):
    """The firmware of the HT802 V3.0A of issue #115 (DVF9919, Program
    1.0.33.4): the stock file carries both processors' boot and core."""
    @classmethod
    def setUpClass(cls):
        cls.c = G.pick(G.parse(rd(STOCK33)), HT802)

    def test_both_processors(self):
        names = [f.name for f in self.c.files]
        for want in ('ht802boot.bin', 'ht802boot.dvf9919.bin', 'ht802core.bin', 'ht802core.dvf9919.bin', 'ht802base.bin', 'ht802prog.bin'):
            self.assertIn(want, names)
        cpu = {f.name: f.open(body=False).cpu for f in self.c.files}
        self.assertEqual((cpu['ht802core.bin'], cpu['ht802core.dvf9919.bin'], cpu['ht802base.bin'], cpu['ht802prog.bin']),
                         ('dvf9918', 'dvf9919', 'any', 'any'))

    def test_dvf9919_core_runs_from_its_own_ram(self):
        core = [f for f in self.c.files if f.name == 'ht802core.dvf9919.bin'][0].open()
        magic, _, _, _, load, entry = struct.unpack('>6I', core.payload[:24])
        self.assertEqual((magic, load, entry), (0x27051956, 0x40008000, 0x40008000))
        core18 = [f for f in self.c.files if f.name == 'ht802core.bin'][0].open()
        self.assertEqual(struct.unpack('>I', core18.payload[16:20])[0], 0xC8008000)

    def test_installs_on_both(self):
        # its container and files say generation 0: what a unit on 1.0.33,
        # which has no partition generation yet, is modelled with
        self.assertEqual(self.c.generation, 0)
        for cpu in ('dvf9918', 'dvf9919'):
            self.assertEqual(G.verify(self.c, HT802._replace(cpu=cpu, generation=0, required_bits=(0, 0, 0, 0x03FF)), bodies=False), [])

    def test_ours_installs_on_that_unit(self):
        # the unit of issue #115 as it is (1.0.33.4: generation 0, bits 0x03FF
        # in its own file) takes our shared file, and refuses the one without
        # its core as it did
        unit = HT802._replace(cpu='dvf9919', generation=0, required_bits=(0, 0, 0, 0x03FF))
        files = [('core', b'\x11' * 1000), ('core.dvf9919', b'\x44' * 1200), ('base', b'\x22' * 5000), ('prog', b'\x33' * 64)]
        c = G.pick(G.parse(G.build(files, model='ht802', version='90.0.1.0')), unit)
        self.assertEqual(G.verify(c, unit), [])
        self.assertIn('for cpu dvf9918', ' / '.join(G.verify(G.parse(ours())[0], unit)))


@unittest.skipUnless(os.path.exists(STOCK801), 'no stock HT801 file here: ' + STOCK801)
class StockHt801(unittest.TestCase):
    def test_what_it_carries(self):
        c = G.pick(G.parse(rd(STOCK801)), HT801)
        self.assertEqual(c.bits, G.MODELS['ht801'][1])
        for f in c.files:
            self.assertEqual(f.open(body=False).model_key, G.MODELS['ht801'][0])
        self.assertEqual(G.verify(c, HT801, bodies=False), [])

if __name__ == '__main__':
    unittest.main(verbosity=1)
