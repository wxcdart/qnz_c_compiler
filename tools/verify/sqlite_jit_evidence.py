#!/usr/bin/env python3
"""Validate an existing SQLite version-result record. Never runs a compiler."""
import argparse
import json
import re
from pathlib import Path, PurePath

CASE = "sqlite --version [jit]"
SQLITE_UNITS = ("shell.c", "sqlite3.c")
REVISION = re.compile(r"[0-9a-f]{40}")
IDENTITY = re.compile(
    r"(?P<version>[0-9]+\.[0-9]+\.[0-9]+(?:\.[0-9]+)?) "
    r"(?P<source_id>[0-9]{4}-[0-9]{2}-[0-9]{2} [0-9]{2}:[0-9]{2}:[0-9]{2} "
    r"[0-9a-f]{64}) \((?:32|64)-bit\)"
)
PREFIX = "JIT phase: "


def identity(text):
    """Read exactly one identity line; verbose driver banners may also appear."""
    matches = [(line, IDENTITY.fullmatch(line)) for line in text.splitlines()]
    valid = [(line, match) for line, match in matches if match]
    if len(valid) != 1:
        return None
    line, match = valid[0]
    return {**match.groupdict(), "line": line}


def read_phases(stderr, units=SQLITE_UNITS):
    """Return last fully completed phase and an error for an invalid trace."""
    expected = []
    for index, name in enumerate(units):
        expected.extend(("compile", state, name) for state in ("begin", "end"))
        if index:
            expected.extend(("merge", state, name) for state in ("begin", "end"))
    expected.extend(("execute", state, None) for state in ("begin", "end"))
    lines = [line.removeprefix(PREFIX) for line in stderr.splitlines() if line.startswith(PREFIX)]
    last = None
    compiled = {}
    for index, line in enumerate(lines):
        if index >= len(expected):
            return last, "duplicate or extra JIT phase marker"
        phase, state, unit = expected[index]
        header, sep, value = line.partition(": ")
        if unit is None:
            good = not sep
        else:
            good = bool(sep) and PurePath(value).name == unit
            if good and phase == "compile" and state == "begin":
                compiled[unit] = value
            good = good and compiled.get(unit) == value
        if not good or header != f"{phase} {state}":
            return last, f"malformed or out-of-order JIT phase marker {index + 1}"
        if state == "end":
            last = {"phase": phase, "translation_unit": unit}
    if len(lines) != len(expected):
        return last, "incomplete JIT phase trace"
    return last, None


def report(records, expected_revision, oracle_text):
    row = {"case": CASE, "status": "fail", "capture_kind": None,
           "compiler_revision": None, "sqlite_version": None, "source_id": None,
           "exit_status": None, "last_completed_jit_phase": None, "reasons": []}
    reasons = row["reasons"]
    if not isinstance(expected_revision, str) or not REVISION.fullmatch(expected_revision):
        reasons.append("expected revision must be a full lowercase Git SHA")
    oracle = identity(oracle_text) if isinstance(oracle_text, str) else None
    if not oracle:
        reasons.append("oracle lacks exactly one valid SQLite identity line")
    if not isinstance(records, list) or len(records) != 1:
        reasons.append("expected exactly one record for the named case")
        return row
    record = records[0]
    if not isinstance(record, dict) or record.get("case") != CASE:
        reasons.append("incorrect or missing case name")
        return row
    kind = record.get("capture_kind")
    if kind not in ("observed", "simulated"):
        reasons.append("capture_kind must be observed or simulated")
    else:
        row["capture_kind"] = kind
        if kind == "simulated":
            reasons.append("simulated data is not project evidence")
    revision = record.get("compiler_revision")
    if isinstance(revision, str) and REVISION.fullmatch(revision):
        row["compiler_revision"] = revision
    if row["compiler_revision"] is None or revision != expected_revision:
        reasons.append("compiler revision missing, malformed, or not the expected revision")
    status = record.get("exit_status")
    if type(status) is not int:
        reasons.append("exit status missing or not an integer")
    else:
        row["exit_status"] = status
        if status != 0:
            reasons.append("nonzero exit status")
    stdout = record.get("stdout")
    observed = identity(stdout) if isinstance(stdout, str) else None
    if observed:
        row["sqlite_version"] = observed["version"]
        row["source_id"] = observed["source_id"]
    if not observed or (oracle and observed["line"] != oracle["line"]):
        reasons.append("SQLite version/source ID missing, ambiguous, or different from oracle")
    stderr = record.get("stderr")
    row["last_completed_jit_phase"], phase_error = read_phases(stderr if isinstance(stderr, str) else "")
    if phase_error:
        reasons.append(phase_error)
    if not reasons:
        row["status"] = "pass"
    return row


def read_existing(path):
    with path.open(encoding="utf-8") as stream:
        data = stream.read(1_048_577)
    if len(data) > 1_048_576:
        raise ValueError("input exceeds 1 MiB of text")
    return data


def unique_object(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise ValueError("duplicate JSON object key")
        result[key] = value
    return result


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--records", type=Path, required=True, help="existing JSON array containing one record")
    ap.add_argument("--oracle", type=Path, required=True, help="existing trusted SQLite version output")
    ap.add_argument("--revision", required=True, help="expected compiler Git commit")
    args = ap.parse_args(argv)
    records, oracle = None, None
    inputs = []
    try:
        records = json.loads(read_existing(args.records), object_pairs_hook=unique_object)
    except (OSError, ValueError, RecursionError):
        inputs.append("result file unavailable or invalid JSON")
    try:
        oracle = read_existing(args.oracle)
    except (OSError, ValueError):
        inputs.append("oracle file unavailable or invalid text")
    row = report(records, args.revision, oracle)
    row["reasons"].extend(inputs)
    print(json.dumps(row, sort_keys=True))
    return 0 if row["status"] == "pass" else 1


if __name__ == "__main__":
    raise SystemExit(main())
