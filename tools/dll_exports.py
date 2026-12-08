#!/usr/bin/env python3
"""Writes a module-definition (.def) file listing a DLL's named exports with their ordinals.

    python3 tools/dll_exports.py UE4SS.dll UE4SS.def

The .def is turned into an import library (llvm-dlltool / lib.exe) so the mod can link against
UE4SS.dll without building UE4SS itself. Standard library only.
"""

from __future__ import annotations

import struct
import sys
from pathlib import Path


def read_exports(data: bytes) -> tuple[str, list[tuple[str, int]]]:
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    if data[pe : pe + 4] != b"PE\0\0":
        raise ValueError("not a PE file")
    num_sections = struct.unpack_from("<H", data, pe + 6)[0]
    opt_size = struct.unpack_from("<H", data, pe + 20)[0]
    opt = pe + 24
    magic = struct.unpack_from("<H", data, opt)[0]
    data_dirs = opt + (112 if magic == 0x20B else 96)  # PE32+ / PE32
    export_rva, _export_size = struct.unpack_from("<II", data, data_dirs)
    sections = []
    for i in range(num_sections):
        off = opt + opt_size + i * 40
        vsize, vaddr, rawsize, rawptr = struct.unpack_from("<IIII", data, off + 8)
        sections.append((vaddr, max(vsize, rawsize), rawptr))

    def at(rva: int) -> int:
        for vaddr, size, rawptr in sections:
            if vaddr <= rva < vaddr + size:
                return rawptr + rva - vaddr
        raise ValueError(f"RVA {rva:#x} outside all sections")

    exp = at(export_rva)
    name_rva = struct.unpack_from("<I", data, exp + 12)[0]
    base, _n_funcs, n_names, _funcs_rva, names_rva, ords_rva = struct.unpack_from("<IIIIII", data, exp + 16)

    def cstr(rva: int) -> str:
        start = at(rva)
        return data[start : data.index(b"\0", start)].decode("ascii")

    exports = []
    for i in range(n_names):
        name = cstr(struct.unpack_from("<I", data, at(names_rva) + 4 * i)[0])
        ordinal = struct.unpack_from("<H", data, at(ords_rva) + 2 * i)[0] + base
        exports.append((name, ordinal))
    exports.sort(key=lambda e: e[1])
    return cstr(name_rva), exports


def main() -> int:
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    dll_name, exports = read_exports(Path(sys.argv[1]).read_bytes())
    lines = [f"LIBRARY {dll_name}", "EXPORTS"] + [f"    {name} @{ordinal}" for name, ordinal in exports]
    Path(sys.argv[2]).write_text("\n".join(lines) + "\n", encoding="ascii")
    print(f"{len(exports)} exports from {dll_name} -> {sys.argv[2]}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
