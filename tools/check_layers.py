"""
Checks the header layering, see info/layering.md. Run by PlatformIO before every build (extra_scripts in
platformio.ini), and fails the build on a violation. Can also be run on its own: python tools/check_layers.py

Every library in lib/ is named <layer>_<name>, and its headers are in that layer.
- A header may include headers from lower layers, and the foundational headers of its own layer.
- A source file may include headers from its own layer and lower layers.
- src/ is above every layer, and may include anything.
- A header that is not in lib/ is external (Arduino, M5, the standard library) and may be included anywhere.
- Quotes are for a header of the same library only, angle brackets for every other.

A foundational header is one every header of its layer may include. It includes lower layers only, nothing of its own
layer, and has no source of its own (no source file of the same name in its library). Every include path therefore
goes down, at the latest after one step sideways into a foundational header. There are two kinds:
- a definitions header, named *_types.h, at most one per library, which holds only what compiles away: #define,
  constexpr (values and functions), typedef (function signatures too), plain struct and enum data, static_assert. No
  classes, templates, extern variables, function prototypes, or other function bodies;
- a header listed in FOUNDATIONAL, which may hold code: the logging macros, the record layouts generated from
  NaviFication.

Include cycles are looked for as well, among all the headers checked, and reported with the includes that close them.
The layering rules out cycles, so a cycle found means a gap in the rules; the compiler would only report a type that
is missing behind an include guard.

Test sources (*_test.cpp) live with the code they test, and may include anything, higher layers too. Test headers
(*_test.h) keep to the rules: a source cannot close an include cycle, a header can.

Vendored libraries are not checked inside, their headers count in their layer for the others.
"""

import os
import re
import sys

VENDORED = {"0_erfa", "0_geodesic"}

# Foundational headers, as they are included: what everything of their layer builds on, see info/layering.md
FOUNDATIONAL = {
    "logging.h",  # 0_foundation: LOG_STATUS and LOG_ERROR, and the writer the log goes to
    "file_formats.h",  # 1_file_formats: the record layouts, generated from NaviFication, never edited
}

HEADER_EXTENSIONS = (".h", ".hpp")
SOURCE_EXTENSIONS = (".c", ".cpp")
DEFINITIONS_SUFFIX = "_types.h"
TEST_SOURCE_SUFFIXES = ("_test.c", "_test.cpp")

LIBRARY_NAME = re.compile(r"^(\d+)_\w+$")
INCLUDE = re.compile(r'^[ \t]*#[ \t]*include[ \t]*([<"])([^>"]+)[>"]', re.MULTILINE)
BLOCK_COMMENT = re.compile(r"/\*.*?\*/", re.DOTALL)
LINE_COMMENT = re.compile(r"//[^\n]*")

STRING_LITERAL = re.compile(r'"(?:\\.|[^"\\\n])*"')
CHARACTER_LITERAL = re.compile(r"'(?:\\.|[^'\\\n])*'")
PREPROCESSOR_LINE = re.compile(r"^[ \t]*#(?:[^\n]*\\\n)*[^\n]*", re.MULTILINE)
FORBIDDEN_KEYWORD = re.compile(r"\b(template|extern|class)\b")
FUNCTION_BODY = re.compile(r"\)\s*(?:const\s*)?(?:noexcept\s*)?\{")
DEFINITION_STATEMENT = re.compile(r"\s*(?:(?:static|inline)\s+)*(?:constexpr|typedef|static_assert|using)\b")


class Library:
    def __init__(self, name, path, layer):
        self.name = name
        self.path = path
        self.layer = layer
        source = os.path.join(path, "src")
        self.include_root = source if os.path.isdir(source) else path


def is_definitions(path):
    return os.path.basename(path).endswith(DEFINITIONS_SUFFIX)


def is_foundational(key):
    return key in FOUNDATIONAL or is_definitions(key)


def is_test_source(path):
    return os.path.basename(path).endswith(TEST_SOURCE_SUFFIXES)


def keep_lines(match):
    return "\n" * match.group(0).count("\n")


def without_comments(text):
    # Keeps the line breaks, so that line numbers still match
    text = BLOCK_COMMENT.sub(keep_lines, text)
    return LINE_COMMENT.sub("", text)


def line_of(text, position):
    while position < len(text) and text[position] in " \t\n":
        position += 1
    return text.count("\n", 0, position) + 1


def statement_start(text, position):
    return max(text.rfind(delimiter, 0, position) for delimiter in ";{}") + 1


def blank_body(text, opening):
    """The body from the brace at opening to its closing brace, as spaces with the line breaks kept, closed by a ;
    so that the head before it reads as a statement of its own."""
    depth = 0
    for position in range(opening, len(text)):
        if text[position] == "{":
            depth += 1
        elif text[position] == "}":
            depth -= 1
            if depth == 0:
                body = "".join("\n" if c == "\n" else " " for c in text[opening:position])
                return text[:opening] + body + ";" + text[position + 1:], position + 1
    return text, len(text)


def definitions_violations(text):
    """What a definitions header holds that does not compile away, as (line, message). Text without comments."""
    violations = []
    text = STRING_LITERAL.sub('""', text)
    text = CHARACTER_LITERAL.sub("''", text)
    text = PREPROCESSOR_LINE.sub(keep_lines, text)

    for match in FORBIDDEN_KEYWORD.finditer(text):
        if match.group(1) == "class" and text[:match.start()].rstrip().endswith("enum"):
            continue  # enum class is data
        violations.append((line_of(text, match.start()), "'%s' in a definitions header" % match.group(1)))

    position = 0
    while True:
        match = FUNCTION_BODY.search(text, position)
        if not match:
            break
        start = statement_start(text, match.start())
        opening = match.end() - 1
        if not re.search(r"\bconstexpr\b", text[start:match.start()]):
            violations.append((line_of(text, start), "function body in a definitions header: only constexpr ones"))
            # Reported once: the head goes with the body, so that it is not taken for a prototype as well
            head = "".join("\n" if c == "\n" else " " for c in text[start:opening])
            text = text[:start] + head + text[opening:]
        text, position = blank_body(text, opening)

    start = 0
    for position, character in enumerate(text):
        if character not in ";{}":
            continue
        statement = text[start:position]
        if character == ";" and "(" in statement and not DEFINITION_STATEMENT.match(statement):
            violations.append((line_of(text, start), "function prototype or call in a definitions header: only "
                                                     "typedef, constexpr and static_assert"))
        start = position + 1

    return violations


def project_files(path):
    for directory, _, names in os.walk(path):
        for name in sorted(names):
            if name.endswith(HEADER_EXTENSIONS + SOURCE_EXTENSIONS):
                yield os.path.join(directory, name)


def check(project_dir):
    errors = []
    lib_dir = os.path.join(project_dir, "lib")

    def report(path, line, message):
        relative = os.path.relpath(path, project_dir).replace(os.sep, "/")
        errors.append("%s:%d: error: %s" % (relative, line, message))

    libraries = []
    for name in sorted(os.listdir(lib_dir)):
        path = os.path.join(lib_dir, name)
        if not os.path.isdir(path):
            continue
        match = LIBRARY_NAME.match(name)
        if not match:
            report(path, 0, "library '%s' has no layer: name it <layer>_<name>" % name)
            continue
        libraries.append(Library(name, path, int(match.group(1))))

    # Header, as it is included, to the library that holds it
    headers = {}
    for library in libraries:
        definitions = []
        for path in project_files(library.include_root):
            if not path.endswith(HEADER_EXTENSIONS):
                continue
            key = os.path.relpath(path, library.include_root).replace(os.sep, "/")
            if key in headers and headers[key] is not library:
                report(path, 0, "header '%s' is also in %s: the include would be ambiguous" % (key, headers[key].name))
                continue
            headers[key] = library
            if is_definitions(path):
                definitions.append(path)
        if len(definitions) > 1 and library.name not in VENDORED:
            for path in definitions[1:]:
                report(path, 0, "%s has more than one definitions header (*%s), the first is %s" %
                       (library.name, DEFINITIONS_SUFFIX, os.path.basename(definitions[0])))

    for key in sorted(FOUNDATIONAL):
        if key not in headers:
            errors.append("tools/check_layers.py:0: error: foundational header '%s' is in no library" % key)

    for key, owner in sorted(headers.items()):
        if owner.name in VENDORED or not is_foundational(key):
            continue
        stem = os.path.splitext(os.path.basename(key))[0]
        for path in project_files(owner.path):
            if path.endswith(SOURCE_EXTENSIONS) and os.path.splitext(os.path.basename(path))[0] == stem:
                report(path, 0, "'%s' is foundational, and must be header-only: no source of its own" % key)

    # Files to check, with their library; None for src/, above every layer
    checked = []
    for library in libraries:
        if library.name not in VENDORED:
            checked += [(path, library) for path in project_files(library.path)]
    checked += [(path, None) for path in project_files(os.path.join(project_dir, "src"))]

    include_count = 0
    graph = {}  # Header, as it is included, to the project headers it includes, with the line of each
    for path, library in checked:
        with open(path, encoding="utf-8", errors="replace") as f:
            text = without_comments(f.read())
        is_header = path.endswith(HEADER_EXTENSIONS)
        key = os.path.relpath(path, library.include_root).replace(os.sep, "/") if library is not None else None
        foundational = library is not None and is_header and is_foundational(key)
        edges = graph.setdefault(key, []) if library is not None and is_header else None

        if library is not None and is_definitions(path):
            for line, message in definitions_violations(text):
                report(path, line, message)

        for match in INCLUDE.finditer(text):
            line = text.count("\n", 0, match.start()) + 1
            quoted = match.group(1) == '"'
            included = match.group(2)
            owner = headers.get(included)

            if owner is None:
                continue  # External
            include_count += 1
            if edges is not None:
                edges.append((included, line))

            if library is None or is_test_source(path):
                continue  # src/ and test sources may include anything

            if quoted and owner is not library:
                report(path, line, "'%s' is in %s: include it with <>, quotes are for the own library" %
                       (included, owner.name))

            if not is_header:
                if owner.layer > library.layer:
                    report(path, line, "source in layer %d includes '%s' from %s (layer %d): a source may only "
                                       "include its own and lower layers" %
                           (library.layer, included, owner.name, owner.layer))
                continue

            if owner.layer < library.layer:
                continue
            if owner.layer == library.layer and is_foundational(included) and not foundational:
                continue  # A foundational header of the own layer

            if foundational:
                rule = "a foundational header may only include lower layers"
            else:
                rule = "a header may only include lower layers, and the foundational headers of its own"
            report(path, line, "header in layer %d includes '%s' from %s (layer %d): %s" %
                   (library.layer, included, owner.name, owner.layer, rule))

    for cycle in include_cycles(graph):
        steps = " -> ".join(key for key, _ in cycle) + " -> " + cycle[0][0]
        for key, line in cycle:
            owner = headers[key]
            report(os.path.join(owner.include_root, key), line, "include cycle: %s" % steps)

    return errors, len(checked), include_count


def include_cycles(graph):
    """The include cycles among the headers, at least one through every tangle, each once, as
    [(header, line of its include of the next one), ...]."""
    cycles = {}
    state = {}  # Header to "open" while on the path, "done" when all it reaches is explored
    path = []

    def visit(key):
        state[key] = "open"
        for included, line in graph.get(key, []):
            path.append((key, line))
            if state.get(included) == "open":
                start = next(n for n, (k, _) in enumerate(path) if k == included)
                cycle = path[start:]
                first = min(range(len(cycle)), key=lambda n: cycle[n][0])
                cycle = cycle[first:] + cycle[:first]
                cycles.setdefault(tuple(k for k, _ in cycle), cycle)
            elif included not in state:
                visit(included)
            path.pop()
        state[key] = "done"

    for key in sorted(graph):
        if key not in state:
            visit(key)

    return [cycles[name] for name in sorted(cycles)]


def main(project_dir):
    errors, file_count, include_count = check(project_dir)

    for error in errors:
        print(error)

    if errors:
        print("Layer check: %d violation(s), see info/layering.md" % len(errors))
        return False

    print("Layer check: %d files, %d project includes, all in order" % (file_count, include_count))
    return True


try:
    Import("env")  # noqa: F821, defined when run by PlatformIO
except NameError:
    env = None

if env is not None:
    if not main(env.subst("$PROJECT_DIR")):
        env.Exit(1)
elif __name__ == "__main__":
    sys.exit(0 if main(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))) else 1)
