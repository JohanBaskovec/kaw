"""LoROM access for the King Arthur's World ROM (512 KB, banks $00-$0F, mirrored at $80-$8F)."""
import hashlib, os

EXPECTED_SHA256 = "aca9eb59d6783e2cae3787c69053888fea98f5dfe4c8af8b5a6360e0afb3b5d7"
DEFAULT_PATH = os.path.join(os.path.dirname(__file__), "..", "..", "rom", "kaw.sfc")


class Rom:
    def __init__(self, path=DEFAULT_PATH):
        self.data = open(path, "rb").read()
        if hashlib.sha256(self.data).hexdigest() != EXPECTED_SHA256:
            raise SystemExit("ROM checksum mismatch: expected King Arthur's World (USA) v1.0")

    def offset(self, addr):
        """24-bit SNES address -> file offset, or None if not ROM."""
        bank, lo = (addr >> 16) & 0x7F, addr & 0xFFFF
        if bank >= 0x7E or lo < 0x8000:
            return None   # WRAM, I/O, or the low half of a LoROM bank
        off = (bank & 0x3F) * 0x8000 + (lo - 0x8000)
        return off % len(self.data)

    def is_rom(self, addr):
        return self.offset(addr) is not None

    def read(self, addr):
        o = self.offset(addr)
        if o is None:
            raise KeyError("not ROM: %06X" % addr)
        return self.data[o]

    def addr(self, off):
        return ((off // 0x8000) << 16) | (0x8000 + off % 0x8000)
