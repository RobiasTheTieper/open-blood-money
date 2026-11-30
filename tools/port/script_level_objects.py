#!/usr/bin/env python3
import struct
import sys
from pathlib import Path

USAGE = """Prepare one level's compiled scene scripts for linking into the executable.

    python -I tools/port/script_level_objects.py LEVEL OUTPUT_DIRECTORY OBJECT ...

Every global symbol the level's objects define, and every reference to one, gets
the prefix __obm_LEVEL_, so the 14 levels' versions of the shared scripts do not
clash. The level's constants, variables and zero-initialised data move to one
writable section, so the engine finds the level's data as one range (the script
image a saved game stores offsets into) and restores it each time the level loads:

    ELF64        obm_scripts_LEVEL (between __start_ and __stop_ symbols)
    x86-64 COFF  .data$obm_scripts_LEVEL_m (between _a and _z markers)
    Mach-O       __DATA,__obm_LEVEL (between section$start$ and section$end$ symbols)

A reference to __obm_level_OTHER__NAME (SCRIPT_LEVEL_SYMBOL in the port's script
patches, which every level compiles) names the symbol NAME of the level OTHER. In
OTHER's objects it becomes OTHER's __obm_OTHER_NAME, which the level must define; in
every other level's objects it becomes that level's __obm_LEVEL_OpenBloodScriptAbsent.

Each object is written to OUTPUT_DIRECTORY under its own file name.
"""

SHT_PROGBITS = 1
SHT_SYMTAB = 2
SHT_NOBITS = 8
SHF_WRITE = 0x1
SHF_ALLOC = 0x2
SHF_MERGE = 0x10
SHF_STRINGS = 0x20
SHF_TLS = 0x400
SHN_UNDEF = 0
SHN_COMMON = 0xFFF2
STB_LOCAL = 0
ELF_SECTION = "<IIQQQQIIQQ"
ELF_SYMBOL = "<IBBHQQ"
ELF_DATA_PREFIXES = (".rodata", ".data", ".bss")

IMAGE_FILE_MACHINE_AMD64 = 0x8664
IMAGE_SCN_CNT_INITIALIZED_DATA = 0x40
IMAGE_SCN_CNT_UNINITIALIZED_DATA = 0x80
IMAGE_SCN_MEM_READ = 0x40000000
IMAGE_SCN_MEM_WRITE = 0x80000000
IMAGE_SCN_TYPE_AND_PERMISSIONS = 0xFE0000E0
IMAGE_SYM_CLASS_EXTERNAL = 2
IMAGE_SYM_CLASS_STATIC = 3
IMAGE_SYM_CLASS_WEAK_EXTERNAL = 105
COFF_SYMBOL_SIZE = 18
COFF_SECTION_SIZE = 40
COFF_DATA_SECTIONS = (".rdata", ".data", ".bss")

MH_MAGIC_64 = b"\xcf\xfa\xed\xfe"
LC_SEGMENT_64 = 0x19
LC_SYMTAB = 0x2
N_STAB = 0xE0
N_TYPE = 0x0E
N_UNDF = 0x0
N_SECT = 0x0E
N_EXT = 0x01
SECTION_TYPE = 0x000000FF
S_ZEROFILL = 0x1
S_THREAD_LOCAL_REGULAR = 0x11
MACHO_SYMBOL = "<IBBHQ"
MACHO_DATA_SECTIONS = {
    ("__DATA", "__data"), ("__DATA", "__bss"), ("__DATA", "__common"), ("__DATA", "__const"),
    ("__TEXT", "__const"), ("__TEXT", "__cstring"),
    ("__TEXT", "__literal4"), ("__TEXT", "__literal8"), ("__TEXT", "__literal16"),
}


LEVEL_SYMBOL = "__obm_level_"
ABSENT_SYMBOL = "OpenBloodScriptAbsent"


def symbol_prefix(level):
    return f"__obm_{level}_"


def level_symbol(name, level, names):
    """The name a reference to __obm_level_OWNER__SYMBOL takes in LEVEL's objects, or None
    for any other name. NAMES are the symbols LEVEL defines."""
    if not name.startswith(LEVEL_SYMBOL):
        return None
    owner, separator, symbol = name[len(LEVEL_SYMBOL):].partition("__")
    if not owner or not separator or not symbol:
        raise ValueError(f"{name} names no level and symbol")
    if owner != level:
        symbol = ABSENT_SYMBOL
    if symbol not in names:
        raise ValueError(f"{name}: level {level} defines no {symbol}")
    return symbol_prefix(level) + symbol


def c_string(table, offset):
    return bytes(table[offset:table.index(b"\0", offset)]).decode()


def append_string(table, text):
    offset = len(table)
    table += text.encode() + b"\0"
    return offset


def place(out, blob, alignment):
    while len(out) % alignment:
        out.append(0)
    offset = len(out)
    out += blob
    return offset


def is_elf(data):
    return data[:4] == b"\x7fELF"


def elf_sections(data):
    if data[4] != 2 or data[5] != 1:
        raise ValueError("only little-endian ELF64 objects are supported")
    shoff, = struct.unpack_from("<Q", data, 0x28)
    shentsize, shnum, shstrndx = struct.unpack_from("<HHH", data, 0x3A)
    sections = [list(struct.unpack_from(ELF_SECTION, data, shoff + i * shentsize)) for i in range(shnum)]
    return sections, shstrndx


def elf_symbol_table(sections):
    for index, section in enumerate(sections):
        if section[1] == SHT_SYMTAB:
            return index
    raise ValueError("the object has no symbol table")


def elf_defined(data):
    sections, _ = elf_sections(data)
    symtab = sections[elf_symbol_table(sections)]
    strtab = sections[symtab[6]]
    strings = data[strtab[4]:strtab[4] + strtab[5]]
    names = set()
    for i in range(symtab[5] // symtab[9]):
        st_name, st_info, _, st_shndx, _, _ = struct.unpack_from(ELF_SYMBOL, data, symtab[4] + i * symtab[9])
        if st_info >> 4 == STB_LOCAL or st_shndx == SHN_UNDEF:
            continue
        name = c_string(strings, st_name)
        if st_shndx == SHN_COMMON:
            raise ValueError(f"{name} is a common symbol; the scripts must compile with -fno-common")
        names.add(name)
    return names


def elf_rewrite(data, level, names):
    sections, shstrndx = elf_sections(data)
    symtab = sections[elf_symbol_table(sections)]
    tables = {}
    for index in (symtab[6], shstrndx):
        tables[index] = bytearray(data[sections[index][4]:sections[index][4] + sections[index][5]])
    strings = tables[symtab[6]]
    section_names = tables[shstrndx]
    symbols = bytearray(data[symtab[4]:symtab[4] + symtab[5]])
    prefix = symbol_prefix(level)
    for i in range(len(symbols) // symtab[9]):
        st_name, st_info = struct.unpack_from("<IB", symbols, i * symtab[9])
        if st_info >> 4 == STB_LOCAL:
            continue
        name = c_string(strings, st_name)
        if name in names:
            struct.pack_into("<I", symbols, i * symtab[9], append_string(strings, prefix + name))
        elif (target := level_symbol(name, level, names)) is not None:
            struct.pack_into("<I", symbols, i * symtab[9], append_string(strings, target))
    out = bytearray(data)
    level_section = append_string(section_names, f"obm_scripts_{level}")
    for section in sections:
        name = c_string(section_names, section[0])
        if not section[2] & SHF_ALLOC or not name.startswith(ELF_DATA_PREFIXES):
            continue
        if section[2] & SHF_TLS:
            raise ValueError(f"{name} holds thread-local data")
        if section[1] not in (SHT_PROGBITS, SHT_NOBITS):
            raise ValueError(f"{name} has section type {section[1]}")
        if section[1] == SHT_NOBITS:
            section[1] = SHT_PROGBITS
            section[4] = place(out, bytes(section[5]), max(section[8], 1))
        section[0] = level_section
        section[2] = (section[2] | SHF_WRITE) & ~(SHF_MERGE | SHF_STRINGS)
        section[9] = 0
    for index, table in tables.items():
        sections[index][4], sections[index][5] = place(out, table, 1), len(table)
    symtab[4] = place(out, symbols, 8)
    struct.pack_into("<Q", out, 0x28, place(out, b"".join(struct.pack(ELF_SECTION, *s) for s in sections), 8))
    return bytes(out)


def coff_header(data):
    machine, nsections, _, symptr, nsyms, optsize, _ = struct.unpack_from("<HHIIIHH", data, 0)
    if machine != IMAGE_FILE_MACHINE_AMD64:
        raise ValueError("unsupported object format (ELF64 and x86-64 COFF are supported)")
    return nsections, symptr, nsyms, 20 + optsize


def coff_symbol_name(raw, strings):
    if raw[:4] == b"\0\0\0\0":
        return c_string(strings, struct.unpack_from("<I", raw, 4)[0])
    return bytes(raw).rstrip(b"\0").decode()


def coff_section_name(raw, strings):
    if raw[:1] == b"/":
        return c_string(strings, int(bytes(raw[1:]).rstrip(b"\0")))
    return bytes(raw).rstrip(b"\0").decode()


def coff_defined(data):
    _, symptr, nsyms, _ = coff_header(data)
    strings = data[symptr + COFF_SYMBOL_SIZE * nsyms:]
    names = set()
    i = 0
    while i < nsyms:
        at = symptr + COFF_SYMBOL_SIZE * i
        value, secnum, _, storage, aux = struct.unpack_from("<IhHBB", data, at + 8)
        if storage == IMAGE_SYM_CLASS_EXTERNAL and secnum > 0:
            names.add(coff_symbol_name(data[at:at + 8], strings))
        elif storage == IMAGE_SYM_CLASS_EXTERNAL and secnum == 0 and value:
            name = coff_symbol_name(data[at:at + 8], strings)
            raise ValueError(f"{name} is a common symbol; the scripts must compile with -fno-common")
        i += 1 + aux
    return names


def coff_rewrite(data, level, names):
    nsections, symptr, nsyms, headers = coff_header(data)
    strtab_at = symptr + COFF_SYMBOL_SIZE * nsyms
    strtab_size, = struct.unpack_from("<I", data, strtab_at)
    if strtab_at + strtab_size != len(data):
        raise ValueError("the object has data after its string table")
    strings = bytearray(data[strtab_at:])
    out = bytearray(data[:symptr])
    level_section = append_string(strings, f".data$obm_scripts_{level}_m")
    reference = f"/{level_section}".encode()
    if len(reference) > 8:
        raise ValueError("the string table is too large for a section name reference")
    renamed = {}
    for index in range(nsections):
        at = headers + COFF_SECTION_SIZE * index
        name = coff_section_name(out[at:at + 8], strings)
        if name not in COFF_DATA_SECTIONS:
            continue
        flags, = struct.unpack_from("<I", out, at + 36)
        if flags & IMAGE_SCN_CNT_UNINITIALIZED_DATA:
            size, = struct.unpack_from("<I", out, at + 16)
            struct.pack_into("<I", out, at + 20, place(out, bytes(size), 16))
        out[at:at + 8] = reference.ljust(8, b"\0")
        flags = flags & ~IMAGE_SCN_TYPE_AND_PERMISSIONS
        flags |= IMAGE_SCN_CNT_INITIALIZED_DATA | IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_WRITE
        struct.pack_into("<I", out, at + 36, flags)
        renamed[index + 1] = name
    symbols_at = place(out, data[symptr:strtab_at], 4)
    struct.pack_into("<I", out, 8, symbols_at)
    prefix = symbol_prefix(level)
    i = 0
    while i < nsyms:
        at = symbols_at + COFF_SYMBOL_SIZE * i
        value, secnum, _, storage, aux = struct.unpack_from("<IhHBB", out, at + 8)
        name = coff_symbol_name(out[at:at + 8], strings)
        if storage in (IMAGE_SYM_CLASS_EXTERNAL, IMAGE_SYM_CLASS_WEAK_EXTERNAL) and name in names:
            out[at:at + 8] = struct.pack("<II", 0, append_string(strings, prefix + name))
        elif storage == IMAGE_SYM_CLASS_EXTERNAL and (target := level_symbol(name, level, names)) is not None:
            out[at:at + 8] = struct.pack("<II", 0, append_string(strings, target))
        elif storage == IMAGE_SYM_CLASS_STATIC and aux and value == 0 and renamed.get(secnum) == name:
            out[at:at + 8] = struct.pack("<II", 0, level_section)
        i += 1 + aux
    struct.pack_into("<I", strings, 0, len(strings))
    return bytes(out + strings)


def is_macho(data):
    return data[:4] == MH_MAGIC_64


def macho_commands(data):
    ncmds, = struct.unpack_from("<I", data, 16)
    at = 32
    for _ in range(ncmds):
        cmd, size = struct.unpack_from("<II", data, at)
        yield cmd, at
        at += size


def macho_symbols(data):
    for cmd, at in macho_commands(data):
        if cmd == LC_SYMTAB:
            return struct.unpack_from("<IIII", data, at + 8)
    raise ValueError("the object has no symbol table")


def macho_defined(data):
    symoff, nsyms, stroff, _ = macho_symbols(data)
    names = set()
    for i in range(nsyms):
        n_strx, n_type, _, _, n_value = struct.unpack_from(MACHO_SYMBOL, data, symoff + 16 * i)
        if n_type & N_STAB or not n_type & N_EXT:
            continue
        name = c_string(data, stroff + n_strx)
        if n_type & N_TYPE == N_UNDF and n_value:
            raise ValueError(f"{name} is a common symbol; the scripts must compile with -fno-common")
        if n_type & N_TYPE == N_SECT:
            names.add(name)
    return names


def macho_rewrite(data, level, names):
    """Symbols keep their places in the table: renaming every external name of the
    level with one prefix changes no symbol's run (local, defined, undefined)."""
    out = bytearray(data)
    level_section = f"__obm_{level}".encode()
    if len(level_section) > 16:
        raise ValueError(f"{level_section.decode()} is longer than a Mach-O section name")
    for cmd, at in macho_commands(data):
        if cmd != LC_SEGMENT_64:
            continue
        nsects, = struct.unpack_from("<I", data, at + 64)
        for k in range(nsects):
            section = at + 72 + 80 * k
            sectname = bytes(out[section:section + 16]).rstrip(b"\0").decode()
            segname = bytes(out[section + 16:section + 32]).rstrip(b"\0").decode()
            size, offset, align, _, _, flags = struct.unpack_from("<QIIIII", out, section + 40)
            if flags & SECTION_TYPE >= S_THREAD_LOCAL_REGULAR:
                raise ValueError(f"{segname},{sectname} holds thread-local data")
            if (segname, sectname) not in MACHO_DATA_SECTIONS:
                continue
            if flags & SECTION_TYPE == S_ZEROFILL:
                struct.pack_into("<I", out, section + 48, place(out, bytes(size), 1 << align))
            out[section:section + 32] = level_section.ljust(16, b"\0") + b"__DATA".ljust(16, b"\0")
            struct.pack_into("<I", out, section + 64, 0)    # a regular section, no attributes
    symoff, nsyms, stroff, strsize = macho_symbols(data)
    strings = bytearray(data[stroff:stroff + strsize])
    # Mach-O puts an underscore in front of every C name; the prefix goes after it.
    prefix = "_" + symbol_prefix(level)
    for i in range(nsyms):
        at = symoff + 16 * i
        n_strx, n_type = struct.unpack_from("<IB", out, at)
        if n_type & N_STAB or not n_type & N_EXT:
            continue
        name = c_string(strings, n_strx)
        if name in names:
            struct.pack_into("<I", out, at, append_string(strings, prefix + name[1:]))
        elif name.startswith("_" + LEVEL_SYMBOL):
            target = level_symbol(name[1:], level, {defined[1:] for defined in names})
            struct.pack_into("<I", out, at, append_string(strings, "_" + target))
    # The linker wants the symbol and string tables together after all section data,
    # which now includes the zero-filled sections' bytes.
    symbols = bytes(out[symoff:symoff + 16 * nsyms])
    symoff = place(out, symbols, 8)
    stroff = place(out, strings, 8)
    while len(out) % 8:
        out.append(0)
    for cmd, at in macho_commands(data):
        if cmd == LC_SYMTAB:
            struct.pack_into("<IIII", out, at + 8, symoff, nsyms, stroff, len(out) - stroff)
    return bytes(out)


def defined_names(data):
    if is_elf(data):
        return elf_defined(data)
    return macho_defined(data) if is_macho(data) else coff_defined(data)


def rewrite(data, level, names):
    if is_elf(data):
        return elf_rewrite(data, level, names)
    return macho_rewrite(data, level, names) if is_macho(data) else coff_rewrite(data, level, names)


def main(argv):
    if len(argv) < 3:
        print(USAGE)
        return 2
    level, output = argv[0], Path(argv[1])
    objects = [Path(argument) for argument in argv[2:]]
    blobs = [path.read_bytes() for path in objects]
    names = set()
    current = objects[0]
    try:
        for current, blob in zip(objects, blobs):
            names |= defined_names(blob)
        output.mkdir(parents=True, exist_ok=True)
        for current, blob in zip(objects, blobs):
            (output / current.name).write_bytes(rewrite(blob, level, names))
    except ValueError as error:
        print(f"script_level_objects.py: {current}: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
