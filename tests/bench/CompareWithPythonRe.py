"""Compares algex with Python's re on ordinary searches: one call per short line, then finditer on a large text.

    make python && PYTHONPATH=.build/linux/python python3 tests/bench/CompareWithPythonRe.py
"""

import random
import re
import time

import algex

PATTERNS = [
    ("literal", r"hello"),
    ("digits", r"\d+"),
    ("email", r"\w+@\w+\.com"),
    ("alternation", r"apple|banana|cherry"),
    ("captures", r"(\w+) (\w+)"),
    ("lazy", r"a.*?b"),
    ("backreference", r"(\w)\1"),
    ("lookahead", r"\w+(?=@)"),
    ("word suffix", r"[a-z]+ing\b"),
    ("ignoring case", r"(?i)HELLO"),
]


def sample_lines(count):
    generator = random.Random(7)
    words = ["".join(generator.choice("abcdefghijklmnopqrstuvwxyz") for _ in range(generator.randint(2, 10))) for _ in range(20000)]
    lines = []
    for index in range(count):
        line = " ".join(generator.choice(words) for _ in range(generator.randint(4, 12)))
        if index % 9 == 0:
            line += f" user{index}@example.com"
        if index % 501 == 0:
            line += " hello world"
        lines.append(line)
    return lines


def best_time(work, repeat=3):
    best, result = float("inf"), None
    for _ in range(repeat):
        start = time.perf_counter()
        result = work()
        best = min(best, time.perf_counter() - start)
    return best, result


def main():
    lines = sample_lines(60000)
    text = "\n".join(lines)
    print(f"{len(lines)} lines, {len(text) / 1e6:.1f} MB; times in ms, ratio = algex / re (below 1: algex is faster)\n")
    print(f"{'pattern':16} {'search per line':>26} {'finditer on the text':>30}")
    print(f"{'':16} {'re':>8} {'algex':>8} {'ratio':>8} {'re':>10} {'algex':>9} {'ratio':>8}")
    for name, source in PATTERNS:
        standard, ours = re.compile(source), algex.compile(source)
        line_re, found_re = best_time(lambda: sum(1 for line in lines if standard.search(line)))
        line_algex, found_algex = best_time(lambda: sum(1 for line in lines if ours.search(line)))
        text_re, all_re = best_time(lambda: sum(1 for _ in standard.finditer(text)))
        text_algex, all_algex = best_time(lambda: sum(1 for _ in ours.finditer(text)))
        agreement = "" if (found_re, all_re) == (found_algex, all_algex) else "  (results differ)"
        print(f"{name:16} {line_re * 1e3:8.1f} {line_algex * 1e3:8.1f} {line_algex / line_re:8.2f} "
              f"{text_re * 1e3:10.1f} {text_algex * 1e3:9.1f} {text_algex / text_re:8.2f}{agreement}")


main()
