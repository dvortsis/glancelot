"""check_hardening.py on generated PE and ELF files: each protection switched off, cut-off files, damaged files. No compiler."""
import contextlib
import io
import json
import random
import struct
import tempfile
import unittest
from pathlib import Path
import check_hardening

BASE = 0x140000000


def pe_file(off=None, calls=200, checks=20, **change):
    """A small x64 PE file with every protection except `off`. Sections: .text at 0x1000, .rdata at 0x3000."""
    value = {"dll": 0x4160, "file": 0x22, "relocations": 0x100, "guard": 0x500, "count": 9, "cookie": BASE + 0x3800,
             "extended": 1, "data_flags": 0x40000040, "sections": 2, "config_size": 0x140}
    value.update({"address-randomization": {"dll": 0x4120}, "high-entropy-addresses": {"dll": 0x4140},
                  "non-executable-data": {"dll": 0x4060}, "control-flow-guard": {"dll": 0x160}, "shadow-stack": {"extended": 0},
                  "stack-checks": {}, None: {}}[off])
    if off == "stack-checks":
        checks = 0
    value.update(change)
    dispatch = BASE + 0x3700
    code = b""
    for index in range(checks):  # mov rax, [cookie]; xor rax, rsp
        code += b"\x48\x8b\x05" + struct.pack("<i", BASE + 0x3800 - (BASE + 0x1000 + len(code) + 7)) + b"\x48\x33\xc4"
    for index in range(calls):  # call [dispatch]
        code += b"\xff\x15" + struct.pack("<i", dispatch - (BASE + 0x1000 + len(code) + 6))
    code = code.ljust(0x1000, b"\xcc")
    data = bytearray(0x1000)
    config = struct.pack("<I", value["config_size"]).ljust(88, b"\0") + struct.pack("<Q", value["cookie"])
    config = config.ljust(112, b"\0") + struct.pack("<QQQQI", dispatch - 8, dispatch, BASE + 0x3900, value["count"], value["guard"])
    data[0:len(config)] = config
    data[0x200:0x21c] = struct.pack("<IIHHIIII", 0, 0, 0, 0, 20, 4, 0x3300, 0x1400 + 0x300)
    data[0x300:0x304] = struct.pack("<I", value["extended"])
    directories = [(0, 0)] * 16
    directories[5], directories[6], directories[10] = (0x3400, value["relocations"]), (0x3200, 28), (0x3000, 0x140)
    optional = bytearray(240)
    struct.pack_into("<H", optional, 0, 0x20B)
    struct.pack_into("<Q", optional, 24, BASE)
    struct.pack_into("<H", optional, 70, value["dll"])
    struct.pack_into("<I", optional, 108, 16)
    for index, entry in enumerate(directories):
        struct.pack_into("<II", optional, 112 + 8 * index, *entry)
    header = b"MZ".ljust(0x3C, b"\0") + struct.pack("<I", 0x40) + b"PE\0\0"
    header += struct.pack("<HHIIIHH", 0x8664, value["sections"], 0, 0, 0, 240, value["file"]) + bytes(optional)
    for name, address, raw, flags in ((b".text", 0x1000, 0x400, 0x60000020), (b".rdata", 0x3000, 0x1400, value["data_flags"])):
        header += name.ljust(8, b"\0") + struct.pack("<IIIIIIHHI", 0x1000, address, 0x1000, raw, 0, 0, 0, 0, flags)
    return header.ljust(0x400, b"\0") + code + bytes(data)


def elf_file(off=None, **change):
    """A small x86-64 PIE program with every protection except `off`."""
    value = {"kind": 3, "flags1": 0x08000001, "flags": 8, "stack": 6, "relro": 0x6474E552, "features": 3, "data": 6, "program": 3,
             "names": [b"__stack_chk_fail", b"__memcpy_chk", b"__snprintf_chk", b"malloc"],
             "code": b"\x48\x83\x0c\x24\x00" * 4}
    without = {"address-randomization": {"kind": 2}, "full-relro": {"flags": 0, "flags1": 0x08000000}, "non-executable-data": {"stack": 7},
               "stack-checks": {"names": [b"__memcpy_chk"]}, "checked-library-calls": {"names": [b"__stack_chk_fail", b"memcpy"]},
               "stack-clash-protection": {"code": b"\x90" * 20}, "control-flow-protection": {"features": 2}, None: {}}
    value.update(without[off])
    value.update(change)
    names = b"\0" + b"\0".join(value["names"]) + b"\0"
    dynamic = b"".join(struct.pack("<QQ", *entry) for entry in
                       ((5, 0x600), (10, len(names)), (30, value["flags"]), (0x6FFFFFFB, value["flags1"]), (0, 0)))
    note = struct.pack("<III", 4, 16, 5) + b"GNU\0" + struct.pack("<IIII", 0xC0000002, 4, value["features"], 0)
    body = bytearray(0x800)
    for offset, part in ((0x400, value["code"]), (0x500, dynamic), (0x5C0, note), (0x600, names)):
        body[offset:offset + len(part)] = part
    segments = [(value["program"], 4, 0x3F0, 4, 1), (1, 5, 0, 0x4F0, 0x1000), (1, value["data"], 0x4F0, 0x310, 0x1000),
                (2, 6, 0x500, len(dynamic), 8), (4, 4, 0x5C0, len(note), 8), (0x6474E551, value["stack"], 0, 0, 16),
                (value["relro"], 4, 0x500, 0x100, 1)]
    header = b"\x7fELF\x02\x01\x01".ljust(16, b"\0") + struct.pack("<HHIQQQIHHHHHH", value["kind"], 62, 1, 0, 64, 0, 0, 64, 56, len(segments), 0, 0, 0)
    for kind, flags, offset, size, alignment in segments:
        header += struct.pack("<IIQQQQQQ", kind, flags, offset, offset, offset, size, size, alignment)
    body[:len(header)] = header
    return bytes(body)


PE_PROTECTIONS = ("address-randomization", "high-entropy-addresses", "non-executable-data", "stack-checks", "control-flow-guard", "shadow-stack")
ELF_PROTECTIONS = ("address-randomization", "full-relro", "non-executable-data", "stack-checks", "checked-library-calls",
                   "stack-clash-protection", "control-flow-protection")


def missing(content):
    return {name for name, problem in check_hardening.check_content(content)[1].items() if problem}


class ProtectionTests(unittest.TestCase):
    def test_all_present(self):
        for make, protections in ((pe_file, PE_PROTECTIONS), (elf_file, ELF_PROTECTIONS)):
            self.assertEqual(tuple(check_hardening.check_content(make())[1]), protections)
            self.assertEqual(missing(make()), set())

    def test_each_one_switched_off(self):
        for make, protections in ((pe_file, PE_PROTECTIONS), (elf_file, ELF_PROTECTIONS)):
            for protection in protections:
                with self.subTest(make.__name__, protection=protection):
                    self.assertEqual(missing(make(off=protection)), {protection})

    def test_other_ways_to_lose_one(self):
        for protection, content in (
                ("address-randomization", pe_file(relocations=0)), ("address-randomization", pe_file(file=0x23)),
                ("high-entropy-addresses", pe_file(file=0x2)), ("non-executable-data", pe_file(data_flags=0xE0000040)),
                ("stack-checks", pe_file(cookie=0)),
                ("control-flow-guard", pe_file(guard=0x100)), ("control-flow-guard", pe_file(count=0)),
                ("address-randomization", elf_file(flags1=1)), ("full-relro", elf_file(relro=0)),
                ("non-executable-data", elf_file(data=7)), ("control-flow-protection", elf_file(features=1))):
            with self.subTest(protection):
                self.assertEqual(missing(content), {protection})

    def test_the_c_runtime_alone_does_not_count(self):
        """The C runtime's own objects check the stack and their calls, whatever our options are."""
        self.assertEqual(missing(pe_file(checks=check_hardening.RUNTIME_STACK_CHECKS)), {"stack-checks"})
        self.assertEqual(missing(pe_file(calls=check_hardening.RUNTIME_GUARDED_CALLS)), {"control-flow-guard"})

    def test_a_short_load_configuration(self):
        self.assertEqual(missing(pe_file(config_size=96)), {"control-flow-guard"})

    def test_a_shared_library_needs_no_program_mark(self):
        self.assertEqual(missing(elf_file(program=0, flags1=1)), set())


class DamagedFileTests(unittest.TestCase):
    def survives(self, content):
        try:
            check_hardening.check_content(content)
        except check_hardening.Malformed:
            return False
        return True

    def test_cut_off(self):
        """Wherever the file ends, that is reported, without a crash."""
        for content in (pe_file(), elf_file()):
            for length in range(len(content)):
                if self.survives(content[:length]):
                    self.fail(f"{content[:4]} cut off after {length} bytes is read as a whole file")

    def test_damaged(self):
        numbers = random.Random(20261223)
        for content in (pe_file(), elf_file()):
            headers = [i for i in range(len(content)) if content[i] or i < 0x400]
            for _ in range(4000):
                damaged = bytearray(content)
                for _ in range(numbers.randint(1, 8)):
                    damaged[numbers.choice(headers)] = numbers.choice((0, 1, 0x7F, 0x80, 0xFF, numbers.randrange(256)))
                self.survives(bytes(damaged))

    def test_counts_and_sizes_have_limits(self):
        for content in (pe_file(sections=0xFFFF), b"MZ", b"\x7fELF", b"", b"text"):
            with self.assertRaises(check_hardening.Malformed):
                check_hardening.check_content(content)
        many = bytearray(elf_file())
        struct.pack_into("<H", many, 56, 0xFFFF)
        with self.assertRaises(check_hardening.Malformed):
            check_hardening.check_content(bytes(many))

    def test_overlapping_code_is_not_scanned_again_and_again(self):
        content = bytearray(elf_file().ljust(8 * 1024**2, b"\0"))
        struct.pack_into("<Q", content, 32, 0x1000)
        struct.pack_into("<H", content, 56, 128)
        for index in range(128):
            struct.pack_into("<IIQQQQQQ", content, 0x1000 + 56 * index, 1, 5, 0, 0, 0, len(content), 0, 1)
        with self.assertRaises(check_hardening.Malformed):
            check_hardening.check_content(bytes(content))


class CommandTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory(prefix="glancelot-hardening-test-")
        self.addCleanup(temporary.cleanup)
        self.work = Path(temporary.name).resolve()

    def write(self, name, content):
        path = self.work / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(content)
        return path

    def run_check(self, *arguments):
        output = io.StringIO()
        with contextlib.redirect_stdout(output), contextlib.redirect_stderr(output):
            try:
                code = check_hardening.main([str(argument) for argument in arguments])
            except SystemExit as stop:
                code = stop.code
        return code, output.getvalue()

    def test_files(self):
        good, bad = self.write("glancelot", elf_file()), self.write("glancelot.exe", pe_file(off="shadow-stack"))
        code, output = self.run_check(good)
        self.assertEqual(code, 0, output)
        code, output = self.run_check(good, bad)
        self.assertEqual(code, 1, output)
        self.assertIn("FAIL glancelot.exe: shadow-stack: ", output)
        self.assertEqual(output.count("FAIL"), 1)
        code, output = self.run_check(self.write("glancelot-decoder", elf_file()[:100]), self.work / "absent")
        self.assertEqual(code, 1, output)
        self.assertIn("FAIL glancelot-decoder: can't be checked: ", output)
        self.assertIn("FAIL absent: can't be checked: ", output)
        self.assertEqual(self.run_check()[0], 2)

    def test_folders(self):
        for viewer, decoder, plugin, make in (("bin/glancelot.exe", "bin/glancelot-decoder.exe", "plugins/imageformats/qtiff.dll", pe_file),
                                              ("bin/glancelot", "bin/glancelot-decoder", "qt/plugins/imageformats/libqtiff.so", elf_file)):
            folder = self.work / make.__name__
            for name in (viewer, decoder, plugin):
                self.write(folder / name, make())
            self.write(folder / "lib/other.so", make(off="stack-checks"))  # not ours: reported, never a failure
            self.write(folder / "lib/broken.so", make()[:90])
            code, output = self.run_check("--folder", folder)
            self.assertEqual(code, 0, output)
            self.assertRegex(output, r"other\.so \(\w+\): not found: stack-checks")
            self.assertRegex(output, r"broken\.so: can't be checked: ")
            self.write(folder / plugin, make(off="stack-checks"))
            code, output = self.run_check("--folder", folder)
            self.assertEqual(code, 1, output)
            self.assertIn(f"FAIL {Path(plugin).name}: stack-checks: ", output)
            (folder / plugin).unlink()
            code, output = self.run_check("--folder", folder)
            self.assertEqual(code, 1, output)
            self.assertIn("the TIFF plugin (qtiff) is not in the folder", output)

    def commands(self, options, compiler, target="app"):
        return [{"directory": "/b", "command": f"{compiler} {options} -c /s/a.cpp", "file": "/s/a.cpp", "output": f"CMakeFiles/{target}.dir/a.cpp.o"}]

    def test_compile_options(self):
        program = self.write("glancelot", elf_file())
        gcc = "-O3 -fstack-protector-strong -fstack-clash-protection -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=3 -fcf-protection=full"
        msvc = "/O2 /GS /guard:cf"
        for compiler, options, problem in (
                ("/usr/bin/c++", gcc, None), ("C:\\VC\\cl.exe", msvc, None), ("cl.exe", msvc.replace("/", "-"), None),
                ('"C:\\Program Files (x86)\\Build Tools 2022\\VC\\bin\\cl.exe" ', msvc, None),
                ('"C:\\Program Files (x86)\\Build Tools 2022\\VC\\bin\\cl.exe" ', "/O2 /GS", "control-flow-guard"),
                ("cl.exe", msvc + " /guard:cf-", "control-flow-guard"), ("cl.exe", "/O2 /GS", "control-flow-guard"),
                ("cl.exe", msvc + " /GS-", "stack-checks"),
                ("c++", gcc + " -fno-stack-protector", "stack-checks"), ("c++", gcc + " -U_FORTIFY_SOURCE", "checked-library-calls"),
                ("c++", gcc.replace("=3", "=2"), "checked-library-calls"), ("c++", gcc.replace("-O3", "-O0"), "checked-library-calls"),
                ("c++", gcc + " -fno-stack-clash-protection", "stack-clash-protection"),
                ("c++", gcc + " -fcf-protection=none", "control-flow-protection")):
            with self.subTest(options):
                path = self.write("compile_commands.json", json.dumps(self.commands(options, compiler)).encode())
                code, output = self.run_check(program, "--compile-commands", path, "--target", "app")
                self.assertEqual(code, 1 if problem else 0, output)
                if problem:
                    self.assertIn(f"FAIL app: a.cpp is compiled without {problem}", output)
                    self.assertEqual(output.count("FAIL"), 1)
        path = self.write("compile_commands.json", json.dumps(self.commands(gcc, "c++")).encode())
        code, output = self.run_check(program, "--compile-commands", path, "--target", "app", "--target", "library")
        self.assertEqual(code, 1, output)
        self.assertIn("FAIL library: no compile command is listed", output)
        for content in (b"[", b"{}", b"[1]", b"\xff", b"[" * 100000):
            code, output = self.run_check(program, "--compile-commands", self.write("compile_commands.json", content), "--target", "app")
            self.assertEqual(code, 1, output)
            self.assertIn("FAIL compile_commands.json: can't be checked: ", output)


if __name__ == "__main__":
    unittest.main()
