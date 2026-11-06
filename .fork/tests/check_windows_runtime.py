#!/usr/bin/env python3
"""Check an existing Windows executable/runtime bundle without building or loading it."""
from pathlib import Path
import struct
import sys


class PortableExecutable:
    def __init__(self, path):
        self.data = Path(path).read_bytes()
        if self.data[:2] != b"MZ":
            raise ValueError("Not a Windows PE file: " + str(path))
        pe = self.u32(0x3C)
        if self.data[pe:pe + 4] != b"PE\0\0":
            raise ValueError("Invalid PE header: " + str(path))
        self.machine = self.u16(pe + 4)
        count = self.u16(pe + 6)
        optional = pe + 24
        magic = self.u16(optional)
        if magic not in (0x10B, 0x20B):
            raise ValueError("Unsupported PE optional header")
        directories = optional + (112 if magic == 0x20B else 96)
        self.export_rva = self.u32(directories)
        self.import_rva = self.u32(directories + 8)
        self.load_config_rva = self.u32(directories + 10 * 8)
        self.dependent_load_flags_offset = 78 if magic == 0x20B else 54
        table = optional + self.u16(pe + 20)
        self.sections = [(
            self.u32(table + i * 40 + 12),
            max(self.u32(table + i * 40 + 8), self.u32(table + i * 40 + 16)),
            self.u32(table + i * 40 + 20),
        ) for i in range(count)]

    def u16(self, offset):
        return struct.unpack_from("<H", self.data, offset)[0]

    def u32(self, offset):
        return struct.unpack_from("<I", self.data, offset)[0]

    def offset(self, rva):
        for address, size, raw in self.sections:
            if address <= rva < address + size:
                return raw + rva - address
        raise ValueError("PE address is outside mapped sections")

    def name(self, rva):
        offset = self.offset(rva)
        end = self.data.index(b"\0", offset)
        return self.data[offset:end].decode("ascii")

    def imports(self):
        if not self.import_rva:
            return set()
        position = self.offset(self.import_rva)
        result = set()
        while any(self.data[position:position + 20]):
            result.add(self.name(self.u32(position + 12)).lower())
            position += 20
        return result

    def exports(self):
        if not self.export_rva:
            return set()
        table = self.offset(self.export_rva)
        count = self.u32(table + 24)
        names = self.offset(self.u32(table + 32))
        return {self.name(self.u32(names + i * 4)) for i in range(count)}

    def dependent_load_flags(self):
        if not self.load_config_rva:
            return 0
        position = self.offset(self.load_config_rva)
        field = self.dependent_load_flags_offset
        if self.u32(position) < field + 2:
            return 0
        return self.u16(position + field)


def main():
    if len(sys.argv) != 2:
        raise SystemExit("Usage: check_windows_runtime.py <folder containing Unigram.exe>")
    directory = Path(sys.argv[1])
    executable = PortableExecutable(directory / "Unigram.exe")
    imported = "unigram_gguf.dll" in executable.imports()
    if executable.machine == 0x14C:
        if imported:
            raise SystemExit("32-bit Telegram must use the GGUF stub instead of importing unigram_gguf.dll")
        print("Windows x86: static GGUF stub, no runtime DLL required")
        return
    if executable.machine not in (0x8664, 0xAA64) or not imported:
        raise SystemExit("Expected a Windows x64/ARM64 Telegram importing unigram_gguf.dll")
    flags = executable.dependent_load_flags()
    if flags != 0xA00:
        raise SystemExit("Telegram DLL search must allow only application directory and System32 "
                         "(/DEPENDENTLOADFLAG:0xA00), got " + hex(flags))
    library_path = directory / "unigram_gguf.dll"
    if not library_path.is_file():
        raise SystemExit("Missing runtime next to Unigram.exe: " + str(library_path))
    library = PortableExecutable(library_path)
    if library.machine != executable.machine:
        raise SystemExit("Unigram.exe and unigram_gguf.dll have different CPU architectures")
    if not {"unigram_gguf_create", "unigram_gguf_run", "unigram_gguf_free"} <= library.exports():
        raise SystemExit("Runtime DLL does not export the required GGUF adapter functions")
    if b"unigram_whisper_avx2.dll" in executable.data:
        for name, exports in (("unigram_gguf_avx2.dll", {"unigram_gguf_create", "unigram_gguf_free", "unigram_gguf_run", "unigram_gguf_cpu_profile"}),
                              ("unigram_whisper_avx2.dll", {"unigram_whisper_get_api"})):
            path = directory / name
            if not path.is_file():
                raise SystemExit("Missing automatic CPU runtime: " + str(path))
            module = PortableExecutable(path)
            if module.machine != executable.machine or not exports <= module.exports():
                raise SystemExit("Wrong architecture or ABI in automatic CPU runtime: " + name)
            if any(symbol.startswith("ggml_") for symbol in module.exports()):
                raise SystemExit("CPU module leaks private GGML symbols: " + name)
    print("Windows runtime bundle: application/System32 search; DLL architecture and exports match")
    print("Existing artifacts inspected only; no compilation, loading or launch performed")


if __name__ == "__main__":
    main()
