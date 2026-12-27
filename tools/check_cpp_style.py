"""Checks two project rules that clang-format and clang-tidy cannot check.

1. Methods in Foo.cpp have the same order as their declarations in Foo.h.
2. Each function in a header has a comment with one @param for each parameter.
   An override without its own comment is correct: Doxygen inherits the text.

This reads the text, not the syntax tree. It covers class methods and free functions for rule 2,
and class methods only for rule 1.

Usage: python tools/check_cpp_style.py [root ...]   (default: src)
"""

import re
import sys
from pathlib import Path

COMMENT_OR_STRING = re.compile(
    r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'', re.S
)
FUNCTION_NAME = re.compile(r"(~?\b\w+|\boperator\s*[^\s(]+)\s*\(")
NOT_FUNCTIONS = {
    "decltype",
    "noexcept",
    "alignas",
    "static_assert",
    "requires",
    "sizeof",
}


def blank(match):
    """Hides comments and strings, and keeps all offsets and line numbers."""
    return re.sub(r"[^\n]", " ", match.group())


def statements(code):
    """Yields (start, text, class_name) for each statement at namespace or class level."""
    code = COMMENT_OR_STRING.sub(blank, code)
    code = re.sub(
        r"^[ \t]*#(?:.*\\\n)*.*", blank, code, flags=re.M
    )  # preprocessor lines
    scopes = []  # "" = namespace, "Name" = class, None = anything else
    start = 0
    for i, char in enumerate(code):
        if char not in "{};":
            continue
        visible = None not in scopes
        text = code[start:i]
        if char != "}" and visible:
            head = re.sub(r"\b(public|protected|private)\s*:(?!:)", blank, text)
            if head.strip():
                offset = start + len(head) - len(head.lstrip())
                yield offset, head.strip(), next((s for s in reversed(scopes) if s), "")
        if char == "{":
            klass = re.search(r"\b(?:class|struct)\s+(\w+)[^()=]*$", text)
            if re.search(r"\bnamespace\b[^()=]*$", text):
                scopes.append("")
            elif klass and not re.search(r"\benum\b", text):
                scopes.append(klass.group(1))
            else:
                scopes.append(None)
        elif char == "}" and scopes:
            scopes.pop()
        start = i + 1


def function_of(text):
    """Returns the match of the function name in a declaration, or None."""
    text = re.sub(r"\btemplate\s*<[^{;()]*>", blank, text)
    match = FUNCTION_NAME.search(text)
    if not match or match.group(1) in NOT_FUNCTIONS or "=" in text[: match.start()]:
        return None
    return match


def parameter_names(text, open_paren):
    depth, current, parts = 0, "", []
    for char in text[open_paren + 1 :]:
        if char == ")" and depth == 0:
            break
        depth += char in "(<[{"
        depth -= char in ")>]}"
        if char == "," and depth == 0:
            parts.append(current)
            current = ""
        else:
            current += char
    names = []
    for part in parts + [current]:
        words = re.findall(r"[A-Za-z_]\w*(?:::\w+)*", re.split(r"=", part)[0])
        words = [w for w in words if w not in ("const", "volatile", "struct", "class")]
        if len(words) > 1:  # one word is a type without a name
            names.append(words[-1])
    return names


def check_comments(header, code, errors):
    for offset, text, _ in statements(code):
        if text.startswith(("using ", "friend ", "typedef ")) or re.search(
            r"=\s*(delete|default)\s*$", text
        ):
            continue
        match = function_of(text)
        if not match:
            continue
        names = parameter_names(text, match.end() - 1)
        if not names:
            continue
        line = code.count("\n", 0, offset) + 1
        before = code[:offset].rstrip()
        before = re.sub(r"\n[ \t]*(public|protected|private):$", "", before).rstrip()
        comment = re.search(
            r"/\*\*(?:(?!\*/).)*\*/\Z|(?:^[ \t]*///[^\n]*\n?)+\Z", before, re.S | re.M
        )
        if not comment:
            if not re.search(r"\boverride\b", text):
                errors.append(f"{header}:{line}: {match.group(1)}: no Doxygen comment")
            continue
        documented = set(
            re.findall(r"[@\\]param(?:\[[^\]]*\])?\s+(\w+)", comment.group())
        )
        for name in names:
            if name not in documented:
                errors.append(
                    f"{header}:{line}: {match.group(1)}: missing @param {name}"
                )


def check_order(header, source, errors):
    declared = {}
    for _, text, klass in statements(header.read_text(encoding="utf-8")):
        match = function_of(text)
        if klass and match and not re.search(r"=\s*(delete|default|0)\s*$", text):
            names = declared.setdefault(klass, [])
            names.append(match.group(1))

    code = source.read_text(encoding="utf-8")
    last = {}  # class -> (index of the last definition, its name)
    for offset, text, _ in statements(code):
        match = re.search(r"\b(\w+)(?:<[^>]*>)?::(~?\w+|operator\s*[^\s(]+)\s*\(", text)
        if not match or match.group(2) not in declared.get(match.group(1), []):
            continue
        klass, name = match.groups()
        indices = [i for i, n in enumerate(declared[klass]) if n == name]
        previous, previous_name = last.get(klass, (-1, ""))
        later = [i for i in indices if i >= previous]  # overloads share a name
        if not later:
            line = code.count("\n", 0, offset) + 1
            errors.append(
                f"{source}:{line}: {klass}::{name} must come before {previous_name} (order in {header.name})"
            )
            continue
        last[klass] = (later[0], name)


def main(roots):
    errors = []
    for header in sorted(h for root in roots for h in Path(root).rglob("*.h")):
        check_comments(header, header.read_text(encoding="utf-8"), errors)
        source = header.with_suffix(".cpp")
        if source.exists():
            check_order(header, source, errors)
    print("\n".join(errors))
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:] or ["src"]))
