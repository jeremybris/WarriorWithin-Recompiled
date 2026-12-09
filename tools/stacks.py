"""Print the call stacks of every thread of the running game (no debugger needed).

usage: python tools/stacks.py [process name = PoPWW.exe] [--depth N]
Guest functions show under their export names (sub_XXXXXXXX = the Xbox address).
"""
import ctypes
import ctypes.wintypes as w
import subprocess
import sys

k32 = ctypes.WinDLL("kernel32", use_last_error=True)
dbg = ctypes.WinDLL("dbghelp", use_last_error=True)

PROCESS_ALL = 0x1FFFFF
THREAD_ALL = 0x1FFFFF
TH32CS_SNAPTHREAD = 4
CONTEXT_FULL = 0x10000B
IMAGE_FILE_MACHINE_AMD64 = 0x8664


class THREADENTRY32(ctypes.Structure):
    _fields_ = [("dwSize", w.DWORD), ("cntUsage", w.DWORD), ("th32ThreadID", w.DWORD),
                ("th32OwnerProcessID", w.DWORD), ("tpBasePri", w.LONG), ("tpDeltaPri", w.LONG),
                ("dwFlags", w.DWORD)]


class ADDRESS64(ctypes.Structure):
    _fields_ = [("Offset", ctypes.c_uint64), ("Segment", w.WORD), ("Mode", ctypes.c_int)]


class STACKFRAME64(ctypes.Structure):
    _fields_ = [("AddrPC", ADDRESS64), ("AddrReturn", ADDRESS64), ("AddrFrame", ADDRESS64),
                ("AddrStack", ADDRESS64), ("AddrBStore", ADDRESS64), ("FuncTableEntry", ctypes.c_void_p),
                ("Params", ctypes.c_uint64 * 4), ("Far", w.BOOL), ("Virtual", w.BOOL),
                ("Reserved", ctypes.c_uint64 * 3), ("KdHelp", ctypes.c_uint64 * 14)]


class SYMBOL_INFO(ctypes.Structure):
    _fields_ = [("SizeOfStruct", w.ULONG), ("TypeIndex", w.ULONG), ("Reserved", ctypes.c_uint64 * 2),
                ("Index", w.ULONG), ("Size", w.ULONG), ("ModBase", ctypes.c_uint64), ("Flags", w.ULONG),
                ("Value", ctypes.c_uint64), ("Address", ctypes.c_uint64), ("Register", w.ULONG),
                ("Scope", w.ULONG), ("Tag", w.ULONG), ("NameLen", w.ULONG), ("MaxNameLen", w.ULONG),
                ("Name", ctypes.c_char * 512)]


class IMAGEHLP_MODULE64(ctypes.Structure):
    _fields_ = [("SizeOfStruct", w.DWORD), ("BaseOfImage", ctypes.c_uint64), ("ImageSize", w.DWORD),
                ("TimeDateStamp", w.DWORD), ("CheckSum", w.DWORD), ("NumSyms", w.DWORD), ("SymType", ctypes.c_int),
                ("ModuleName", ctypes.c_char * 32), ("ImageName", ctypes.c_char * 256),
                ("LoadedImageName", ctypes.c_char * 256), ("pad", ctypes.c_char * 2048)]


k32.OpenProcess.restype = w.HANDLE
k32.OpenThread.restype = w.HANDLE
k32.CreateToolhelp32Snapshot.restype = w.HANDLE
k32.GetThreadContext.argtypes = [w.HANDLE, ctypes.c_void_p]
k32.GetThreadTimes.argtypes = [w.HANDLE] + [ctypes.c_void_p] * 4
k32.QueryFullProcessImageNameW.argtypes = [w.HANDLE, w.DWORD, w.LPWSTR, ctypes.c_void_p]
k32.SuspendThread.argtypes = k32.ResumeThread.argtypes = k32.CloseHandle.argtypes = [w.HANDLE]
dbg.SymInitializeW.argtypes = [w.HANDLE, w.LPCWSTR, w.BOOL]
dbg.SymFromAddr.argtypes = [w.HANDLE, ctypes.c_uint64, ctypes.POINTER(ctypes.c_uint64), ctypes.c_void_p]
dbg.SymGetModuleInfo64.argtypes = [w.HANDLE, ctypes.c_uint64, ctypes.c_void_p]
dbg.SymFunctionTableAccess64.restype = ctypes.c_void_p
dbg.SymFunctionTableAccess64.argtypes = [w.HANDLE, ctypes.c_uint64]
dbg.SymGetModuleBase64.restype = ctypes.c_uint64
dbg.SymGetModuleBase64.argtypes = [w.HANDLE, ctypes.c_uint64]
dbg.StackWalk64.argtypes = [w.DWORD, w.HANDLE, w.HANDLE, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p,
                            ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p]


def pid_of(name):
    out = subprocess.run(["tasklist", "/FI", f"IMAGENAME eq {name}", "/FO", "CSV", "/NH"],
                         capture_output=True, text=True).stdout
    for line in out.splitlines():
        parts = [p.strip('"') for p in line.split('","')]
        if len(parts) > 1 and parts[0].lower() == name.lower():
            return int(parts[1])
    raise SystemExit(f"{name} is not running")


def threads_of(pid):
    snap = k32.CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0)
    te = THREADENTRY32(dwSize=ctypes.sizeof(THREADENTRY32))
    ok = k32.Thread32First(w.HANDLE(snap), ctypes.byref(te))
    while ok:
        if te.th32OwnerProcessID == pid:
            yield te.th32ThreadID
        ok = k32.Thread32Next(w.HANDLE(snap), ctypes.byref(te))
    k32.CloseHandle(snap)


_exports = {}
_game_dll = [None, 0]


def pe_exports(path):
    """sorted (rva, name) of a PE's exports: the game code DLL has no PDB, and dbghelp would pair it with the exe's"""
    import bisect, struct
    if path not in _exports:
        d = open(path, "rb").read()
        pe = struct.unpack_from("<I", d, 0x3C)[0]
        nsec, opt = struct.unpack_from("<H", d, pe + 6)[0], struct.unpack_from("<H", d, pe + 20)[0]
        secs = [struct.unpack_from("<IIII", d, pe + 24 + opt + i * 40 + 8) for i in range(nsec)]

        def off(rva):
            for vsize, va, rsize, raw in secs:
                if va <= rva < va + max(vsize, rsize):
                    return raw + rva - va
            return None
        exp_rva = struct.unpack_from("<I", d, pe + 24 + 112)[0]
        out = []
        if exp_rva:
            e = off(exp_rva)
            nfunc, nname, funcs, names, ords = struct.unpack_from("<IIIII", d, e + 20)
            for i in range(nname):
                n = off(struct.unpack_from("<I", d, off(names) + i * 4)[0])
                o = struct.unpack_from("<H", d, off(ords) + i * 2)[0]
                out.append((struct.unpack_from("<I", d, off(funcs) + o * 4)[0], d[n:d.index(b"\0", n)].decode()))
        out.sort()
        _exports[path] = out
    return _exports[path]


def describe(proc, addr):
    base = dbg.SymGetModuleBase64(proc, addr)
    path = _game_dll[0]
    if base and path and base == _game_dll[1]:
        import bisect
        ex = pe_exports(path)
        i = bisect.bisect_right(ex, (addr - base, "\xff")) - 1
        if i >= 0:
            return f"PoPWW.dll!{ex[i][1]}+0x{addr - base - ex[i][0]:X}"
        return f"PoPWW.dll!+{addr - base:#x}"
    sym = SYMBOL_INFO(SizeOfStruct=88, MaxNameLen=500)
    disp = ctypes.c_uint64()
    mod = IMAGEHLP_MODULE64(SizeOfStruct=ctypes.sizeof(IMAGEHLP_MODULE64) - 2048 + 0)
    mname = "?"
    for size in (ctypes.sizeof(IMAGEHLP_MODULE64) - 2048, 584, 1664, 1672, 3264):
        mod.SizeOfStruct = size
        if dbg.SymGetModuleInfo64(proc, addr, ctypes.byref(mod)):
            img = mod.LoadedImageName.decode(errors="replace") or mod.ImageName.decode(errors="replace")
            mname = img.replace("/", chr(92)).split(chr(92))[-1] or mod.ModuleName.decode(errors="replace")
            break
    if dbg.SymFromAddr(proc, addr, ctypes.byref(disp), ctypes.byref(sym)):
        return f"{mname}!{sym.Name.decode(errors='replace')}+0x{disp.value:X}"
    return f"{mname}!{addr:#x}"


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    depth = int(sys.argv[sys.argv.index("--depth") + 1]) if "--depth" in sys.argv else 24
    if "--depth" in sys.argv:
        args = [a for a in args if a != str(depth)]
    pid = pid_of(args[0] if args else "PoPWW.exe")
    proc = w.HANDLE(k32.OpenProcess(PROCESS_ALL, False, pid))
    if not proc:
        raise SystemExit("OpenProcess failed")
    dbg.SymSetOptions(0x2 | 0x4 | 0x10)  # undecorate, deferred loads, load lines
    exe = ctypes.create_unicode_buffer(1024)
    n = w.DWORD(1024)
    k32.QueryFullProcessImageNameW(proc, 0, exe, ctypes.byref(n))
    dbg.SymInitializeW(proc, exe.value.rsplit(chr(92), 1)[0], True)  # the PDB is beside the exe
    dll = exe.value[:-4] + ".dll"
    k32.GetModuleHandleW  # the DLL's base in the target: the module list of the process
    import os
    if True:
        hmods = (w.HMODULE * 1024)()
        need = w.DWORD()
        psapi = ctypes.WinDLL("psapi")
        psapi.EnumProcessModules(proc, hmods, ctypes.sizeof(hmods), ctypes.byref(need))
        psapi.GetModuleFileNameExW.argtypes = [w.HANDLE, w.HMODULE, w.LPWSTR, w.DWORD]
        buf = ctypes.create_unicode_buffer(1024)
        for h in hmods[:need.value // ctypes.sizeof(w.HMODULE)]:
            psapi.GetModuleFileNameExW(proc, h, buf, 1024)
            if os.path.basename(buf.value).lower() == os.path.basename(dll).lower():
                _game_dll[0], _game_dll[1] = buf.value, h
    raw = ctypes.create_string_buffer(1232 + 16)
    ctx_addr = (ctypes.addressof(raw) + 15) & ~15
    for tid in threads_of(pid):
        th = w.HANDLE(k32.OpenThread(THREAD_ALL, False, tid))
        if not th:
            continue
        k32.SuspendThread(th)
        ctypes.memset(ctx_addr, 0, 1232)
        ctypes.c_uint32.from_address(ctx_addr + 0x30).value = CONTEXT_FULL
        if k32.GetThreadContext(th, ctx_addr):
            rsp = ctypes.c_uint64.from_address(ctx_addr + 0x98).value
            rbp = ctypes.c_uint64.from_address(ctx_addr + 0xA0).value
            rip = ctypes.c_uint64.from_address(ctx_addr + 0xF8).value
            frame = STACKFRAME64()
            frame.AddrPC.Offset, frame.AddrPC.Mode = rip, 3
            frame.AddrStack.Offset, frame.AddrStack.Mode = rsp, 3
            frame.AddrFrame.Offset, frame.AddrFrame.Mode = rbp, 3
            lines = []
            for _ in range(depth):
                if not dbg.StackWalk64(IMAGE_FILE_MACHINE_AMD64, proc, th, ctypes.byref(frame), ctx_addr, None,
                                       dbg.SymFunctionTableAccess64, dbg.SymGetModuleBase64, None):
                    break
                if not frame.AddrPC.Offset:
                    break
                lines.append(describe(proc, frame.AddrPC.Offset))
            t = [ctypes.c_uint64() for _ in range(4)]
            k32.GetThreadTimes(th, *[ctypes.byref(x) for x in t])
            print(f"--- thread {tid}  cpu {(t[2].value + t[3].value) / 1e7:.2f}s")
            for line in lines:
                print("   ", line)
        k32.ResumeThread(th)
        k32.CloseHandle(th)
    dbg.SymCleanup(proc)


if __name__ == "__main__":
    main()
