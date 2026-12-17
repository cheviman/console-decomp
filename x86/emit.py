# license:BSD-3-Clause
# copyright-holders:Sebastian Toyos
"""
Name:        emit.py
Description: writes the game's functions as C, through the decompiler's writer
Version:     0.6.0
Created:     26-10-2026
Modified:    16-12-2026
Author:      Sebastian Toyos

The decompiler's FunctionWriter does the work (tools/core/decompiler/emit.py); this gives it the Xbox's
memory and the x86's effects. The game's memory is the guest's, the one the recompiled C reads and
writes: MEM8, MEM16 and MEM32 of an address (xboxrecomp's recomp_types.h), so that the C and the
recompiled code share it. A place symbols.txt names goes by that name, as symbols.h spells it
(GuestNames: vcGameTime, D3D__TextureState(3), MEM32(vcDataDir_VA + 0x4u)); a field of a record of a
structure in place by its name, the record by its table's index (Level_chapter(Levels(level))); and an
address the C uses as a value by its name too (ecx = Levels_VA; eax = Levels(level)). A field a pointer
reaches has no name in the C yet. The string instructions' effects and the 64-bit divisions print as the calls of x86.h
(x86_rep_stos32, x86_udiv64...). A call of a function that stays recompiled goes as the recompiled code
makes it: the registers it reads in the globals g_eax..., its arguments on the guest's stack
(x86_call), what it hands back read from the globals after. A jump through a table of addresses that the
value itself indexes is a switch on the value (case 0, case 1...); one whose index is a byte of a table
of its own still goes by the code's addresses, read from both tables.
"""
import bisect
import decimal
import fractions
import re
import struct
import threading

from decompiler import cprint, emit, structure
from decompiler.stack import MEMORY_SP
from v60 import ir

from . import byte_switches, constant_reads, frame_records, frame_view, slot_names, webs, worked_out, x87_names
from .profile import ARG0, ARGUMENTS, EAX, FLOAT0, FLOATS, FRAME


def float_literal(bits):
    """C's float literal of a float's bits, in the fewest digits that make that float ("0.5f", "0.1f"); a
    literal is rounded to the nearest float, so one between the halves to the float's neighbours is the
    float, as loading its bits is. None for a NaN or an infinity."""
    if (bits >> 23) & 0xFF == 0xFF:
        return None
    sign = "-" if bits & 0x80000000 else ""
    magnitude = bits & 0x7FFFFFFF
    if magnitude == 0:
        return sign + "0.0f"

    def value(of):
        return fractions.Fraction(struct.unpack("<f", struct.pack("<I", of))[0])
    exact = value(magnitude)
    below = (exact + value(magnitude - 1)) / 2
    above = (exact + value(magnitude + 1)) / 2 if magnitude + 1 < 0x7F800000 else exact + (exact - value(magnitude - 1)) / 2
    for digits in range(1, 10):
        text = format(float(exact), f".{digits}g")
        near = fractions.Fraction(decimal.Decimal(text))
        if below < near < above or (near in (below, above) and magnitude % 2 == 0):
            if "." not in text and "e" not in text:
                text += ".0"
            # a float those digits are exactly (0.5, 255.0) is a double literal: C works out two float
            # literals in the same expression as floats, the x87 as its doubles
            return sign + text + ("" if near == exact else "f")
    return None


# symbols.h's u32 view of a float (NAME_BITS, NAME_BITS(i), STRUCT_field_BITS(record)[i]) at the start of an
# access: the float's own accessor beside it is the same without _BITS
FLOAT_BITS = re.compile(r"(\w+)_BITS(?=[(\[]|$)")
FLOAT_READ = "\x01"    # marks a float slot an x87 load reads (X86Names.float_slot), taken out of the C written
REGISTER_NAME = re.compile(r"(eax|ebx|ecx|edx|esi|edi|ebp)(_\d+)?")
# names that say only where a value was, which a slot takes from nobody (held_name)
PLACE_NAME = re.compile(r"e[abcd]x|e[sd]i|e[bs]p|arg\d*|stack(?:_[0-9A-F]+)?|saved(?:_\w+)?|f[0-7]|t\d+|p_\w+|"
                        r"value|frame|ignored|result|local")


def closing(text, at):
    """The position after the parenthesis or bracket that closes the one at 'at', or None."""
    opening, depth = text[at], 0
    for position in range(at, len(text)):
        depth += (text[position] == opening) - (text[position] == {"(": ")", "[": "]"}[opening])
        if not depth:
            return position + 1
    return None


def float_view(text):
    """The C of the float whose bits the access 'text' is (an f32 symbols.txt names, by its u32 view), or None
    where it is something else."""
    found = FLOAT_BITS.match(text)
    if found is None:
        return None
    rest, position = text[found.end():], 0
    for opening in "([":
        if position is not None and rest[position:position + 1] == opening:
            position = closing(rest, position)
    return found.group(1) + rest if position == len(rest) else None


def shared_words(names):
    """The words the snake_case 'names' all end with, else the ones they all start with; None for none."""
    words = [name.split("_") for name in names]
    for step in (-1, 1):
        count = 0
        while words and all(len(each) > count for each in words) and len({each[::step][count] for each in words}) == 1:
            count += 1
        if count:
            return "_".join(words[0][-count:] if step < 0 else words[0][:count])
    return None


def memory_word(text):
    """True if 'text' is one MEM32(address) and nothing more."""
    return text.startswith("MEM32(") and closing(text, 5) == len(text)


def snake_case(name):
    """A structure's name as a local's: AIState -> ai_state, EntityAI -> entity_ai, vcPhysiqueManager ->
    vc_physique_manager, XINPUT_STATE -> xinput_state."""
    text = re.sub(r"([a-z0-9])([A-Z])", r"\1_\2", name)
    return re.sub(r"([A-Z]+)([A-Z][a-z])", r"\1_\2", text).lower()


HINT_STATS_LOCK = threading.Lock()      # (the functions are written on threads)

REGISTER_GLOBALS = {0: "g_eax", 1: "g_ecx", 2: "g_edx", 3: "g_ebx", 5: "g_ebp", 6: "g_esi", 7: "g_edi"}


def use_memory_map():
    """Makes the guest's memory the one decompiler/memory.py and decompiler/pointers.py work on: no area
    of it holds named variables, tables or structures yet."""
    from decompiler import memory
    from decompiler import pointers
    memory.WORK_RAM = (0, 0)
    memory.ROM_AREAS = ()
    memory.ADDRESS_MASK = 0xFFFFFFFF
    memory.ADDRESS_DIGITS = 8
    memory.RAM_MACRO, memory.ROM_MACRO = "MEM", "MEM"
    memory.RAM_FUNCTION, memory.ROM_FUNCTION = "guest_at", "guest_at"
    memory.PAGED = False
    memory.PLAYER_FIELDS = None
    memory.CANONICAL = lambda address: address
    memory.ROM_NAMES_FROM = 0xFFFFFFFF
    memory.VARIABLES = None
    memory.HARDWARE = []
    memory.BUS_ONLY = []
    memory.BYTE_INDEXES = True
    memory.NAMED_BASES = {}
    memory.NOTES = {"variables": [], "scoped": [], "tables": [], "hardware": []}
    pointers.STRUCTS = {}
    pointers.PLAYERS = (0, 0, 0)
    pointers.VARIABLES = None
    pointers.CONTEXT_KINDS = {}
    pointers.OBJECT_REGISTERS = ()
    pointers.HANDLER_FIELD = None
    pointers.WORK_RAM = (0, 0)
    pointers.ADDRESS_MASK = 0xFFFFFFFF
    pointers.POINTER_BITS = 32
    pointers.PAGE_LINKS = False
    pointers.ROM_DATA = (0, 0)
    pointers.ARRAYS = {}
    pointers.INSTANCES = {}
    pointers.VARIABLE_BLOCKS = {}
    pointers.BASE_KINDS = {}
    pointers.PAGE_LINK_KINDS = {}
    pointers.NESTED = {}
    pointers.BELOW = {}
    pointers.OWN_REGISTERS = ()
    pointers.STRUCT_FUNCTION = "guest_at"
    pointers.ROM_STRUCTS = set()
    pointers.RUNS = set()
    pointers.ELEMENTS = {}
    pointers.RECORD_TABLES = {}
    pointers.FIELD_ARRAYS = {}
    pointers.ROM_FUNCTION = "guest_at"
    pointers.CONSTANTS = True
    pointers.PAGED = False


INTEGER_TYPES = {"u8": (8, False), "s8": (8, True), "u16": (16, False), "s16": (16, True),
                 "u32": (32, False), "s32": (32, True)}
INTEGER_BITS = (8, 16, 32)    # the widths MEM8, MEM16 and MEM32 read
TYPE_BYTES = {"u8": 1, "s8": 1, "u16": 2, "s16": 2, "u32": 4, "s32": 4, "f32": 4, "f64": 8, "char": 1}
# the operations that leave a value what it was, for what names it
WRAPPERS = ("zext", "fits", "trunc", "sext", "f.from32", "f.from64", "f.bits32", "f.bits64")
# the names that say a place and nothing else: no name for a member of a frame
PLACE_NAME = re.compile(r"(?:p_)?(?:eax|ebx|ecx|edx|esi|edi|ebp|f[0-7]|t\d+|arg\d+|stack(?:_[0-9A-F]+)?)(?:_\d+)?$"
                        r"|(?:saved|at|gap)_|(?:local|frame)$")


class GuestNames:
    """The game's memory by the names symbols.txt gives it, as symbols.h spells them for C (tools/symbols.py
    header): a variable NAME, an element of one NAME(i), a field of a record of a structure in place
    STRUCT_field(NAME(i)) (STRUCT_field(NAME_VA) for one record), and any other place in one, or at a data
    label, by its address NAME_VA. 'variables': {address: (name, type or structure, count: None for one, -1
    for an array of a count not given)}; 'labels': {address: name}; 'structs': {name: (size, [(offset, field,
    type, count)])}, its fields' types integers or floats as the variables' are; 'bases': {name: the structure
    it starts with and extends}, whose fields are its own where it names none (Entity_hit_points(excalibur)).
    The same goes for a pointer symbols.txt says a parameter is (param ... STRUCT): its record is the C of
    the pointer (Entity_hit_points(entity)). A field's type may be a structure (field ... INNER, INNER[N]):
    a record of it in place, whose bytes are read by its own fields, the record's address its field's
    (EntitySpec_motions(VeritechModel_battloid_spec_VA(p)), the i-th of N STRUCT_NAME(p, i)); and a 32-bit
    read of an f32 is its bits, by symbols.h's u32 view (Entity_position_BITS(p)[1], NAME_BITS)."""

    def __init__(self, variables, labels, structs=None, bases=None):
        self.variables = variables
        self.labels = labels
        self.structs = structs or {}
        self.bases = bases or {}
        self.starts = sorted(variables)

    def lineage(self, struct, inner):
        """The structures whose fields may say what lies 'inner' bytes into a record of 'struct': it, then
        the one it extends where 'inner' is inside that one's bytes, and so on."""
        seen = set()
        while struct in self.structs and struct not in seen:
            seen.add(struct)
            yield struct
            struct = self.bases.get(struct)
            if struct is None or struct not in self.structs or inner >= self.structs[struct][0]:
                return

    def containing(self, address):
        """(start, name, type or structure, count, size of one) of the variable 'address' lies in, or None."""
        position = bisect.bisect_right(self.starts, address) - 1
        if position < 0:
            return None
        start = self.starts[position]
        name, kind, count = self.variables[start]
        size = TYPE_BYTES.get(kind) or self.structs.get(kind, (0,))[0]
        if not size:
            return None
        # an array of a count not given (-1) goes on up to the next variable
        end = (self.starts[position + 1] if position + 1 < len(self.starts) else start + 0x10000) \
            if count == -1 else start + size * (count or 1)
        return (start, name, kind, count, size) if address < end else None

    @staticmethod
    def record(name, count, number):
        """C for the guest address of record 'number' (C text or a number) of the records in place NAME."""
        return f"{name}_VA" if count is None else f"{name}({number})"

    def unit(self, kind):
        """The bytes of one of a field's type: a value's width, or the size of a structure a record of which
        lies in place in the field (field ... INNER, INNER[N]); 0 for a structure with no struct line."""
        return TYPE_BYTES.get(kind) or self.structs.get(kind, (0,))[0]

    def embeds(self, kind):
        """Whether a field of type 'kind' is a record of another structure in place."""
        return kind not in TYPE_BYTES and kind in self.structs

    @staticmethod
    def embedded(struct, name, record, count, number):
        """C for the guest address of the record in place in the field NAME of the record of 'struct' at the
        C 'record': STRUCT_NAME_VA(record) for one, STRUCT_NAME(record, i) for the i-th of INNER[N]."""
        return f"{struct}_{name}_VA({record})" if count is None else f"{struct}_{name}({record}, {number})"

    def inside(self, struct, inner):
        """(structure, offset, name, type, count, bytes into it) of the field 'inner' bytes into a record of
        'struct' lies in (of the structure it extends where it names none there), or None."""
        for struct in self.lineage(struct, inner):
            size = self.structs[struct][0]
            for offset, name, kind, count in self.structs[struct][1]:
                one = self.unit(kind)
                extent = size - offset if count == -1 else one * (count or 1)
                if one and offset <= inner < offset + extent:
                    return struct, offset, name, kind, count, inner - offset
        return None

    def field(self, struct, record, inner, bits, depth=0):
        """(C text, signed) of the memory 'bits' wide 'inner' bytes into the record of 'struct' whose guest
        address is the C 'record': its field by name where one is there (of the structure it extends where
        it names none there); inside a record of another structure in place in it, that one's field
        (EntitySpec_motions(VeritechModel_battloid_spec_VA(p))); an element of an array field by its index
        (Entity_flags(p)[1]); a 32-bit read of an f32 by its bits (Entity_position_BITS(p)[1]). Any other
        read inside a field (narrower, unaligned, of a char array) by its bytes into it."""
        found = self.inside(struct, inner)
        if found is None:
            return (f"MEM{bits}({record} + 0x{inner:X}u)" if inner else f"MEM{bits}({record})"), False
        struct, offset, name, kind, count, within = found
        one = self.unit(kind)
        if self.embeds(kind) and depth < 8:     # (8 deep: a structure that held itself would never end)
            number, rest = divmod(within, one)
            return self.field(kind, self.embedded(struct, name, record, count, number), rest, bits, depth + 1)
        integer = INTEGER_TYPES.get(kind)
        if integer is not None and integer[0] == bits and within % one == 0:
            accessor = f"{struct}_{name}({record})"
            return (accessor if count is None else f"{accessor}[{within // one}]"), integer[1]
        if kind == "f32" and bits == 32 and within % 4 == 0:
            # the float's bits, as a mov or a test of the original reads them (symbols.h's u32 view)
            accessor = f"{struct}_{name}_BITS({record})"
            return (accessor if count is None else f"{accessor}[{within // 4}]"), False
        place = f"{struct}_{name}_VA({record})"
        return (f"MEM{bits}({place} + 0x{within:X}u)" if within else f"MEM{bits}({place})"), False

    def place(self, address, bits):
        """(C text, signed) of the memory at a constant address 'bits' wide, or None."""
        found = self.containing(address)
        if found is not None:
            start, name, kind, count, size = found
            offset = address - start
            if kind in self.structs:
                number, inner = divmod(offset, size)
                return self.field(kind, self.record(name, count, number), inner, bits)
            integer = INTEGER_TYPES.get(kind)
            if integer is not None and integer[0] == bits and offset % size == 0:
                return (f"{name}({offset // size})" if count else name), integer[1]
            if kind == "f32" and bits == 32 and offset % 4 == 0:
                # a float's bits, by symbols.h's u32 view of it
                return (f"{name}_BITS({offset // 4})" if count else f"{name}_BITS"), False
            return f"MEM{bits}({name}_VA + 0x{offset:X}u)" if offset else f"MEM{bits}({name}_VA)", False
        if address in self.labels:
            return f"MEM{bits}({self.labels[address]}_VA)", False
        return None

    def half(self, address, bits):
        """(C text, signed) of a 16-bit read of the low or the high half of a 32-bit variable (a handle's
        class is its high half: NAME >> 16), or None."""
        found = self.containing(address) if bits == 16 else None
        if found is None or INTEGER_TYPES.get(found[2], (0,))[0] != 32:
            return None
        start, name, _, count, _ = found
        number, inner = divmod(address - start, 4)
        if inner not in (0, 2):
            return None
        whole = f"{name}({number})" if count else name
        return (f"((uint16_t)({whole} >> 16))" if inner else f"((uint16_t){whole})"), False

    def float_field(self, struct, record, inner, depth=0):
        """C for the float 'inner' bytes into the record of 'struct' at the C 'record', by its field's
        accessor (a volatile float), or None where no f32 field lies there."""
        found = self.inside(struct, inner)
        if found is None:
            return None
        struct, offset, name, kind, count, within = found
        if self.embeds(kind) and depth < 8:
            # inside a record of another structure in place: that one's float
            number, rest = divmod(within, self.unit(kind))
            return self.float_field(kind, self.embedded(struct, name, record, count, number), rest, depth + 1)
        if kind != "f32" or within % 4:
            return None
        accessor = f"{struct}_{name}({record})"
        return accessor if count is None else f"{accessor}[{within // 4}]"

    def float_place(self, address, exact):
        """C for the float at 'address' (a constant, or "base + index * size" into a table of records in
        place) where symbols.txt gives it a name: a variable or an element of an array of f32, or an f32
        field of a record in place; None otherwise. An lvalue of type float."""
        if isinstance(address, ir.Const):
            found = self.containing(address.value & 0xFFFFFFFF)
            if found is None:
                return None
            start, name, kind, count, size = found
            offset = (address.value & 0xFFFFFFFF) - start
            if kind in self.structs:
                number, inner = divmod(offset, size)
                return self.float_field(kind, self.record(name, count, number), inner)
            if kind != "f32" or offset % 4:
                return None
            return f"{name}({offset // 4})" if count else name
        table = self.indexed(address)
        if table is None:
            return None
        name, kind, count, value, number, inner = table
        return self.float_field(kind, self.record(name, count, self.numbered(exact(value), number)), inner)

    @staticmethod
    def scaled(index, size):
        """What 'index' multiplies by 'size' ("i * size", "i << n"), or None."""
        if size == 1:
            return index
        if isinstance(index, ir.Op) and index.name in ("mul", "shl") and len(index.args) == 2:
            for value, factor in (index.args, index.args[::-1]):
                if isinstance(factor, ir.Const) and not isinstance(value, ir.Const) and \
                        ((index.name == "mul" and factor.value == size) or
                         (index.name == "shl" and factor is index.args[1] and 1 << factor.value == size)):
                    return value
        return None

    def indexed(self, address):
        """For an address "base + index * size" into a table of records in place: (name, structure, count,
        the index, the records the base is past the table's start, the bytes into the record); else None."""
        if not (isinstance(address, ir.Op) and address.name == "add"):
            return None
        left, right = address.args
        base, index = (left, right) if isinstance(left, ir.Const) else (right, left)
        if not isinstance(base, ir.Const) or isinstance(index, ir.Const):
            return None
        found = self.containing(base.value & 0xFFFFFFFF)
        if found is None or found[2] not in self.structs or found[3] is None:
            return None
        start, name, kind, count, size = found
        value = self.scaled(index, size)
        if value is None:
            return None
        number, inner = divmod((base.value & 0xFFFFFFFF) - start, size)
        return name, kind, count, value, number, inner

    @staticmethod
    def numbered(text, number):
        """An index's C plus records more: "i", "i + 2", "(a - b) + 2"."""
        if not number:
            return text
        simple = re.fullmatch(r"[\w.]+", text) is not None
        return f"{text if simple else '(' + text + ')'} + {number}"

    def element(self, address, bits, exact):
        """For an address "base + index * size": (C text, signed) of the element of the array of integers
        starting at base whose elements are 'bits' wide and size bytes apart, or of the field of the record
        the index picks in a table of records in place; None if it is neither. 'exact' prints the index."""
        table = self.indexed(address)
        if table is not None:
            name, kind, count, value, number, inner = table
            return self.field(kind, self.record(name, count, self.numbered(exact(value), number)), inner, bits)
        if not (isinstance(address, ir.Op) and address.name == "add"):
            return None
        left, right = address.args
        base, index = (left, right) if isinstance(left, ir.Const) else (right, left)
        if not isinstance(base, ir.Const) or isinstance(index, ir.Const):
            return None
        found = self.variables.get(base.value & 0xFFFFFFFF)
        if found is None or found[2] is None:
            return None
        if INTEGER_TYPES.get(found[1], (None,))[0] == bits:
            name, signed = found[0], INTEGER_TYPES[found[1]][1]
        elif found[1] == "f32" and bits == 32:
            name, signed = found[0] + "_BITS", False     # an element's bits, by the u32 view of the array
        else:
            return None
        size = TYPE_BYTES[found[1]]
        if size == 1:
            return f"{name}({exact(index)})", signed
        if isinstance(index, ir.Op) and isinstance(index.args[1], ir.Const) and \
                ((index.name == "mul" and index.args[1].value == size) or
                 (index.name == "shl" and 1 << index.args[1].value == size)):
            return f"{name}({exact(index.args[0])})", signed
        return None

    def record_place(self, kind, record, inner, depth=0):
        """(C, precedence) of the guest address 'inner' bytes into the record of 'kind' at the C 'record':
        the record's, a field's (STRUCT_field_VA(record)), a place inside a record of another structure in
        place in it by that one's (INNER_field_VA(STRUCT_NAME_VA(record))), a place inside an array field
        from the field's (STRUCT_field_VA(record) + bytes), or past the record's."""
        if not inner:
            return record, cprint.PRIMARY
        for kind in self.lineage(kind, inner):
            size = self.structs[kind][0]
            for offset, name, of, count in self.structs[kind][1]:
                if offset == inner:
                    return f"{kind}_{name}_VA({record})", cprint.PRIMARY
                one = self.unit(of)
                extent = size - offset if count == -1 else one * (count or 1)
                if one and self.embeds(of) and depth < 8 and offset < inner < offset + extent:
                    number, rest = divmod(inner - offset, one)
                    return self.record_place(of, self.embedded(kind, name, record, count, number), rest, depth + 1)
                if count is not None and offset < inner < offset + extent:
                    return f"{kind}_{name}_VA({record}) + 0x{inner - offset:X}u", cprint.ADD
        return f"{record} + 0x{inner:X}u", cprint.ADD

    def address(self, value):
        """(C, precedence) of a constant that is the guest address of a place symbols.txt names, as the C
        uses it for a value (a pointer handed on, a table to walk): NAME_VA, a record of a table NAME(i), a
        field's address in one, NAME_VA + bytes into a variable; None for any other number."""
        found = self.containing(value)
        if found is not None:
            start, name, kind, count, size = found
            offset = value - start
            if not offset:
                return f"{name}_VA", cprint.PRIMARY
            if kind in self.structs:
                number, inner = divmod(offset, size)
                return self.record_place(kind, self.record(name, count, number) if number else f"{name}_VA",
                                         inner)
            return f"{name}_VA + 0x{offset:X}u", cprint.ADD
        if value in self.labels:
            return f"{self.labels[value]}_VA", cprint.PRIMARY
        return None

    def sum(self, node, exact):
        """(C, precedence) of "index * size + base" where base is in a table of records in place: the
        address of the record the index picks (NAME(i)), or of a place in it; None otherwise."""
        table = self.indexed(node)
        if table is None:
            return None
        name, kind, count, value, number, inner = table
        return self.record_place(kind, self.record(name, count, self.numbered(exact(value), number)), inner)


class X86Names(emit.Names):
    # The core writes "(x & 0xFFFF0000) | link" as LINKED(x, link) where a pointer moves within its 64 KB
    # page (an arcade board's links); the x86 has none of those, and that is a write of AX.
    def pointer(self, node):
        return False

    def link(self, load):
        return False

    def float_slot(self, node):
        writer = self.writer
        if writer.float_names and node.offset < 0 and writer.slot_name(node) in writer.float_names:
            return writer.slot_name(node) + FLOAT_READ
        return super().float_slot(node)

    def memory(self, load):
        from . import named_places     # (a named place the C read by its address: named_places.py)
        named = named_places.read(self.writer, load)
        if named is not None:
            return named
        found = super().memory(load)
        if found is not None:
            return found
        guest = getattr(self.writer.emitter, "guest", None)
        if guest is not None and isinstance(load.address, ir.Const):
            half = guest.half(load.address.value & 0xFFFFFFFF, load.bits)
            if half is not None:
                return half
            named = guest.place(load.address.value & 0xFFFFFFFF, load.bits)
            if named is not None:
                return named
        if guest is not None:
            element = guest.element(load.address, load.bits, self.writer.exact)
            if element is not None:
                return element
        return f"MEM{load.bits}({self.writer.exact(load.address)})", False


class X86Printer(emit.Printer):
    def __init__(self, writer):
        super().__init__(writer)
        self.names = X86Names(writer)

    def emit(self, node):
        from . import named_places     # (a named double read whole: named_places.py)
        named = named_places.double_read(self, node)
        if named is not None:
            return named
        guest = getattr(self.writer.emitter, "guest", None)
        if guest is not None and isinstance(node, ir.Op) and node.name == "add":
            # the address of a record of a table in place, from its index: Levels(level)
            found = guest.sum(node, self.writer.exact)
            if found is not None:
                return cprint.Value(found[0], found[1], True, "u32")
        if guest is not None and isinstance(node, ir.Op) and node.name == "f.from32" \
                and isinstance(node.args[0], ir.Load) and node.args[0].bits == 32:
            # a float symbols.txt names, as FLD loads it: its value as a double (the conversion makes a
            # signaling NaN quiet, as x87_float does)
            place = self.writer.struct_float(id(node.args[0])) or                 guest.float_place(node.args[0].address, self.writer.exact)
            if place is not None:
                return cprint.Value(f"(double){place}", cprint.UNARY, True, "f64")
        if isinstance(node, ir.Op) and node.name == "f.from32" and isinstance(node.args[0], ir.Reg) \
                and self.writer.float_names:
            name = self.writer.register_read(node.args[0])[0]
            if name in self.writer.float_names:
                return cprint.Value(f"(double){name}", cprint.UNARY, True, "f64")
        if isinstance(node, ir.Op) and node.name == "f.const32" and isinstance(node.args[0], ir.Const):
            # a float of the program's constants, or of fld1 and fldz: its literal
            literal = float_literal(node.args[0].value & 0xFFFFFFFF)
            if literal is not None:
                from decompiler.cprint import PRIMARY, UNARY, Value
                return Value(literal, UNARY if literal.startswith("-") else PRIMARY, True, "f64")
        return super().emit(node)

    def helper(self, name, args, bits):
        if name.startswith("x86_"):
            from decompiler.cprint import PRIMARY, Value
            values = ", ".join(self.exact(arg).text for arg in args)
            return Value(f"{name}({values})", PRIMARY, True, "u32")
        return super().helper(name, args, bits)


class X86Writer(emit.FunctionWriter):
    def __init__(self, *args, float_webs=frozenset(), float_slot_names=frozenset(), **kwargs):
        # with emitter.float_fields: the variables declared as floats, since all they do is move floats
        # (decompile.py tries the ones float_candidates finds and takes out float_rejects), and what it leaves
        self.float_names = frozenset()
        self.float_lines = set()            # the lines written as a move of a float
        self.float_undeclared = set()       # float_names the function declares otherwise
        self.float_of_web = {}              # a float variable's name -> the webs it is
        self.integer_locals = set()         # the variables it declares as integers, by their names as written
        super().__init__(*args, **kwargs)
        self.printer = X86Printer(self)
        if float_webs or float_slot_names:
            self.name_float_webs(float_webs)
            self.float_names = frozenset(self.float_of_web) | float_slot_names

    # ---- floats moved as floats (emitter.float_fields) ----

    @staticmethod
    def whole(value):
        """'value' without the 32-bit wrappers that leave its bits as they are."""
        while isinstance(value, ir.Op) and value.name in ("trunc", "fits", "zext") and value.args[0].bits == 32:
            value = value.args[0]
        return value

    def web_table(self):
        """({web: its definitions}, {definition: [(statement or block end that reads it, the Reg node, or None
        for a call's or an end's implicit read)]}, the ids of the Reg nodes an x87 load reads)."""
        if not hasattr(self, "_web_table"):
            members, readers, loaded = {}, {}, set()
            for item in list(self.vars.webs.parent):
                members.setdefault(self.vars.webs.find(item), []).append(item)
            for block in self.function.blocks.values():
                for statement in block.statements + [block.end]:
                    for expression in ir.statement_expressions(statement):
                        for node in ir.walk(expression):
                            if isinstance(node, ir.Reg):
                                for definition in self.vars.uses.get(id(node), ()):
                                    readers.setdefault(definition, []).append((statement, node))
                            elif isinstance(node, ir.Op) and node.name == "f.from32" \
                                    and isinstance(node.args[0], ir.Reg):
                                loaded.add(id(node.args[0]))
            for definitions in self.vars.implicit.values():
                for definition in definitions:
                    readers.setdefault(definition, []).append((None, None))
            self._web_table = members, readers, loaded
        return self._web_table

    def set_by(self, definition):
        """The SetReg that is the definition, a whole write of its register; None for any other (a call's, an
        entry's, a partial write)."""
        statement = self.vars.statement_of(definition[1]) if definition[0] == "def" else None
        if isinstance(statement, ir.SetReg) and statement.index == definition[2] \
                and not emit.partial_keeps(statement) \
                and not (statement.index in self.context and statement.index not in self.scratch_context):
            return statement
        return None

    def at(self, statement, find, *args):
        """find(*args) with 'statement' as the one being written (its registers' variables)."""
        saved, self.current = self.current, statement
        try:
            return find(*args)
        finally:
            self.current = saved

    def stored_view(self, statement):
        """The float field a 32-bit store writes, or None."""
        if not isinstance(statement, ir.Store) or statement.bits != 32:
            return None
        return float_view(self.at(statement, self.float_target, statement))

    def constant_read(self, node):
        """The bits the register 'node' reads where every definition that reaches it sets that one constant."""
        found = set()
        for definition in self.vars.uses.get(id(node), ()):
            statement = self.set_by(definition)
            value = self.whole(statement.value) if statement is not None else None
            if not isinstance(value, ir.Const):
                return None
            found.add(value.value & 0xFFFFFFFF)
        return found.pop() if len(found) == 1 else None

    def constant_float(self, bits):
        """C's literal for the float of 'bits', or None for what is no float someone wrote (a denormal: a small
        number; a NaN or an infinity)."""
        return float_literal(bits) if bits & 0x7F800000 or not bits & 0x7FFFFFFF else None

    def given_up(self, statement):
        """True for a register set to a constant that only stores into float fields read: each writes the
        constant itself (float_source), and the register's write is nothing."""
        definition = self.vars.defined.get((id(statement), statement.index))
        value = self.whole(statement.value)
        if definition is None or not isinstance(value, ir.Const) or self.set_by(definition) is not statement \
                or self.constant_float(value.value & 0xFFFFFFFF) is None:
            return False
        readers = self.web_table()[1].get(definition, ())
        return bool(readers) and all(
            node is not None and isinstance(reader, ir.Store) and self.whole(reader.value) is node
            and self.stored_view(reader) is not None and self.constant_read(node) is not None
            for reader, node in readers)

    def float_source(self, value, into_float):
        """C for 'value' as a float where C moves it as one: a float field or variable symbols.txt names, a
        variable of float_names, a float slot, and, into a float ('into_float'), a constant, a word of memory
        with no name and a float worked out (f.bits32); None for anything else."""
        value = self.whole(value)
        if value.bits != 32:
            return None
        if isinstance(value, ir.Reg):
            if value.index in self.context and value.index not in self.scratch_context:
                return None
            if into_float:
                bits = self.constant_read(value)
                if bits is not None and self.constant_float(bits) is not None:
                    return self.constant_float(bits)
            name = self.register_read(value)[0]
            return name if name in self.float_names else None
        if isinstance(value, ir.Stack):
            if value.offset >= 0:
                return None
            name = self.slot_name(value)
            return name if value.offset in self.float_slots() else None
        if isinstance(value, ir.Load):
            text = self.exact(value)
            view = float_view(text)
            if view is not None:
                return view
            return "MEMF" + text[5:] if into_float and memory_word(text) else None
        if into_float and isinstance(value, ir.Const):
            return self.constant_float(value.value & 0xFFFFFFFF)
        if into_float and isinstance(value, ir.Op) and value.name == "f.bits32":
            return self.expr(ir.op("f.round32", (value.args[0],), 64))
        return None

    def float_target(self, statement):
        """The C a 32-bit store writes to, as statement() names it."""
        target = self.memory(statement.address, statement.bits, id(statement))
        if target is not None and target[2]:
            return target[0]
        guest = getattr(self.emitter, "guest", None)
        if guest is not None:
            if isinstance(statement.address, ir.Const):
                named = guest.place(statement.address.value & 0xFFFFFFFF, 32)
                if named is not None:
                    return named[0]
            element = guest.element(statement.address, 32, self.exact)
            if element is not None:
                return element[0]
        return f"MEM32({self.exact(statement.address)})"

    def float_statement(self, statement):
        """The lines of a statement that moves a float (into a float field, from one into memory, to or from a
        variable of float_names) as C moves a float, noted in float_lines; None for any other statement."""
        if isinstance(statement, ir.SetReg) and self.given_up(statement):
            return []
        lines = self.float_move(statement)
        if lines is not None:
            self.float_lines.update(lines)
        elif isinstance(statement, ir.SetStack) and statement.offset < 0 and statement.bits == 32 \
                and self.float_names and self.slot_name(ir.Stack(statement.offset, 32)) in self.float_names:
            # (a slot tried as a float takes something else: float_rejects takes it out again)
            lines = [f"{self.slot_name(ir.Stack(statement.offset, 32))} = {self.stored(statement.value, 32)};"]
        return lines

    def float_move(self, statement):
        if isinstance(statement, ir.Store):
            if statement.bits != 32:
                return None
            target = self.float_target(statement)
            view = float_view(target)
            if view is None and not memory_word(target):
                return None
            source = self.float_source(statement.value, view is not None)
            if source is None:
                return None
            return [f"{view or 'MEMF' + target[5:]} = {source};"]
        if not self.float_names:
            return None
        if isinstance(statement, ir.SetReg):
            if statement.index in self.context and statement.index not in self.scratch_context:
                return None
            name = self.register_set(statement.index)
            if name not in self.float_names or emit.partial_keeps(statement):
                return None
        elif isinstance(statement, ir.SetStack) and statement.offset < 0 and statement.bits == 32:
            name = self.slot_name(ir.Stack(statement.offset, statement.bits))
            if name not in self.float_names:
                return None
        else:
            return None
        source = self.float_source(statement.value, True)
        return None if source is None else [f"{name} = {source};"]

    def float_web_candidates(self):
        """The webs whose every register write sets what a float variable can hold (a word of memory, a
        constant, a float worked out, a slot, another such web) and whose every read in an expression moves it
        on as a float (into memory or a slot, into another such web, into the x87), with a float field among
        the ones their copies join. What a call or an end of the function does with it is left to
        float_rejects, which sees what is written: a register handed through a call is mostly not written."""
        members, readers, loaded = self.web_table()
        copies, named, found = {}, set(), {}
        for root, items in members.items():
            linked, ok, sets = set(), True, 0
            for item in items:
                statement = self.set_by(item)
                if statement is None:
                    continue    # a call's result, the entry's value: float_rejects sees what is written
                if self.given_up(statement):
                    ok = False
                    break
                sets += 1
                value = self.whole(statement.value)
                if value.bits != 32:
                    ok = False
                    break
                if isinstance(value, ir.Reg):
                    sources = self.vars.uses.get(id(value))
                    if not sources:
                        ok = False
                        break
                    linked |= {self.vars.webs.find(source) for source in sources}
                elif isinstance(value, ir.Load):
                    if float_view(self.at(statement, self.exact, value)) is not None:
                        named.add(root)
                elif isinstance(value, ir.Const):
                    ok = self.constant_float(value.value & 0xFFFFFFFF) is not None
                elif not (isinstance(value, ir.Stack) or isinstance(value, ir.Op) and value.name == "f.bits32"):
                    ok = False
                for reader, node in readers.get(item, ()) if ok else ():
                    if node is None or id(node) in loaded:
                        continue
                    elif isinstance(reader, (ir.Store, ir.SetStack, ir.SetReg)) and self.whole(reader.value) is node \
                            and reader.value.bits == 32:
                        if isinstance(reader, ir.SetReg):
                            definition = self.vars.defined.get((id(reader), reader.index))
                            if definition is None:
                                ok = False
                            else:
                                linked.add(self.vars.webs.find(definition))
                        elif self.stored_view(reader) is not None:
                            named.add(root)
                    else:
                        ok = False
                    if not ok:
                        break
                if not ok:
                    break
            if ok and sets:
                found[root] = items
                copies[root] = linked - {root}
        # without the ones copied from or to a web that is not one
        while True:
            lost = {root for root in found if not copies[root] <= found.keys()
                    or any(root in copies[other] and other not in found for other in copies)}
            if not lost:
                break
            for root in lost:
                del found[root]
        # with a float field in one of the webs the copies join
        floating = set(named & found.keys())
        while True:
            more = {root for root in found if root not in floating
                    and (copies[root] & floating or any(root in copies[other] for other in floating))}
            if not more:
                return frozenset(floating)
            floating |= more

    def name_float_webs(self, webs):
        """Each of 'webs' a variable that holds floats only: its own name where every web of that name is one of
        them and it is no register's, else one for its register by the float field it moves."""
        members = self.web_table()[0]
        shared = {}
        for root, name in self.vars.names.items():
            shared.setdefault(name, set()).add(root)
        made = {}
        for root in sorted(webs, key=lambda web: self.vars.first_position(members[web])):
            name = self.vars.names.get(root)
            if name is None:
                continue
            if not shared[name] <= webs or REGISTER_NAME.fullmatch(name):
                register = root[2] if root[0] == "def" else root[1]
                base = self.float_base(members[root])
                if (register, base) not in made:
                    made[register, base] = self.vars.unused(base)
                name = made[register, base]
                self.vars.names[root] = name
                self.widths[name] = 32
            self.vars.widths[root] = 32
            self.float_of_web.setdefault(name, set()).add(root)

    def float_base(self, items):
        """The name a float variable takes, after the float fields it moves: the one its readers write, else
        the one its definitions read; where they move several, the words those share ('x' for min_x and max_x),
        else 'value'."""
        readers = self.web_table()[1]
        written, read = set(), set()
        for item in items:
            statement = self.set_by(item)
            value = self.whole(statement.value) if statement is not None else None
            if isinstance(value, ir.Load):
                read.add(self.field_word(float_view(self.at(statement, self.exact, value))))
            written |= {self.field_word(self.stored_view(reader))
                        for reader, node in readers.get(item, ()) if node is not None}
        written.discard(None)
        read.discard(None)
        found = min(written) if len(written) == 1 else min(read) if len(read) == 1 else shared_words(written | read)
        return (found and self.emitter.local_name(found)) or "value"

    def field_word(self, view):
        """The field or variable a float accessor names, as a local is named after it, without "saved_" (the
        local holds the value, and saved_x is how the registers kept on the stack are named); None for None."""
        if view is None:
            return None
        accessor = re.match(r"\w+", view).group(0)
        structs = [name for name in self.emitter.guest.structs if accessor.startswith(name + "_")]
        word = accessor[len(max(structs, key=len)) + 1:] if structs else snake_case(accessor)
        return word.removeprefix("saved_")

    def printed(self, statement):
        if constant_reads.gone(self, statement):
            return []    # (a constant only calls read, each as the literal: constant_reads.py)
        from . import string_copies     # (a run of moves that copy a string: one copy, string_copies.py)
        joined = string_copies.printed(self, statement)
        if joined is not None:
            return joined
        # a float variable's value never goes into a call: the call would convert the float to an integer
        planned = self.inline_plan.get(id(statement))
        if planned is not None and self.float_names \
                and self.vars.def_name(statement, planned[1]) in self.float_names:
            return [line for line in self.statement(statement) if not emit.SELF_ASSIGNMENT.fullmatch(line)]
        return super().printed(statement)

    def float_slots(self):
        found = super().float_slots()
        if self.float_names:
            found = found | {offset for offset, name in self.slots.items()
                             if name in self.float_names and self.slot_widths.get(offset) == 32}
        return found

    def float_kinds(self):
        kinds = super().float_kinds()
        if self.float_names:
            slots = set(self.slots.values())    # (declared with the float slots)
            kinds = {**kinds, **{name: "f32" for name in self.float_names if name not in slots}}
        return kinds

    def declarations(self, words):
        lines = super().declarations(words)
        self.integer_locals = {name for line in lines if line.startswith("uint32_t ")
                               for name in re.findall(r"(\w+) = 0\b", line)}
        floating = {name for line in lines if line.startswith("float ") for name in re.findall(r"(\w+) = 0\b", line)}
        self.float_undeclared = {name for name in self.float_names if name in words and name not in floating}
        return lines

    def float_candidates(self):
        """(webs, slots) to try as floats, for the function written already: float_web_candidates, and the
        integer slots that take a float field's value or give theirs to one."""
        names = set()
        for line in (line.strip() for line in self.written):
            load = re.fullmatch(r"(\w+) = (.+);", line)
            if load is not None and float_view(load.group(2)) is not None:
                names.add(load.group(1))
            store = re.fullmatch(r"(.+?) = (\w+);", line)
            if store is not None and float_view(store.group(1)) is not None:
                names.add(store.group(2))
        return self.float_web_candidates(), frozenset(names & set(self.slots.values()) & self.integer_locals)

    def float_rejects(self):
        """The float_names the function (written already) cannot hold as floats: one it mentions anywhere but
        as what a float move moves or takes it, an x87 load apart, or one it declares otherwise."""
        rejected = set(self.float_undeclared)
        for line in self.written:
            text = line.strip()
            sides = text.removesuffix(";").split(" = ", 1) if text in self.float_lines else [text]
            for name in self.float_names - rejected:
                for side in sides:
                    if side == name and len(sides) == 2:
                        continue
                    loaded = re.sub(rf"\(double\){name}(?!\w)", " ", side)
                    if re.search(rf"(?<![\w.>]){name}(?![\w{FLOAT_READ}])", loaded):
                        rejected.add(name)
        return rejected

    def write(self):
        # the marks of the float reads out (float_rejects looks at them in self.written, which keeps them),
        # then the guest frame as typed members
        text = super().write().replace(FLOAT_READ, "")
        if getattr(self.function, "guest_frame", None) is None or frame_view.SETS not in text:
            return text
        names, notes = self.frame_names(self.vars)
        text, names, kinds, kept = frame_records.names(self, text, names)    # (what takes their address)
        return frame_view.typed(text, names, notes, kinds, kept)

    # ---- the guest frame's members, named by what the function stores in them ----

    def frame_facts(self):
        if not hasattr(self, "_frame_facts"):
            self._frame_facts = frame_view.facts(self.function) \
                if getattr(self.function, "guest_frame", None) is not None else frame_view.Facts()
        return self._frame_facts

    def frame_names(self, variables):
        """({offset: (name, element or None)}, {offset: what it holds}) of the frame's members: the names
        frame_member gives, but the elements of an array field only where its first ones are kept side by side
        (a vector, position[3]); what the typing says each points at, for its comment."""
        offsets = sorted(self.frame_facts().stores.keys() | self.frame_facts().loads.keys())
        names = {}
        for offset in offsets:
            found = self.frame_member(variables, offset)
            if found is not None:
                names[offset] = found
        for offset, (name, element) in list(names.items()):
            if element is None:
                continue
            start = offset - 4 * element
            if names.get(start) != (name, 0) or names.get(start + 4) != (name, 1) \
                    or any(names.get(start + 4 * number) != (name, number) for number in range(2, element)):
                del names[offset]
        notes = {}
        for offset, (holds, struct, inner) in getattr(self.emitter, "frame_kinds", {}).get(self.entry, {}).items():
            if holds == "handle":
                notes[offset] = "the handle of %s %s" % ("an" if struct[0] in "AEIOU" else "a", struct)
            else:
                notes[offset] = "%s *" % struct if not inner else "into %s, at 0x%X" % (struct, inner)
        return names, notes

    def frame_member(self, variables, offset, depth=0):
        """(name, element of an array field or None) for what is kept at 'offset' of the frame, or None. It
        takes one only where the function reads what it stored there and hands its address to nothing
        (frame_view.Facts.private), and every
        store is the same kind of value: by the rules of a local's name (named_by), each value stored
        giving the same name, or the same structure as the typing has it (frame_kinds); where its one store
        says nothing, what the calls it is handed to call it (passed_name: of more stores that say nothing,
        a slot used again, nothing says they are one kind). A constant 0 or -1 (no record, no handle) says
        nothing and is let by."""
        if not hasattr(self, "_members"):
            self._members = {}
        if offset in self._members:
            return self._members[offset]
        facts = self.frame_facts()
        if not getattr(self.emitter, "typed_local_names", False) or not facts.private(offset) or depth > 3:
            return None
        self._members[offset] = None    # (a member stored from itself, or from one loaded from it: no name)
        found, other = set(), False
        for statement in facts.stores.get(offset, ()):
            value = statement.value
            while isinstance(value, ir.Op) and value.name in WRAPPERS:
                value = value.args[0]
            if isinstance(value, ir.Const):
                if value.value & 0xFFFFFFFF not in (0, 0xFFFFFFFF, 0x80000000):
                    other = True
                continue
            found.add(self.stored_name(variables, value, depth))
        name = None
        if not other and len(found) == 1:
            name = next(iter(found))
        if name is None and not other:
            kind = getattr(self.emitter, "frame_kinds", {}).get(self.entry, {}).get(offset)
            if kind is not None and not (kind[0] == "pointer" and kind[2]):
                name = snake_case(kind[1]) + ("_handle" if kind[0] == "handle" else ""), None
            elif found == {None} and len(facts.stores[offset]) == 1:
                passed = self.member_passed(variables, offset)
                name = (passed, None) if passed is not None else None
        if name is not None:
            text = None if PLACE_NAME.match(name[0]) else self.typed_name(name[0])
            name = (text, name[1]) if text is not None else None
        self._members[offset] = name
        return name

    def stored_name(self, variables, value, depth):
        """(name, element) of a value stored in the frame: the field or member it is read from, or the name
        the variable it is has or would have; None where neither says."""
        if isinstance(value, ir.Load):
            return self.loaded_name(variables, value, depth)
        if not isinstance(value, ir.Reg):
            return None
        sources = {variables.webs.find(definition) for definition in variables.uses.get(id(value), ())}
        if len(sources) != 1:
            return None
        root = sources.pop()
        items = self.web_items(variables, root)
        register = root[2] if root[0] == "def" else root[1]
        if ("entry", register) in items and register in variables.entry_registers:
            name = variables.entry_names.get(register)
            return (name, None) if name is not None else None
        name = variables.chosen_name(register, items) or self.named_by(variables, root, items, depth + 1)[0]
        if name is not None:
            return name, None
        if len(items) == 1 and items[0][0] == "def":    # (an element of an array field, in a register)
            statement = variables.statement_of(items[0][1])
            if isinstance(statement, ir.SetReg):
                read = statement.value
                while isinstance(read, ir.Op) and read.name in WRAPPERS:
                    read = read.args[0]
                if isinstance(read, ir.Load):
                    return self.loaded_name(variables, read, depth)
        return None

    def loaded_name(self, variables, load, depth):
        """(name, element) of what a load reads: a member of the frame, a field of a structure, or an
        element of a field that is an array of values."""
        where = frame_view.over_frame(load.address)
        if where is not None:
            return None if where[1] else self.frame_member(variables, where[0], depth + 1)
        hit = self.typed_hit(id(load))
        found = self.emitter.guest.inside(hit[0], hit[1]) if hit is not None else None
        if found is None:
            return None
        _, offset, name, kind, count, within = found
        width = TYPE_BYTES.get(kind)
        if width is None or width * 8 != load.bits:
            return None
        if count is None:
            return (name, None) if not within else None
        return (name, within // width) if not within % width else None

    def member_passed(self, variables, offset):
        """What the calls the member at 'offset' is handed to call it, when every variable it is loaded
        into is passed so; None otherwise."""
        found = set()
        for statement in self.frame_facts().loads.get(offset, ()):
            if not isinstance(statement, ir.SetReg):
                return None
            root = variables.webs.find(("def", id(statement), statement.index))
            items = self.web_items(variables, root)
            found.add(self.passed_name(variables, root, items) if items else None)
        return found.pop() if len(found) == 1 else None

    def web_items(self, variables, root):
        """The definitions of the web 'root'."""
        if not hasattr(self, "_web_items"):
            self._web_items = {}
            for item in list(variables.webs.parent):
                self._web_items.setdefault(variables.webs.find(item), []).append(item)
        return self._web_items.get(root, [])

    def struct_record(self, key):
        """(structure, C of the record's guest address, offset in it) for an access through a pointer to the
        start of a record a parameter's structure says, or None: the emitter's struct_hits, the accesses
        through a pointer symbols.txt gives a parameter (param ... STRUCT) and through the registers and
        stack slots it is copied to (decompile.py's typing), id -> (structure, offset, the pointer's node...)."""
        hit = getattr(self.emitter, "struct_hits", {}).get(self.entry, {}).get(key)
        guest = getattr(self.emitter, "guest", None)
        if hit is None or guest is None or len(hit) != 5 or hit[3] or hit[0] not in guest.structs:
            return None    # (a pointer past the record's start, into it, reads by its address as before)
        return hit[0], self.printer.wrap(self.printer.any(hit[2]), cprint.ADD), hit[1]

    def struct_float(self, key):
        """C of the f32 field (a volatile float lvalue) an access through a parameter's structure reaches,
        or None."""
        found = self.struct_record(key)
        if found is not None:
            return self.emitter.guest.float_field(found[0], found[1], found[2])
        element = self.indexed_element(key, 32, as_float=True)
        return element[0] if element is not None else None

    @staticmethod
    def small(node):
        """Whether the value 'node' computes is never negative as an int32: a constant below 2^31, a byte or a
        halfword widened with zeros, a mask."""
        if isinstance(node, ir.Const):
            return node.value < 0x80000000
        if isinstance(node, ir.Load):
            return node.bits < 32
        if isinstance(node, ir.Op) and node.name == "zext":
            return getattr(node.args[0], "bits", 32) < 32
        if isinstance(node, ir.Op) and node.name == "and":
            return any(isinstance(arg, ir.Const) and arg.value < 0x80000000 for arg in node.args)
        return False

    def indexed_element(self, key, bits, as_float=False):
        """(C, signed) of an access "record + index * size [+ offset]" the typing noted (the emitter's
        indexed_hits, typed_indexed: decompile.py) where the record's structure has an array whose elements
        are 'size' bytes apart there: STRUCT_field(record)[index], a field of the index's record where they
        are records in place; None for any other access."""
        if not getattr(self.emitter, "typed_indexed", False):
            return None
        hit = getattr(self.emitter, "indexed_hits", {}).get(self.entry, {}).get(key)
        guest = getattr(self.emitter, "guest", None)
        if hit is None or guest is None or hit[0] not in guest.structs:
            return None
        struct, at, base, index, size = hit
        def array(found):
            return found is not None and found[4] is not None and guest.unit(found[3]) == size

        found, before = guest.inside(struct, at), 0
        after = guest.inside(struct, at + size)
        if array(after) and not after[5] and not (array(found) and found[:3] == after[:3]):
            # elements[i - 1]: the address one before the first, in no array or in the last element of the
            # field before (PathRoute: nodes[i - 1] is 8 bytes on, in start[2])
            found, before = after, 1
        elif not array(found):
            return None
        struct, offset, name, kind, count, within = found
        number, rest = divmod(within, size)
        number -= before
        record = self.printer.wrap(self.printer.any(base), cprint.ADD)
        place = self.exact(index)
        if number:
            place = place if re.fullmatch(r"[\w.]+", place) else f"({place})"
            place = f"{place} {'+' if number > 0 else '-'} {abs(number)}"
        if number < 0 or not self.small(index):
            # an array's accessor is a host pointer: an index the code counts down (-1 as 0xFFFFFFFF) has to
            # stay a step back there, as the guest's 32-bit sum makes it
            place = f"(int32_t){place}" if re.fullmatch(r"\w+", place) else f"(int32_t)({place})"
        if guest.embeds(kind):
            if as_float:
                found = guest.float_field(kind, guest.embedded(struct, name, record, count, place), rest)
                done = (found, True) if found is not None else None
            else:
                done = guest.field(kind, guest.embedded(struct, name, record, count, place), rest, bits)
        elif rest:
            done = None
        elif as_float:
            done = (f"{struct}_{name}({record})[{place}]", True) if kind == "f32" else None
        elif kind in INTEGER_TYPES and INTEGER_TYPES[kind][0] == bits:
            done = f"{struct}_{name}({record})[{place}]", INTEGER_TYPES[kind][1]
        elif kind == "f32" and bits == 32:
            done = f"{struct}_{name}_BITS({record})[{place}]", False    # the float's bits, as a mov reads them
        elif kind == "char" and bits == 8:
            done = f"MEM8({struct}_{name}_VA({record}) + {place})", False
        else:
            done = None
        if done is not None:
            self.emitter.indexed_printed.add((self.entry, key))
        return done

    def local_hint(self, variables, root, items):
        """A name for a local from what it holds, as the core's (emit.FunctionWriter.local_hint) names an
        object or the field its values are read from, with the typing's notes the core does not see
        (struct_hits: the typing's accesses through a pointer to a structure are taken out of the writer's
        'fields' so that it declares no C pointers, decompile.py): a value read whole from a field of a
        structure takes the field's name (gun_spec), else a pointer that fields are read through takes
        the structure's (a WeaponSpec is weapon_spec), else what its calls pass it as (passed_name). Where
        decompile.py has not turned typed_local_names on, the core's."""
        if not getattr(self.emitter, "typed_local_names", False):
            return super().local_hint(variables, root, items)
        found, how = self.named_by(variables, root, items)
        stats = getattr(self.emitter, "hint_stats", None)
        if stats is not None:
            # (decompile.py --hint-stats: webs and their mentions, by what named them, or why nothing did)
            mentions = len(items) + self.web_reads(variables).get(root, 0)
            kind = how if found is not None else "unnamed: " + self.unnamed_kind(variables, items)
            mix = self.definition_kinds(variables, items) if found is None else ()
            if (root[2] if root[0] == "def" else root[1]) in FLOATS:
                kind = "x87 " + kind
            with HINT_STATS_LOCK:
                stats[kind, "webs"] += 1
                stats[kind, "mentions"] += mentions
                if len(mix) > 1:
                    stats["mix: " + " + ".join(sorted(mix)), "webs"] += 1
                    stats["mix: " + " + ".join(sorted(mix)), "mentions"] += mentions
        return found

    def named_by(self, variables, root, items, depth=0):
        """(a name for the web, the rule that gave it), or (None, None): the first rule that has one. With
        typed_def_names, two more: what the typing says each of its values points at, and the name of the one
        variable it is a copy of."""
        defs = getattr(self.emitter, "typed_def_names", False)
        rules = (("field", lambda: self.field_hint(variables, items)),
                 ("record field", lambda: self.record_field_hint(variables, root, items) if defs else None),
                 ("structure", lambda: self.structure_hint(variables, root, items)),
                 ("typed value", lambda: self.def_hint(variables, items) if defs else None),
                 ("passed", lambda: self.passed_name(variables, root, items)),
                 ("copy", lambda: self.copy_hint(variables, root, items, depth) if defs else None),
                 ("stored", lambda: self.stored_hint(variables, root, items) if defs else None),
                 ("result", lambda: self.result_hint(variables, items)),
                 ("x87 place or copy", lambda: x87_names.hint(self, variables, root, items, depth) if defs else None),
                 ("loop counter", lambda: self.worked(variables).counter_name(root, items) if defs else None),
                 ("walking pointer", lambda: self.worked(variables).walker_name(root, items) if defs else None),
                 ("index", lambda: self.worked(variables).index_name(root) if defs else None),
                 ("field address", lambda: self.worked(variables).field_address_name(root, items) if defs else None),
                 ("element address",
                  lambda: self.worked(variables).element_address_name(root, items) if defs else None),
                 ("element offset",
                  lambda: self.worked(variables).element_offset_name(root, items) if defs else None),
                 ("field bits", lambda: self.worked(variables).field_bits_name(root, items) if defs else None),
                 ("mixed", lambda: self.mixed_hint(variables, root, items, depth) if defs else None),
                 ("returned", lambda: webs.returned_name(self, variables, items)))
        for how, rule in rules:
            name = rule()
            if name is not None:
                return name, how
        return None, None

    def record_field_hint(self, variables, root, items):
        """The field's name for the address of a record in place in a record (typed_locals.record_field_name)."""
        import typed_locals
        return typed_locals.record_field_name(self.worked(variables), root, items)

    def names_at(self, statement, register):
        return x87_names.names_at(self, statement, register, super().names_at(statement, register))

    def result_hint(self, variables, items):
        """The name of a web whose every value is what calls hand back, in the return register or through a
        pointer (&ecx): what symbols.txt calls that value of the callee (ret ... =NAME; the emitter's
        value_names, by the callee's name, so that no function's C depends on another's being written
        first). None unless every definition gives the same name; a call that only hands the register back
        as it was does not count."""
        named = getattr(self.emitter, "value_names", None)
        if not named:
            return None
        found = set()
        for item in items:
            if item[0] != "def":
                return None
            statement = variables.statement_of(item[1])
            if isinstance(statement, ir.TailCall):
                targets = [statement.target]
            elif isinstance(statement, ir.Call) and statement.slot is None:
                if item[2] not in variables.new_values(statement) and variables.passes_only(statement, item[2]):
                    continue    # (the call hands the register back as it was: its value is an earlier one)
                targets = [statement.target] if statement.target is not None else list(statement.choices)
            else:
                return None
            for target in targets:
                target = self.emitter.resolve(target & 0xFFFFFF, getattr(statement, "entry", None))[0]
                found.add(named.get((self.emitter.names.get(target), item[2])))
        if len(found) != 1 or None in found:
            return None
        return self.emitter.local_name(found.pop())

    def def_hint(self, variables, items):
        """The structure every value of a web is a pointer to, or a handle of, as the typing leaves it where
        the value is made (def_kinds), whether or not anything is read through it: what GameObjectFromHandle
        and GameObjectLastObject give for a handle symbols.txt types is that structure (entity), and the
        handle itself is its handle (entity_handle). None unless all the values say the same (or one structure
        that extends the others), at the record's start."""
        kinds = getattr(self.emitter, "def_kinds", {}).get(self.entry)
        if not kinds:
            return None
        found = set()
        for item in items:
            if item[0] == "def":
                statement = variables.statement_of(item[1])
                if isinstance(statement, ir.Call) and item[2] not in variables.new_values(statement) \
                        and variables.passes_only(statement, item[2]):
                    continue    # (the call hands the register back as it was: its value is an earlier one)
            kind = kinds.get(item[1], {}).get(item[2]) if item[0] == "def" else None
            if kind is None or kind[1] not in self.emitter.guest.structs:
                return None
            found.add(kind)
        if not found or len({kind[0] for kind in found}) != 1 or any(kind[2] for kind in found):
            return None
        struct = self.one_structure({kind[1] for kind in found})
        if struct is None:
            return None
        return self.typed_name(snake_case(struct) + ("_handle" if next(iter(found))[0] == "handle" else ""))

    def copy_hint(self, variables, root, items, depth):
        """A web whose one value is another variable as it is (ebp = weapon) takes that one's name (weapon_2
        if the name is taken). None where it has more values, or the one copied has no name."""
        if depth > 3 or len(items) != 1 or items[0][0] != "def":
            return None
        statement = variables.statement_of(items[0][1])
        if not isinstance(statement, ir.SetReg) or not isinstance(statement.value, ir.Reg) or statement.value.bits != 32:
            return None
        sources = {variables.webs.find(definition) for definition in variables.uses.get(id(statement.value), ())}
        if len(sources) != 1 or root in sources:
            return None
        source = sources.pop()
        theirs = self.web_items(variables, source)
        register = source[2] if source[0] == "def" else source[1]
        if ("entry", register) in theirs and register in variables.entry_registers:
            return variables.entry_names.get(register)
        return variables.chosen_name(register, theirs) or self.named_by(variables, source, theirs, depth + 1)[0]

    def stored_hint(self, variables, root, items):
        """The name of the named place the values of a web are written to: a variable symbols.txt names
        (recon_light_effect_scene) or a named field of a typed record (shot_object). Each value is stored there
        whole (a store of the web's width, the value as it is; a float rounded into the place) and none into
        a place of another name; None otherwise. A web of constants alone is a register kept at one (a zero the
        code stores, compares and passes): named only where those stores are all that reads it."""
        if getattr(self.emitter, "guest", None) is None:
            return None
        register = root[2] if root[0] == "def" else root[1]
        width = None if register in FLOATS else variables.width(register, items)
        stores = self.named_stores(variables)
        names, nodes, constant = set(), set(), True
        for item in items:
            if item[0] != "def":
                return None
            statement = variables.statement_of(item[1])
            if isinstance(statement, ir.Call) and item[2] not in variables.new_values(statement) \
                    and variables.passes_only(statement, item[2]):
                continue    # (the call hands the register back as it was: its value is an earlier one)
            found = [(node, name) for node, name, bits in stores.get(item, ()) if width is None or bits == width]
            if not found:
                return None
            nodes.update(id(node) for node, _ in found)
            names.update(name for _, name in found)
            constant = constant and self.constant_definition(variables, item)
        if len(names) != 1:
            return None
        if constant:
            definitions = set(items)
            if self.web_reads(variables).get(root, 0) != len(nodes) or any(
                    reaching & definitions and self.really_reads(variables.statement_of(statement_id), index)
                    for (statement_id, index), reaching in variables.implicit.items()
                    if index == register):
                return None
        return self.typed_name(re.sub(r"_+", "_", snake_case(names.pop())))

    def named_stores(self, variables):
        """{definition: [(the Reg node, the place's name, the store's bits)]}, the stores of a register's value
        as it is into a named place."""
        if not hasattr(self, "_named_stores"):
            self._named_stores = {}
            for block in self.function.blocks.values():
                for statement in block.statements:
                    node = self.stored_register(statement)
                    name = self.stored_place(statement) if node is not None else None
                    if name is None:
                        continue
                    for definition in variables.uses.get(id(node), ()):
                        self._named_stores.setdefault(definition, []).append((node, name, statement.bits))
        return self._named_stores

    @staticmethod
    def stored_register(statement):
        """The Reg node whose value a store writes as it is (rounded to a float, for an x87 register), or None."""
        if not isinstance(statement, ir.Store):
            return None
        value = statement.value
        if isinstance(value, ir.Op) and value.name in ("f.bits32", "f.bits64"):
            value = value.args[0]
            while isinstance(value, ir.Op) and value.name == "f.round32":
                value = value.args[0]
            return value if isinstance(value, ir.Reg) else None
        while isinstance(value, ir.Op) and value.name in ("trunc", "fits", "zext") \
                and value.bits >= statement.bits and value.args[0].bits >= statement.bits:
            value = value.args[0]
        return value if isinstance(value, ir.Reg) else None

    def stored_place(self, statement):
        """The name symbols.txt gives the place a store writes whole: a variable's, or a field's of a record
        (through a pointer the typing knows, or in place in a variable or a table of them); None where it has
        none, or the store is part of a field, or of an array."""
        guest, key, bits = self.emitter.guest, id(statement), statement.bits
        hit = self.typed_hit(key)
        if hit is not None:
            return self.place_field(hit[0], hit[1], bits)
        if key in getattr(self.emitter, "struct_hits", {}).get(self.entry, {}) \
                or key in getattr(self.emitter, "indexed_hits", {}).get(self.entry, {}):
            return None     # (into a record through a pointer past its start, or an array's element)
        if isinstance(statement.address, ir.Const):
            address = statement.address.value & 0xFFFFFFFF
            found = guest.containing(address)
            if found is None:
                return None
            start, name, kind, count, size = found
            if kind in guest.structs:
                return self.place_field(kind, (address - start) % size, bits)
            return name if address == start and count is None and size * 8 == bits else None
        table = guest.indexed(statement.address)
        if table is not None and table[1] in guest.structs:
            return self.place_field(table[1], table[5], bits)
        return None

    def place_field(self, struct, inner, bits):
        """The name of the field 'inner' bytes into a record of 'struct' that a store of 'bits' writes whole
        (of a record in place in it, that one's field); None for a part of one, an array's element, or a field
        symbols.txt knows by its offset alone (at_1C)."""
        guest = self.emitter.guest
        found = guest.inside(struct, inner)
        for _ in range(8):
            if found is None or not guest.embeds(found[3]):
                break
            found = guest.inside(found[3], found[5] % guest.unit(found[3]))
        if found is None:
            return None
        _, _, name, kind, count, within = found
        if within or count is not None or TYPE_BYTES.get(kind, 0) * 8 != bits or re.fullmatch(r"at_[0-9A-Fa-f]+", name):
            return None
        return name

    def mixed_hint(self, variables, root, items, depth):
        """A web of constants (a default, a sentinel: eax = 0 before the path that gives the value) and other
        values takes the name the rules give the others alone (all of them again, named_by); None where it has
        no constant or nothing but constants, or a constant that meets none of the others at a read (no other
        value of the same thing: an argument's constant in the variable the call hands a result back in)."""
        others = {item for item in items if not self.constant_definition(variables, item)}
        if not others or len(others) == len(items):
            return None
        met = self.met_definitions(variables)
        if any(item not in others and not met.get(item, set()) & others for item in items):
            return None
        return self.named_by(variables, root, [item for item in items if item in others], depth)[0]

    def met_definitions(self, variables):
        """{definition: the definitions that reach some read it reaches}, for the reads reached by several."""
        if not hasattr(self, "_met"):
            self._met = {}
            reads = list(variables.uses.values())
            reads += [reaching for (statement_id, index), reaching in variables.implicit.items()
                      if len(reaching) > 1 and self.really_reads(variables.statement_of(statement_id), index)]
            for reaching in reads:
                if len(reaching) > 1:
                    for definition in reaching:
                        self._met.setdefault(definition, set()).update(reaching)
        return self._met

    def constant_definition(self, variables, item):
        """Whether the definition sets its register to a constant, whole."""
        statement = variables.statement_of(item[1]) if item[0] == "def" else None
        if not isinstance(statement, ir.SetReg) or emit.partial_keeps(statement):
            return False
        value = statement.value
        while isinstance(value, ir.Op) and value.name in ("zext", "fits", "trunc", "sext", "f.from32", "f.from64"):
            value = value.args[0]
        return isinstance(value, ir.Const)

    def web_reads(self, variables):
        """{web root: reads of its values}, for hint_stats and stored_hint."""
        if not hasattr(self, "_web_reads"):
            self._web_reads = {}
            for definitions in variables.uses.values():
                for root in {variables.webs.find(definition) for definition in definitions}:
                    self._web_reads[root] = self._web_reads.get(root, 0) + 1
        return self._web_reads

    def unnamed_kind(self, variables, items):
        """What a web no rule named holds, for hint_stats: the one kind its definitions are, or 'several'."""
        kinds = self.definition_kinds(variables, items)
        found = next(iter(kinds)) if len(kinds) == 1 else "several of those"
        if "a value the code works out" in kinds:    # (split by what the value is: worked_out.WorkedOut.kind)
            found += ": " + self.worked(variables).kind(variables.webs.find(items[0]), items)
        return found

    def definition_kinds(self, variables, items):
        """The kinds of value the definitions of a web are, for hint_stats."""
        kinds = set()
        for item in items:
            statement = variables.statement_of(item[1]) if item[0] == "def" else None
            if item[0] != "def":
                kinds.add("a register as the function starts")
            elif isinstance(statement, (ir.Call, ir.TailCall)):
                kinds.add("what a call hands back")
            elif not isinstance(statement, ir.SetReg):
                kinds.add("an effect")
            else:
                value = statement.value
                while isinstance(value, ir.Op) and value.name in ("zext", "fits", "trunc", "sext", "f.from32", "f.from64"):
                    value = value.args[0]
                if isinstance(value, ir.Const):
                    kinds.add("a constant")
                elif isinstance(value, ir.Reg):
                    reaching = variables.uses.get(id(value), ())
                    kinds.add("a copy of the register as the function starts"
                              if reaching and all(definition[0] == "entry" for definition in reaching)
                              else "a copy of another value")
                elif isinstance(value, ir.Load):
                    hit = getattr(self.emitter, "struct_hits", {}).get(self.entry, {}).get(id(value))
                    kinds.add("a read of a field the typing knows, but not whole" if hit is not None
                              else "a read of memory the typing does not know")
                else:
                    kinds.add("a value the code works out")
        return kinds

    def worked(self, variables):
        """The facts of the function the rules for worked-out values read (worked_out.py), made once."""
        if not hasattr(self, "_worked"):
            self._worked = worked_out.WorkedOut(self, variables, snake_case)
        return self._worked

    def typed_hit(self, key):
        """The typing's note of an access by id, when it reaches a record from its start (the accesses
        struct_record prints by field), else None."""
        hit = getattr(self.emitter, "struct_hits", {}).get(self.entry, {}).get(key)
        guest = getattr(self.emitter, "guest", None)
        if hit is None or guest is None or len(hit) != 5 or hit[3] or hit[0] not in guest.structs:
            return None
        return hit

    def field_hint(self, variables, items):
        """The name of the field every value of a web is read whole from (a load of the field's width, taken
        as a float where the x87 loads it), when they all are the same field of one structure and the field
        is no array, no record in place; a named member of the guest frame counts as a field. None
        otherwise."""
        guest = self.emitter.guest
        sources = set()
        for item in items:
            statement = variables.statement_of(item[1]) if item[0] == "def" else None
            if not isinstance(statement, ir.SetReg):
                return None
            value = statement.value
            while isinstance(value, ir.Op) and value.name in ("zext", "fits", "trunc", "sext", "f.from32", "f.from64"):
                value = value.args[0]
            where = frame_view.over_frame(value.address) if isinstance(value, ir.Load) else None
            if where is not None and not where[1]:
                member = self.frame_member(variables, where[0])
                if member is None or member[1] is not None:
                    return None
                sources.add(member[0])
                continue
            hit = self.typed_hit(id(value)) if isinstance(value, ir.Load) else None
            found = guest.inside(hit[0], hit[1]) if hit is not None else None
            if found is None:
                return None
            _, offset, name, kind, count, within = found
            width = TYPE_BYTES.get(kind)
            if within or count is not None or width is None or width * 8 != value.bits:
                return None
            sources.add(name)
        if len(sources) != 1:
            return None
        return self.typed_name(sources.pop())

    def one_structure(self, structs):
        """The structure of 'structs', or the one that extends all the others (a record read as the structure
        that extends it, and as the one it extends: the first); None otherwise."""
        if len(structs) > 1:
            structs = {one for one in structs if all(other == one or other in self.bases_of(one) for other in structs)}
        return next(iter(structs)) if len(structs) == 1 else None

    def structure_hint(self, variables, root, items):
        """The structure a web's values point at, as a name (EntitySpec: entity_spec), when every access
        through them that the typing noted says the same, or the most derived of those that extend one
        another; None when two structures are read through it, when a value of the web is worked out
        from the web itself (a pointer that walks its record, esi += 4, is no record: the walk keeps its own),
        or when the web also holds something else (holds_other, of every value of the web, also when the rule is
        asked about some of them: mixed_hint; a register used again for another value)."""
        for item in items:
            statement = variables.statement_of(item[1]) if item[0] == "def" else None
            if isinstance(statement, ir.SetReg) and isinstance(statement.value, ir.Op) \
                    and self.updates(variables, root, statement.value):
                return None
        if not hasattr(self, "_through"):
            self._through = {}
            for hit in getattr(self.emitter, "struct_hits", {}).get(self.entry, {}).values():
                if len(hit) == 5 and not hit[3] and isinstance(hit[2], ir.Reg) and hit[0] in self.emitter.guest.structs:
                    for definition in variables.uses.get(id(hit[2]), ()):
                        self._through.setdefault(variables.webs.find(definition), set()).add(hit[0])
            if getattr(self.emitter, "typed_indexed", False):
                # (an array's element through the record's start reads through it too)
                for hit in getattr(self.emitter, "indexed_hits", {}).get(self.entry, {}).values():
                    if isinstance(hit[2], ir.Reg) and hit[0] in self.emitter.guest.structs:
                        for definition in variables.uses.get(id(hit[2]), ()):
                            self._through.setdefault(variables.webs.find(definition), set()).add(hit[0])
        struct = self.one_structure(self._through.get(root, set()))
        if not struct or self.holds_other(variables, self.web_items(variables, root), struct):
            return None
        return self.typed_name(snake_case(struct))

    def holds_other(self, variables, items, struct):
        """Whether a value of the web is clearly no pointer to a 'struct': a number that is neither 0 nor -1,
        or a value the typing has (def_kinds) as a handle, or as a pointer to a structure that neither
        extends 'struct' nor is extended by it. The web is a register used for more than the record, and the
        record's name would be wrong for the rest."""
        kinds = getattr(self.emitter, "def_kinds", {}).get(self.entry, {})
        for item in items:
            if item[0] != "def":
                continue
            statement = variables.statement_of(item[1])
            if isinstance(statement, ir.SetReg):
                value = statement.value
                while isinstance(value, ir.Op) and value.name in WRAPPERS:
                    value = value.args[0]
                if isinstance(value, ir.Const) and value.value & 0xFFFFFFFF not in (0, 0xFFFFFFFF):
                    return True
            kind = kinds.get(item[1], {}).get(item[2])
            if kind is None or kind[1] not in self.emitter.guest.structs:
                continue
            if kind[0] == "handle" or kind[1] != struct and kind[1] not in self.bases_of(struct) \
                    and struct not in self.bases_of(kind[1]):
                return True
        return False

    def updates(self, variables, root, value):
        """Whether the arithmetic 'value' works a register out from the web 'root' itself (esi + 4 where esi is
        of the web). A plain copy of the web into itself (edi = edi where two ways meet) is no work, and the
        address a read goes through does not count: x = x->next is no move of the record."""
        if isinstance(value, ir.Reg):
            return any(variables.webs.find(definition) == root for definition in variables.uses.get(id(value), ()))
        if isinstance(value, ir.Op):
            return any(self.updates(variables, root, arg) for arg in value.args)
        return False

    def bases_of(self, struct):
        """The structures 'struct' extends, nearest first."""
        found, bases = [], self.emitter.guest.bases
        while struct in bases and bases[struct] not in found:
            struct = bases[struct]
            found.append(struct)
        return found

    def typed_name(self, name):
        """'name' for a local, unless something global takes it: a place symbols.txt names is a macro in C
        (its name, NAME_VA and NAME_BITS), and so is each function and register; else None. A name that starts
        saved_, as the core names a register kept on the stack, starts save_ instead (SavedGameSlot:
        save_game_slot), as worked_out.py's do (slot_names.save_word)."""
        name = slot_names.save_word(name) if getattr(self.emitter, "slot_rules", False) else name
        taken = getattr(self.emitter, "_guest_words", None)
        if taken is None:
            guest = self.emitter.guest
            taken = self.emitter._guest_words = {word for name_ in
                                                 [var[0] for var in guest.variables.values()] + list(guest.labels.values())
                                                 for word in (name_, name_ + "_VA", name_ + "_BITS")}
        return self.emitter.local_name(name) if name not in taken else None

    def memory(self, address, bits, key):
        found = self.struct_record(key)
        if found is not None and bits in INTEGER_BITS:
            text, signed = self.emitter.guest.field(found[0], found[1], found[2], bits)
            if text.startswith("MEM") and key not in self.store_keys():
                import typed_locals     # (a byte or a half of an integer field read: by the field's value)
                narrow = typed_locals.narrow_read(self.emitter.guest, found[0], found[1], found[2], bits, INTEGER_TYPES)
                text, signed = narrow if narrow is not None else (text, signed)
            return text, signed, True
        if found is None and bits in INTEGER_BITS:
            element = self.indexed_element(key, bits)
            if element is not None:
                return element[0], element[1], True
        return super().memory(address, bits, key)

    def narrow_store(self, statement):
        """'FIELD op= constant;' for a store of a byte or a half of an integer field the typing found, or None
        (typed_locals.narrow_store)."""
        found = self.struct_record(id(statement)) if statement.bits in (8, 16) else None
        if found is None:
            return None
        import typed_locals
        return typed_locals.narrow_store(self.emitter.guest, found[0], found[1], found[2], statement, INTEGER_TYPES)

    def store_keys(self):
        """The ids of the function's stores (memory()'s key for a write, not a read)."""
        if not hasattr(self, "_store_keys"):
            self._store_keys = {id(statement) for block in self.function.blocks.values()
                                for statement in block.statements if isinstance(statement, ir.Store)}
        return self._store_keys

    def slot_hint(self, offset):
        return slot_names.named(self, offset, self.held_slot_hint(offset))

    def held_slot_hint(self, offset):
        """The name of what the slot holds (slot_holds), else the core's saved_NAME as NAME; none for a slot
        that holds an address of a guest frame (g_esp, g_esp + n: decompile.py, arguments.guest_frame): that is a
        local's address, not g_esp saved to be put back. Where decompile.py has not turned typed_local_names on,
        the core's saved_NAME."""
        if getattr(self.function, "guest_frame", None) is not None:
            for block in self.function.blocks.values():
                for statement in block.statements:
                    if isinstance(statement, ir.SetStack) and statement.offset == offset and any(
                            isinstance(node, ir.Reg) and node.index in (MEMORY_SP, FRAME) for node in ir.walk(statement.value)):
                        return None
        if not getattr(self.emitter, "typed_local_names", False):
            return super().slot_hint(offset)
        held = self.slot_holds(offset)
        if held is not None:
            return self.slot_name_of(held)
        found = super().slot_hint(offset)
        if found is not None and found.startswith("saved_"):
            held = self.held_name(found[len("saved_"):])
            if held is not None:
                return self.slot_name_of(held)
        return found

    def slot_name_of(self, held):
        """'held', numbered where a variable of the function has it, or a parameter or a result of it does (one
        nothing reads has no variable, so vars.unused does not know it)."""
        taken = {self.emitter.param_name(self.entry, value) for value in self.params + self.results}
        name = self.vars.unused(held)
        while name in taken:
            name = self.vars.unused(held)
        return name

    def held_name(self, name):
        """'name' without its number, as a stack slot that holds that variable takes it: None for one that says
        only where a value was (a register, an argument's or a slot's place, a temporary) or nothing."""
        if name is None or not name.isidentifier():
            return None
        base = re.sub(r"(?:_\d+)+$", "", name)
        if PLACE_NAME.fullmatch(base):
            return None
        return self.typed_name(base)

    def value_word(self, statement, value):
        """What a value stored into a slot says it is: the variable it copies (held_name), or the field it is
        read whole from, through a temporary too; None otherwise."""
        while isinstance(value, ir.Op) and value.name in ("zext", "fits", "trunc", "sext", "f.from32", "f.from64"):
            value = value.args[0]
        if isinstance(value, ir.Temp):
            if not hasattr(self, "_set_temps"):
                self._set_temps = {one.temp.name: (one, one.value) for block in self.function.blocks.values()
                                   for one in block.statements if isinstance(one, ir.SetTemp)}
            found = self._set_temps.get(value.name)
            return self.value_word(*found) if found is not None else None
        if isinstance(value, ir.Reg):
            return self.held_name(self.register_read(value)[0]) if value.bits == 32 else None
        if isinstance(value, ir.Load):
            hit = self.typed_hit(id(value))
            found = self.emitter.guest.inside(hit[0], hit[1]) if hit is not None else None
            if found is None:
                return None
            _, offset, name, kind, count, within = found
            width = TYPE_BYTES.get(kind)
            if within or count is not None or width is None or width * 8 != value.bits:
                return None
            return self.typed_name(name)
        return None

    def slot_holds(self, offset):
        """A name for a stack slot from what it holds, by the rules that name a register's variable
        (named_by): the field every value of it is read from, or the variable every one is a copy of; the
        structure the accesses through it are of; the one name of the variables it is read back into (those
        its reads pass it as, among them). None where no rule has one. A slot worked out from itself (a
        counter, a walk) takes none from the last two."""
        stores = self.slot_stores(offset)
        if not stores:
            return None
        words = {self.value_word(statement, statement.value) for statement in stores}
        if len(words) == 1 and None not in words:
            return words.pop()
        if any(isinstance(node, ir.Stack) and node.offset == offset
               for statement in stores for node in ir.walk(statement.value)):
            return None
        # (the accesses through a record's start, and its arrays' elements: structure_hint's)
        hits = [hit for hit in getattr(self.emitter, "struct_hits", {}).get(self.entry, {}).values()
                if len(hit) == 5 and not hit[3]]
        hits += getattr(self.emitter, "indexed_hits", {}).get(self.entry, {}).values()
        structs = {hit[0] for hit in hits if isinstance(hit[2], ir.Stack) and hit[2].offset == offset
                   and hit[0] in self.emitter.guest.structs}
        if structs:
            struct = self.one_structure(structs)
            return self.typed_name(snake_case(struct)) if struct else None
        names, reads = set(), 0
        for block in self.function.blocks.values():
            for statement in block.statements + ([block.end] if block.end is not None else []):
                found = sum(1 for expression in ir.statement_expressions(statement) for node in ir.walk(expression)
                            if isinstance(node, ir.Stack) and node.offset == offset)
                if not found:
                    continue
                value = statement.value if isinstance(statement, ir.SetReg) else None
                while isinstance(value, ir.Op) and value.name in ("zext", "fits", "trunc", "sext"):
                    value = value.args[0]
                if found != 1 or not isinstance(value, ir.Stack):
                    return None
                reads += 1
                names.add(self.held_name(self.vars.def_name(statement, statement.index)))
        return names.pop() if reads and len(names) == 1 else None

    def call(self, statement):
        if statement.target is not None and statement.target in self.emitter.recompiled:
            return self.recompiled_call(statement.target, statement.return_address, address=statement.address)
        return super().call(statement)

    def node(self, node, depth, last):
        if isinstance(node, structure.Switch):
            # (the table is read before the cases are written: a switch in one of them opens its own)
            self.emitter.open_table(node.value)
            lines = byte_switches.written(self, node, depth)     # (a sparse switch's: on its index)
            if lines is not None:
                return lines
        return super().node(node, depth, last)

    def ending(self, end):
        if isinstance(end, ir.TailCall) and end.target in self.emitter.recompiled:
            self.current = end
            return self.recompiled_call(end.target, None, tail=True) + self.copy_out() + [self.return_text()]
        return super().ending(end)

    def implicit_value(self, index):
        found = constant_reads.literal(self, self.current, index)
        return found if found is not None else super().implicit_value(index)

    def register_input(self, index):
        """What the caller's register holds where the call reads it: its variable, or 0 when nothing has
        set it (as the core passes a register a function never sets)."""
        if self.never_set(index):
            return "0u"
        held = self.inlined_value(self.current, index)
        if held is not None:
            return held     # (the value set for the call, put here)
        name = self.implicit_value(index)
        if name == constant_reads.literal(self, self.current, index):
            return name     # (a constant: constant_reads.py)
        declared = set(self.widths) | {self.emitter.param_name(self.entry, value) for value in self.params + self.results}
        return name if name in declared else "0u"

    def live_register(self, index, live):
        """True if the register is read after the call being written, or if that is not known (a tail call's
        end: what the function hands back)."""
        return live is None or any(variable[0] == "r" and variable[1] == index for variable in live)

    def direct_call(self, target, arguments, results, live, tail, handed=()):
        """(the C name, what it returns) of the function written by hand a call can be made to as C: its own
        arguments, what it hands back as its value (emitter.direct, decompile.py). None where it cannot: it
        takes other arguments than the call pushes (the arguments of a function whose stack stays in memory
        are there already), the caller reads the eax a function that hands nothing back leaves (unless eax is
        one the original may leave as it was: then it goes in and comes out as the same variable), or it
        is a jump to it."""
        found = getattr(self.emitter, "direct", {}).get(target)
        if found is None or target in getattr(self.emitter, "icalls", ()):
            return None
        name, count, kind = found
        if sorted(arguments) != list(range(ARG0, ARG0 + count)) \
                or tail and getattr(self.function, "memory_stack", False):
            return None
        eax = any(value[0] == "r" and value[1] == EAX for value in results)
        if kind == "void" and eax and self.live_register(EAX, live) and EAX not in handed:
            # (the C leaves g_eax as it was: that is what the callers read only where the original may leave it
            # as it was too, and the variable goes in and comes out)
            return None
        if kind == "float" and not any(value[0] == "r" and value[1] == FLOAT0 for value in results) \
                and target in getattr(self.emitter, "float_returns", ()):
            return None
        return name, kind

    def recompiled_call(self, target, return_address, tail=False, address=None):
        """A call of a function left recompiled (decompile.py, recompiled.py): the registers it reads, and
        the ones it may leave as they were, into the register globals; its arguments on the guest's stack,
        under the return address the original pushes (x86_call); what it hands back from the globals. From
        a function whose stack stays in memory its arguments are there already: only the return address
        goes on, and a jump to it pushes nothing (x86_jump). A call through a pointer is one of the code at
        'address', which the recompiled code's tables find (x86_icall). A function written by hand as C is
        called as C (direct_call): its arguments in the call, its value what it returns. What the callee
        hands back in a register that nothing reads afterwards is not read back."""
        emitter = self.emitter
        by_value, by_pointer, returned = emitter.by_value(target), emitter.by_pointer(target), emitter.returned(target)
        params = emitter.signatures[target].params
        live = self.after.get(id(self.current))
        arguments, handed = [], set()
        for value in by_value + by_pointer:
            index = value[1]
            if ARG0 <= index < ARG0 + ARGUMENTS:
                arguments.append(index)
            elif value in params:
                handed.add(index)
            elif not emitter.always_written(target, value) and \
                    (live is None or any(variable[0] == "r" and variable[1] == index for variable in live)):
                handed.add(index)   # one it may leave as it was, which the caller reads afterwards
        results = [value for value in by_pointer] + ([returned] if returned is not None else [])
        direct = self.direct_call(target, arguments, results, live, tail, handed)
        # (a function written by hand reads no register but eax, which one that hands nothing back on some way
        # leaves as it was (EAX_AS_CALLER_LEFT), and leaves the others as they were: the variable that goes in
        # is the one that comes out, and neither goes through the globals)
        passed = set(handed) - {EAX} if direct is not None else set()
        lines = [f"{REGISTER_GLOBALS[index]} = {self.register_input(index)};" for index in sorted(handed - passed)]
        values = "".join(", " + self.register_input(index) for index in sorted(arguments))
        icalls = getattr(emitter, "icalls", {})
        if direct is not None:
            call = f"{direct[0]}({values[2:]})"
            emitter.direct_used.setdefault(self.entry, set()).add(direct[0])
        elif target in icalls:
            call = (f"x86_icall({self.exact(address)}, 0x{icalls[target]:08X}u, 0x{return_address:08X}u, "
                    f"{len(arguments)}{values})")
        elif tail and getattr(self.function, "memory_stack", False):
            call = f"x86_jump({emitter.names[target]}, 0x{getattr(self.function, 'laid_frame', 0):X}u)"
        else:
            call = f"x86_call({emitter.names[target]}, 0x{return_address or 0:08X}u, {len(arguments)}{values})"
        float_read = any(value[0] == "r" and value[1] == FLOAT0 for value in results)
        # the value the call hands back as its own in eax: what the function returns, or the g_eax it leaves
        eax_value = next((value for value in results if value[0] == "r" and value[1] == EAX), None)
        if direct is not None and direct[1] == "float":
            # (the double it returns, where the recompiled code leaves it on the x87's stack)
            lines.append(f"{self.register_set(FLOAT0)} = {call};" if float_read else call + ";")
            eax_value = None
        elif direct is not None:
            lines.append(f"{self.register_set(EAX)} = {call};" if direct[1] == "int" and eax_value is not None
                         and self.live_register(EAX, live) else call + ";")
        elif returned is not None and returned[1] == EAX and self.live_register(EAX, live):
            lines.append(f"{self.register_set(EAX)} = {call};")
        else:
            lines.append(call + ";")
        # what else it hands back, read from the globals where something reads it after
        lines += [f"{self.register_set(value[1])} = {REGISTER_GLOBALS[value[1]]};"
                  for value in results if value[1] != FLOAT0 and self.live_register(value[1], live)
                  and value[1] not in passed
                  and not (value is eax_value and (direct is not None or value is returned))]
        if direct is None and target in getattr(emitter, "float_returns", ()):
            # the float it hands back in st(0), off the recompiled code's stack, read or not
            read = any(value[1] == FLOAT0 for value in results)
            lines.append(f"{self.register_set(FLOAT0)} = x87_pop();" if read else "x87_pop();")
        return lines

    def statement(self, statement):
        from . import named_places     # (a named place the C wrote by its address: named_places.py)
        named = named_places.statement(self, statement)
        if named is not None:
            return named
        if getattr(self.emitter, "float_fields", False):
            self.current = statement    # (the registers it reads and sets are named by its webs)
            lines = self.float_statement(statement)
            if lines is not None:
                return lines
        if isinstance(statement, ir.Store) and isinstance(statement.value, ir.Op) \
                and statement.value.name in ("f.bits32", "f.bits64"):
            guest = getattr(self.emitter, "guest", None)
            if guest is not None and statement.value.name == "f.bits32" and statement.bits == 32:
                # a float symbols.txt names: NAME = value, rounded to a float as MEMF's is
                place = self.struct_float(id(statement)) or guest.float_place(statement.address, self.exact)
                if place is not None:
                    stored = ir.op("f.round32", (statement.value.args[0],), 64)
                    return [f"{place} = {self.expr(stored)};"]
            return super().statement(statement)     # a float or a double: MEMF(address) = value
        if isinstance(statement, ir.Store):
            whole = self.narrow_store(statement)
            if whole is not None:
                return [whole]
            target = self.memory(statement.address, statement.bits, id(statement))
            if target is not None and target[2]:
                return [self.assignment(target[0], statement, target[1])]
            guest = getattr(self.emitter, "guest", None)
            if guest is not None and isinstance(statement.address, ir.Const):
                named = guest.place(statement.address.value & 0xFFFFFFFF, statement.bits)
                if named is not None:
                    return [f"{named[0]} = {self.stored(statement.value, statement.bits)};"]
            element = guest.element(statement.address, statement.bits, self.exact) if guest is not None else None
            if element is not None:
                return [f"{element[0]} = {self.stored(statement.value, statement.bits)};"]
            return [f"MEM{statement.bits}({self.exact(statement.address)}) = "
                    f"{self.stored(statement.value, statement.bits)};"]
        return super().statement(statement)

    def passed_name(self, variables, root, items):
        # (not for what a call hands back anew where a ret line names it: webs.py)
        if webs.named_back(self, variables, items):
            return None
        return super().passed_name(variables, root, items)

    def fresh_outputs(self, statement):
        # (and a register a call takes and hands back as a new value: webs.py)
        return super().fresh_outputs(statement) | webs.handed_anew(self, statement)

    def effect(self, statement):
        name = statement.name
        if name.startswith("x86_rep_"):
            values = ", ".join(self.exact(arg) for arg in statement.args)
            return [f"{name}({values});"]
        raise emit.EmitError(f"{self.function.name}: effect {name}")


class X86Emitter(emit.Emitter):
    """emit.Emitter with nothing of the V60 program's: no context registers, no structures yet."""

    def __init__(self, functions, signatures, names, memory_, always, layouts):
        # the one register the whole program shares: the guest's SP, g_esp, where a function's stack stays
        # in memory (stack.MEMORY_SP)
        super().__init__(functions, signatures, names, (MEMORY_SP,), set(), memory_, always, self.table_word)
        self.tables = {}            # a jump table's address -> its entries, for the switches written on
                                    # their index (disassembler.Program.index_tables, set by decompile.py)
        self.byte_tables = {}       # the same of the sparse switches, read by a byte of a table of their own
                                    # (byte_switches.tables, set by decompile.py)
        self.open = threading.local()   # the table of the switch being written, of each thread (table)
        self.register_names = {MEMORY_SP: "g_esp"}
        self.layouts = layouts
        self.saved_locals = True
        self.flow = None
        self.recompiled = set()     # the functions called that stay recompiled (decompile.py)
        self.direct = {}            # target -> (NAME, arguments, "int", "void" or "float") of a function written by
                                    # hand a call is made to as C (direct_call, decompile.py)
        self.direct_used = {}       # function -> the names of those it calls as C (the headers its file needs)
        self.float_fields = False   # a float symbols.txt names moves as a float, through variables declared so
                                    # (X86Writer.float_statement; decompile.py)
        self.guest = None           # the game's memory by name (GuestNames, decompile.py)
        self.typed_local_names = False  # a local named by the structure it points at or the field it is read
                                    # from, through the typing's notes (X86Writer.local_hint); decompile.py
        self.typed_def_names = False    # a local named too by what its values point at (def_kinds: what the
                                        # typing leaves where each is made) or the variable it copies; decompile.py
        self.typed_indexed = False      # "record + index * size" into an array field of a typed record as
        self.indexed_hits = {}          # record->field[index] (indexed_element, the typing's indexed_hits);
        self.indexed_printed = set()    # decompile.py; (entry, access) printed so

    @property
    def table(self):
        """The one of the switch being written (open_table), by the thread that writes it."""
        return getattr(self.open, "table", None)

    @table.setter
    def table(self, value):
        self.open.table = value

    def open_table(self, value):
        """Takes the table of the switch about to be written, whose value is 'value': a word read from a
        constant plus the index times 4, the constant a table of self.tables; none for any other."""
        address = value.address if isinstance(value, ir.Load) else None
        bases = [arg.value & 0xFFFFFFFF for arg in address.args if isinstance(arg, ir.Const)] \
            if isinstance(address, ir.Op) and address.name == "add" else []
        self.table = bases[0] if len(bases) == 1 and bases[0] in self.tables else None

    def table_word(self, address):
        """The core's read32 (emit.switch_index reads a table with it, from its start up to the first word
        that is no case): the words of the open table, and 0 past its last entry. The program's own words
        go on there, often with the table of the switch after it, whose cases may be this one's too
        (StrafeAttackSteeringAdvanceStep's eight tables, of Robotech): read on, they would be cases the
        original's compare never lets through."""
        entries = self.tables.get(self.table, ())
        number = (address - self.table) // 4 if entries else 0
        return entries[number] if 0 <= number < len(entries) else 0

    def restores_current(self, entry):
        return None, None

    def address_text(self, value):
        """(C, precedence) of a constant the C uses as a value that is the address of a place symbols.txt
        names (GuestNames.address), or None: the board's memories and ROM of the core's are not the Xbox's."""
        return self.guest.address(value & 0xFFFFFFFF) if self.guest is not None else None
