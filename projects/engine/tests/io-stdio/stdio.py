#!/usr/bin/env python3
"""Drive isolated descriptor-capture consumers; never redirect the test runner itself."""

import argparse
import os
from pathlib import Path
import subprocess
import tempfile
import threading


TIMEOUT = 20
OUT = b"printf-out\ncout-out\nnative-out\nutf8=\xe2\x98\x83\npartial-out"
ERR = b"printf-err\ncerr-err\nnative-err\npartial-err"


def require(condition, message):
    if not condition:
        raise AssertionError(message)


def report_fields(path):
    fields = {}
    for line in path.read_text(encoding="ascii").splitlines():
        key, separator, value = line.partition(" ")
        require(separator, f"malformed helper report: {line!r}")
        fields.setdefault(key, []).append(value)
    return fields


def raw(fields, key):
    return bytes.fromhex(fields[key][0])


def successful(process, stdout, stderr):
    require(process.returncode == 0,
            f"helper exited {process.returncode}; stdout={stdout[-2048:]!r}; stderr={stderr[-4096:]!r}")


def run(helper, mode, directory, payload=b"", keep_input_open=False):
    report = directory / f"{mode}.txt"
    with subprocess.Popen([helper, mode, str(report)], cwd=directory,
                          stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE) as process:
        try:
            if keep_input_open:
                # Do not read output while waiting: this also tests slow inherited
                # destinations and an input writer that never sends EOF.
                process.wait(timeout=TIMEOUT)
                stdout, stderr = process.stdout.read(), process.stderr.read()
            else:
                stdout, stderr = process.communicate(payload, timeout=TIMEOUT)
        except BaseException:
            process.kill()
            process.communicate()
            raise
        successful(process, stdout, stderr)
    return report_fields(report), stdout, stderr


def capture(helper, directory):
    for mode, tee in (("capture", True), ("no-tee", False)):
        fields, stdout, stderr = run(helper, mode, directory)
        require(raw(fields, "stdout") == OUT, "stdout frontend bytes changed")
        require(raw(fields, "stderr") == ERR, "stderr frontend bytes changed")
        for chunk in fields.get("chunk", []):
            bytes.fromhex(chunk).decode("utf-8", errors="strict")
        require(stdout == (OUT if tee else b""), "stdout tee changed or duplicated bytes")
        require(stderr == (ERR if tee else b""), "stderr tee changed or duplicated bytes")


def input_lines(helper, directory):
    fields, stdout, stderr = run(helper, "input", directory,
        payload=b"alpha\r\n\n12345678\r\n123456789\nvalid\nlast")
    require([bytes.fromhex(value) for value in fields.get("line", [])] ==
            [b"alpha", b"", b"12345678", b"valid", b"last"],
            "stdin changed CRLF, empty/exact-limit lines, oversize recovery, or trailing EOF text")
    require(fields["rejected"] == ["1"], "oversized input was not rejected exactly once")
    require(stdout == stderr == b"", "stdin handling emitted unrelated output")
    fields, _, _ = run(helper, "input", directory, payload=b"123456789")
    require(not fields.get("line") and fields["rejected"] == ["1"],
            "oversized final EOF line was retained or rejected more than once")
    fields, _, _ = run(helper, "input", directory, payload=b"")
    require(not fields.get("line") and fields["rejected"] == ["0"],
            "empty EOF manufactured an input command")


def overflow(helper, directory):
    read_control, write_control = os.pipe()
    report = directory / "overflow.txt"
    payload = b"first\nsecond\n" + b"overflow\n" * 131072
    producer_errors = []
    try:
        with subprocess.Popen([helper, "overflow", str(report), str(read_control)], cwd=directory,
                              pass_fds=(read_control,), stdin=subprocess.PIPE,
                              stdout=subprocess.PIPE, stderr=subprocess.PIPE) as process:
            os.close(read_control)
            read_control = -1

            def produce():
                try:
                    process.stdin.write(payload)
                    process.stdin.flush()
                    process.stdin.close()
                except (BrokenPipeError, OSError, ValueError) as error:
                    producer_errors.append(error)

            producer = threading.Thread(target=produce, daemon=True)
            producer.start()
            try:
                # More bytes than the OS input pipe can hold force the worker to
                # fill its queue before the independent owner-drain barrier opens.
                producer.join(timeout=TIMEOUT)
                require(not producer.is_alive(), "stdin producer blocked before the overflow barrier")
                require(not producer_errors, f"stdin producer failed: {producer_errors!r}")
                os.write(write_control, b"g")
                os.close(write_control)
                write_control = -1
                process.wait(timeout=TIMEOUT)
                stdout, stderr = process.stdout.read(), process.stderr.read()
            except BaseException:
                process.kill()
                process.wait()
                producer.join(timeout=TIMEOUT)
                raise
            successful(process, stdout, stderr)
        fields = report_fields(report)
        rejected = int(fields["rejected"][0])
        delivered = int(fields["delivered"][0])
        require(rejected > 0 and delivered + rejected == 131074,
                "bounded queue lost complete-line rejection/delivery accounting")
    finally:
        if read_control >= 0:
            os.close(read_control)
        if write_control >= 0:
            os.close(write_control)


def lifecycle(helper, directory):
    fields, stdout, stderr = run(helper, "lifecycle", directory, keep_input_open=True)
    require(raw(fields, "stdout") == b"held-writersecond-capture" and raw(fields, "stderr") == b"",
            "repeated capture or explicit-write bypass changed raw records")
    require(stdout == b"bypass-out\nrestored-out\n" and stderr == b"bypass-err\nrestored-err\n",
            "restored descriptors or bypass writes lost/duplicated terminal output")


def logger(helper, directory):
    fields, stdout, stderr = run(helper, "logger", directory)
    compiled = int(fields["compiled"][0])
    require(int(fields["logger_records"][0]) == compiled, "logger frontend observation was duplicated or lost")
    require((stdout + stderr).count(b"logger-only") == compiled, "logger terminal output was duplicated or lost")
    require(raw(fields, "stdout") == raw(fields, "stderr") == b"",
            "logger terminal sink fed back into raw frontend capture")


def pressure(helper, directory):
    fields, _, _ = run(helper, "pressure", directory, keep_input_open=True)
    require(fields["bounded"] == ["1"], "bounded slow-destination probe did not complete")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--helper", required=True)
    parser.add_argument("--case", required=True, choices=("capture", "input", "overflow", "lifecycle", "logger", "pressure"))
    arguments = parser.parse_args()
    helper = str(Path(arguments.helper).resolve())
    with tempfile.TemporaryDirectory(prefix="cheryl-io-stdio-") as directory:
        checks = {"capture": capture, "input": input_lines, "overflow": overflow,
                  "lifecycle": lifecycle, "logger": logger, "pressure": pressure}
        checks[arguments.case](helper, Path(directory))
    print(f"stdio {arguments.case} passed")


if __name__ == "__main__":
    main()
