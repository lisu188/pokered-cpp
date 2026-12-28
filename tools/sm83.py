"""Translate a *known code interval* into C++ expressions at build time.

Addressing modes, immediate constants, branches, and costs are resolved here.
No decoder, instruction byte stream or fetch loop is linked into the game.
"""
from dataclasses import dataclass

REG = ("r.b", "r.c", "r.d", "r.e", "r.h", "r.l", "g.read(r.hl())", "r.a")
PAIRS = ("bc", "de", "hl", "sp")
STACK = ("bc", "de", "hl", "af")
ALU = ("add", "add", "sub", "sub", "andWith", "xorWith", "orWith", "compare")
ROTATE = ("rlc", "rrc", "rl", "rr", "sla", "sra", "swap", "srl")
CONDITION = ("!r.zero()", "r.zero()", "!r.carry()", "r.carry()")
THREE = {0x01, 0x08, 0x11, 0x21, 0x31, 0xc2, 0xc3, 0xc4, 0xca, 0xcc, 0xcd,
         0xd2, 0xd4, 0xda, 0xdc, 0xea, 0xfa}
TWO = {0x06, 0x0e, 0x10, 0x16, 0x18, 0x1e, 0x20, 0x26, 0x28, 0x2e, 0x30,
       0x36, 0x38, 0x3e, 0xc6, 0xcb, 0xce, 0xd6, 0xde, 0xe0, 0xe6, 0xe8,
       0xee, 0xf0, 0xf6, 0xf8, 0xfe}


def size(op):
    return 3 if op in THREE else (2 if op in TWO else 1)


def word(v):
    return f"0x{v & 65535:04x}"


def put(index, value):
    if index == 6:
        return f"g.write(r.hl(), {value});"
    return f"{REG[index]} = {value};"


def alu(index, value):
    return f"r.{ALU[index]}({value}{', true' if index in (1, 3) else ''});"


def pair_get(index):
    return "r.sp" if index == 3 else f"r.{PAIRS[index]}()"


def pair_set(index, value):
    return f"r.sp = {value};" if index == 3 else f"r.{PAIRS[index]}({value});"


@dataclass(frozen=True)
class Statement:
    body: str
    clocks: int = 0  # Zero indicates an explicit transfer with its own timing.
    target: int | None = None
    falls_through: bool = True


def cb(op):
    group, bit, index = op >> 6, (op >> 3) & 7, op & 7
    value = REG[index]
    if group == 1:
        return Statement(f"r.testBit({value}, {bit});", 12 if index == 6 else 8)
    if group == 0:
        expr = f"r.{ROTATE[bit]}({value})"
    elif group == 2:
        expr = f"Byte({value} & 0x{255 ^ (1 << bit):02x})"
    else:
        expr = f"Byte({value} | 0x{1 << bit:02x})"
    return Statement(put(index, expr), 16 if index == 6 else 8)


def decode(pc, ins):
    op = ins[0]
    if len(ins) != size(op):
        raise ValueError(f"truncated operation at {pc:04x}")
    if op == 0xcb:
        return cb(ins[1])

    after = (pc + len(ins)) & 0xffff
    arg = int.from_bytes(ins[1:], "little")
    byte = f"0x{arg:02x}"
    addr, resume = word(arg), word(after)
    rel = (after + (arg - 256 if arg & 128 else arg)) & 0xffff
    x, y, z = op >> 6, (op >> 3) & 7, op & 7
    p, q = y >> 1, y & 1

    def transfer(body, target=None, conditional=None, otherwise=0):
        if conditional is None:
            return Statement("return " + body + ";", 0, target, False)
        return Statement(f"if ({CONDITION[conditional]}) return {body}; "
                         f"return g.go({resume}, {otherwise});", 0, target)

    if x == 0:
        if z == 0:
            if y == 0:
                return Statement("", 4)
            if y == 1:
                return Statement(f"g.write16({addr}, r.sp);", 20)
            if y == 2:
                raise ValueError(f"unexpected STOP in game code at {pc:04x}")
            return transfer(f"g.go({word(rel)}, 12)", rel, y - 4 if y >= 4 else None, 8)
        if z == 1:
            if not q:
                return Statement(pair_set(p, addr), 12)
            return Statement(f"r.addHL({pair_get(p)});", 8)
        if z == 2:
            dest = ("r.bc()", "r.de()", "r.nextHL()", "r.prevHL()")[p]
            return Statement(f"r.a = g.read({dest});" if q else f"g.write({dest}, r.a);", 8)
        if z == 3:
            return Statement(pair_set(p, f"Word({pair_get(p)} {'-' if q else '+'} 1)"), 8)
        if z in (4, 5):
            return Statement(put(y, f"r.{'inc' if z == 4 else 'dec'}({REG[y]})"),
                             12 if y == 6 else 4)
        if z == 6:
            return Statement(put(y, byte), 12 if y == 6 else 8)
        if y < 4:
            return Statement(f"r.a = r.{ROTATE[y]}(r.a); r.f &= Registers::C;", 4)
        return Statement(("r.decimalAdjust();", "r.complement();", "r.setCarry();",
                          "r.flipCarry();")[y - 4], 4)
    if x == 1:
        if op == 0x76:
            return Statement(f"g.halted = true; return g.go({resume}, 4);")
        return Statement(put(y, REG[z]) if y != z else "", 8 if 6 in (y, z) else 4)
    if x == 2:
        return Statement(alu(y, REG[z]), 8 if z == 6 else 4)

    if z == 0:
        if y < 4:
            return transfer("g.ret(20)", conditional=y, otherwise=8)
        port = word(arg + 0xff00)
        if y == 6 and arg in (4, 0x44):
            # DIV and LY are sampled at the start of the final M-cycle.
            return Statement(f"r.a = g.read({port}); g.advance(4);", 8)
        return (Statement(f"g.write({port}, r.a);", 12),
                Statement(f"r.sp = r.offsetSP({byte});", 16),
                Statement(f"r.a = g.read({port});", 12),
                Statement(f"r.hl(r.offsetSP({byte}));", 12))[y - 4]
    if z == 1:
        if not q:
            return Statement(f"r.{STACK[p]}(g.pop());", 12)
        return (transfer("g.ret()"), transfer("g.reti()"), transfer("g.go(r.hl(), 4)"),
                Statement("r.sp = r.hl();", 8))[p]
    if z == 2:
        if y < 4:
            return transfer(f"g.go({addr}, 16)", arg, y, 12)
        dest = addr if q else "Word(0xff00 + r.c)"
        return Statement(f"r.a = g.read({dest});" if y >= 6 else f"g.write({dest}, r.a);",
                         16 if q else 8)
    if z == 3:
        if y == 0:
            return transfer(f"g.go({addr}, 16)", arg)
        if y in (6, 7):
            return Statement("g.disableInterrupts();" if y == 6 else "g.enableInterrupts();", 4)
    if z == 4 and y < 4:
        return transfer(f"g.call({addr}, {resume})", arg, y, 12)
    if z == 5:
        if not q:
            return Statement(f"g.push(r.{STACK[p]}());", 16)
        if p == 0:
            return transfer(f"g.call({addr}, {resume})", arg)
    if z == 6:
        return Statement(alu(y, byte), 8)
    if z == 7:
        return transfer(f"g.call({word(8 * y)}, {resume}, 16)", 8 * y)
    raise ValueError(f"invalid opcode {op:02x} in source at {pc:04x}")
