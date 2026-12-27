"""
Checks that every third party component of the firmware has its licence in licenses/. Run by PlatformIO before every
build (extra_scripts in platformio.ini), and fails the build when something is missing. Can also be run on its own:
python tools/check_licenses.py

licenses/components.toml gives each component a key, the version whose licence was read and its text; README.md is the
page for people, read on the card in the web view. Checked:
- Every library in lib_deps of platformio.ini, and every library PlatformIO has installed (.pio/libdeps/<env>/, the
  dependencies of dependencies too), has an entry keyed by its name, with the installed version.
- Every vendored library, a folder in lib/ with a licence file of its own, has an entry keyed lib/<folder>.
- Every font in assets/fonts/ has an entry keyed by its path.
- The Arduino framework package has an entry keyed by its package name, with the installed version.
- Every source in NaviFication's sources.toml, what the card's files are made from, has an entry keyed source:<key>: the
  card is part of the device.
- Every text file README.md or components.toml names is in licenses/, and every text file in licenses/ is linked from
  README.md.
- navi-suite-mit.txt, the Navi suite's licence, is the same text as the LICENSE of NaviPuter and of each submodule.

A library or framework not yet installed, on a fresh checkout before PlatformIO fetches it, is checked by name only.
"""

import glob
import json
import os
import re
import sys

INDEX = os.path.join("licenses", "README.md")
COMPONENTS = os.path.join("licenses", "components.toml")
SUITE_TEXT = "navi-suite-mit.txt"
SUITE = [".", "NaviView", "NaviFication"]
FRAMEWORK = "framework-arduinoespressif32"
LICENCE_FILE = re.compile(r"^(licen[cs]e|copying)", re.IGNORECASE)

# A link to a text in licenses/ itself; one into the card's other folders, as ../README.txt, is not the check's
TEXT_LINK = re.compile(r"\]\(([^)/]+\.txt)\)")
LIB_DEP = re.compile(r"^\s*(?:[\w.-]+/)?([\w.-]+)\s*(?:@.*)?$")


def read_index(project_dir):
    """The version recorded for each key, the texts components.toml names, and the texts README.md links to."""
    import tomllib

    with open(os.path.join(project_dir, COMPONENTS), "rb") as f:
        components = tomllib.load(f)["component"]

    with open(os.path.join(project_dir, INDEX), encoding="utf-8") as f:
        linked = set(TEXT_LINK.findall(f.read()))

    versions = {c["key"]: c["version"] for c in components}
    named = {c["text"] for c in components if "text" in c}
    return versions, named, linked


def lib_deps(project_dir):
    """The library names in lib_deps of platformio.ini, without owner and version."""
    with open(os.path.join(project_dir, "platformio.ini"), encoding="utf-8") as f:
        lines = f.read().splitlines()

    names = []
    inside = False
    for line in lines:
        if re.match(r"^\s*lib_deps\s*=", line):
            inside = True
            line = line.split("=", 1)[1]
        elif inside and (not line[:1].isspace() or not line.strip()):
            inside = False
        if inside and line.strip() and not line.strip().startswith(";"):
            name = LIB_DEP.match(line.strip())
            if name:
                names.append(name.group(1))

    return names


def installed_version(library_dir):
    """The version of an installed library, from library.json or library.properties; None if neither says."""
    json_path = os.path.join(library_dir, "library.json")
    if os.path.exists(json_path):
        with open(json_path, encoding="utf-8") as f:
            version = json.load(f).get("version")
        if isinstance(version, str):
            return version

    properties_path = os.path.join(library_dir, "library.properties")
    if os.path.exists(properties_path):
        with open(properties_path, encoding="utf-8") as f:
            for line in f:
                if line.startswith("version="):
                    return line.split("=", 1)[1].strip()

    return None


def installed_libraries(project_dir):
    """Each library PlatformIO has installed, any environment: its name and folder."""
    libraries = {}
    for library_dir in glob.glob(os.path.join(project_dir, ".pio", "libdeps", "*", "*")):
        if os.path.isdir(library_dir):
            libraries[os.path.basename(library_dir)] = library_dir
    return libraries


def framework_version(framework_dir):
    """The version of the framework package, without build metadata (the +sha... of a semantic version)."""
    package_path = os.path.join(framework_dir or "", "package.json")
    if not os.path.exists(package_path):
        return None
    with open(package_path, encoding="utf-8") as f:
        return json.load(f).get("version", "").split("+")[0] or None


def default_framework_dir():
    core_dir = os.environ.get("PLATFORMIO_CORE_DIR", os.path.join(os.path.expanduser("~"), ".platformio"))
    return os.path.join(core_dir, "packages", FRAMEWORK)


def card_sources(project_dir):
    """The keys of NaviFication's sources.toml: what the card's files are made from. None without the submodule."""
    path = os.path.join(project_dir, "NaviFication", "sources.toml")

    if not os.path.isfile(path):
        return None

    import tomllib

    with open(path, "rb") as f:
        return sorted(tomllib.load(f))


def check(project_dir, framework_dir):
    versions, named, linked = read_index(project_dir)
    errors = []

    def require(key, version=None, what="component"):
        if key not in versions:
            errors.append("%s: the %s '%s' has no entry" % (COMPONENTS, what, key))
        elif version is not None and versions[key] != version:
            errors.append("%s: '%s' is recorded as version %s, but %s is installed: read its licence again, and "
                          "update its entry and %s" % (COMPONENTS, key, versions[key], version, INDEX))

    installed = installed_libraries(project_dir)

    for name in lib_deps(project_dir):
        if name not in installed:
            require(name, what="library in lib_deps")

    for name, library_dir in sorted(installed.items()):
        require(name, installed_version(library_dir), "installed library")

    for library_dir in sorted(glob.glob(os.path.join(project_dir, "lib", "*"))):
        if os.path.isdir(library_dir) and any(LICENCE_FILE.match(f) for f in os.listdir(library_dir)):
            require("lib/" + os.path.basename(library_dir), what="vendored library")

    for source in card_sources(project_dir) or []:
        require("source:" + source, what="source of the card's data")

    # The libraries inlined in NaviView, the web view's page the firmware serves (info/web-view.md)
    for script in sorted(glob.glob(os.path.join(project_dir, "NaviView", "lib", "*.js"))):
        require("NaviView/lib/" + os.path.basename(script), what="library of the web page")

    for font in sorted(glob.glob(os.path.join(project_dir, "assets", "fonts", "*.ttf"))):
        require("assets/fonts/" + os.path.basename(font), what="font")

    require(FRAMEWORK, framework_version(framework_dir), "framework")

    licence_dir = os.path.join(project_dir, "licenses")
    present = {f for f in os.listdir(licence_dir) if f.endswith(".txt")}

    for missing in sorted(linked - present):
        errors.append("%s: links to licenses/%s, which is not there" % (INDEX, missing))
    for missing in sorted(named - present):
        errors.append("%s: names licenses/%s, which is not there" % (COMPONENTS, missing))
    for unlisted in sorted(present - linked):
        errors.append("licenses/%s is not linked from %s" % (unlisted, INDEX))

    suite_path = os.path.join(licence_dir, SUITE_TEXT)
    suite = open(suite_path, "rb").read() if os.path.isfile(suite_path) else None

    for folder in SUITE:
        own = os.path.join(project_dir, folder, "LICENSE")
        if os.path.isfile(own) and open(own, "rb").read() != suite:
            errors.append("licenses/%s differs from %s: copy it again" % (SUITE_TEXT, os.path.normpath(own)))

    return errors, len(versions), len(present)


def main(project_dir, framework_dir):
    errors, row_count, text_count = check(project_dir, framework_dir)

    for error in errors:
        print(error)

    if errors:
        print("Licence check: %d problem(s), see %s" % (len(errors), INDEX))
        return False

    print("Licence check: %d components, %d licence texts, all in order" % (row_count, text_count))
    return True


try:
    Import("env")  # noqa: F821, defined when run by PlatformIO
except NameError:
    env = None

if env is not None:
    if not main(env.subst("$PROJECT_DIR"), env.PioPlatform().get_package_dir(FRAMEWORK)):
        env.Exit(1)
elif __name__ == "__main__":
    sys.exit(0 if main(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), default_framework_dir()) else 1)
