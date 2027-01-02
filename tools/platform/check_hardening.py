"""Check that the shipped binaries were built with the platform's standard protections (cmake/BuildHardening.cmake).

    python check_hardening.py glancelot glancelot-decoder libqtiff.so    check these files
    python check_hardening.py --folder <installed folder or package>     find them there and report the other files too
    python check_hardening.py ... --compile-commands compile_commands.json --target glancelot --target ...

It reads PE and ELF headers itself and needs only the standard library. A file is untrusted input: every read is bounded.
Only our own three files can fail the check. Qt's and other files in a folder are reported.

Some protections leave no mark in the headers, so the check looks for what the compiler adds to the code. Whether every
source file was compiled with them can't be seen there. --compile-commands checks that in the build folder.

Exit status: 0 all present, 1 something is missing or a file can't be read, 2 wrong use.
"""
import argparse
import json
import os
import re
import struct
import sys
from pathlib import Path

MAX_FILE = 512 * 1024**2
MAX_COMMANDS = 64 * 1024**2
MAX_FOLDER_FILES = 20000
MAX_SECTIONS = 96  # the limit of the Windows loader
MAX_SEGMENTS = 128
MAX_ENTRIES = 4096  # debug directory entries, dynamic entries, notes
# The C runtime's own objects check the stack and their calls even when our code is compiled without these protections.
RUNTIME_STACK_CHECKS = 0
RUNTIME_GUARDED_CALLS = 8
MAX_NAMES = 64 * 1024**2
OWN = {"glancelot": "viewer", "glancelot-decoder": "decoder", "qtiff": "TIFF plugin"}


class Malformed(Exception):
    pass


class Data:
    """The bytes of a file. A read outside of them raises Malformed."""

    def __init__(self, content):
        self.content = content

    def require(self, offset, length):
        if offset < 0 or length < 0 or offset + length > len(self.content):
            raise Malformed(f"the file ends before offset {offset + length}")

    def bytes(self, offset, length):
        self.require(offset, length)
        return self.content[offset:offset + length]

    def unpack(self, layout, offset):
        return struct.unpack("<" + layout, self.bytes(offset, struct.calcsize("<" + layout)))


def calls_through(code, code_address, pointers, opcodes):
    """How often the code uses one of these opcodes with the address of one of these pointers, relative to the next instruction."""
    count = 0
    for opcode, tail in opcodes:
        for match in re.finditer(re.escape(opcode) + b"(....)" + re.escape(tail), code, re.S):
            following = code_address + match.start(1) + 4
            if following + struct.unpack("<i", match[1])[0] in pointers:
                count += 1
    return count


def pe_parts(data):
    """(offset of the optional header, file characteristics, directory(index), sections, offset_of(address)) of a 64-bit x86 PE file."""
    header, = data.unpack("I", 0x3C)
    if data.bytes(header, 4) != b"PE\0\0":
        raise Malformed("no PE header")
    machine, section_count, _, _, _, optional_size, characteristics = data.unpack("HHIIIHH", header + 4)
    optional = header + 24
    if machine != 0x8664 or optional_size < 112 or data.unpack("H", optional)[0] != 0x20B:
        raise Malformed("not a 64-bit x86 program")
    if section_count > MAX_SECTIONS:
        raise Malformed("too many sections")
    directory_count = min(data.unpack("I", optional + 108)[0], (optional_size - 112) // 8, 16)

    def directory(index):
        return data.unpack("II", optional + 112 + 8 * index) if index < directory_count else (0, 0)

    sections = []
    for index in range(section_count):
        _, address, raw_size, raw = data.unpack("IIII", optional + optional_size + 40 * index + 8)
        flags, = data.unpack("I", optional + optional_size + 40 * index + 36)
        data.require(raw, raw_size)
        sections.append((address, raw_size, raw, flags))

    def offset_of(address):
        for start, size, raw, _ in sections:
            if start <= address < start + size:
                return raw + address - start
        raise Malformed(f"address {address:#x} is in no section")

    return optional, characteristics, directory, sections, offset_of


def imported_libraries(content):
    """The names, in lower case, of the DLLs that Windows has to find before this PE file can start."""
    data = Data(content)
    _, _, directory, _, offset_of = pe_parts(data)
    table, _ = directory(1)
    names = set()
    if table:
        start = offset_of(table)
        for index in range(MAX_ENTRIES):
            name, = data.unpack("I", start + 20 * index + 12)
            if not name:
                break
            name = offset_of(name)
            names.add(content[name:name + 260].split(b"\0")[0].decode("ascii", "replace").lower())
    return names


def check_pe(data):
    """{protection: None if present, else what is missing} for a 64-bit x86 PE file."""
    optional, characteristics, directory, sections, offset_of = pe_parts(data)
    image_base, = data.unpack("Q", optional + 24)
    dll_characteristics, = data.unpack("H", optional + 70)

    # The load configuration names the stack cookie and the Control Flow Guard tables. An older one is shorter.
    config = {"cookie": 0, "check": 0, "dispatch": 0, "table": 0, "count": 0, "flags": 0}
    config_address, _ = directory(10)
    if config_address:
        start = offset_of(config_address)
        size, = data.unpack("I", start)
        for name, layout, position in (("cookie", "Q", 88), ("check", "Q", 112), ("dispatch", "Q", 120),
                                       ("table", "Q", 128), ("count", "Q", 136), ("flags", "I", 144)):
            if position + struct.calcsize(layout) <= size:
                config[name], = data.unpack(layout, start + position)

    extended = 0  # IMAGE_DEBUG_TYPE_EX_DLLCHARACTERISTICS
    debug_address, debug_size = directory(6)
    if debug_address:
        start = offset_of(debug_address)
        for index in range(min(debug_size // 28, MAX_ENTRIES)):
            kind, size, _, raw = data.unpack("IIII", start + 28 * index + 12)
            if kind == 20 and size >= 4:
                extended, = data.unpack("I", raw)

    if sum(size for _, size, _, flags in sections if flags & 0x20000000) > len(data.content):
        raise Malformed("the sections overlap")
    cookie_uses = guarded_calls = 0
    guards = {config["check"], config["dispatch"]} - {0}
    for address, size, raw, flags in sections:
        if flags & 0x20000000:
            code = data.bytes(raw, size)
            # mov rax, [cookie]; xor rax, rsp (or rbp): the start of a function with a stack check
            cookie_uses += calls_through(code, image_base + address, {config["cookie"]} - {0},
                                         ((b"\x48\x8b\x05", b"\x48\x33\xc4"), (b"\x48\x8b\x05", b"\x48\x33\xc5")))
            # call, jmp
            guarded_calls += calls_through(code, image_base + address, guards, ((b"\xff\x15", b""), (b"\xff\x25", b"")))

    result = {}
    stripped = characteristics & 0x1 or not directory(5)[1]
    result["address-randomization"] = ("the DYNAMICBASE flag is not set" if not dll_characteristics & 0x40
                                       else "the file has no relocations" if stripped else None)
    result["high-entropy-addresses"] = (None if dll_characteristics & 0x20 and characteristics & 0x20
                                        else "the HIGHENTROPYVA or LARGEADDRESSAWARE flag is not set")
    result["non-executable-data"] = ("the NXCOMPAT flag is not set" if not dll_characteristics & 0x100
                                     else "a section is both writable and executable"
                                     if any(flags & 0xA0000000 == 0xA0000000 for *_, flags in sections) else None)
    result["stack-checks"] = ("the file has no stack cookie" if not config["cookie"]
                              else "none of our functions checks the stack cookie" if cookie_uses <= RUNTIME_STACK_CHECKS else None)
    result["control-flow-guard"] = ("the GUARD_CF flag is not set" if not dll_characteristics & 0x4000
                                    else "the table of call targets is missing"
                                    if not (config["flags"] & 0x400 and config["table"] and config["count"])
                                    else "none of our calls is checked" if guarded_calls <= RUNTIME_GUARDED_CALLS else None)
    result["shadow-stack"] = None if extended & 0x1 else "the CETCOMPAT flag is not set"
    return result, {"stack checks": cookie_uses, "guarded calls": guarded_calls}


def check_elf(data):
    """{protection: None if present, else what is missing} for a 64-bit x86 ELF file."""
    if data.bytes(4, 2) != b"\x02\x01" or data.unpack("H", 18)[0] != 62:
        raise Malformed("not a 64-bit x86 program")
    kind, = data.unpack("H", 16)
    segment_offset, = data.unpack("Q", 32)
    entry_size, segment_count = data.unpack("HH", 54)
    if entry_size != 56 or segment_count > MAX_SEGMENTS:
        raise Malformed("unusable program headers")
    segments = []
    for index in range(segment_count):
        segment_type, flags, offset, address, _, size, _, alignment = data.unpack("IIQQQQQQ", segment_offset + 56 * index)
        data.require(offset, size)
        segments.append((segment_type, flags, offset, address, size, alignment))

    def offset_of(address):
        for segment_type, _, offset, start, size, _ in segments:
            if segment_type == 1 and start <= address < start + size:
                return offset + address - start
        raise Malformed(f"address {address:#x} is in no segment")

    dynamic = {}
    for segment_type, _, offset, _, size, _ in segments:
        if segment_type == 2:
            for index in range(min(size // 16, MAX_ENTRIES)):
                tag, value = data.unpack("QQ", offset + 16 * index)
                if tag == 0:
                    break
                dynamic[tag] = value
    names = set()
    if 5 in dynamic:  # DT_STRTAB, DT_STRSZ: the names of imported functions
        if dynamic.get(10, 0) > MAX_NAMES:
            raise Malformed("the name table is too large")
        names = set(data.bytes(offset_of(dynamic[5]), dynamic.get(10, 0)).split(b"\0"))

    properties = 0
    for segment_type, _, offset, _, size, alignment in segments:
        if segment_type == 4 and alignment == 8:  # PT_NOTE with GNU properties
            properties |= gnu_properties(data, offset, size)

    if sum(s[4] for s in segments if s[0] == 1 and s[1] & 1) > len(data.content):
        raise Malformed("the segments overlap")
    probes = 0
    for segment_type, flags, offset, _, size, _ in segments:
        if segment_type == 1 and flags & 1:
            probes += data.bytes(offset, size).count(b"\x48\x83\x0c\x24\x00")  # orq $0, (%rsp): touches a page of the stack

    fortified = sum(1 for name in names if re.fullmatch(rb"__\w+_chk", name) and name != b"__stack_chk_fail")
    stack = [flags for segment_type, flags, *_ in segments if segment_type == 0x6474E551]
    is_program = any(segment_type == 3 for segment_type, *_ in segments)
    result = {}
    result["address-randomization"] = ("the file is not position-independent" if kind != 3
                                       else "the program is not marked as PIE"
                                       if is_program and not dynamic.get(0x6FFFFFFB, 0) & 0x08000000
                                       else "the code is changed when it is loaded" if 22 in dynamic else None)
    bound = 24 in dynamic or dynamic.get(30, 0) & 0x8 or dynamic.get(0x6FFFFFFB, 0) & 0x1
    result["full-relro"] = ("there is no RELRO segment" if not any(s[0] == 0x6474E552 for s in segments)
                            else "functions are bound late" if not bound else None)
    result["non-executable-data"] = ("the stack is executable" if not stack or any(flags & 1 for flags in stack)
                                     else "a segment is both writable and executable"
                                     if any(s[0] == 1 and s[1] & 3 == 3 for s in segments) else None)
    result["stack-checks"] = None if b"__stack_chk_fail" in names else "no function checks the stack"
    result["checked-library-calls"] = None if fortified else "no checked variant of a C library function is used"
    result["stack-clash-protection"] = None if probes else "no function touches the stack page by page"
    result["control-flow-protection"] = (None if properties & 3 == 3 else
                                         "not all of the code is marked for indirect branch tracking and shadow stacks")
    return result, {"checked library functions": fortified, "stack probes": probes}


def gnu_properties(data, offset, size):
    """GNU_PROPERTY_X86_FEATURE_1_AND of the notes in this segment, or 0."""
    end = offset + size
    for _ in range(MAX_ENTRIES):
        if offset + 16 > end:
            break
        name_size, content_size, kind = data.unpack("III", offset)
        content = offset + 12 + (name_size + 3 & ~3)
        if kind == 5 and data.bytes(offset + 12, min(name_size, 4)) == b"GNU\0":
            position, content_end = content, min(content + content_size, end)
            for _ in range(MAX_ENTRIES):
                if position + 12 > content_end:
                    break
                property_kind, property_size, value = data.unpack("III", position)
                if property_kind == 0xC0000002 and property_size == 4:
                    return value
                position += 8 + (property_size + 7 & ~7)
        offset = content + (content_size + 7 & ~7)
    return 0


def check_content(content):
    """(format, {protection: None or what is missing}, {what was counted: number}). Raises Malformed."""
    data = Data(content)
    if content[:2] == b"MZ":
        return ("PE", *check_pe(data))
    if content[:4] == b"\x7fELF":
        return ("ELF", *check_elf(data))
    raise Malformed("neither a PE nor an ELF file")


def check_file(path):
    with open(path, "rb") as source:
        content = source.read(MAX_FILE + 1)
    if len(content) > MAX_FILE:
        raise Malformed("the file is too large")
    return check_content(content)


def is_binary(path):
    try:
        if path.is_symlink() or not path.is_file():
            return False
        with path.open("rb") as source:
            start = source.read(4)
    except OSError:
        return False
    return start == b"\x7fELF" or start[:2] == b"MZ"


def own_name(path):
    """Which of our three files this is by its name, or None. A Debug plugin on Windows ends in d."""
    name = path.name.lower()
    stem = re.sub(r"\.(exe|dll|so)$", "", name)
    if name.endswith((".dll", ".so")):
        stem = re.sub(r"^lib", "", stem)
        return "qtiff" if stem in ("qtiff", "qtiffd") else None
    return stem if stem in ("glancelot", "glancelot-decoder") else None


def scan_folder(folder):
    """The binaries in a folder: our own, and all others."""
    own, others, seen = {}, [], 0
    for parent, folders, files in os.walk(folder):
        folders.sort()
        for name in sorted(files):
            seen += 1
            if seen > MAX_FOLDER_FILES:
                raise Malformed(f"more than {MAX_FOLDER_FILES} files in the folder")
            path = Path(parent) / name
            if is_binary(path):
                key = own_name(path)
                if key:
                    own.setdefault(key, []).append(path)
                else:
                    others.append(path)
    return own, others


def check_commands(path, targets):
    """Problems in the options that the sources of these targets were compiled with."""
    with open(path, "rb") as source:
        content = source.read(MAX_COMMANDS + 1)
    if len(content) > MAX_COMMANDS:
        raise Malformed("the compile commands are too large")
    try:
        entries = json.loads(content)
    except (ValueError, RecursionError) as error:
        raise Malformed(f"the compile commands are not JSON: {error}") from None
    if not isinstance(entries, list) or not all(isinstance(entry, dict) for entry in entries):
        raise Malformed("the compile commands are not a list")
    problems, counts = [], dict.fromkeys(targets, 0)
    for entry in entries:
        output, command, source = (str(entry.get(key, "")) for key in ("output", "command", "file"))
        match = re.search(r"CMakeFiles[/\\]([^/\\]+)\.dir[/\\]", output)
        if not match or match[1] not in counts or not source.lower().endswith((".c", ".cc", ".cpp", ".cxx")):
            continue
        counts[match[1]] += 1
        for missing in missing_options(command):
            problems.append(f"{match[1]}: {Path(source).name} is compiled without {missing}")
    problems += [f"{target}: no compile command is listed" for target, count in counts.items() if not count]
    return problems, counts


def missing_options(command):
    words = command.split()

    def last(*prefixes):
        return next((word for word in reversed(words) if word.startswith(prefixes)), "")

    compiler = re.split(r"\s[-/@]", command, maxsplit=1)[0].strip().strip('"')  # its path can have spaces
    msvc = re.search(r"(^|[/\\\s])(clang-)?cl(\.exe)?$", compiler, re.I)
    if msvc:
        words = ["/" + word[1:] if word.startswith("-") else word for word in words]
        if last("/guard:cf") != "/guard:cf":
            yield "control-flow-guard (/guard:cf)"
        if last("/GS-") or "/GS" not in words:
            yield "stack-checks (/GS)"
        return
    if last("-fstack-protector", "-fno-stack-protector") not in ("-fstack-protector-strong", "-fstack-protector-all"):
        yield "stack-checks (-fstack-protector-strong)"
    if last("-D_FORTIFY_SOURCE", "-U_FORTIFY_SOURCE") != "-D_FORTIFY_SOURCE=3" or last("-O") in ("", "-O0"):
        yield "checked-library-calls (-D_FORTIFY_SOURCE=3)"
    if last("-fstack-clash-protection", "-fno-stack-clash-protection") != "-fstack-clash-protection":
        yield "stack-clash-protection (-fstack-clash-protection)"
    if last("-fcf-protection") not in ("-fcf-protection", "-fcf-protection=full"):
        yield "control-flow-protection (-fcf-protection=full)"


def main(arguments=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("files", nargs="*", type=Path, help="binaries that must have every protection")
    parser.add_argument("--folder", type=Path, help="an installed folder or an unpacked package")
    parser.add_argument("--compile-commands", type=Path, help="compile_commands.json of the build folder")
    parser.add_argument("--target", action="append", default=[], help="a target whose sources must be listed there")
    options = parser.parse_args(arguments)
    if not options.files and not options.folder or bool(options.compile_commands) != bool(options.target):
        parser.error("give files or --folder, and --compile-commands together with --target")

    failures, own, others = [], list(options.files), []
    if options.folder:
        try:
            found, others = scan_folder(options.folder)
            for name, title in OWN.items():
                own += found.get(name, [])
                if not found.get(name):
                    failures.append(f"{options.folder}: the {title} ({name}) is not in the folder")
        except Malformed as error:
            failures.append(f"{options.folder}: {error}")

    for path in own:
        try:
            kind, result, counted = check_file(path)
        except (Malformed, OSError) as error:
            failures.append(f"{path.name}: can't be checked: {error}")
            continue
        print(f"{path} ({kind})")
        for protection, missing in result.items():
            print(f"  {'MISSING' if missing else 'ok':8}{protection}{': ' + missing if missing else ''}")
            if missing:
                failures.append(f"{path.name}: {protection}: {missing}")
        print("  counted " + ", ".join(f"{name}: {number}" for name, number in counted.items()))

    if others:
        print("Other files, not built here (reported only; a small one may have no code that needs a protection):")
        for path in others:
            try:
                kind, result, _ = check_file(path)
                missing = [protection for protection, problem in result.items() if problem]
                print(f"  {path.name} ({kind}): {'not found: ' + ', '.join(missing) if missing else 'all present'}")
            except (Malformed, OSError) as error:
                print(f"  {path.name}: can't be checked: {error}")

    if options.compile_commands:
        try:
            problems, counts = check_commands(options.compile_commands, options.target)
            failures += problems
            print("Compile options of " + ", ".join(f"{target} ({count} files)" for target, count in counts.items()))
        except (Malformed, OSError) as error:
            failures.append(f"{options.compile_commands.name}: can't be checked: {error}")
    else:
        print("The options of each source file were not checked (--compile-commands).")

    for failure in failures:
        print(f"FAIL {failure}")
    if not failures:
        print(f"PASS {len(own)} files have every protection")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
