"""Runs gates: a gate is one or more commands that must all succeed. Each command's own exit code decides, never a line of
its output or the exit code of a shell around it, and a gate that could not run has failed."""

import re
import shlex
import subprocess
import time
from collections.abc import Callable
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass, field
from pathlib import Path

# a build must not take the machine from a game or an editor
PRIORITY = getattr(subprocess, "BELOW_NORMAL_PRIORITY_CLASS", 0)
ERROR = re.compile(r"\berror\b[ :]|\bfatal\b|\*\*\*Failed|^FAILED|^FAIL:|^ERROR:|LNK\d{4}|Traceback|contradict", re.I)


@dataclass
class Step:
    """
    One command of a gate. `expect` is a pattern the output must have for the step to count: a tool that found nothing
    to do exits 0 too. `always` runs it even after a failure, to put something back.
    """

    command: list[str]
    cwd: Path
    env: dict[str, str] | None = None
    expect: str = ""
    always: bool = False

    def text(self) -> str:
        """
        The command as one would type it.
        """
        return shlex.join(str(part) for part in self.command)


@dataclass
class Gate:
    """
    Something that has to pass, by its steps in order. `before` runs ahead of them, for what no command does.
    """

    name: str
    steps: list[Step]
    before: Callable[[], None] | None = None


@dataclass
class Result:
    """
    How a gate went: the exit code of the step that failed, or 0. `why` says what failed, `errors` its error lines.
    """

    name: str
    code: int
    seconds: float
    log: Path
    why: str = ""
    errors: list[str] = field(default_factory=list)


def run_gate(gate: Gate, folder: Path) -> Result:
    """
    Runs one gate with its output in <folder>/<name>.txt. The first step that fails ends it, but for the steps that
    always run; one of those failing fails the gate too.
    """
    log, started = folder / f"{gate.name}.txt", time.monotonic()
    code, why = 0, ""
    with log.open("wb") as output:
        try:
            if gate.before:
                gate.before()
        except OSError as error:
            code, why = 1, f"could not start: {error}"
        for step in gate.steps:
            if code and not step.always:
                continue
            output.write(f"> {step.text()}\n".encode())
            output.flush()
            at = output.tell()
            try:
                found = subprocess.run(step.command, cwd=step.cwd, env=step.env, stdout=output, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL, creationflags=PRIORITY).returncode
                said = f"exit {found}: {step.text()}"
            except OSError as error:
                found, said = 127, f"did not run: {step.text()}: {error}"
            output.seek(0, 2)
            if not found and step.expect and not re.search(step.expect, read(log, at)):
                found, said = 1, f"exit 0, but its output lacks {step.expect!r}: {step.text()}"
            output.write(f"< exit {found}\n".encode())
            if found and not code:
                code, why = found, said
    return Result(gate.name, code, time.monotonic() - started, log, why, error_lines(read(log)) if code else [])


def error_lines(text: str) -> list[str]:
    """
    A log's lines that name an error, each once. Where there are hardly any, the log's end too: a check that only counts
    its problems in its verdict lists them right before it.
    """
    lines = [line.strip() for line in text.splitlines() if line.strip() and not line.startswith((">", "< "))]
    found = [line for line in lines if ERROR.search(line)]
    if len(found) < 3:
        found = [line for line in lines[:-3] if ERROR.search(line)] + lines[-3:]
    return list(dict.fromkeys(found))


def read(path: Path, start: int = 0) -> str:
    """
    A log's text from a byte on.
    """
    with path.open("rb") as file:
        file.seek(start)
        return file.read().decode("utf-8", "replace").replace("\r\n", "\n")


def run_all(gates: list[list[Gate]], folder: Path, workers: int = 1) -> list[Result]:
    """
    Runs groups of gates: one group after another, the gates of a group side by side. Every gate has a result, and a
    failed one doesn't stop the others. Each gate's line is printed as it ends.
    """
    folder.mkdir(parents=True, exist_ok=True)
    for old in folder.glob("*.txt"):
        old.unlink()
    results = []

    def run(gate: Gate) -> Result:
        found = run_gate(gate, folder)
        print(f"{'ok    ' if not found.code else 'FAILED'} {found.name}: exit {found.code}, {found.seconds:.0f} s", flush=True)
        return found

    for group in gates:
        with ThreadPoolExecutor(max(1, workers)) as pool:
            results += pool.map(run, group)
    return results


def report(results: list[Result], wanted: int, lines: int = 12) -> str:
    """
    What failed and where its log is, then one line for all. `wanted` is how many gates there were to run.
    """
    text = []
    failed = [result for result in results if result.code]
    for result in failed:
        text.append(f"\n{result.name}: {result.why}")
        text += [f"    {line[:260]}" for line in result.errors[:lines]]
        text += [f"    ... and {len(result.errors) - lines} more error lines"] if len(result.errors) > lines else []
        text.append(f"    log: {result.log}")
    missing = wanted - len(results)
    text.append(f"\n{'FAILED' if failed or missing else 'PASSED'}: {len(results) - len(failed)} of {wanted} gates passed" + (f", {missing} did not run" if missing else ""))
    return "\n".join(text)


def exit_code(results: list[Result], wanted: int) -> int:
    """
    0 when every gate there was to run did run and passed, else 1.
    """
    return 0 if wanted and len(results) == wanted and not any(result.code for result in results) else 1
