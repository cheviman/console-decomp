# license:BSD-3-Clause
# copyright-holders:Sebastian Toyos
"""
Name:        disassembler.py
Description: the game's x86 functions decoded: their instructions, where each goes, their jump tables
Version:     0.4.1
Created:     26-10-2026
Modified:    09-12-2026
Author:      Sebastian Toyos

The functions are the ones xboxrecomp's disassembler found (analysis/disasm/functions.json), each the
stretch from its start to its end, decoded with Capstone. An instruction's operands become Operand
values the lifter reads without Capstone's types. A jump through a table of addresses
("jmp [reg*4 + table]") gets the table's entries: as many as the compare that guards it allows
("cmp reg, N; ja default" before it: N + 1), else the words that point into the function.
"""
import json
import os
import struct
from dataclasses import dataclass, field

import capstone
from capstone import x86_const as X

# the game's repository, which keeps console-decomp at tools/console: this file is its
# tools/console/x86/disassembler.py, and what it reads is xboxrecomp's analysis of the game's XBE
REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
XBE = os.path.join(REPO, "analysis", "default.xbe")
ANALYSIS_JSON = os.path.join(REPO, "analysis", "default_analysis.json")
FUNCTIONS = os.path.join(REPO, "analysis", "disasm", "functions.json")
JOINED = os.path.join(REPO, "symbols", "joined_pieces.json")   # pieces of an owner's code the disassembler split off
KERNEL_THUNK_COUNT = 512     # the entries of the XBE's table of the kernel's functions, at most
# the game's and the engine's code (decompile.py's GAME_CODE_END): the tables among it are no instructions. Past it
# the C runtime and XAPI keep the decoding they had (memmove's tables lie past where its function ends)
TABLES_IN_CODE_END = 0x00147000

FLOW_NONE, FLOW_BRANCH, FLOW_JUMP, FLOW_COMPUTED, FLOW_CALL, FLOW_RETURN, FLOW_STOP = range(7)
NO_FALL_THROUGH = (FLOW_JUMP, FLOW_COMPUTED, FLOW_RETURN, FLOW_STOP)
BRANCHES = {"je", "jne", "jb", "jae", "jbe", "ja", "js", "jns", "jl", "jge", "jle", "jg", "jo", "jno",
            "jp", "jnp", "jecxz"}


def is_padding(instruction):
    """An instruction the compiler pads with: nop, int3, "mov edi, edi", "lea esi, [esi]"."""
    if instruction.mnemonic in ("nop", "int3"):
        return True
    operands = instruction.operands
    return instruction.mnemonic in ("mov", "lea", "xchg") and len(operands) == 2         and operands[0].kind == "reg" and (operands[1].kind == "reg" and operands[1].reg == operands[0].reg
                                           or instruction.mnemonic == "lea" and operands[1].kind == "mem"
                                           and operands[1].base == operands[0].reg and operands[1].index is None
                                           and operands[1].disp == 0)


@dataclass(frozen=True)
class Operand:
    """kind 'reg', 'mem' or 'imm'; 'bits' its width. A register by its Capstone name (eax, al, ah, ax);
    a memory operand by its base and index registers (or None), scale, displacement and segment."""
    kind: str
    bits: int
    reg: str = None
    base: str = None
    index: str = None
    scale: int = 1
    disp: int = 0
    segment: str = None
    imm: int = 0


@dataclass
class Instruction:
    address: int
    length: int
    mnemonic: str            # with its prefix, as Capstone spells it: "rep stosd"
    op_str: str
    operands: tuple
    flow: int
    targets: tuple = ()      # where a branch, jump or call goes (a jump table's entries)
    table: int = None        # a jump table's address
    byte_table: int = None   # and the byte table its index comes from, where it has one (jump_table)
    reads: tuple = ()        # the registers it reads and writes, by Capstone's names, the implied ones too
    writes: tuple = ()       # ("rep stosd": ecx, edi; "cdq": edx): recompiled.py

    @property
    def next(self):
        return self.address + self.length


@dataclass
class Function:
    entry: int
    end: int
    name: str
    instructions: dict = field(default_factory=dict)    # address -> Instruction, in order
    data: list = field(default_factory=list)            # [start, end) of the jump tables and byte tables in it


class Program:
    """The XBE's sections and the game's functions, decoded on demand."""

    def __init__(self, names=None):
        analysis = json.load(open(ANALYSIS_JSON))
        self.raw = open(XBE, "rb").read()
        # the XBE's table of the kernel's functions, [start, end): a call or a jump through a word of it
        # is one of the kernel's (recompiled.py)
        thunks = int(analysis["kernel_thunk_addr"], 16)
        self.kernel_thunks = (thunks, thunks + 4 * KERNEL_THUNK_COUNT)
        self.sections = [(s["name"], int(s["virtual_addr"], 16), s["virtual_size"], int(s["raw_addr"], 16),
                          s["raw_size"]) for s in analysis["sections"]]
        self.joined = {}        # an owner's entry -> the pieces of code that run on its frame, read as its own
        if os.path.exists(JOINED):
            for join in json.load(open(JOINED)):
                self.joined.setdefault(int(join["owner"], 16), []).append(int(join["piece"], 16))
        self.functions = {}
        self.callers = {}       # entry -> the functions that call or jump to it (the disassembler's own)
        for f in json.load(open(FUNCTIONS)):
            entry = int(f["start"], 16)
            name = (names or {}).get(entry) or f["name"]
            self.functions[entry] = (int(f["end"], 16), name, f["section"])
            self.callers[entry] = {int(caller, 16) for caller in f.get("called_by", ())}
        self.md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
        self.md.detail = True
        self.decoded = {}

    def read(self, va, n):
        for _, base, size, raw_at, raw_size in self.sections:
            if base <= va < base + size:
                at = va - base
                data = self.raw[raw_at + at:raw_at + min(at + n, raw_size)]
                return data + bytes(n - len(data))
        return None

    def word(self, va):
        data = self.read(va, 4)
        return struct.unpack("<I", data)[0] if data else None

    def function(self, entry):
        if entry not in self.decoded:
            end, name, _ = self.functions[entry]
            function = Function(entry, end, name)
            code = self.read(entry, end - entry)
            self.decode(function, code, ())
            if function.data and entry < TABLES_IN_CODE_END:
                # the compiler's tables lie among the code (after the function's last "ret", mostly): what the
                # first pass found of them is no instruction, so it is decoded again without them
                self.decode(function, code, function.data)
            for piece in self.joined.get(entry, ()):
                self.join(function, piece)
            self.decoded[entry] = function
        return self.decoded[entry]

    def join(self, function, piece):
        """A piece the disassembler split off (a function of its own, but for the stack it runs on: the one its owner
        laid, as the epilogue that pops what the owner pushed) read as the owner's code: its instructions are the
        owner's, and the owner ends where the later of the two does (symbols/joined_pieces.json)."""
        end, name, _ = self.functions[piece]
        taken = Function(piece, end, name)
        self.decode(taken, self.read(piece, end - piece), taken.data)
        function.instructions.update(taken.instructions)
        function.end = max(function.end, end)

    def decode(self, function, code, data):
        """The instructions of 'function' (its 'code', from its entry) but for the 'data' ranges, [start, end):
        jump tables and the byte tables their indexes come from, which Capstone would take for code ("daa", "in"
        and a branch out of the function, where a table's words are). Function.data gets the ranges the jump
        tables found say."""
        function.instructions = {}
        function.data = []
        listed, at = [], function.entry
        while at < function.end:
            inside = next((span for span in data if span[0] <= at < span[1]), None)
            if inside is not None:
                at = inside[1]
                continue
            following = min([start for start, _ in data if start > at] + [function.end])
            decoded = list(self.md.disasm(code[at - function.entry:following - function.entry], at))
            if not decoded:
                break
            kept = []
            for insn in decoded:
                instruction = self.convert(insn)
                if instruction.flow == FLOW_COMPUTED and instruction.operands[0].kind == "mem":
                    self.jump_table(instruction, listed, function)
                kept.append(instruction)
                listed.append(insn)
            last = decoded[-1]
            if data:
                # the padding before a table and past the function's last jump or return runs into nothing
                while kept and is_padding(kept[-1]) and (len(kept) == 1 or kept[-2].flow in NO_FALL_THROUGH):
                    kept.pop()
            for instruction in kept:
                function.instructions[instruction.address] = instruction
            at = last.address + last.size
            if at < following:
                break       # an undecodable byte: what follows it is not decoded, as it never was

    def convert(self, insn):
        operands = []
        for op in insn.operands:
            bits = op.size * 8
            if op.type == X.X86_OP_REG:
                operands.append(Operand("reg", bits, reg=insn.reg_name(op.reg)))
            elif op.type == X.X86_OP_IMM:
                operands.append(Operand("imm", bits, imm=op.imm & 0xFFFFFFFF))
            elif op.type == X.X86_OP_MEM:
                m = op.mem
                operands.append(Operand("mem", bits,
                                        base=insn.reg_name(m.base) if m.base else None,
                                        index=insn.reg_name(m.index) if m.index else None,
                                        scale=m.scale, disp=m.disp & 0xFFFFFFFF,
                                        segment=insn.reg_name(m.segment) if m.segment else None))
        name = insn.mnemonic
        targets, flow = (), FLOW_NONE
        if name in BRANCHES:
            flow, targets = FLOW_BRANCH, (operands[0].imm,)
        elif name == "jmp":
            if operands[0].kind == "imm":
                flow, targets = FLOW_JUMP, (operands[0].imm,)
            else:
                flow = FLOW_COMPUTED
        elif name == "call":
            flow = FLOW_CALL
            if operands[0].kind == "imm":
                targets = (operands[0].imm,)
        elif name in ("ret", "retn"):
            flow = FLOW_RETURN
        elif name in ("int3", "hlt", "ud2"):
            flow = FLOW_STOP
        read, written = insn.regs_access()
        return Instruction(insn.address, insn.size, name, insn.op_str, tuple(operands), flow, targets,
                           reads=tuple(insn.reg_name(r) for r in read), writes=tuple(insn.reg_name(r) for r in written))

    def table_entries(self, table, count, function):
        """A jump table's 'count' entries, None when one leaves the function; with no count, the entries up
        to the first that does."""
        entries = []
        for k in range(count if count is not None else 512):
            target = self.word(table + 4 * k)
            if target is None or not function.entry <= target < function.end:
                if count is not None:
                    return None
                break
            entries.append(target)
        return entries

    def jump_table(self, instruction, before, function):
        op = instruction.operands[0]
        if op.base is not None or op.index is None or op.scale != 4 or op.segment:
            return
        count = None
        # a sparse switch: the index a byte of a table of its own ("movzx reg, byte ptr [value + bytes]"),
        # its cases sharing entries; the compare then guards the value. A push may come between the two
        # (SceneObjectSetVisibilityFlagsRecursive's, of Robotech): it leaves the index as it was
        indexed = None
        load = next((insn for insn in reversed(before[-6:]) if insn.mnemonic != "push"), None)
        if load is not None and load.mnemonic == "movzx" and len(load.operands) == 2:
            dst, src = load.operands
            if dst.type == X.X86_OP_REG and load.reg_name(dst.reg) == op.index and src.type == X.X86_OP_MEM \
                    and src.size == 1 and src.mem.base != 0 and src.mem.index == 0 and not src.mem.segment:
                indexed = (load.reg_name(src.mem.base), src.mem.disp & 0xFFFFFFFF)
        guarded = indexed[0] if indexed is not None else op.index
        # "cmp reg, N" then "ja" within the few instructions before: N + 1 entries
        for insn in reversed(before[-6:]):
            if insn.mnemonic == "cmp" and len(insn.operands) == 2 and insn.operands[1].type == X.X86_OP_IMM \
                    and insn.operands[0].type == X.X86_OP_REG and insn.reg_name(insn.operands[0].reg) == guarded:
                count = (insn.operands[1].imm & 0xFFFFFFFF) + 1
                break
        byte_table = None
        if indexed is not None:
            cases = self.read(indexed[1], count) if count is not None and count <= 1024 else None
            byte_table = (indexed[1], indexed[1] + count) if cases else None
            count = max(cases) + 1 if cases and len(cases) >= count else None
        entries = self.table_entries(op.disp, count, function)
        if entries is None and indexed is not None and count is not None:
            # a byte table the compare does not bound (D3D_LazySetTextureTransform's, whose compare guards a
            # value the bits of others make up): the entries that point into the function, as for a table
            # with no compare
            entries = self.table_entries(op.disp, None, function)
        if entries is None:
            return       # a guarded table whose entries leave the function: not one of ours
        if entries:
            instruction.table = op.disp
            instruction.byte_table = indexed[1] if indexed is not None else None
            instruction.targets = tuple(entries)
            for span in ((op.disp, op.disp + 4 * len(entries)), byte_table):
                if span is not None and function.entry <= span[0] < function.end and span not in function.data:
                    function.data.append((span[0], min(span[1], function.end)))

    def index_tables(self, entries):
        """{a jump table's address: its entries, one for each number of its index}, for the tables the
        functions in 'entries' jump through with the value itself. Not the ones whose index is a byte of a
        table of its own: a switch on that byte would still need the byte table, which is in the program's
        code too."""
        return {instruction.table: instruction.targets for entry in entries
                for instruction in self.function(entry).instructions.values()
                if instruction.table is not None and instruction.byte_table is None}
