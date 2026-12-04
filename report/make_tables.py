#!/usr/bin/env python3
"""Build report/tables/*.tex (median and min-max per configuration) from results/*.csv."""
import csv
import statistics
from collections import OrderedDict
from pathlib import Path

HERE = Path(__file__).resolve().parent
RESULTS = HERE.parent / "results"
OUT = HERE / "tables"
RUNS = 5


def load(name):
    groups = OrderedDict()
    with open(RESULTS / (name + ".csv"), newline="") as fh:
        for row in csv.DictReader(fh):
            groups.setdefault((row["mode"], row["param_value"]), []).append(row)
    for key, rows in groups.items():
        if len(rows) != RUNS:
            raise SystemExit(f"{name} {key}: {len(rows)} runs, expected {RUNS}")
        if key[0] != "nosync" and any(int(r["violations"]) or int(r["checks_failed"]) for r in rows):
            raise SystemExit(f"{name} {key}: a correct mode has violations")
    return groups


def cell(rows, column, digits, scale=1.0):
    values = [float(r[column]) * scale for r in rows]
    fmt = "{:.%df}" % digits
    return r"\mm{%s}{%s--%s}" % (
        fmt.format(statistics.median(values)),
        fmt.format(min(values)),
        fmt.format(max(values)),
    )


def tex(name):
    return r"\texttt{%s}" % name.replace("_", r"\_")


def write(filename, spec, header, body):
    lines = [r"\begin{tabular}{%s}" % spec, r"\toprule", header + r" \\", r"\midrule"]
    previous = None
    for group, cells in body:
        if previous is not None and group != previous:
            lines.append(r"\midrule")
        previous = group
        lines.append(" & ".join(cells) + r" \\")
    lines += [r"\bottomrule", r"\end{tabular}"]
    (OUT / filename).write_text("\n".join(lines) + "\n", encoding="utf-8")


def table(filename, source, spec, header, label, columns):
    body = []
    for (mode, value), rows in load(source).items():
        cells = [tex(mode), label(value)]
        cells += [cell(rows, *c) for c in columns]
        body.append((mode, cells))
    write(filename, spec, header, body)


def main():
    OUT.mkdir(exist_ok=True)

    table("E1.tex", "E1", "lcrrrrr",
          r"mode & $P{=}D$ & \hd{lost}{(patients)} & \hd{duplicated}{(patients)} & "
          r"\hd{violations}{(count)} & \hd{elapsed}{(s)} & \hd{throughput}{(patients/s)}",
          str,
          [("lost", 0), ("duplicated", 0), ("violations", 0), ("elapsed_s", 3),
           ("throughput_ops_s", 1)])

    table("E2.tex", "E2", "lrrrrr",
          r"mode & $Q$ & \hd{throughput}{(patients/s)} & \hd{amb.\ blocked}{(ms, total)} & "
          r"\hd{avg wait}{(ms)} & \hd{max wait}{(ms)}",
          str,
          [("throughput_ops_s", 1), ("amb_blocked_ms", 0), ("avg_wait_ms", 1),
           ("max_wait_ms", 1)])

    waits = [("wait_sev1_ms", 2), ("max_sev1_ms", 2), ("wait_sev2_ms", 2),
             ("max_sev2_ms", 2), ("wait_sev3_ms", 2), ("max_sev3_ms", 2)]
    wait_header = (r"\hd{sev 1 avg}{(ms)} & \hd{sev 1 max}{(ms)} & \hd{sev 2 avg}{(ms)} & "
                   r"\hd{sev 2 max}{(ms)} & \hd{sev 3 avg}{(ms)} & \hd{sev 3 max}{(ms)}")

    body = []
    for (_, value), rows in load("E3").items():
        cells = [value] + [cell(rows, *c) for c in waits]
        cells.append(cell(rows, "doctor_util", 1, 100.0))
        body.append(("sem", cells))
    write("E3.tex", "rrrrrrrr", r"$D$ & " + wait_header + r" & \hd{doctor util.}{(\%)}", body)

    table("E4.tex", "E4", "lcrrrrrr",
          r"mode & \hd{gap}{(ms)} & " + wait_header, str, waits)

    table("E4_aging.tex", "E4_aging", "lcrrrrrr",
          r"mode & \hd{gap}{(ms)} & " + wait_header, str, waits)

    table("E5.tex", "E5", "llrrrr",
          r"mode & load & \hd{throughput}{(patients/s)} & \hd{avg wait}{(ms)} & "
          r"\hd{max wait}{(ms)} & \hd{sem.\ ops}{(per patient)}",
          str,
          [("throughput_ops_s", 1), ("avg_wait_ms", 3), ("max_wait_ms", 2),
           ("sem_ops_per_item", 2)])

    total = 0
    for name in ["E1", "E2", "E3", "E4", "E5", "E4_aging"]:
        for (mode, _), rows in load(name).items():
            if mode != "nosync":
                total += len(rows)
    print("tables written to", OUT)
    print("recorded runs of correct modes, all with 0 violations:", total)


if __name__ == "__main__":
    main()
