"""Generate a small Wii program to check IOS networking through the Libretro RAM API."""
import argparse
import struct
from pathlib import Path

# PowerPC D-form instructions. r3 = uncached MEM1, r4 = IPC registers.
code = []


def emit(*words):
    code.extend(words)


def d(op, rt, ra, imm):
    return op << 26 | rt << 21 | ra << 16 | (imm & 0xffff)


def const(reg, value):
    emit(d(15, reg, 0, value >> 16), d(24, reg, reg, value))


def put(offset, value):
    const(5, value)
    emit(d(36, 5, 3, offset))


def copy_word(src, dst):
    emit(d(32, 5, 3, src), d(36, 5, 3, dst))


def ipc(cmd):
    if cmd != 1:
        copy_word(0x204, 8)  # IOS writes the command over the fd on each reply.
    put(0, cmd)
    put(4, 0xdeadbeef)
    # IOS can also acknowledge its own boot. Consume every ACK until
    # the reply is ready, and then acknowledge the reply.
    const(5, BASE)
    emit(0x7c0004ac, d(36, 5, 4, 0), d(14, 5, 0, 1), d(36, 5, 4, 4))
    emit(d(32, 6, 4, 4), d(28, 6, 7, 2), 0x41820010,
         d(36, 7, 4, 4), d(36, 8, 4, 0x30), 0x4bffffec,
         d(28, 6, 6, 4), 0x4182ffe4)
    emit(d(14, 5, 0, 4), d(36, 5, 4, 4), 0x7c0004ac)


BASE = 0x100000
const(3, 0xc0000000 | BASE)
const(4, 0xcd000000)
const(8, 0x40000000)
emit(d(14, 5, 0, 6), d(36, 5, 4, 4), d(36, 8, 4, 0x30))
put(0x200, 0x57494900)
path = b'/dev/net/ip/top\0'
for i in range(0, len(path), 4):
    put(0x40 + i, int.from_bytes(path[i:i+4], 'big'))
put(12, BASE + 0x40)
put(16, 0)
ipc(1)  # OPEN
copy_word(4, 0x204)
for i in range(16, 32, 4):
    put(i, 0)
put(12, 16)  # IOCTL_SO_GETHOSTID
ipc(6)
copy_word(4, 0x208)
for index, option in enumerate((0x4003, 0x4006)):
    put(12, 28)  # IOCTLV_SO_GETINTERFACEOPT
    put(16, 1)
    put(20, 2)
    put(24, BASE + 0x80)
    result = 0x240 + 0x40 * index
    for v, (ptr, size) in enumerate(((0xc0, 8), (result, 32), (result + 32, 4))):
        put(0x80 + v * 8, BASE + ptr)
        put(0x84 + v * 8, size)
    put(0xc0, 0xfffe)
    put(0xc4, option)
    put(result + 4, 0)
    put(result + 32, 32)
    ipc(7)
    copy_word(4, 0x20c + 4 * index)
ipc(2)  # CLOSE
copy_word(4, 0x214)
put(0x200, 0x57494901)
emit(0x7c0004ac, 0x48000000, 0x7c13fba6)  # Done, idle, Wii mode marker.
while len(code) % 8:
    emit(0x60000000)
header = bytearray(256)
for offset, value in ((0, 256), (0x48, 0x80004000), (0x90, 4 * len(code)), (0xe0, 0x80004000)):
    struct.pack_into('>I', header, offset, value)

def check(data):
    # Big-endian MEM1 from retro_get_memory_data(RETRO_MEMORY_SYSTEM_RAM).
    if len(data) < BASE + 0x2c0:
        raise ValueError("Truncated MEM1 dump")
    words = struct.unpack_from(">48I", data, BASE + 0x200)
    if words[0] != 0x57494901:
        raise ValueError("IOS probe did not finish")
    if words[1] >= 0x80000000 or any(words[3:6]):
        raise ValueError("IOS open, interface query or close failed")
    if words[2] != 0x0A00011E:
        raise ValueError("Unexpected host ID")
    if words[16:19] != (words[2], 0xFFFFFF00, 0x0A0001FF) or words[24] != 12:
        raise ValueError("Inconsistent interface data")
    if words[32:36] != (0, 0, 0x0A000101, 1) or words[40] != 24:
        raise ValueError("Inconsistent routing table")
    print("PASS Wii IOS host ID, address table and routing table")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--dol", type=Path, help="Generate a diagnostic Wii executable")
    mode.add_argument("--mem1", type=Path, help="Check a raw MEM1 dump from the running diagnostic")
    args = parser.parse_args()
    if args.dol:
        with args.dol.open("xb") as output:
            output.write(header + struct.pack(">%dI" % len(code), *code))
    else:
        with args.mem1.open("rb") as dump:
            check(dump.read(BASE + 0x300))
