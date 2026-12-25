#!/usr/bin/env python3
"""Report sfizz opcode coverage against the SFZ specification.

Scans src/sfizz for the opcodes the parser handles (hash() cases,
case_any_*() CC templates and EG/LFO prefix matches), normalizes them
the same way OpcodeCleanup.re does, and compares against the opcode
list published in the sfzformat documentation repository
(sfzformat/sfzformat.github.io, data/sfz/syntax.yml).

Usage:
    python3 scripts/opcode_coverage.py            # summary to stdout
    python3 scripts/opcode_coverage.py --json out.json
    python3 scripts/opcode_coverage.py --markdown devtools/opcode-coverage.md

Requires the `gh` CLI (authenticated) to fetch the spec list, unless a
previously exported spec JSON is passed with --spec.
"""

import argparse
import json
import re
import subprocess
import sys
from collections import Counter
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent
SRC_DIR = REPO_ROOT / "src" / "sfizz"
SPEC_REPO = "sfzformat/sfzformat.github.io"
SPEC_PATH = "data/sfz/syntax.yml"

EG_LFO_PREFIXES = ("ampeg_", "amplfo_", "fileg_", "fillfo_", "pitcheg_", "pitchlfo_")
SKIP_NAMES = {"#define", "#include"}


def extract_handled():
    handled = set()
    prefixes = set()
    for cpp in SRC_DIR.rglob("*.cpp"):
        text = cpp.read_text()
        for m in re.finditer(r'case\s+hash\("([^"\\]+)"\)', text):
            handled.add(m.group(1))
        for m in re.finditer(r'case_any_\w+\("([^"\\]+)"\)', text):
            handled.add(m.group(1))
        for m in re.finditer(r'StartsWith\(opcode\.name,\s*"([^"\\]+)"\)', text):
            prefixes.add(m.group(1))
    return handled, prefixes


def normalize(name):
    return re.sub(r"\d+", "N", name.replace("&", "N"))


def alias(name):
    """Mirror the alias rules of src/sfizz/OpcodeCleanup.re."""
    if re.fullmatch(r"tune(_.*)?", name):
        return re.sub(r"^tune", "pitch", name)
    if name == "gain_random":
        return "amp_random"
    if re.fullmatch(r"gain(_.*)?", name):
        return re.sub(r"^gain", "volume", name)
    if name == "filtype":
        return "fil1_type"
    if re.fullmatch(r"fil_.*", name):
        return "fil1" + name[3:]
    if name == "cutoff":
        return "cutoff1"
    if re.fullmatch(r"cutoff_.*", name):
        return "cutoff1" + name[6:]
    if name == "resonance":
        return "resonance1"
    if re.fullmatch(r"resonance_.*", name):
        return "resonance1" + name[9:]
    if re.fullmatch(r"on_(hi|lo)ccN", name):
        return re.sub(r"^on_", "start_", name)
    if name == "loop_startccN":
        return "loop_start_onccN"
    if name in ("loop_lengthccN", "loop_length_onccN"):
        return "loop_end_onccN"
    if name == "looptune":
        return "loop_tune"
    if name == "looptype":
        return "loop_type"
    if name == "loopcount":
        return "loop_count"
    return name


def load_spec(path):
    if path:
        return json.load(open(path))
    raw = subprocess.run(
        ["gh", "api", f"repos/{SPEC_REPO}/contents/{SPEC_PATH}?ref=source", "--jq", ".content"],
        capture_output=True, text=True, check=True).stdout
    import base64
    import yaml
    data = yaml.safe_load(base64.b64decode(raw))
    opcodes = {}

    def add(name, version):
        if name:
            opcodes.setdefault(normalize(name), set()).add(version or "Unknown")

    def walk_opcode(op):
        add(op.get("name"), op.get("version"))
        for cc in (op.get("modulation") or {}).get("midi_cc") or []:
            add(cc.get("name"), cc.get("version"))
            for a in cc.get("alias") or []:
                add(a.get("name"), a.get("version"))
        for a in op.get("alias") or []:
            add(a.get("name"), a.get("version"))

    def walk(node):
        if isinstance(node, dict):
            for op in node.get("opcodes") or []:
                if isinstance(op, dict):
                    walk_opcode(op)
            for v in node.values():
                walk(v)
        elif isinstance(node, list):
            for v in node:
                walk(v)

    walk(data.get("categories"))
    return {k: sorted(v) for k, v in opcodes.items()}


def compute_coverage(spec, handled, prefixes):
    handled_n = {normalize(h) for h in handled}
    patterns = [re.compile(re.escape(h).replace("N", r"\d+") + "$") for h in handled_n if "N" in h]

    def is_covered(name):
        n = normalize(alias(name))
        if n in handled_n:
            return True
        if any(p.fullmatch(n) for p in patterns):
            return True
        if any(n.startswith(p) for p in prefixes):
            return True
        if "*" in name:
            pat = "^" + re.escape(name).replace(r"\*", ".*") + "$"
            if any(re.match(pat, h) for h in handled_n):
                return True
        return False

    covered, missing = {}, {}
    for name, versions in sorted(spec.items()):
        if name in SKIP_NAMES:
            continue
        (covered if is_covered(name) else missing)[name] = versions
    return covered, missing


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--spec", help="local spec JSON instead of fetching from GitHub")
    ap.add_argument("--json", help="write full covered/missing result as JSON")
    ap.add_argument("--markdown", help="write a markdown report to this path")
    args = ap.parse_args()

    spec = load_spec(args.spec)
    handled, prefixes = extract_handled()
    covered, missing = compute_coverage(spec, handled, prefixes)

    total = len(covered) + len(missing)
    print(f"spec opcodes (normalized): {total}")
    print(f"covered: {len(covered)} ({100 * len(covered) / total:.0f}%)  missing: {len(missing)}")
    for label, d in (("covered", covered), ("missing", missing)):
        c = Counter(v for versions in d.values() for v in versions)
        print(f"  {label}: " + ", ".join(f"{k}={n}" for k, n in sorted(c.items())))
    for ver in ("SFZ v1", "SFZ v2", "ARIA"):
        ms = sorted(k for k, v in missing.items() if ver in v)
        cs = sum(1 for v in covered.values() if ver in v)
        print(f"  {ver}: {cs} covered, {len(ms)} missing")
    print("\nmissing opcodes:")
    for ver in ("SFZ v1", "SFZ v2", "ARIA"):
        ms = sorted(k for k, v in missing.items() if ver in v)
        if ms:
            print(f"  {ver}: {', '.join(ms)}")

    if args.json:
        json.dump({"covered": covered, "missing": missing}, open(args.json, "w"), indent=1)
    if args.markdown:
        from datetime import date
        lines = [
            "# Opcode coverage",
            "",
            f"Snapshot: {date.today().isoformat()}.",
            "",
            "Coverage of the SFZ specification opcodes by the sfizz parser, derived from",
            "the `case hash(...)` / `case_any_*()` handlers in `src/sfizz` (aliases from",
            "`OpcodeCleanup.re` applied), compared against the opcode list published at",
            "[sfzformat.com](https://sfzformat.com/opcodes/) (source: `sfzformat/sfzformat.github.io`,",
            "`data/sfz/syntax.yml`). Regenerate with `python3 scripts/opcode_coverage.py --markdown devtools/opcode-coverage.md`.",
            "",
            f"- Spec opcodes (normalized): {total}",
            f"- Covered: {len(covered)} ({100 * len(covered) / total:.0f}%)",
            f"- Missing: {len(missing)}",
            "",
        ]
        for ver in ("SFZ v1", "SFZ v2", "ARIA"):
            ms = sorted(k for k, v in missing.items() if ver in v)
            cs = sum(1 for v in covered.values() if ver in v)
            mt = sum(1 for v in spec.values() if ver in v)
            lines.append(f"## {ver}: {cs}/{mt} covered")
            lines.append("")
            if ms:
                lines.append("Missing: " + ", ".join(f"`{m}`" for m in ms))
            else:
                lines.append("None missing.")
            lines.append("")
        Path(args.markdown).write_text("\n".join(lines))


if __name__ == "__main__":
    sys.exit(main())
