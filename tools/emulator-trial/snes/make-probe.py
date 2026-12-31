#!/usr/bin/env python3
"""Generate a scratch-only LoROM test cartridge from original 65816 and SPC700 code."""
from pathlib import Path
import struct
import sys
import zipfile


def generate(variant):
    # Boot upload to SPC700 RAM. Use DSP noise on channel 0 to test audio.
    spc = bytearray()
    for reg, value in ((0x6c, 0x3b), (0x0c, 40), (0x1c, 40),
                       (0x00, 70), (0x01, 70), (0x02, 0), (0x03, 0),
                       (0x05, 0), (0x07, 120), (0x3d, 1), (0x5c, 0), (0x4c, 1)):
        spc.extend([0x8f, reg, 0xf2, 0x8f, value, 0xf3])
    spc.extend([0x8f, 0x6e, 0xf4, 0x2f, 0xfe])  # acknowledge and idle

    code = bytearray()

    def emit(*values):
        code.extend(values)

    def store(addr, value):
        emit(0xa9, value, 0x8d, addr & 255, addr >> 8)

    def wait(value):
        emit(0xad, 0x40, 0x21, 0xc9, value, 0xd0, 0xf9)

    emit(0x78, 0xd8)  # SEI, CLD. Emulation mode, 8-bit A/X/Y.
    store(0x2100, 0x80)
    for addr in (0x4200, 0x420b, 0x420c, 0x212c, 0x212d, 0x2130, 0x2131):
        store(addr, 0)
    wait(0xaa)
    store(0x2142, 0)
    store(0x2143, 2)
    store(0x2141, 1)
    store(0x2140, 0xcc)
    wait(0xcc)
    for index, value in enumerate(spc):
        store(0x2141, value)
        store(0x2140, index)
        wait(index)
    store(0x2141, 0)
    store(0x2140, len(spc) + 1)
    wait(0x6e)
    if variant == 'dsp1':
        # Multiply 0.5 x 0.5 in 1.15 fixed point, using DSP-1 command 00.
        for value in (0, 0, 0x40, 0, 0x40):
            emit(0xa9, value, 0x8f, 0, 0x80, 0x30)
            emit(*([0xea] * 50))
        for value in (0, 0x20):
            emit(0xaf, 0, 0x80, 0x30, 0xc9, value, 0xd0, 0xfe)
    elif variant == 'dsp2':
        # DSP-2 unsigned multiply, command 09.
        for value in (9, 3, 0, 4, 0):
            emit(0xa9, value, 0x8f, 0, 0x80, 0x20)
            emit(*([0xea] * 50))
        for value in (12, 0, 0, 0):
            emit(0xaf, 0, 0x80, 0x20, 0xc9, value, 0xd0, 0xfe)
    elif variant == 'superfx':
        # GSU version register.
        emit(0xad, 0x3b, 0x30, 0xc9, 4, 0xd0, 0xfe)
    elif variant == 'cx4':
        # CX4 on-chip RAM, reflected in the paired bank.
        store(0x6011, 0x55)
        emit(0xaf, 0x11, 0x60, 0x80, 0xc9, 0x55, 0xd0, 0xfe)
    elif variant == 'sa1':
        # Unlock shared SA-1 IRAM, write via bank 0, read through the high mirror.
        store(0x2229, 0xff)
        store(0x30c2, 0x68)
        emit(0xaf, 0xc2, 0x30, 0x80, 0xc9, 0x68, 0xd0, 0xfe)
    elif variant == 'sdd1':
        # S-DD1 memory map register, without attempting to exercise the codec.
        store(0x4804, 2)
        emit(0xad, 4, 0x48, 0xc9, 2, 0xd0, 0xfe)
    store(0x4200, 1)  # Automatic gamepad read
    store(0x2100, 15)
    emit(0xa2, 0)  # X is the display counter
    loop = len(code)
    emit(0xad, 0x12, 0x42, 0x30, 0xfb)  # wait for VBlank low
    emit(0xad, 0x12, 0x42, 0x10, 0xfb)  # wait for VBlank high
    emit(*([0xea] * 12))
    emit(0xad, 0x12, 0x42, 0x29, 1, 0xd0, 0xf9)  # wait for JOY busy to clear
    emit(0xe8, 0x9c, 0x21, 0x21, 0x8a, 0x29, 31, 0x8d, 0x22, 0x21)
    emit(0xad, 0x19, 0x42, 0x29, 0x80, 0x4a, 0x8d, 0x22, 0x21)
    if variant in ('plain', 'pal'):
        # Leave a recognizable SRAM signature, frame count and latched B button.
        emit(0xa9, 0x6e, 0x8f, 0, 0, 0x70, 0x8a, 0x8f, 1, 0, 0x70)
        emit(0xad, 0x19, 0x42, 0x0f, 2, 0, 0x70, 0x8f, 2, 0, 0x70)
    emit(0x80, (loop - len(code) - 2) & 255)
    mode, chip, ram = {
        'plain': (0x20, 2, 3), 'pal': (0x20, 2, 3),
        'dsp1': (0x20, 3, 0), 'dsp2': (0x20, 5, 5),
        'superfx': (0x20, 0x13, 5), 'cx4': (0x20, 0xf3, 0),
        'sa1': (0x23, 0x35, 5), 'sdd1': (0x32, 0x43, 0)
    }[variant]
    size = 5 if variant in ('plain', 'pal') else 10
    rom = bytearray(1024 << size)
    rom[:len(code)] = code
    rom[0x7fbd] = ram
    rom[0x7fbf] = 0x10 if variant == 'cx4' else 0
    rom[0x7fc0:0x7fd5] = b'GB SIGNAL TEST'.ljust(21)
    rom[0x7fd5:0x7fdc] = bytes([mode, chip, size, ram, 2 if variant == 'pal' else 1, 1, 0])
    struct.pack_into('<H', rom, 0x7ffc, 0x8000)
    checksum = (sum(rom) + 510) & 65535
    struct.pack_into('<HH', rom, 0x7fdc, checksum ^ 65535, checksum)
    assert sum(rom) & 65535 == checksum
    return rom


if __name__ == '__main__':
    out = Path(sys.argv[1])
    out.mkdir(exist_ok=True)
    for variant in ('plain', 'pal', 'dsp1', 'dsp2', 'superfx', 'cx4', 'sa1', 'sdd1'):
        (out / (variant + '.sfc')).write_bytes(generate(variant))
    rom = generate('plain')
    (out / 'clean.smc').write_bytes(rom)
    (out / 'copier.smc').write_bytes(bytes(512) + rom)
    with zipfile.ZipFile(out / 'archive.zip', 'w') as z:
        z.writestr(zipfile.ZipInfo('signal.sfc'), rom, zipfile.ZIP_DEFLATED)
    # bsnes strips headers only for multiples of 512 KiB; check that boundary too.
    rom.extend(bytes(512 * 1024 - len(rom)))
    rom[0x7fd7] = 9
    checksum = sum(rom) & 65535
    struct.pack_into('<HH', rom, 0x7fdc, checksum ^ 65535, checksum)
    (out / 'wide.smc').write_bytes(bytes(512) + rom)
