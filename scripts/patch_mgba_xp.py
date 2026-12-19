import pathlib
import re
import sys

root = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else "mgba")

# 1. Alinhar _WIN32_WINNT / WINVER / NTDDI_VERSION para Windows XP SP3 (0x0501)
ver_pat = re.compile(r"(^\s*#\s*define\s+(?:_WIN32_WINNT|WINVER)\s+)0x[0-9a-fA-F]+")
ntddi_pat = re.compile(r"(^\s*#\s*define\s+NTDDI_VERSION\s+)0x[0-9a-fA-F]+")
for p in sorted(root.rglob("*")):
    if p.suffix not in (".c", ".h", ".cmake") and p.name != "CMakeLists.txt":
        continue
    txt = p.read_text(encoding="utf-8", errors="replace")
    new_lines = []
    changed = False
    for line in txt.splitlines(True):
        if any(k in line for k in ("_WIN32_WINNT", "WINVER", "NTDDI_VERSION")):
            nl = ver_pat.sub(r"\g<1>0x0501", line)
            nl = ntddi_pat.sub(r"\g<1>0x05010300", nl)
            nl = re.sub(r"(-D(?:_WIN32_WINNT|WINVER)=)0x[0-9a-fA-F]+", r"\g<1>0x0501", nl)
            if nl != line:
                print(f"WINVER PATCH {p}: {line.strip()} -> {nl.strip()}")
                changed = True
            new_lines.append(nl)
        else:
            new_lines.append(line)
    if changed:
        p.write_text("".join(new_lines), encoding="utf-8")

# 2. Substituir SHGetKnownFolderPath (Vista+) por SHGetFolderPathW (XP) em config.c
cfg = root / "src/core/config.c"
ctxt = cfg.read_text(encoding="utf-8", errors="replace")
ctxt = ctxt.replace("WCHAR* home;", "WCHAR* home = NULL;", 1)
target = "SHGetKnownFolderPath(&FOLDERID_RoamingAppData, 0, NULL, &home);"
if target not in ctxt:
    raise SystemExit("ERRO: SHGetKnownFolderPath nao encontrado em config.c")

replacement = """{
        WCHAR _xp_buf[MAX_PATH];
        if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_APPDATA, NULL, 0, _xp_buf))) {
            size_t _xp_len = wcslen(_xp_buf) + 1;
            home = (PWSTR)CoTaskMemAlloc(_xp_len * sizeof(WCHAR));
            if (home) {
                memcpy(home, _xp_buf, _xp_len * sizeof(WCHAR));
            }
        }
    }"""
ctxt = ctxt.replace(target, replacement, 1)
header = (
    "\n#ifdef _WIN32\n"
    "#include <shlobj.h>\n"
    "#include <objbase.h>\n"
    "#include <wchar.h>\n"
    "#include <string.h>\n"
    "#endif\n"
)
includes = list(re.finditer(r"^\s*#include\b[^\n]*\n", ctxt, re.MULTILINE))
if includes:
    pos = includes[-1].end()
    ctxt = ctxt[:pos] + header + ctxt[pos:]
cfg.write_text(ctxt, encoding="utf-8")
print("PATCHED config.c")

# 3. Shims XP para ConditionVariable em threading.h
th = root / "include/mgba-util/platform/windows/threading.h"
ttxt = th.read_text(encoding="utf-8", errors="replace")
ttxt = re.sub(r"\bInitializeConditionVariable\s*\(", "xp_InitializeConditionVariable(", ttxt)
ttxt = re.sub(r"\bSleepConditionVariableCS\s*\(", "xp_SleepConditionVariableCS(", ttxt)
ttxt = re.sub(r"\bWakeAllConditionVariable\s*\(", "xp_WakeAllConditionVariable(", ttxt)
ttxt = re.sub(r"\bWakeConditionVariable\s*\(", "xp_WakeAllConditionVariable(", ttxt)
cond_shim = """
static inline void xp_InitializeConditionVariable(CONDITION_VARIABLE* cv) {
    cv->Ptr = CreateEvent(NULL, TRUE, FALSE, NULL);
}
static inline BOOL xp_SleepConditionVariableCS(CONDITION_VARIABLE* cv, CRITICAL_SECTION* cs, DWORD ms) {
    HANDLE ev = (HANDLE)cv->Ptr;
    DWORD res;
    if (!ev) {
        HANDLE nev = CreateEvent(NULL, TRUE, FALSE, NULL);
        if (InterlockedCompareExchange((LONG volatile*)&cv->Ptr, (LONG)nev, 0) != 0 && nev) {
            CloseHandle(nev);
        }
        ev = (HANDLE)cv->Ptr;
    }
    if (!ev) return FALSE;
    ResetEvent(ev);
    LeaveCriticalSection(cs);
    res = WaitForSingleObject(ev, ms);
    EnterCriticalSection(cs);
    return res == WAIT_OBJECT_0;
}
static inline void xp_WakeAllConditionVariable(CONDITION_VARIABLE* cv) {
    if (cv->Ptr) SetEvent((HANDLE)cv->Ptr);
}
"""
m = re.search(r"\n[^\n]*\bConditionInit\s*\(", ttxt)
if not m:
    raise SystemExit("ERRO: ConditionInit nao encontrado em threading.h")
ttxt = ttxt[:m.start()] + "\n" + cond_shim + ttxt[m.start():]
th.write_text(ttxt, encoding="utf-8")
print("PATCHED threading.h")

# 4. Shim global XP para InitOnceExecuteOnce (log.c, thread.c e qualquer outro ficheiro)
for base_dir in ("src", "include"):
    for p in sorted((root / base_dir).rglob("*")):
        if p.suffix not in (".c", ".h"):
            continue
        txt = p.read_text(encoding="utf-8", errors="replace")
        ntxt = re.sub(r"\bInitOnceExecuteOnce\s*\(", "xp_InitOnceExecuteOnce(", txt)
        if ntxt != txt:
            p.write_text(ntxt, encoding="utf-8")
            print(f"PATCHED InitOnceExecuteOnce in {p}")

cmn = root / "include/mgba-util/common.h"
cmntxt = cmn.read_text(encoding="utf-8", errors="replace")
once_shim = """
#ifdef _WIN32
typedef BOOL (WINAPI *XP_INIT_ONCE_FN)(INIT_ONCE*, PVOID, PVOID*);
static inline BOOL xp_InitOnceExecuteOnce(INIT_ONCE* once, XP_INIT_ONCE_FN fn, PVOID param, PVOID* ctx) {
    for (;;) {
        LONG state = InterlockedCompareExchange((LONG volatile*)&once->Ptr, 1, 0);
        if (state == 0) {
            BOOL ok = fn(once, param, ctx);
            InterlockedExchange((LONG volatile*)&once->Ptr, ok ? 2 : 0);
            return ok;
        }
        if (state == 2) return TRUE;
        Sleep(0);
    }
}
#endif
"""
m = re.search(r"^\s*#include\s*<(?:winsock2|windows)\.h>[^\n]*\n", cmntxt, re.MULTILINE)
if not m:
    raise SystemExit("ERRO: include winsock2/windows nao encontrado em common.h")
cmntxt = cmntxt[:m.end()] + once_shim + cmntxt[m.end():]
cmn.write_text(cmntxt, encoding="utf-8")
print("ADDED xp_InitOnceExecuteOnce to common.h")