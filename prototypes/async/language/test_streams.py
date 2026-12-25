"""Run with Python 3 and the path to zyron-async[.exe]."""
from pathlib import Path
import subprocess
import sys
import tempfile

binary = str(Path(sys.argv[1]).resolve())
with tempfile.TemporaryDirectory() as tmp:
    src = Path(tmp) / "streams.zy"
    bc = src.with_suffix(".zybc")
    src.write_bytes(b"""async func reader():
    attempt:
        await read_async()
    ensure:
        await write_async("clean")

t = reader()
await write_async("ready")
cancel(t)
""")
    # The write must complete while stdin remains open and empty.
    with subprocess.Popen([binary, "run", src], stdin=subprocess.PIPE,
                          stdout=subprocess.PIPE, stderr=subprocess.PIPE) as proc:
        try:
            proc.wait(timeout=10)
        except subprocess.TimeoutExpired:
            proc.kill()
            raise
        output, err = proc.communicate()
        assert proc.returncode == 0 and output == b"readyclean", (output, err)

    src.write_bytes(b"""a = read_async()
b = read_async()
await write_async(await a)
await write_async(await b)
show(await read_async())
""")
    for _ in range(2):
        subprocess.run([binary, "compile", src, "-o", bc], check=True, timeout=10)
    line = ("Салом 🌍" * 1500).encode()
    for mode, path in (("run", src), ("exec", bc)):
        result = subprocess.run([binary, mode, path], input=line + b"\r\nend",
                                capture_output=True, timeout=15, check=True)
        assert result.stdout == line + b"endnil\n", result.stdout[-30:]
        # Remove only the CR in CRLF. Preserve a standalone CR at EOF.
        result = subprocess.run([binary, mode, path], input=b"\r\nend\r",
                                capture_output=True, timeout=15, check=True)
        assert result.stdout == b"end\rnil\n", result.stdout
print("PASS stream cancellation, FIFO, UTF-8, CRLF, EOF and bytecode")
