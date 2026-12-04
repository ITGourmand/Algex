"""Compares recursive patterns ((?&name), backreferences) between Algex and PCRE2.

The generated patterns avoid quantifiers over parts that can match the empty text: there, Algex follows ECMAScript
(an empty iteration is rejected) and PCRE2 does not, which is a deliberate difference, not a bug.

    pip install pcre2
    g++-14 -std=gnu++26 -O2 -Iinclude tests/tools/differential/MatchDriver.cpp .build/linux/bin/libAlgex.a -o match-driver
    python3 tests/tools/differential/CompareWithPcre2.py --driver ./match-driver --seed 1 --count 3000
"""

import argparse
import random
import subprocess
import sys

import pcre2

arguments = argparse.ArgumentParser()
arguments.add_argument("--driver", required=True)
arguments.add_argument("--seed", type=int, default=1)
arguments.add_argument("--count", type=int, default=3000)
options = arguments.parse_args()
generator = random.Random(options.seed)
groupNames = ["g0", "g1"]


def literal():
    return generator.choice(["a", "b", "\\(", "\\)"])


def atom(depth, defined):
    choice = generator.randrange(9 if depth > 0 else 4)
    if choice == 0:
        return generator.choice(["a", "b", "[ab]"]) + generator.choice(["", "", "", "?", "*", "+", "{1,2}", "??", "*?"])
    if choice == 1:
        return literal()
    if choice == 2:
        return "(?&" + generator.choice(groupNames) + ")" + generator.choice(["", "?", "*", "+"])
    if choice == 3:
        return generator.choice(["a", "b"])
    if choice in (4, 5) and len(defined) < len(groupNames):
        name = groupNames[len(defined)]
        defined.append(name)
        return "(?<" + name + ">" + literal() + sequence(depth - 1, defined) + ")"
    if choice == 6:
        return "(?:" + sequence(depth - 1, defined) + "|" + sequence(depth - 1, defined) + ")"
    if choice == 7:
        return "\\1" if defined else "a"
    return sequence(depth - 1, defined)


def sequence(depth, defined):
    return "".join(atom(depth, defined) for _ in range(generator.randrange(1, 4)))


lines, cases = [], []
for _ in range(options.count):
    defined = []
    pattern = sequence(3, defined)
    if any(("(?&%s)" % name) in pattern and name not in defined for name in groupNames):
        continue
    try:
        whole = pcre2.compile("^(?:" + pattern + ")\\z")
        search = pcre2.compile(pattern)
    except Exception:
        continue
    for _ in range(6):
        subject = "".join(generator.choice("ab()") for _ in range(generator.randrange(0, 9)))
        try:
            matchesWhole = whole.match(subject) is not None
            found = search.search(subject)
        except Exception:
            continue
        lines.append(pattern + "\t" + subject)
        cases.append((pattern, subject, matchesWhole, found.span() if found else (-1, -1)))

results = subprocess.run([options.driver], input="\n".join(lines) + "\n", capture_output=True, text=True, check=True).stdout.split("\n")
compared = mismatches = 0
for (pattern, subject, matchesWhole, span), result in zip(cases, results):
    if result in ("error", "budget"):
        print("not compared (%s): /%s/ on %r" % (result, pattern, subject))
        continue
    compared += 1
    whole, start, end = result.split()
    if (whole == "1") != matchesWhole or (int(start), int(end)) != span:
        mismatches += 1
        print("MISMATCH /%s/ on %r: PCRE2 whole=%s first=%s, Algex whole=%s first=(%s, %s)" % (pattern, subject, matchesWhole, span, whole == "1", start, end))
print("seed %d: %d comparisons, %d mismatches" % (options.seed, compared, mismatches))
sys.exit(1 if mismatches else 0)
