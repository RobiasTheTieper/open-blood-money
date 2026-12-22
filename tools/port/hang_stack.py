"""Show where a running game is stuck: the call stack of its busiest thread.

    python tools/port/hang_stack.py [PID]

Windows only. The names come from the PDB beside the executable. The game is
halted for a moment while its stack is read and then goes on. Without a process
id it takes the running openbloodmoney.exe. level.py prints this by itself when
the game stops answering.
"""
import csv
import ctypes
from ctypes import wintypes
import io
import subprocess
import sys
import time

THREAD_ALL_ACCESS = PROCESS_ALL_ACCESS = 0x1FFFFF
SNAP_THREADS = 4
IMAGE_AMD64 = 0x8664
CONTEXT_FULL = 0x10000B
# Offsets in the x64 CONTEXT, which must be aligned to 16 bytes.
CONTEXT_SIZE, FLAGS, RSP, RBP, RIP = 1232, 0x30, 0x98, 0xA0, 0xF8
FLAT = 3
U64 = ctypes.c_uint64


class ThreadEntry(ctypes.Structure):
    _fields_ = [("size", wintypes.DWORD), ("usage", wintypes.DWORD), ("thread", wintypes.DWORD),
                ("process", wintypes.DWORD), ("base", wintypes.LONG), ("delta", wintypes.LONG),
                ("flags", wintypes.DWORD)]


class Address(ctypes.Structure):
    _fields_ = [("offset", U64), ("segment", wintypes.WORD), ("mode", wintypes.DWORD)]


class StackFrame(ctypes.Structure):
    _fields_ = [("pc", Address), ("ret", Address), ("frame", Address), ("stack", Address), ("store", Address),
                ("table", ctypes.c_void_p), ("params", U64 * 4), ("far", wintypes.BOOL),
                ("virtual", wintypes.BOOL), ("reserved", U64 * 3), ("help", ctypes.c_ubyte * 112)]


class Symbol(ctypes.Structure):
    _fields_ = [("size", wintypes.ULONG), ("type", wintypes.ULONG), ("reserved", U64 * 2),
                ("index", wintypes.ULONG), ("length", wintypes.ULONG), ("base", U64), ("flags", wintypes.ULONG),
                ("value", U64), ("address", U64), ("register", wintypes.ULONG), ("scope", wintypes.ULONG),
                ("tag", wintypes.ULONG), ("name_length", wintypes.ULONG), ("max_name", wintypes.ULONG),
                ("name", ctypes.c_char * 512)]


class Line(ctypes.Structure):
    _fields_ = [("size", wintypes.DWORD), ("key", ctypes.c_void_p), ("number", wintypes.DWORD),
                ("file", ctypes.c_char_p), ("address", U64)]


def _threads(kernel, pid):
    snapshot = wintypes.HANDLE(kernel.CreateToolhelp32Snapshot(SNAP_THREADS, 0))
    entry = ThreadEntry(size=ctypes.sizeof(ThreadEntry))
    more = kernel.Thread32First(snapshot, ctypes.byref(entry))
    while more:
        if entry.process == pid:
            yield wintypes.HANDLE(kernel.OpenThread(THREAD_ALL_ACCESS, False, entry.thread))
        more = kernel.Thread32Next(snapshot, ctypes.byref(entry))
    kernel.CloseHandle(snapshot)


def _busy(kernel, thread):
    times = [U64() for _ in range(4)]
    kernel.GetThreadTimes(thread, *map(ctypes.byref, times))
    return times[2].value + times[3].value


def _describe(helper, process, address):
    symbol = Symbol(size=ctypes.sizeof(Symbol) - 512, max_name=511)
    line, offset, column = Line(size=ctypes.sizeof(Line)), U64(), wintypes.DWORD()
    name = hex(address.value)
    if helper.SymFromAddr(process, address, ctypes.byref(offset), ctypes.byref(symbol)):
        name = symbol.name.decode(errors="replace")
    if helper.SymGetLineFromAddr64(process, address, ctypes.byref(column), ctypes.byref(line)):
        name += f"  {line.file.decode(errors='replace').lstrip('/')}:{line.number}"
    return name


def stack(pid, symbols, limit=40):
    """The busiest thread's calls, innermost first, or [] where this is not possible."""
    if sys.platform != "win32":
        return []
    kernel, helper = ctypes.WinDLL("kernel32"), ctypes.WinDLL("dbghelp")
    for function in (kernel.OpenProcess, kernel.OpenThread, kernel.CreateToolhelp32Snapshot):
        function.restype = wintypes.HANDLE
    helper.SymFunctionTableAccess64.restype = ctypes.c_void_p
    helper.SymGetModuleBase64.restype = U64
    process = wintypes.HANDLE(kernel.OpenProcess(PROCESS_ALL_ACCESS, False, pid))
    threads = list(_threads(kernel, pid))
    if not process or not threads:
        return []
    before = [_busy(kernel, thread) for thread in threads]
    time.sleep(.5)
    thread = max(zip(threads, before), key=lambda item: _busy(kernel, item[0]) - item[1])[0]
    helper.SymSetOptions(0x2 | 0x4 | 0x10)  # UNDNAME, DEFERRED_LOADS, LOAD_LINES
    helper.SymInitialize(process, str(symbols).encode(), True)
    memory = ctypes.create_string_buffer(CONTEXT_SIZE + 16)
    context = (ctypes.addressof(memory) + 15) & ~15
    ctypes.c_uint32.from_address(context + FLAGS).value = CONTEXT_FULL
    calls = []
    kernel.SuspendThread(thread)
    try:
        kernel.GetThreadContext(thread, ctypes.c_void_p(context))
        frame = StackFrame()
        for part, register in ((frame.pc, RIP), (frame.frame, RBP), (frame.stack, RSP)):
            part.offset, part.mode = U64.from_address(context + register).value, FLAT
        while len(calls) < limit and helper.StackWalk64(
                IMAGE_AMD64, process, thread, ctypes.byref(frame), ctypes.c_void_p(context), None,
                helper.SymFunctionTableAccess64, helper.SymGetModuleBase64, None) and frame.pc.offset:
            calls.append(_describe(helper, process, U64(frame.pc.offset)))
    finally:
        kernel.ResumeThread(thread)
        helper.SymCleanup(process)
        for handle in (*threads, process):
            kernel.CloseHandle(handle)
    return calls


def main():
    from pathlib import Path
    symbols = Path(__file__).resolve().parents[2] / "build/port/windows"
    if len(sys.argv) > 1:
        pid = int(sys.argv[1])
    else:
        listed = subprocess.run(["tasklist", "/fo", "csv", "/nh", "/fi", "imagename eq openbloodmoney.exe"],
                                capture_output=True, text=True, check=True).stdout
        found = [row[1] for row in csv.reader(io.StringIO(listed)) if len(row) > 1]
        if not found:
            sys.exit("the game is not running")
        pid = int(found[0])
    print("\n".join(stack(pid, symbols)) or "no stack: this needs Windows and a running game")


if __name__ == "__main__":
    main()
