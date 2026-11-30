#!/usr/bin/env python3
"""Checks the Studio's Spanish table (pc/studio/strings_es.cpp) against the texts the code asks for.

Every tr("..."), trf("..."), trId("..."), winId("...") and TR_NOOP("...") literal in pc/studio/*.cpp must have a Spanish
entry, and an entry must keep the printf specifiers of its English text in the same order. Prints the keys that are missing
and the entries nothing uses. Exit code 0 when nothing is missing and no specifier differs.

Usage: python3 pc/studio/tools/check_strings.py [pc/studio]
"""
import glob
import os
import re
import sys

STRING = r'"(?:[^"\\]|\\.)*"'
CALL = re.compile(r'(?<![A-Za-z0-9_])(tr|trf|trId|winId|TR_NOOP)\s*\(\s*((?:' + STRING + r'\s*)+)')
ENTRY = re.compile(r'\{\s*((?:' + STRING + r'\s*)+),\s*((?:' + STRING + r'\s*)+)\}')
ESCAPES = {'n': '\n', 't': '\t', '"': '"', '\\': '\\', "'": "'", '0': '\0'}


def unescape(body):
    out, i = [], 0
    while i < len(body):
        c = body[i]
        if c == '\\' and i + 1 < len(body):
            n = body[i + 1]
            if n == 'x':  # \xE2\x80\x94: bytes of UTF-8
                j = i + 2
                while j < len(body) and body[j] in '0123456789abcdefABCDEF':
                    j += 1
                out.append(bytes([int(body[i + 2:j], 16)]))
                i = j
                continue
            out.append(ESCAPES.get(n, n))
            i += 2
        else:
            out.append(c)
            i += 1
    # mix of str and bytes: encode everything as UTF-8 bytes, then decode
    return b''.join(p if isinstance(p, bytes) else p.encode('utf-8') for p in out).decode('utf-8', 'replace')


def join(literals):
    return ''.join(unescape(m[1:-1]) for m in re.findall(STRING, literals))


def specifiers(text):
    out = []
    for m in re.finditer(r'%(?:%|[-+ #0]*[0-9*]*(?:\.[0-9*]+)?(?:hh|h|ll|l|L|q|j|z|t)?([diouxXeEfFgGaAcspn]))', text):
        if m.group(1):
            out.append('d' if m.group(1) == 'i' else m.group(1))
    return out


def main():
    root = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
    keys = {}
    for path in sorted(glob.glob(os.path.join(root, '*.cpp'))):
        name = os.path.basename(path)
        if name in ('strings_es.cpp', 'i18n.cpp') or name.startswith('smoke_'):
            continue
        text = open(path, encoding='utf-8').read()
        text = re.sub(r'^\s*//.*$', '', text, flags=re.M)
        for m in CALL.finditer(text):
            key = join(m.group(2))
            if m.group(1) == 'trId':
                key = key.split('##')[0]
            keys.setdefault(key, name)
    table = {}
    src = open(os.path.join(root, 'strings_es.cpp'), encoding='utf-8').read()
    for m in ENTRY.finditer(src):
        table[join(m.group(1))] = join(m.group(2))
    missing = sorted(k for k in keys if k and k not in table)
    unused = sorted(k for k in table if k not in keys)
    bad = [(k, v) for k, v in table.items() if specifiers(k) != specifiers(v)]
    for k in missing:
        print('missing (%s): %r' % (keys[k], k))
    for k, v in bad:
        print('specifiers differ: %r / %r' % (k, v))
    for k in unused:
        print('unused entry: %r' % k)
    print('studio strings: %d keys, %d Spanish entries, %d missing, %d specifier problems, %d unused' %
          (len(keys), len(table), len(missing), len(bad), len(unused)))
    return 1 if missing or bad else 0


if __name__ == '__main__':
    sys.exit(main())
