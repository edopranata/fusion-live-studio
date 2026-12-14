#!/usr/bin/env python3
"""Makes an application bundle self-contained: every library that a Mach-O file in the
bundle loads from outside the system (Homebrew) is copied into Contents/Frameworks and
loaded through @rpath. Run after macdeployqt and after the GStreamer plugins, the plugin
scanner and the GIO modules were copied into the bundle.

Usage: bundle_dylibs.py <App.app>
Ends with an error if any file still points outside the bundle and the system.
Only the Python standard library and the Xcode command line tools (otool,
install_name_tool) are used.
"""

import os
import shutil
import subprocess
import sys

SYSTEM_PREFIXES = ("/usr/lib/", "/System/")
EXECUTABLE_FRAMEWORKS = "@executable_path/../Frameworks/"
MACHO_MAGICS = {
    b"\xcf\xfa\xed\xfe",  # 64-bit, little endian
    b"\xfe\xed\xfa\xcf",
    b"\xca\xfe\xba\xbe",  # universal
    b"\xbe\xba\xfe\xca",
}


def run(*args):
    return subprocess.run(args, check=True, capture_output=True, text=True).stdout


def is_macho(path):
    if os.path.islink(path) or not os.path.isfile(path):
        return False
    with open(path, "rb") as f:
        return f.read(4) in MACHO_MAGICS


def dependencies(path):
    """Install names the file loads (its own id excluded)."""
    lines = run("otool", "-L", path).splitlines()[1:]
    names = [line.strip().split(" (")[0] for line in lines if line.strip()]
    own = install_id(path)
    return [n for n in names if n != own]


def install_id(path):
    out = run("otool", "-D", path).splitlines()
    return out[1].strip() if len(out) > 1 else None


def rpaths(path):
    out = run("otool", "-l", path).splitlines()
    found = []
    for i, line in enumerate(out):
        if line.strip() == "cmd LC_RPATH":
            for follow in out[i + 1:i + 4]:
                follow = follow.strip()
                if follow.startswith("path "):
                    found.append(follow[5:].split(" (offset")[0])
    return found


APP_ROOT = None  # set by Bundler: absolute paths inside the bundle are not foreign


def is_foreign(name):
    if not name.startswith("/") or name.startswith(SYSTEM_PREFIXES):
        return False
    if APP_ROOT and os.path.realpath(name).startswith(APP_ROOT + os.sep):
        return False
    return True


class Bundler:
    def __init__(self, app):
        global APP_ROOT
        self.app = os.path.realpath(app)
        APP_ROOT = self.app
        self.frameworks = os.path.join(self.app, "Contents", "Frameworks")
        os.makedirs(self.frameworks, exist_ok=True)
        # Where each copied file came from, to resolve @loader_path and @rpath of the original.
        self.origin = {}

    def resolve(self, name, path):
        """Absolute path outside the bundle that an install name points to, or None."""
        if is_foreign(name):
            return os.path.realpath(name)
        source = self.origin.get(path, path)
        if name.startswith("@loader_path/"):
            candidate = os.path.join(os.path.dirname(source), name[len("@loader_path/"):])
            return os.path.realpath(candidate) if is_foreign(os.path.realpath(candidate)) and os.path.exists(candidate) else None
        if name.startswith("@rpath/"):
            rest = name[len("@rpath/"):]
            if os.path.exists(os.path.join(self.frameworks, rest)):
                return None  # already in the bundle (e.g. copied by macdeployqt)
            for rp in rpaths(path):
                base = rp.replace("@loader_path", os.path.dirname(source))
                candidate = os.path.join(base, rest)
                if os.path.exists(candidate) and is_foreign(os.path.realpath(candidate)):
                    return os.path.realpath(candidate)
        return None

    def copy_in(self, source, name, user):
        """Copies a library into Frameworks under the base name it is loaded by."""
        if ".framework/" in source:
            # A framework macdeployqt already copied (e.g. Qt, loaded by the WebEngine helper
            # with its Homebrew path): load the bundled copy.
            inner = source[source.rindex("/", 0, source.index(".framework/")) + 1:]
            if os.path.exists(os.path.join(self.frameworks, inner)):
                return inner
            raise SystemExit(f"error: {os.path.relpath(user, self.app)} loads {name}, a framework "
                             f"outside the bundle (macdeployqt should copy it): {source}")
        base = os.path.basename(name)
        target = os.path.join(self.frameworks, base)
        if not os.path.exists(target):
            shutil.copy2(source, target)
            os.chmod(target, 0o755)
            self.origin[target] = source
            run("install_name_tool", "-id", f"@rpath/{base}", target)
        return base

    def fix(self, path):
        """Points the file's foreign dependencies at Frameworks; returns True if it changed."""
        changed = False
        for name in dependencies(path):
            if name.startswith(EXECUTABLE_FRAMEWORKS):
                # macdeployqt's form: right for the main executable only, wrong in the
                # helper processes (Qt WebEngine's), which have their own executable.
                run("install_name_tool", "-change", name, "@rpath/" + name[len(EXECUTABLE_FRAMEWORKS):], path)
                changed = True
                continue
            source = self.resolve(name, path)
            if source is None:
                continue
            base = self.copy_in(source, name, path)
            new = f"@rpath/{base}"
            if name != new:
                run("install_name_tool", "-change", name, new, path)
            changed = True
        # Search the bundle's Frameworks, and no folder outside the bundle.
        wanted = "@loader_path/" + os.path.relpath(self.frameworks, os.path.dirname(path))
        for rp in rpaths(path):
            if is_foreign(rp) or (rp.startswith("@loader_path") and rp != wanted and not self.inside(rp, path)):
                run("install_name_tool", "-delete_rpath", rp, path)
                changed = True
        if wanted not in rpaths(path) and dependencies_use_rpath(path):
            run("install_name_tool", "-add_rpath", wanted, path)
            changed = True
        return changed

    def inside(self, rp, path):
        target = os.path.realpath(rp.replace("@loader_path", os.path.dirname(path)))
        return target.startswith(self.app + os.sep)

    def machos(self):
        for root, _dirs, files in os.walk(self.app):
            for f in files:
                p = os.path.join(root, f)
                if is_macho(p):
                    yield p

    def bundle(self):
        done = set()
        while True:
            pending = [p for p in self.machos() if p not in done]
            if not pending:
                break
            for p in pending:
                self.fix(p)
                done.add(p)

    def check(self):
        problems = []
        for p in self.machos():
            for name in dependencies(p):
                # Any absolute path outside the system, even one inside this bundle,
                # breaks once the application is moved.
                if (name.startswith("/") and not name.startswith(SYSTEM_PREFIXES)) or name.startswith("@executable_path/"):
                    problems.append(f"{os.path.relpath(p, self.app)} -> {name}")
            own = rpaths(p)
            for rp in own:
                if is_foreign(rp):
                    problems.append(f"{os.path.relpath(p, self.app)} rpath {rp}")
            # Every @rpath name must be found in the bundle through the file's own rpaths
            # (a helper process does not inherit the main executable's).
            for name in unresolved(p):
                problems.append(f"{os.path.relpath(p, self.app)} -> {name} (not found through its rpaths)")
        return problems

    def prune_qt_plugins(self):
        """Removes Qt plugins whose Qt modules macdeployqt did not copy (virtual keyboard,
        Qt 3D… that the application does not use): they could never be loaded."""
        plugins = os.path.join(self.app, "Contents", "PlugIns")
        gstreamer = os.path.join(plugins, "gstreamer") + os.sep
        removed = []
        for p in list(self.machos()):
            if p.startswith(plugins + os.sep) and not p.startswith(gstreamer):
                missing = [n for n in unresolved(p) if ".framework/" in n]
                if missing:
                    os.remove(p)
                    removed.append(os.path.relpath(p, self.app))
        # macdeployqt links each QML module's plugin from Contents/Resources/qml: a module
        # whose plugin is gone cannot be imported, and its dangling link breaks codesign.
        qml = os.path.join(self.app, "Contents", "Resources", "qml")
        for root, _dirs, files in os.walk(qml, topdown=False):
            for f in files:
                link = os.path.join(root, f)
                if os.path.islink(link) and not os.path.exists(link) and os.path.isdir(root):
                    shutil.rmtree(root)
                    removed.append(os.path.relpath(root, self.app))
                    break
        for r in removed:
            print(f"Removed (Qt module not in the bundle): {r}")


def unresolved(path):
    """@rpath names of the file that none of its own @loader_path rpaths lead to."""
    own = [rp for rp in rpaths(path) if rp.startswith("@loader_path")]
    return [n for n in dependencies(path) if n.startswith("@rpath/") and not any(
        os.path.exists(os.path.join(rp.replace("@loader_path", os.path.dirname(path)), n[len("@rpath/"):]))
        for rp in own)]


def dependencies_use_rpath(path):
    return any(n.startswith("@rpath/") for n in dependencies(path))


def main():
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    bundler = Bundler(sys.argv[1])
    bundler.bundle()
    bundler.prune_qt_plugins()
    problems = bundler.check()
    if problems:
        print("error: files still load from outside the bundle:", file=sys.stderr)
        for p in problems:
            print("  " + p, file=sys.stderr)
        raise SystemExit(1)
    print(f"Bundled libraries: {len(os.listdir(bundler.frameworks))} entries in Contents/Frameworks")


if __name__ == "__main__":
    main()
