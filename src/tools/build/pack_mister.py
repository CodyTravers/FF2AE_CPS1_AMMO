"""Pack a megaman-layout ROM set (tools/build/pack_cps1.py) for MiSTer's JTCPS1 core: a zip and its MRA.

usage: python3 -I pack_mister.py <rom dir> <out dir> <zip name> <MRA title> [DIP defaults]

The zip holds the set's files under megaman's names; the MRA names each part by CRC, so MiSTer takes
them from this zip alone. The MRA's first part is JTCPS1's configuration: megaman's (mame2mra.toml:
CPS-B-21 registers, mapper 0x1B, RCM63B's bank offsets and masks) with the in2 register at 0x36, where
the game reads player 3 (docs/real_hardware_audit.md I1), and the CPS-A board byte 03 (bit 0: 12 MHz; bits 3-1 = 001:
the extra CPS-B inputs, three players, as kod's; jtcps1 README "MRA Format"). JTCPS1 answers 0x36 with MiSTer's third
pad (its directions, buttons 1-2, Coin and Start: jtcps1_mmr.v in2).
The MRA's DIP defaults are ff,ff,ff (every switch Off: the factory settings, C5 Players 2); [DIP defaults] gives others
as three hex bytes, e.g. ff,ff,ef: C5 On, 3 players.
"""
import os
import sys
import zipfile
import zlib

PROGRAM = ("rcmu_23b.8f", "rcmu_22b.7f", "rcmu_21a.6f")
Z80, OKI = "rcm_09.11a", ("rcm_18.11c", "rcm_19.12c")
GFX = (("rcm_01.3a", "rcm_02.4a", "rcm_03.5a", "rcm_04.6a"), ("rcm_05.7a", "rcm_06.8a", "rcm_07.9a", "rcm_08.10a"),
       ("rcm_10.3c", "rcm_11.4c", "rcm_12.5c", "rcm_13.6c"), ("rcm_14.7c", "rcm_15.8c", "rcm_16.9c", "rcm_17.10c"))
MAPS = ("00000021", "00002100", "00210000", "21000000")
HEADER = """            00 06 40 06 40 07 FF FF
            FF FF FF FF FF FF FF FF
            32 FF 00 02 04 06 26 28
            2A 2C 2E 36 00 30 02 04
            08 30 1B 40 C8 73 77 03
            FF FF FF FF FF FF FF FF
            FF FF FF FF FF FF FF FF
            FF FF FF FF FF FF FF FF"""
DIPS = """    <switches page_id="1" page_name="Switches" base="8" default="{dsw}">
        <!-- every switch Off = factory settings -->
        <dip name="Coin A" bits="0,2" ids="4C1C,3C1C,2C1C,1C6C,1C4C,1C3C,1C2C,1C1C"/>
        <dip name="Coin B" bits="3,5" ids="4C1C,3C1C,2C1C,1C6C,1C4C,1C3C,1C2C,1C1C"/>
        <dip name="2 Credits to Start" bits="6" ids="On,Off"/>
        <dip name="Infinite Time" bits="7" ids="On,Off"/>
        <dip name="Difficulty" bits="8,10" ids="Medium,Hard,Harder,Hardest,Easiest,Easier,Easy,Normal"/>
        <dip name="Difficulty 2" bits="11,12" ids="Hard,Hardest,Easy,Normal"/>
        <dip name="Extra Life" bits="13,14" ids="None,100k+every 200k,200k,100k"/>
        <dip name="Players Hit Each Other" bits="15" ids="No,Yes"/>
        <dip name="Lives" bits="16,17" ids="1,4,3,2"/>
        <dip name="Free Play" bits="18" ids="On,Off"/>
        <dip name="Freeze" bits="19" ids="On,Off"/>
        <dip name="Players" bits="20" ids="3,2"/>
        <dip name="Demo Sounds" bits="21" ids="Off,On"/>
        <dip name="Allow Continue" bits="22" ids="No,Yes"/>
        <dip name="Game Mode" bits="23" ids="Test,Game"/>
    </switches>
    <buttons names="Attack,Jump,-,-,-,-,Start,Coin,Core credits" default="A,B,Start,Select,-" count="2"/>"""


def main():
    src, out, name, title = sys.argv[1:5]
    dsw = sys.argv[5] if len(sys.argv) > 5 else "ff,ff,ff"
    os.makedirs(out, exist_ok=True)
    files = list(PROGRAM) + [Z80] + list(OKI) + [n for g in GFX for n in g]
    data = {n: open(os.path.join(src, n), "rb").read() for n in files}
    crc = {n: f"{zlib.crc32(d) & 0xFFFFFFFF:08x}" for n, d in data.items()}
    with zipfile.ZipFile(os.path.join(out, name + ".zip"), "w", zipfile.ZIP_DEFLATED) as z:
        for n in files:                       # fixed time stamps and modes: the same bytes on every run
            i = zipfile.ZipInfo(n, (1980, 1, 1, 0, 0, 0))
            i.compress_type, i.external_attr = zipfile.ZIP_DEFLATED, 0o644 << 16
            z.writestr(i, data[n])
    part = lambda n, extra="": f'            <part name="{n}" crc="{crc[n]}"{extra}/>'
    lines = ['<misterromdescription>', f'    <name>{title}</name>', f'    <setname>{name}</setname>',
             '    <rbf>jtcps1</rbf>', '    <mameversion>0251</mameversion>', '    <year>2026</year>',
             '    <manufacturer>AMMO</manufacturer>', '    <players>3</players>', '    <joystick>8</joystick>',
             '    <rotation>horizontal</rotation>', '    <region>World</region>',
             f'    <rom index="0" zip="{name}.zip" md5="None">', '        <part>', HEADER, '        </part>',
             '        <!-- maincpu - starts at 0x0 - length 0x180000 -->']
    lines += [part(n)[4:] for n in PROGRAM]
    lines += ['        <!-- audiocpu - starts at 0x180000 - length 0x10000 -->', part(Z80)[4:],
              '        <!-- oki - starts at 0x190000 - length 0x40000 -->'] + [part(n)[4:] for n in OKI]
    lines.append('        <!-- gfx - starts at 0x1D0000 - length 0x800000 -->')
    for g in GFX:
        lines.append('        <interleave output="64">')
        lines += [part(n, f' map="{m}"') for n, m in zip(g, MAPS)]
        lines.append('        </interleave>')
    lines += ['    </rom>', '    <rom index="1">', '        <part>00</part>', '    </rom>', DIPS.replace("{dsw}", dsw), '</misterromdescription>']
    open(os.path.join(out, title + ".mra"), "w").write("\n".join(lines) + "\n")
    print(f"{out}/{name}.zip, {out}/{title}.mra")


if __name__ == "__main__":
    main()
