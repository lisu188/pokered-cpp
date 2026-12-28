#!/usr/bin/env python3
"""Verify English Red control flow using just the local cartridge and translated PCs.

The addresses identify source structures, not runtime dispatch overrides.
The game's live bank and memory still decide the destination.
"""

from collections import Counter


# The 41 home-bank calls and jumps into the switchable window. Each key is
# the caller's PC, each value the bank of the target named by the source.
HOMEBANK = {
    0x01a4: 0x03, 0x04b2: 0x01, 0x0945: 0x01, 0x0948: 0x01, 0x094e: 0x01,
    0x0989: 0x01, 0x098c: 0x01, 0x13c2: 0x0f, 0x1500: 0x1d, 0x1f9e: 0x01,
    0x2001: 0x01, 0x205b: 0x01, 0x2080: 0x02, 0x2089: 0x08, 0x208c: 0x08,
    0x2091: 0x1f, 0x23f8: 0x02, 0x2402: 0x08, 0x2408: 0x1f, 0x2438: 0x01,
    0x2a12: 0x05, 0x2a49: 0x01, 0x2a84: 0x01, 0x2b54: 0x04, 0x2b59: 0x04,
    0x2b5e: 0x04, 0x2b63: 0x04, 0x2b68: 0x04, 0x2b6d: 0x04, 0x2bc5: 0x03,
    0x2bda: 0x03, 0x2d34: 0x01, 0x30ce: 0x03, 0x30f2: 0x01, 0x3819: 0x1e,
    0x3879: 0x1c, 0x38c6: 0x0d, 0x3a5d: 0x03, 0x3a72: 0x03, 0x3e7d: 0x13,
    0x3ec5: 0x11,
}

# 98 per-map script tables plus the three NPC movement tables.
# (bank, table address, number of 16-bit pointers)
SCRIPT_TABLES = (
    (0x06, 0x4e73, 7), (0x06, 0x4ffd, 4), (0x06, 0x5243, 7), (0x06, 0x549d, 5),
    (0x06, 0x57dc, 5), (0x06, 0x5b47, 2), (0x06, 0x5d9a, 3), (0x06, 0x5fb6, 3),
    (0x06, 0x61f0, 3), (0x06, 0x6442, 5), (0x06, 0x6510, 2), (0x06, 0x657d, 2),
    (0x07, 0x4a34, 2), (0x07, 0x4b28, 19), (0x07, 0x5495, 3), (0x07, 0x5f3f, 2),
    (0x07, 0x604a, 2), (0x07, 0x610d, 2), (0x07, 0x61d3, 2), (0x07, 0x62d9, 3),
    (0x07, 0x669e, 3), (0x07, 0x6776, 6), (0x11, 0x4326, 3), (0x11, 0x44ef, 3),
    (0x11, 0x49b1, 3), (0x11, 0x4c0e, 3), (0x11, 0x4e3a, 4), (0x11, 0x5238, 4),
    (0x11, 0x54ae, 4), (0x11, 0x5f03, 3), (0x11, 0x5ffe, 3), (0x11, 0x65fb, 4),
    (0x11, 0x67ad, 5), (0x12, 0x494e, 4), (0x12, 0x4c12, 3), (0x12, 0x56cf, 4),
    (0x12, 0x5887, 4), (0x12, 0x59db, 3), (0x12, 0x5d63, 6), (0x14, 0x4d1c, 3),
    (0x14, 0x4ebe, 8), (0x14, 0x5213, 3), (0x14, 0x53cb, 5), (0x14, 0x5622, 3),
    (0x14, 0x57eb, 3), (0x14, 0x5c17, 6), (0x14, 0x6047, 3), (0x14, 0x6235, 3),
    (0x14, 0x6430, 3), (0x15, 0x550b, 3), (0x15, 0x566b, 3), (0x15, 0x56cf, 3),
    (0x15, 0x5831, 3), (0x15, 0x59e6, 3), (0x15, 0x5b8d, 3), (0x15, 0x5d57, 3),
    (0x15, 0x5efe, 3), (0x15, 0x6577, 3), (0x16, 0x50c3, 3), (0x16, 0x51c9, 3),
    (0x16, 0x5349, 3), (0x16, 0x545f, 3), (0x16, 0x5611, 4), (0x16, 0x57c1, 3),
    (0x16, 0x5951, 4), (0x16, 0x5ada, 3), (0x16, 0x5d80, 3), (0x16, 0x5fbe, 3),
    (0x16, 0x6180, 3), (0x16, 0x62fa, 5), (0x16, 0x64b2, 4), (0x17, 0x40bc, 2),
    (0x17, 0x4109, 2), (0x17, 0x43ca, 4), (0x17, 0x46f8, 4), (0x17, 0x4a95, 4),
    (0x17, 0x4d7b, 4), (0x17, 0x5053, 4), (0x17, 0x5885, 3), (0x17, 0x5a3a, 3),
    (0x18, 0x4509, 3), (0x18, 0x46df, 3), (0x18, 0x4809, 3), (0x18, 0x4945, 3),
    (0x18, 0x4b0d, 5), (0x18, 0x4d23, 5), (0x18, 0x5120, 3), (0x18, 0x53b3, 5),
    (0x18, 0x56c1, 3), (0x18, 0x5989, 3), (0x18, 0x5b64, 3), (0x18, 0x5d68, 3),
    (0x18, 0x61cf, 6), (0x1d, 0x48e1, 5), (0x1d, 0x51d9, 7), (0x1d, 0x5482, 4),
    (0x1d, 0x57a6, 4), (0x1d, 0x5f31, 11), (0x1d, 0x61bb, 5), (0x1d, 0x6312, 5),
    (0x1d, 0x6469, 5),
)

# Non-table branches selected via registers and stack manipulation.
EXTRA_TARGETS = (
    (0x02, 0x5103),  # Audio1_UpdateMusic
    (0x08, 0x5879),  # Audio2_UpdateMusic
    (0x1f, 0x5177),  # Audio3_UpdateMusic
    (0x01, 0x7096),  # DisplayTextIDInit
    (0x1e, 0x5771),  # ReshowSubstituteAnim
    (0x0f, 0x7ba8),  # PlayCurrentMoveAnimation
    (0x0f, 0x4d5a),  # DrawHUDsAndHPBars
    (0x0f, 0x7b53),  # PrintButItFailedText_
    (0x1e, 0x56e0),  # AnimationSubstitute
    (0x1e, 0x559f),  # AnimationMinimizeMon
    (0x1a, 0x4000),  # DecrementPP
    (0x1e, 0x5747),  # HideSubstituteShowMonAnim
    (0x1e, 0x5787),  # AnimationTransformMon
    (0x15, 0x67f9),  # _GetSpritePosition1
    (0x15, 0x6819),  # _GetSpritePosition2
    (0x15, 0x683d),  # _SetSpritePosition1
    (0x15, 0x685d),  # _SetSpritePosition2
    (0x03, 0x43ff),  # IsPlayerFacingEdgeOfMap
    (0x03, 0x444e),  # IsWarpTileInFrontOfPlayer
    (0x04, 0x6cd2),  # DrawPartyMenu_
    (0x04, 0x6ce3),  # RedrawPartyMenu_
    (0x01, 0x78e6),  # PlayerPC
    (0x08, 0x54c2),  # BillsPC_
    (0x14, 0x671b),  # CeladonPrizeMenu
    (0x05, 0x7e2c),  # ActivatePC
    (0x0f, 0x580a),  # ExecutePlayerMoveDone
    (0x0f, 0x5705),  # HandleIfPlayerMoveMissed
    (0x0f, 0x56dc),  # PlayerCalcMoveDamage
    (0x0f, 0x5714),  # GetPlayerAnimationType
    (0x0f, 0x56b0),  # PlayerCanExecuteMove
    (0x0f, 0x688c),  # ExecuteEnemyMoveDone
    (0x0f, 0x6782),  # HandleIfEnemyMoveMissed
    (0x0f, 0x6750),  # EnemyCalcMoveDamage
    (0x0f, 0x6794),  # GetEnemyAnimationType
    (0x0f, 0x672b),  # EnemyCanExecuteMove
)

# (bank, CPU address, record count, stride, offset of 16-bit target)
TABLES = {
    'text commands':      (0x00, 0x1cc1, 14, 2, 0),
    'trade center':       (0x01, 0x5a5b,  2, 2, 0),
    'naming screen':      (0x01, 0x665e, 16, 2, 0),
    'text boxes':         (0x01, 0x7387,  3, 3, 1),
    'map edges':          (0x03, 0x4422,  4, 2, 0),
    'items':              (0x03, 0x55e1, 83, 2, 0),
    'field moves':        (0x04, 0x717c,  9, 2, 0),
    'slot rewards':       (0x0d, 0x7678,  6, 4, 0),
    'AI move choices':    (0x0e, 0x57a3,  4, 2, 0),
    'trainer AI':         (0x0e, 0x655c, 47, 3, 1),
    'move effects':       (0x0f, 0x7150, 86, 2, 0),
    'trade animations':   (0x10, 0x515f, 17, 2, 0),
    'battle transitions': (0x1c, 0x49d2,  8, 2, 0),
    'palettes':           (0x1c, 0x5f73, 14, 2, 0),
    'animation effects':  (0x1e, 0x50da, 39, 3, 1),
    'attack animations':  (0x1e, 0x4dcf,  6, 2, 0),
    'frame effects':      (0x1e, 0x4ef5, 24, 3, 1),
    'boulder dust':       (0x1e, 0x5fb0,  4, 4, 2),
}

# Deliberate holes in the original MapHeaderBanks table.
UNUSED_MAPS = {
    0x0b, 0x69, 0x6a, 0x6b, 0x6d, 0x6e, 0x6f, 0x70, 0x72, 0x73, 0x74,
    0x75, 0xcc, 0xcd, 0xce, 0xe7, 0xed, 0xee, 0xf1, 0xf2, 0xf3, 0xf4,
}


def validate_flow(source, entries, offset, size):
    """Raise on a missing target. Entries must be (bank, PC) pairs."""
    counts = Counter()
    switch_calls = set()
    text_targets = set()

    def byte(bank, pc):
        return source[offset(bank, pc)]

    def word(bank, pc):
        return byte(bank, pc) | (byte(bank, pc + 1) << 8)

    def check(kind, bank, pc):
        if pc < 0x4000 or pc >= 0x8000:
            bank = 0
        if (bank, pc) not in entries:
            raise ValueError(f"{kind}: missing translation for {bank:02x}:{pc:04x}")
        counts[kind] += 1

    for pc in (*range(0x00, 0x61, 8), 0x0100, 0xff80):
        check('vectors and startup', 0, pc)

    # All normal continuations, including returns after calls. The nine
    # unused RST $38 vectors loop forever with no possible return.
    for bank, pc in entries:
        op = byte(bank, pc)
        resume = pc + size(op)
        if op not in (0x18, 0xc3, 0xc9, 0xd9, 0xe9, 0xff):
            check('fallthrough', bank, resume)
        if op == 0xe9:
            counts['jp hl sites'] += 1
        if op not in (0xc2, 0xc3, 0xc4, 0xca, 0xcc, 0xcd, 0xd2, 0xd4, 0xda, 0xdc):
            continue
        target = word(bank, pc + 1)
        if bank == 0 and 0x4000 <= target < 0x8000:
            if pc not in HOMEBANK:
                raise ValueError(f"unidentified banked call at {pc:04x}")
            check('home to bank', HOMEBANK[pc], target)
            switch_calls.add(pc)
        if target == 0x35d6 and pc >= 5:
            # farcall and callfar load B and HL in opposite orders.
            if byte(bank, pc - 5) == 0x06 and byte(bank, pc - 3) == 0x21:
                check('far calls', byte(bank, pc - 4), word(bank, pc - 2))
            elif byte(bank, pc - 5) == 0x21 and byte(bank, pc - 2) == 0x06:
                check('far calls', byte(bank, pc - 1), word(bank, pc - 4))
        if bank == 0x1e and target == 0x5155 and byte(bank, pc - 3) == 0x21:
            check('turn-flipped effects', bank, word(bank, pc - 2))
    if switch_calls != HOMEBANK.keys():
        raise ValueError("incomplete set of home-to-bank calls")

    # Select code spans immediately following TX_START_ASM. An instrumented
    # assembly confirms this finds exactly the 599 text_asm macro expansions.
    occupied = {(b, pc + i) for b, pc in entries for i in range(size(byte(b, pc)))}
    for bank, pc in entries:
        if (0x100 < pc < 0x8000 and pc != 0x4000 and
                (bank, pc - 1) not in occupied and byte(bank, pc - 1) == 8):
            text_targets.add((bank, pc))
    counts['text code'] = len(text_targets)

    for name, (bank, base, n, stride, pos) in TABLES.items():
        for i in range(n):
            ptr = word(bank, base + i * stride + pos)
            # Seven effects have no separate combat routine.
            if name == 'move effects' and ptr == 0:
                continue
            check(name, bank, ptr)
    for bank, base, n in SCRIPT_TABLES:
        for i in range(n):
            check('map and NPC scripts', bank, word(bank, base + i * 2))
    for i in range(248):
        if i not in UNUSED_MAPS:
            bank = byte(3, 0x423d + i)
            header = word(0, 0x01ae + 2 * i)
            check('map headers', bank, word(bank, header + 7))
    for i in range(85):
        pos = word(0x11, 0x6a96 + i * 2)
        while byte(0x11, pos) != 0xff:
            check('hidden events', byte(0x11, pos + 3), word(0x11, pos + 4))
            pos += 6
    for i in range(99):
        # These three unused predefs have mismatched banks in the cartridge.
        if i not in (6, 87, 88):
            base = 0x7e79 + i * 3
            check('predefs', byte(0x13, base), word(0x13, base + 1))
    for bank, pc in EXTRA_TARGETS:
        check('other indirect targets', bank, pc)

    expected = {
        'fallthrough': 52853, 'jp hl sites': 27, 'home to bank': 41, 'far calls': 260,
        'turn-flipped effects': 5, 'text code': 599, 'move effects': 79,
        'map and NPC scripts': 390, 'map headers': 226,
        'hidden events': 217, 'predefs': 96,
    }
    for key, value in expected.items():
        if counts[key] != value:
            raise ValueError(f"{key}: found {counts[key]}, expected {value}")
    return counts
