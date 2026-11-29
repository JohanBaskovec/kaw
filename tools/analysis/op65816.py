"""65816 opcode table and single-instruction decoder.

Modes:
  imp acc immM immX imm8 imm16 dp dpx dpy dpi dpix dpiy dpil dpily
  abs absx absy absl abslx absi absix absil rel8 rel16 sr sriy blk
"""

_TABLE = """
brk imm8|ora dpix|cop imm8|ora sr|tsb dp|ora dp|asl dp|ora dpil|php imp|ora immM|asl acc|phd imp|tsb abs|ora abs|asl abs|ora absl
bpl rel8|ora dpiy|ora dpi|ora sriy|trb dp|ora dpx|asl dpx|ora dpily|clc imp|ora absy|inc acc|tcs imp|trb abs|ora absx|asl absx|ora abslx
jsr abs|and dpix|jsl absl|and sr|bit dp|and dp|rol dp|and dpil|plp imp|and immM|rol acc|pld imp|bit abs|and abs|rol abs|and absl
bmi rel8|and dpiy|and dpi|and sriy|bit dpx|and dpx|rol dpx|and dpily|sec imp|and absy|dec acc|tsc imp|bit absx|and absx|rol absx|and abslx
rti imp|eor dpix|wdm imm8|eor sr|mvp blk|eor dp|lsr dp|eor dpil|pha imp|eor immM|lsr acc|phk imp|jmp abs|eor abs|lsr abs|eor absl
bvc rel8|eor dpiy|eor dpi|eor sriy|mvn blk|eor dpx|lsr dpx|eor dpily|cli imp|eor absy|phy imp|tcd imp|jml absl|eor absx|lsr absx|eor abslx
rts imp|adc dpix|per rel16|adc sr|stz dp|adc dp|ror dp|adc dpil|pla imp|adc immM|ror acc|rtl imp|jmp absi|adc abs|ror abs|adc absl
bvs rel8|adc dpiy|adc dpi|adc sriy|stz dpx|adc dpx|ror dpx|adc dpily|sei imp|adc absy|ply imp|tdc imp|jmp absix|adc absx|ror absx|adc abslx
bra rel8|sta dpix|brl rel16|sta sr|sty dp|sta dp|stx dp|sta dpil|dey imp|bit immM|txa imp|phb imp|sty abs|sta abs|stx abs|sta absl
bcc rel8|sta dpiy|sta dpi|sta sriy|sty dpx|sta dpx|stx dpy|sta dpily|tya imp|sta absy|txs imp|txy imp|stz abs|sta absx|stz absx|sta abslx
ldy immX|lda dpix|ldx immX|lda sr|ldy dp|lda dp|ldx dp|lda dpil|tay imp|lda immM|tax imp|plb imp|ldy abs|lda abs|ldx abs|lda absl
bcs rel8|lda dpiy|lda dpi|lda sriy|ldy dpx|lda dpx|ldx dpy|lda dpily|clv imp|lda absy|tsx imp|tyx imp|ldy absx|lda absx|ldx absy|lda abslx
cpy immX|cmp dpix|rep imm8|cmp sr|cpy dp|cmp dp|dec dp|cmp dpil|iny imp|cmp immM|dex imp|wai imp|cpy abs|cmp abs|dec abs|cmp absl
bne rel8|cmp dpiy|cmp dpi|cmp sriy|pei dpi|cmp dpx|dec dpx|cmp dpily|cld imp|cmp absy|phx imp|stp imp|jml absil|cmp absx|dec absx|cmp abslx
cpx immX|sbc dpix|sep imm8|sbc sr|cpx dp|sbc dp|inc dp|sbc dpil|inx imp|sbc immM|nop imp|xba imp|cpx abs|sbc abs|inc abs|sbc absl
beq rel8|sbc dpiy|sbc dpi|sbc sriy|pea imm16|sbc dpx|inc dpx|sbc dpily|sed imp|sbc absy|plx imp|xce imp|jsr absix|sbc absx|inc absx|sbc abslx
"""

OPS = []
for row in _TABLE.strip().splitlines():
    for cell in row.split("|"):
        mn, mode = cell.split()
        OPS.append((mn, mode))
assert len(OPS) == 256

_FIXED = {"imp": 1, "acc": 1, "imm8": 2, "imm16": 3, "dp": 2, "dpx": 2, "dpy": 2,
          "dpi": 2, "dpix": 2, "dpiy": 2, "dpil": 2, "dpily": 2, "abs": 3, "absx": 3,
          "absy": 3, "absl": 4, "abslx": 4, "absi": 3, "absix": 3, "absil": 3,
          "rel8": 2, "rel16": 3, "sr": 2, "sriy": 2, "blk": 3}

# Instructions after which execution does not fall through.
STOPS = {"rts", "rtl", "rti", "jmp", "jml", "bra", "brl", "stp", "brk", "cop"}
BRANCHES = {"bpl", "bmi", "bvc", "bvs", "bcc", "bcs", "bne", "beq", "bra", "brl"}


def length(op, m, x):
    mn, mode = OPS[op]
    if mode == "immM":
        return 2 if m else 3
    if mode == "immX":
        return 2 if x else 3
    return _FIXED[mode]


def decode(read, pc, m, x):
    """Decode one instruction at 24-bit pc. read(addr) -> byte.
    Returns dict: mn, mode, len, operand(int|None), target(int|None, 24-bit)."""
    op = read(pc)
    mn, mode = OPS[op]
    n = length(op, m, x)
    b = [read(((pc & 0xFF0000) | ((pc + i) & 0xFFFF))) for i in range(1, n)]
    val = 0
    for i, v in enumerate(b):
        val |= v << (8 * i)
    bank = pc & 0xFF0000
    nxt = (pc & 0xFFFF) + n
    target = None
    if mode == "rel8":
        target = bank | ((nxt + (val - 256 if val & 0x80 else val)) & 0xFFFF)
    elif mode == "rel16":
        target = bank | ((nxt + (val - 65536 if val & 0x8000 else val)) & 0xFFFF)
    elif mn in ("jmp", "jsr") and mode == "abs":
        target = bank | val
    elif mn in ("jml", "jsl") and mode == "absl":
        target = val
    return {"op": op, "mn": mn, "mode": mode, "len": n, "operand": val if n > 1 else None,
            "bytes": b, "target": target}


def fmt(ins, pc):
    """Text in MAME-like syntax, so it can be compared against MAME traces."""
    mn, mode, v = ins["mn"], ins["mode"], ins["operand"]
    n = ins["len"]
    if mode in ("imp",):
        return mn
    if mode == "acc":
        return mn + " a"
    if mode in ("immM", "immX", "imm8", "imm16"):
        if mn == "pea":
            return "pea $%04x" % v
        return "%s #$%0*x" % (mn, 2 * (n - 1), v)
    if mode == "dp":
        return "%s $%02x" % (mn, v)
    if mode == "dpx":
        return "%s $%02x,x" % (mn, v)
    if mode == "dpy":
        return "%s $%02x,y" % (mn, v)
    if mode == "dpi":
        return "%s ($%02x)" % (mn, v)
    if mode == "dpix":
        return "%s ($%02x,x)" % (mn, v)
    if mode == "dpiy":
        return "%s ($%02x),y" % (mn, v)
    if mode == "dpil":
        return "%s [$%02x]" % (mn, v)
    if mode == "dpily":
        return "%s [$%02x],y" % (mn, v)
    if mode == "abs":
        return "%s $%04x" % (mn, v)
    if mode == "absx":
        return "%s $%04x,x" % (mn, v)
    if mode == "absy":
        return "%s $%04x,y" % (mn, v)
    if mode == "absl":
        return "%s $%06x" % (mn, v)
    if mode == "abslx":
        return "%s $%06x,x" % (mn, v)
    if mode == "absi":
        return "%s ($%04x)" % (mn, v)
    if mode == "absix":
        return "%s ($%04x,x)" % (mn, v)
    if mode == "absil":
        return "%s [$%04x]" % (mn, v)
    if mode in ("rel8", "rel16"):
        return "%s $%04x" % (mn, ins["target"] & 0xFFFF)
    if mode == "sr":
        return "%s $%02x,s" % (mn, v)
    if mode == "sriy":
        return "%s ($%02x,s),y" % (mn, v)
    if mode == "blk":
        return "%s $%02x,$%02x" % (mn, v & 0xFF, v >> 8)
    return mn
