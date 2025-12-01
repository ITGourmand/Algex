import re
from typing import List, Tuple, Dict, Union

Segment = Union[Tuple[str, str], Tuple[str, str, str]]

class Algex:
    def __init__(self, pattern: str, condition: str):
        self.pattern = pattern
        self.condition = condition
        self.segments = self._parse_pattern(pattern)

    def _parse_pattern(self, pattern: str) -> List[Segment]:
        token_regex = re.compile(r'\((.*?)\)\{(\w+)\}|(\w)\{(\w+)\}')
        segments = []
        last = 0
        for m in token_regex.finditer(pattern):
            if m.start() > last:
                fixed = pattern[last:m.start()]
                if fixed:
                    segments.append(("fixed", fixed))
            if m.group(1):
                segments.append(("group", m.group(1), m.group(2)))
            else:
                segments.append(("letter", m.group(3), m.group(4)))
            last = m.end()
        if last < len(pattern):
            fixed = pattern[last:]
            if fixed:
                segments.append(("fixed", fixed))
        return segments

    def match(self, s: str) -> bool:
        memo = {}
        return self._backtrack(0, 0, {}, s, memo)

    def _backtrack(self, i_seg: int, pos: int, vars_dict: Dict[str, int], s: str, memo: Dict) -> bool:
        key = (i_seg, pos, tuple(sorted(vars_dict.items())))
        if key in memo:
            return memo[key]

        if i_seg == len(self.segments):
            if pos == len(s):
                try:
                    result = eval(self.condition, {}, vars_dict)
                except:
                    result = False
                memo[key] = result
                return result
            memo[key] = False
            return False

        seg = self.segments[i_seg]

        if seg[0] == "fixed":
            if s.startswith(seg[1], pos):
                result = self._backtrack(i_seg + 1, pos + len(seg[1]), vars_dict, s, memo)
            else:
                result = False

        elif seg[0] == "letter":
            letter, var = seg[1], seg[2]
            max_len = 0
            while pos + max_len < len(s) and s[pos + max_len] == letter:
                max_len += 1
            result = False
            for count in range(max_len + 1):
                old_val = vars_dict.get(var, None)
                vars_dict[var] = count
                if self._backtrack(i_seg + 1, pos + count, vars_dict, s, memo):
                    result = True
                    break
                if old_val is None:
                    del vars_dict[var]
                else:
                    vars_dict[var] = old_val

        elif seg[0] == "group":
            group_pattern, var = seg[1], seg[2]
            max_repeats = (len(s) - pos) // len(group_pattern)
            result = False
            for repeat in range(max_repeats + 1):
                success = True
                start = pos
                for _ in range(repeat):
                    sub_s = s[start:start + len(group_pattern)]
                    if not Algex(group_pattern, "True").match(sub_s):
                        success = False
                        break
                    start += len(group_pattern)
                if success:
                    old_val = vars_dict.get(var, None)
                    vars_dict[var] = repeat
                    if self._backtrack(i_seg + 1, start, vars_dict, s, memo):
                        result = True
                        break
                    if old_val is None:
                        del vars_dict[var]
                    else:
                        vars_dict[var] = old_val

        memo[key] = result
        return result


# --- Tests ---
tests = [
    ("aaaaaa", "a{n}b{m}a{p}", "p==n+m"),
    ("aaabcbcbc", "a{n}(bc){k}", "k>=n"),
    ("aaabbbaaaaaa", "a{n}b{m}a{p}", "p==n+m"),
    ("aaabbbaaaa", "a{n}b{m}a{p}", "p==n+1"),
    ("aaabb", "a{n}b{m}", "n>=m"),
    ("aaa", "a{n}", "n==3"),
    ("aaabbb", "a{n}b{m}", "n==m"),
    ("ababab", "(ab){n}", "n%2 == 0 or True"),
    ("aabb", "a{n}b{m}", "n!=m")
    # WIP
    # ("aaaabcbcaaaabcbcaaa", "(a{n}(bc){i}a{p}){u}", "p!=n and i==2 and u<=2"),
    # ("aaaabcbcaaaaabcbcaaa", "(a{n}(bc){i}a{p}){u}", "p!=n and i==2 and u<=2"),
]

for i, (s, pat, cond) in enumerate(tests, 1):
    print(f"Test {i}:", Algex(pat, cond).match(s))
