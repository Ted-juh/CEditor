#!/usr/bin/env python3
"""Token-sequence copy detection: our C/C++ files against reference trees.

Every reference file is tokenised (comments dropped, string and character literals kept as one
token each) and every k-gram of tokens is hashed. Each of our files is then tokenised the same way
and every token covered by a k-gram that also occurs in a reference is marked. Reported per file:
the longest run of covered tokens and which reference file it came from.

Two modes: 'raw' keeps identifiers (a verbatim copy), 'norm' turns every identifier into I and
every number into N (a copy with names changed).
"""
import os, re, sys, json, hashlib, collections

EXT = ('.c', '.cpp', '.cc', '.h', '.hpp', '.mm', '.m', '.inl')
TOKEN = re.compile(r'''
    (?P<ws>\s+)
  | (?P<lc>//[^\n]*)
  | (?P<bc>/\*.*?\*/)
  | (?P<str>"(?:\\.|[^"\\\n])*")
  | (?P<chr>'(?:\\.|[^'\\\n])*')
  | (?P<pp>\#\s*\w+)
  | (?P<id>[A-Za-z_]\w*)
  | (?P<num>\d[\w.']*)
  | (?P<op>::|->|<<=|>>=|<=|>=|==|!=|&&|\|\||\+\+|--|[-+*/%&|^!~<>=?:;,.(){}\[\]])
  | (?P<other>.)
''', re.S | re.X)

def tokens(text, norm):
    out = []
    for m in TOKEN.finditer(text):
        kind = m.lastgroup
        if kind in ('ws', 'lc', 'bc', 'other'):
            continue
        v = m.group()
        if kind == 'pp' and v.replace(' ', '') in ('#include',):
            out.append('#include'); continue
        if norm:
            if kind == 'id':
                out.append('I' if v not in KEYWORDS else v); continue
            if kind == 'num':
                out.append('N'); continue
            if kind in ('str', 'chr'):
                out.append('S'); continue
        out.append(v)
    return out

KEYWORDS = set('''alignas alignof and asm auto bool break case catch char char8_t char16_t char32_t class
const consteval constexpr constinit const_cast continue co_await co_return co_yield decltype default delete do
double dynamic_cast else enum explicit export extern false float for friend goto if inline int long mutable
namespace new noexcept not nullptr operator or private protected public register reinterpret_cast requires
return short signed sizeof static static_assert static_cast struct switch template this thread_local throw
true try typedef typeid typename union unsigned using virtual void volatile wchar_t while override final
std size_t'''.split())

def files(root):
    for d, _, names in os.walk(root):
        for n in names:
            if n.endswith(EXT):
                yield os.path.join(d, n)

def read(p):
    with open(p, 'rb') as f:
        return f.read().decode('utf-8', 'replace')

def grams(toks, k):
    for i in range(len(toks) - k + 1):
        yield i, hash('\x00'.join(toks[i:i + k]))

def main():
    mode, k = sys.argv[1], int(sys.argv[2])
    ours_root, skip = sys.argv[3], sys.argv[4]
    refs = sys.argv[5:]
    norm = mode == 'norm'
    index = {}
    for ref in refs:
        for p in files(ref):
            t = tokens(read(p), norm)
            for _, h in grams(t, k):
                index.setdefault(h, p)
    print(f'# {mode} k={k}: {len(index)} reference grams', file=sys.stderr)
    report = []
    for p in files(ours_root):
        if skip and skip in p:
            continue
        t = tokens(read(p), norm)
        covered = [False] * len(t)
        sources = collections.Counter()
        for i, h in grams(t, k):
            src = index.get(h)
            if src is not None:
                sources[src] += 1
                for j in range(i, i + k):
                    covered[j] = True
        best = run = 0
        for c in covered:
            run = run + 1 if c else 0
            best = max(best, run)
        total = sum(covered)
        if total:
            report.append({'file': p, 'tokens': len(t), 'covered': total, 'longest': best,
                           'top': sources.most_common(3)})
    report.sort(key=lambda r: -r['longest'])
    json.dump(report, sys.stdout, indent=1)

if __name__ == '__main__':
    main()
