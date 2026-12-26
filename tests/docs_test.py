#!/usr/bin/env python3
"""Every link in the documents leads to a file and a heading that are there, and every guide is in the list."""
import os
import re
import subprocess
import sys

root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
files = subprocess.run(["git", "ls-files", "-co", "--exclude-standard", "*.md"], cwd=root, capture_output=True, text=True, check=True).stdout.split()
bad, links = [], 0


def headings(path):
    with open(path, encoding="utf-8") as f:
        text = re.sub(r"```.*?```", "", f.read(), flags=re.S)
    return {re.sub(r"[^\w\- ]", "", h.lower()).strip().replace(" ", "-") for h in re.findall(r"^#+ (.+)$", text, re.M)}


for name in files:
    if not os.path.exists(os.path.join(root, name)):
        continue
    with open(os.path.join(root, name), encoding="utf-8") as f:
        text = re.sub(r"```.*?```", "", f.read(), flags=re.S)
    for to in re.findall(r"\]\(([^)\s]+)\)", text) + re.findall(r'(?:src|href)="([^"]+)"', text):
        if re.match(r"[a-z]+:", to):
            continue
        links += 1
        path, _, at = to.partition("#")
        full = os.path.normpath(os.path.join(root, os.path.dirname(name), path)) if path else os.path.join(root, name)
        if not os.path.exists(full):
            bad.append(f"{name}: {to} is not there")
        elif at and full.endswith(".md") and at not in headings(full):
            bad.append(f"{name}: {to} has no such heading")
with open(os.path.join(root, "docs/README.md"), encoding="utf-8") as f:
    index = f.read()
bad += [f"docs/README.md does not name {g}" for g in os.listdir(os.path.join(root, "docs")) if g.endswith(".md") and g != "README.md" and f"({g})" not in index]
print("\n".join(bad) if bad else f"docs: {links} links lead somewhere")
sys.exit(bool(bad))
