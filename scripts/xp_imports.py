#!/usr/bin/env python3
"""Lista, por DLL, as funcoes que um PE (exe/DLL) importa - sem dependencias.

Uso: scripts/xp_imports.py <ficheiro.exe|dll> [mais ficheiros...]

Sai uma linha por simbolo, "dll!simbolo", agrupada por DLL e ordenada,
seguida de um resumo. Serve para auditar binarios Windows XP: uma DLL
que importe um simbolo que o XP nao tem (ex.: de kernel32/msvcrt) falha
ao carregar com "The specified procedure could not be found", mesmo
que o Wine a carregue sem problemas - foi assim que o snes9x escapou
a auditoria anterior, que so procurava uma lista negra curta.

Analisa apenas a tabela de imports do PE32; nao executa nada.
"""
import struct
import sys


def imports_of(path):
    with open(path, "rb") as f:
        data = f.read()
    if data[:2] != b"MZ":
        raise ValueError("%s: nao e um executavel PE (sem MZ)" % path)
    (pe_off,) = struct.unpack_from("<I", data, 0x3C)
    if data[pe_off:pe_off + 4] != b"PE\0\0":
        raise ValueError("%s: assinatura PE nao encontrada" % path)
    coff = pe_off + 4
    (_machine, nsections, _stamp, _symtab, _nsyms,
     opt_size, _chars) = struct.unpack_from("<HHIIIHH", data, coff)
    opt = coff + 20
    (magic,) = struct.unpack_from("<H", data, opt)
    if magic == 0x10B:      # PE32
        dirbase = opt + 96
    elif magic == 0x20B:    # PE32+
        dirbase = opt + 112
    else:
        raise ValueError("%s: magic de optional header desconhecido %#x"
                         % (path, magic))
    (import_rva,) = struct.unpack_from("<I", data, dirbase + 8)
    sects = []
    sect_off = opt + opt_size
    for i in range(nsections):
        off = sect_off + 40 * i
        vsize, vaddr, rawsize, rawoff = struct.unpack_from(
            "<IIII", data, off + 8)
        sects.append((vaddr, max(vsize, rawsize), rawoff))

    def rva2off(rva):
        for vaddr, vsize, rawoff in sects:
            if vaddr <= rva < vaddr + vsize:
                return rawoff + (rva - vaddr)
        return None

    def cstr(rva):
        off = rva2off(rva)
        if off is None:
            return "?"
        end = data.find(b"\0", off)
        return data[off:end].decode("ascii", "replace")

    result = {}
    if import_rva:
        desc = rva2off(import_rva)
        while desc is not None:
            oft, _ts, _fwd, name_rva, ft = struct.unpack_from(
                "<IIIII", data, desc)
            if oft == 0 and ft == 0 and name_rva == 0:
                break
            dll = cstr(name_rva)
            thunk_rva = oft or ft
            syms = result.setdefault(dll, [])
            toff = rva2off(thunk_rva)
            while toff is not None:
                if magic == 0x20B:
                    (val,) = struct.unpack_from("<Q", data, toff)
                    toff += 8
                    if val == 0:
                        break
                    if val >> 63:
                        syms.append("#%d" % (val & 0xFFFF))
                    else:
                        syms.append(cstr((val & 0x7FFFFFFF) + 2))
                else:
                    (val,) = struct.unpack_from("<I", data, toff)
                    toff += 4
                    if val == 0:
                        break
                    if val & 0x80000000:
                        syms.append("#%d" % (val & 0xFFFF))
                    else:
                        syms.append(cstr(val + 2))
            desc += 20
    return result


def main(argv):
    if len(argv) < 2:
        sys.stderr.write(__doc__)
        return 2
    for path in argv[1:]:
        try:
            imps = imports_of(path)
        except (ValueError, struct.error, IndexError) as exc:
            sys.stderr.write("erro: %s\n" % exc)
            return 1
        print("=== %s ===" % path)
        total = 0
        for dll in sorted(imps, key=lambda s: s.lower()):
            syms = sorted(set(imps[dll]), key=lambda s: s.lower())
            total += len(syms)
            print("-- %s (%d)" % (dll, len(syms)))
            for sym in syms:
                print("  %s!%s" % (dll, sym))
        print("total: %d simbolos de %d DLLs" % (total, len(imps)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
