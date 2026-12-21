# SPDX-License-Identifier: Apache-2.0
"""Bounded, noninteractive subprocesses for CX Formal.

A trusted run still has resource limits. An untrusted run additionally requires
an isolated network, PID and mount namespace. Its cwd must be a disposable,
private working copy. Explicitly granted dependency directories are read-only.
Never retry an isolation failure as trusted.
"""
from __future__ import annotations

from contextlib import contextmanager
from contextvars import ContextVar
import math
import os
from pathlib import Path
import shutil
import signal
import subprocess
import sys
import threading
import time


class IsolationError(RuntimeError):
    """The requested protection could not be established."""


class OutputLimitError(RuntimeError):
    """Combined stdout and stderr exceeded the allowed number of bytes."""


_deadline = ContextVar("formal_deadline", default=math.inf)
_limits = ContextVar("formal_tool_limits", default=(math.inf, math.inf))


def check_deadline():
    """Cooperate with the current deadline in finite host-side searches."""
    if time.monotonic() >= _deadline.get():
        raise subprocess.TimeoutExpired("formal search", 0)


@contextmanager
def budget(seconds, *, memory_mb=None, output_limit=None):
    """Share a deadline and bound each nested invocation, including CXC probes."""
    if not 0 < seconds < math.inf:
        raise ValueError("timeout must be positive and finite")
    current = _limits.get()
    requested = (memory_mb, output_limit)
    if any(v is not None and (type(v) is not int or v <= 0) for v in requested):
        raise ValueError("memory and output limits must be positive integers")
    limits = _limits.set(tuple(min(x or math.inf, y) for x, y in zip(requested, current)))
    token = _deadline.set(min(_deadline.get(), time.monotonic() + seconds))
    try:
        yield
    finally:
        _deadline.reset(token)
        _limits.reset(limits)


def _sandbox(command, cwd, env, readonly):
    bwrap = shutil.which("bwrap", path="/usr/bin:/bin")
    if not bwrap:
        raise IsolationError("untrusted code requires bubblewrap")
    path = "/usr/bin:/bin"
    clean = {"HOME": "/tmp", "LANG": "C.UTF-8", "PATH": path, "TMPDIR": "/tmp"}
    for name in ("LEAN_PATH", "LEAN_SYSROOT", "LEAN_SRC_PATH", "LEAN_NUM_THREADS"):
        if env and name in env:
            clean[name] = env[name]
    executable = command[0]
    if "/" not in executable:
        executable = shutil.which(executable, path=path)
        if not executable:
            raise FileNotFoundError(command[0])
    binary = (cwd / executable).resolve(strict=True)
    grants = {Path(p).resolve(strict=True) for p in readonly}
    system = ("/usr/bin", "/usr/lib", "/usr/lib64", "/bin", "/lib", "/lib64",
              "/etc/ld.so.cache")
    if binary.name == "lean" and binary.parent.name == "bin" and binary.parent.parent != Path("/usr"):
        grants.add(binary.parent.parent)
    elif not binary.is_relative_to(cwd):
        grants.add(binary)
    forbidden = {Path("/"), Path.home(), Path("/tmp")}
    if cwd in forbidden or grants & forbidden:
        raise IsolationError("expected private working directory and explicit dependencies")
    args = [bwrap, "--unshare-all", "--unshare-user", "--disable-userns", "--die-with-parent",
            "--cap-drop", "ALL", "--proc", "/proc", "--dev", "/dev",
            "--size", str(256 << 20), "--tmpfs", "/tmp"]
    for name in system:
        if Path(name).exists():
            args.extend(("--ro-bind", name, name))
    for grant in sorted(grants):
        if any(grant.is_relative_to(name) for name in system):
            continue
        if cwd.is_relative_to(grant) or grant.is_relative_to(cwd):
            raise IsolationError("read-only dependency overlaps writable work directory")
        args.extend(("--ro-bind", str(grant), str(grant)))
    args.extend(("--bind", str(cwd), str(cwd), "--chdir", str(cwd),
                 "--", str(binary), *command[1:]))
    return args, clean


def _linux_command(command, cwd, env, untrusted, readonly, memory_bytes, cpu):
    limiter = shutil.which("prlimit", path="/usr/bin:/bin")
    if not limiter:
        raise IsolationError("CX Formal requires prlimit from util-linux")
    prefix = [limiter, f"--as={memory_bytes}", f"--cpu={cpu}:{cpu+1}", "--core=0"]
    if untrusted:
        command, env = _sandbox(command, cwd, env, readonly)
        prefix.extend(("--nproc=256", "--nofile=256", f"--fsize={256 << 20}"))
    return [*prefix, "--", *command], env


def _windows_job(proc, memory_bytes, cpu):
    """Assign a suspended process before any user code runs. Keep one job handle."""
    import ctypes as ct
    from ctypes import wintypes as w

    class Basic(ct.Structure):
        _fields_ = [
            ("PerProcessUserTimeLimit", ct.c_longlong),
            ("PerJobUserTimeLimit", ct.c_longlong),
            ("LimitFlags", w.DWORD),
            ("MinimumWorkingSetSize", ct.c_size_t),
            ("MaximumWorkingSetSize", ct.c_size_t),
            ("ActiveProcessLimit", w.DWORD),
            ("Affinity", ct.c_size_t),
            ("PriorityClass", w.DWORD),
            ("SchedulingClass", w.DWORD),
        ]

    class Extended(ct.Structure):
        _fields_ = [
            ("BasicLimitInformation", Basic),
            ("IoInfo", ct.c_uint64 * 6),
            ("ProcessMemoryLimit", ct.c_size_t),
            ("JobMemoryLimit", ct.c_size_t),
            ("PeakProcessMemoryUsed", ct.c_size_t),
            ("PeakJobMemoryUsed", ct.c_size_t),
        ]

    api = ct.WinDLL("kernel32", use_last_error=True)
    api.CreateJobObjectW.argtypes = [ct.c_void_p, w.LPCWSTR]
    api.CreateJobObjectW.restype = w.HANDLE
    api.SetInformationJobObject.argtypes = [w.HANDLE, ct.c_int, ct.c_void_p, w.DWORD]
    api.AssignProcessToJobObject.argtypes = [w.HANDLE, w.HANDLE]
    api.CloseHandle.argtypes = [w.HANDLE]
    resume = ct.WinDLL("ntdll").NtResumeProcess
    resume.argtypes = [w.HANDLE]
    resume.restype = w.LONG
    job = api.CreateJobObjectW(None, None)
    if not job:
        raise IsolationError(str(ct.WinError(ct.get_last_error())))
    try:
        limits = Extended()
        # JOB_TIME | JOB_MEMORY | KILL_ON_JOB_CLOSE
        limits.BasicLimitInformation.LimitFlags = 0x4 | 0x200 | 0x2000
        limits.BasicLimitInformation.PerJobUserTimeLimit = cpu * 10_000_000
        limits.JobMemoryLimit = memory_bytes
        if not api.SetInformationJobObject(job, 9, ct.byref(limits), ct.sizeof(limits)):
            raise IsolationError(str(ct.WinError(ct.get_last_error())))
        if not api.AssignProcessToJobObject(job, int(proc._handle)):
            raise IsolationError(str(ct.WinError(ct.get_last_error())))
        if resume(int(proc._handle)) != 0:
            raise IsolationError("could not resume bounded process")
    except BaseException:
        api.CloseHandle(job)
        raise
    return lambda: api.CloseHandle(job)


def _capture(proc, command, timeout, deadline, limit, cleanup):
    # communicate() retains unlimited output. Drain both pipes concurrently
    # under one byte limit, then close the whole job even on normal parent exit.
    buffers = (bytearray(), bytearray())
    lock = threading.Lock()
    overflow = threading.Event()
    remaining = limit

    def drain(stream, dest):
        nonlocal remaining
        with stream:
            while block := stream.read(32 * 1024):
                with lock:
                    take = min(remaining, len(block))
                    dest.extend(block[:take])
                    remaining -= take
                    if take != len(block):
                        overflow.set()
                        return

    threads = []
    timed_out = False
    try:
        for stream, dest in zip((proc.stdout, proc.stderr), buffers):
            thread = threading.Thread(target=drain, args=(stream, dest), daemon=True)
            thread.start()
            threads.append(thread)
        while proc.poll() is None and not overflow.is_set():
            left = deadline - time.monotonic()
            if left <= 0:
                timed_out = True
                break
            overflow.wait(min(0.01, left))
    finally:
        cleanup()
        proc.wait()
        for thread in threads:
            thread.join(timeout=1)
    if any(thread.is_alive() for thread in threads):
        raise IsolationError("descendant retained an output pipe")
    if overflow.is_set():
        raise OutputLimitError(f"combined tool output exceeded {limit} bytes")
    stdout, stderr = (b.decode("utf-8", errors="replace") for b in buffers)
    if timed_out or (os.name == "posix" and proc.returncode == -signal.SIGXCPU):
        raise subprocess.TimeoutExpired(command, timeout, stdout, stderr)
    return subprocess.CompletedProcess(command, proc.returncode, stdout, stderr)


def run(argv, cwd, timeout=120, *, env=None, untrusted=False, memory_mb=2048,
        cpu_seconds=None, output_limit=1 << 20, readonly=()):
    """Run with wall, CPU, memory and combined output limits, returning UTF-8 text.

    Linux CPU and address-space limits apply per process. Windows Job Object
    limits apply to the tree. Only explicit Lean search paths and thread count
    are passed to an isolated run. A trusted env mapping replaces inheritance.
    """
    command = [os.fspath(arg) for arg in argv]
    cwd = Path(cwd).resolve(strict=True)
    if not command or not 0 < timeout < math.inf:
        raise ValueError("expected a command and a positive, finite timeout")
    if any(type(n) is not int or n <= 0 for n in (memory_mb, output_limit)):
        raise ValueError("memory and output limits must be positive integers")
    if cpu_seconds is not None and not 0 < cpu_seconds < math.inf:
        raise ValueError("invalid CPU limit")
    now = time.monotonic()
    deadline = min(now + timeout, _deadline.get())
    if deadline <= now:
        raise subprocess.TimeoutExpired(command, timeout)
    cpu = math.ceil(min(cpu_seconds or timeout, deadline - now))
    max_memory, max_output = _limits.get()
    memory_mb = min(memory_mb, max_memory)
    output_limit = min(output_limit, max_output)
    memory_bytes = memory_mb << 20
    if sys.platform == "linux":
        args, env = _linux_command(command, cwd, env, untrusted, readonly, memory_bytes, cpu)
        options = {"start_new_session": True}
    elif os.name == "nt" and not untrusted:
        args = command
        options = {"creationflags": 0x4}  # CREATE_SUSPENDED
    else:
        raise IsolationError("host cannot provide the requested execution isolation")
    proc = subprocess.Popen(args, cwd=cwd, env=env, stdin=subprocess.DEVNULL,
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                            bufsize=0, close_fds=True, **options)
    if os.name == "nt":
        try:
            cleanup = _windows_job(proc, memory_bytes, cpu)
        except BaseException:
            proc.kill()
            proc.wait()
            proc.stdout.close()
            proc.stderr.close()
            raise
    else:
        def cleanup():
            try:
                os.killpg(proc.pid, signal.SIGKILL)
            except ProcessLookupError:
                pass
    result = _capture(proc, command, timeout, deadline, output_limit, cleanup)
    if result.returncode and result.stderr.startswith(("bwrap:", "prlimit:")):
        raise IsolationError(result.stderr.strip())
    return result
