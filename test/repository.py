# MMgr - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
# SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
"""The harness commands that act on the repository and not on one suite.

  lean       builds each Lean project of theory/ and fails on an open proof
  format     runs the three formatters of the Format job, and --fix writes their output
  api        compares the public names of two git refs
  profiles   links every source of src/ once for each anchor cost profile
  papers     writes the chapters of each research paper from its Markdown
  archive    moves the contents of build/ into tar files in another folder

test/harness.py is the entry point, and it passes the paths to each function here.
"""

import concurrent.futures
import glob
import os
import re
import shutil
import subprocess
import sys
import tarfile

LEAN_PROJECTS = ("locus_carcerum", "linea", "memoria_anularis")

# An open proof fails the command. The other words can be correct, so the command only lists them.
LEAN_OPEN = re.compile(r"\b(sorry|admit)\b")
LEAN_LISTED = re.compile(r"\b(axiom|opaque|native_decide|implemented_by|extern)\b")

# The version that .github/workflows/format-code.yml installs. The two must agree.
CLANG_FORMAT_VERSION = "22.1.8"

PROFILE_FOLDER = os.path.join("src", "impensa_ancorae_acus")
PROFILE_TABLE = "mmgr_ancorae_impensa_table"


def call(cmd, cwd, env=None):
    """Run @p cmd in @p cwd and return the completed process with its two outputs as one text."""
    return subprocess.run(
        cmd, cwd=cwd, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, encoding="utf-8", errors="replace"
    )


def git(root, *args):
    """Run git in @p root. The safe.directory option lets Windows git read a tree in WSL."""
    return call(["git", "-c", "safe.directory=*", *args], root)


def lean_words(root, project):
    """Print each line of @p project that holds a listed word, and return the count of open proofs."""
    base = os.path.join(root, "theory", project)
    open_proofs = 0
    for path in sorted(glob.glob(os.path.join(base, "**", "*.lean"), recursive=True)):
        with open(path, encoding="utf-8") as source:
            for number, line in enumerate(source, 1):
                is_open = LEAN_OPEN.search(line) is not None
                if is_open or LEAN_LISTED.search(line):
                    kind = "OPEN" if is_open else "listed"
                    print("  %s %s:%d: %s" % (kind, os.path.relpath(path, root), number, line.strip()))
                open_proofs += is_open
    return open_proofs


def lean(root, container, projects, module, file):
    """Build Lean projects of theory/, or one module or one file of a project."""
    env = dict(os.environ)
    env["PATH"] = os.path.join(os.path.expanduser("~"), ".elan", "bin") + os.pathsep + env.get("PATH", "")
    lake = shutil.which("lake", path=env["PATH"])
    if lake is None:
        print("lean: lake not found - install elan")
        return 1
    projects = projects or LEAN_PROJECTS
    if (module or file) and len(projects) != 1:
        print("lean: --module and --file need one --project")
        return 1

    os.makedirs(container, exist_ok=True)
    failed = 0
    for project in projects:
        cmd = [lake, "env", "lean", os.path.abspath(file)] if file else [lake, "build"] + ([module] if module else [])
        r = call(cmd, os.path.join(root, "theory", project), env)
        log = os.path.join(container, "lean-%s.txt" % project)
        with open(log, "w", encoding="utf-8") as out:
            out.write(r.stdout)
        lines = r.stdout.splitlines()
        errors = [line for line in lines if re.search(r"\berror\b", line)]
        warnings = [line for line in lines if re.search(r"\bwarning\b", line)]
        if file:
            print(r.stdout.rstrip())
        else:
            for line in (errors + warnings)[:60]:
                print("  " + line)
        open_proofs = 0 if (module or file) else lean_words(root, project)
        print("%s: exit %d, %d errors, %d warnings, %d open proofs - %s"
              % (project, r.returncode, len(errors), len(warnings), open_proofs, os.path.relpath(log, root)))
        failed |= r.returncode != 0 or open_proofs != 0
    return int(failed)


def format_tools(root, container):
    """Return the folder of a venv that holds clang-format at its pin and black, or None where pip fails."""
    venv = os.path.join(container, "format-venv")
    folder = os.path.join(venv, "Scripts" if os.name == "nt" else "bin")
    clang = shutil.which("clang-format", path=folder)
    if clang and shutil.which("black", path=folder) and CLANG_FORMAT_VERSION in call([clang, "--version"], root).stdout:
        return folder
    for cmd in (
        [sys.executable, "-m", "venv", venv],
        [os.path.join(folder, "python"), "-m", "pip", "install", "--quiet",
         "clang-format==" + CLANG_FORMAT_VERSION, "black"],
    ):
        r = call(cmd, root)
        if r.returncode != 0:
            print(r.stdout[-2000:])
            return None
    return folder


def format_tree(root, container, fix):
    """Run clang-format, black and prettier on the files that the Format job gives them."""
    folder = format_tools(root, container)
    if folder is None:
        print("format: the tools did not install")
        return 1
    sources = []
    for top in ("src", "test"):
        for kind in ("*.c", "*.h"):
            sources += glob.glob(os.path.join(top, "**", kind), root_dir=root, recursive=True)
    vendor = os.path.join("test", "vendor") + os.sep
    sources = sorted(s for s in sources if not s.startswith(vendor) and os.path.basename(s) != "unity_runner.c")

    # Windows bounds the length of a command line, so clang-format reads the names from a file.
    names = os.path.join(container, "format-files.txt")
    with open(names, "w", encoding="utf-8") as out:
        out.write("\n".join(sources) + "\n")
    checks = [
        ("clang-format", [shutil.which("clang-format", path=folder), "--files=" + names]
         + (["-i"] if fix else ["--dry-run", "--Werror"])),
        ("black", [shutil.which("black", path=folder)] + ([] if fix else ["--check"]) + ["tools"]),
    ]
    npm = shutil.which("npm")
    prettier = npm is not None and os.path.isdir(os.path.join(root, "node_modules", "prettier"))
    if prettier:
        checks.append(("prettier", [npm, "run", "--silent", "format" if fix else "format:check"]))

    failed = 0
    for name, cmd in checks:
        r = call(cmd, root)
        print("%s: %s" % (name, "clean" if r.returncode == 0 else "FAILED"))
        if r.returncode != 0:
            print(r.stdout[-3000:].rstrip())
            failed = 1
    if not prettier:
        print("prettier: NOT RUN - run npm ci first")
        failed = 1
    return failed


def public_names(root, ref):
    """Return the mmgr_ and MMGR_ names in the headers at @p ref, or None where git refuses the ref."""
    if git(root, "rev-parse", "--verify", "--quiet", ref + "^{commit}").returncode != 0:
        print("api: git has no commit %s" % ref)
        return None
    r = git(root, "grep", "-h", "-o", "-w", "-E", "(mmgr|MMGR)_[A-Za-z0-9_]+", ref, "--", "src/*.h", "include/*.h")
    return set(r.stdout.split())


def api(root, old, new):
    """Print the public names that one of two refs has and the other does not."""
    before = public_names(root, old)
    after = public_names(root, new)
    if before is None or after is None:
        return 1
    for title, names in (("gone", before - after), ("new", after - before)):
        print("%s: %d" % (title, len(names)))
        for name in sorted(names):
            print("  " + name)
    return 0


def profiles(root, container, compiler):
    """Link every source of src/ for each profile, as PlatformIO does, and hold each link to one cost table."""
    include = os.path.join(root, "deps", "embedded_types", "include")
    if not os.path.isdir(include):
        print("profiles: no deps/embedded_types - run harness.py build first")
        return 1
    with open(os.path.join(root, PROFILE_FOLDER, "impensa_ancorae_acus.h"), encoding="utf-8") as header:
        formae = re.findall(r"^#define MMGR_ANCORAE_FORMA_([A-Z]+) \d", header.read(), re.MULTILINE)
    out = os.path.join(container, "profiles")
    os.makedirs(out, exist_ok=True)
    main = os.path.join(out, "main.c")
    with open(main, "w", encoding="utf-8") as source:
        source.write("int main(void)\n{\n    return 0;\n}\n")
    sources = sorted(glob.glob(os.path.join(root, "src", "**", "*.c"), recursive=True))
    # The library leaves its clock and its wait to the host, and these two files supply them.
    sources += [os.path.join(root, "test", "support", name) for name in ("host_wait.c", "platform_host.c")] + [main]
    base = [compiler, "-std=gnu11", "-O1", "-c", "-Isrc", "-Iinclude", "-Itest/support", "-I" + include]

    failed = not formae
    for forma in [None] + formae:
        flags = ["-DMMGR_ANCORAE_FORMA=MMGR_ANCORAE_FORMA_" + forma] if forma else []
        objects = [os.path.join(out, "%d.o" % index) for index in range(len(sources))]
        with concurrent.futures.ThreadPoolExecutor(os.cpu_count()) as pool:
            results = list(pool.map(lambda pair: call(base + flags + [pair[0], "-o", pair[1]], root),
                                    zip(sources, objects)))
        bad = next((r for r in results if r.returncode != 0), None)
        if bad is None:
            link = call([compiler, *objects, "-o", os.path.join(out, "link"), "-lpthread"], root)
            bad = link if link.returncode != 0 else None
        title = forma or "default"
        if bad is not None:
            print("%s: FAILED\n%s" % (title, bad.stdout[:2000]))
            failed = True
            continue
        holders = [os.path.basename(source) for source, item in zip(sources, objects)
                   if re.search(r" [RDBV] %s$" % PROFILE_TABLE, call(["nm", item], root).stdout, re.MULTILINE)]
        right = holders == ["impensa_ancorae_acus_%s.c" % (forma or "GENERIC").lower()]
        print("%s: links, table of %s%s" % (title, ", ".join(holders) or "no file", "" if right else " - WRONG"))
        failed |= not right

    refused = call(base + ["-DMMGR_ANCORAE_FORMA=99", os.path.join(PROFILE_FOLDER, "impensa_ancorae_acus_generic.c"),
                           "-o", os.path.join(out, "bad.o")], root)
    held = refused.returncode != 0 and "MMGR_ANCORAE_FORMA must be" in refused.stdout
    print("a value outside the list: %s" % ("refused" if held else "NOT REFUSED"))
    return int(failed or not held)


def papers(root):
    """Write the chapters of each research paper from its Markdown, and print what changed in theory/."""
    r = call([sys.executable, "-I", os.path.join("maint", "texbuild", "theory_tex.py")], root)
    print(r.stdout.rstrip())
    print(git(root, "status", "--short", "--", "theory").stdout.rstrip() or "theory/ has no change")
    return r.returncode


def entries_of(base, name):
    """Return @p name and every path under it, relative to @p base, as tar names them."""
    top = os.path.join(base, name)
    found = {name}
    if os.path.isdir(top) and not os.path.islink(top):
        for folder, folders, files in os.walk(top):
            found |= {os.path.relpath(os.path.join(folder, item), base).replace(os.sep, "/") for item in folders + files}
    return found


def archive(container, destination, keep, remove_tree):
    """Move each entry of build/ into a tar in @p destination.

    A folder gets a tar of its own, and the loose files share one. An entry leaves build/ only after its tar lists
    every path that the entry holds. A tar that is already there stops the command before it changes anything.
    """
    destination = os.path.abspath(destination)
    source = os.path.abspath(container)
    if not os.path.isdir(source):
        print("archive: no %s" % source)
        return 1
    if (destination + os.sep).startswith(source + os.sep):
        print("archive: the destination is inside %s" % source)
        return 1
    names = sorted(name for name in os.listdir(source) if name not in keep)
    folders = [n for n in names if os.path.isdir(os.path.join(source, n)) and not os.path.islink(os.path.join(source, n))]
    loose = [n for n in names if n not in folders]
    groups = [("build_%s.tar" % name, [name]) for name in folders]
    if loose:
        groups.append(("build_loose_files.tar", loose))
    taken = [tar for tar, _ in groups if os.path.lexists(os.path.join(destination, tar))]
    if taken or len({tar for tar, _ in groups}) != len(groups):
        print("archive: a tar name is in use: %s" % (", ".join(taken) or "build_loose_files.tar"))
        return 1

    os.makedirs(destination, exist_ok=True)
    kept = 0
    for tar, members in groups:
        path = os.path.join(destination, tar)
        try:
            with tarfile.open(path, "w") as out:
                for name in members:
                    out.add(os.path.join(source, name), arcname=name)
            with tarfile.open(path) as back:
                have = set(back.getnames())
        except (OSError, tarfile.TarError) as error:
            print("KEPT   %s: %s" % (tar, error))
            kept += 1
            continue
        want = set().union(*(entries_of(source, name) for name in members))
        if have != want:
            print("KEPT   %s: the tar and the folder differ in %d paths" % (tar, len(have ^ want)))
            kept += 1
            continue
        for name in members:
            if name in folders:
                remove_tree(os.path.join(source, name))
            else:
                os.unlink(os.path.join(source, name))
        left = [name for name in members if os.path.lexists(os.path.join(source, name))]
        if left:
            print("KEPT   %s: the tar is whole, but %s did not go" % (tar, ", ".join(left)))
            kept += 1
            continue
        print("moved  %s: %d entries" % (tar, len(have)))
    print("%d moved, %d kept" % (len(groups) - kept, kept))
    return int(kept != 0)
