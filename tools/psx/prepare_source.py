#!/usr/bin/env python3
"""prepare_source.py: write the PS1 build's copy of the decompilation's C.

The PS1 port compiles the game's C with the PC port's TARGET_PC code, which already does what a non-N64 machine needs:
little-endian reads of the ROM's data, the heap, the overlays and the frame hand-off as port functions. Its record
layouts hold real pointers, so they are correct on any CPU, but many checks in the decompilation compare a layout with
the numbers it has on a 64-bit PC ("the display record is 0x50 bytes on a 64-bit PC"). The PS1 is a 32-bit machine, so
those numbers do not hold there.

This script copies include/ and src/ of the decompilation into the build folder and changes only those checks: every
_Static_assert whose message names a 64-bit PC is kept on a 64-bit machine and skipped on a 32-bit one:

    _Static_assert(X, "... 64-bit PC ...")  ->  _Static_assert(__SIZEOF_POINTER__ != 8 || (X), "... 64-bit PC ...")

Checks that compare one layout with another ("El must follow common.h's Nw2MenuEl") hold on every CPU and stay as they
are; they find the views whose padding was written for 64-bit pointers.

Then it applies the patches in cmake/patches/source-psx (if any), which make the remaining PS1 changes.

Usage: prepare_source.py <decomp dir> <output dir> [<patch dir>]
A file is rewritten only when its content changes, so a rebuild recompiles only what changed.
"""
import os
import subprocess
import sys


def find_call_end(text, start):
    """Index just past the ')' that closes the '(' at text[start], skipping strings, chars and comments."""
    depth = 0
    i = start
    n = len(text)
    while i < n:
        c = text[i]
        if c == '"' or c == "'":
            q = c
            i += 1
            while i < n and text[i] != q:
                i += 2 if text[i] == '\\' else 1
        elif text.startswith('/*', i):
            i = text.index('*/', i) + 1
        elif text.startswith('//', i):
            i = text.index('\n', i)
        elif c == '(':
            depth += 1
        elif c == ')':
            depth -= 1
            if depth == 0:
                return i + 1
        i += 1
    raise ValueError('unbalanced _Static_assert')


def split_last_arg(body):
    """Split 'cond, "msg"' at the comma before the message string (the last top-level comma)."""
    depth = 0
    last = -1
    i = 0
    while i < len(body):
        c = body[i]
        if c == '"' or c == "'":
            q = c
            i += 1
            while body[i] != q:
                i += 2 if body[i] == '\\' else 1
        elif c in '([{':
            depth += 1
        elif c in ')]}':
            depth -= 1
        elif c == ',' and depth == 0:
            last = i
        i += 1
    return body[:last], body[last + 1:]


def relax_64bit_asserts(text):
    out = []
    pos = 0
    count = 0
    key = '_Static_assert('
    while True:
        i = text.find(key, pos)
        if i < 0:
            break
        open_paren = i + len(key) - 1
        end = find_call_end(text, open_paren)
        body = text[open_paren + 1:end - 1]
        cond, msg = split_last_arg(body)
        out.append(text[pos:i])
        if '64-bit' in msg:
            out.append('_Static_assert(__SIZEOF_POINTER__ != 8 || (%s),%s)' % (cond.strip(), msg))
            count += 1
        else:
            out.append(text[i:end])
        pos = end
    out.append(text[pos:])
    return ''.join(out), count


def write_if_changed(path, data):
    try:
        with open(path, 'rb') as f:
            if f.read() == data:
                return
    except FileNotFoundError:
        pass
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'wb') as f:
        f.write(data)


def main():
    if len(sys.argv) not in (3, 4):
        sys.exit(__doc__)
    src_root, out_root = sys.argv[1], sys.argv[2]
    patch_dir = sys.argv[3] if len(sys.argv) == 4 else None
    staged = {}
    relaxed = 0
    for top in ('include', 'src'):
        for dirpath, _, files in os.walk(os.path.join(src_root, top)):
            for name in files:
                if not name.endswith(('.c', '.h')):
                    continue
                path = os.path.join(dirpath, name)
                rel = os.path.relpath(path, src_root)
                with open(path, encoding='utf-8') as f:
                    text = f.read()
                text, n = relax_64bit_asserts(text)
                relaxed += n
                staged[rel] = text
    # Patches apply to the staged text in a scratch tree, so a patch sees the relaxed checks.
    if patch_dir and os.path.isdir(patch_dir):
        patches = sorted(p for p in os.listdir(patch_dir) if p.endswith('.patch'))
    else:
        patches = []
    if patches:
        import tempfile
        with tempfile.TemporaryDirectory() as tmp:
            for rel, text in staged.items():
                p = os.path.join(tmp, rel)
                os.makedirs(os.path.dirname(p), exist_ok=True)
                with open(p, 'w', encoding='utf-8') as f:
                    f.write(text)
            for patch in patches:
                r = subprocess.run(['patch', '-p1', '-s', '--no-backup-if-mismatch', '-d', tmp,
                                    '-i', os.path.abspath(os.path.join(patch_dir, patch))],
                                   capture_output=True, text=True)
                if r.returncode != 0:
                    sys.exit('prepare_source.py: %s does not apply:\n%s%s' % (patch, r.stdout, r.stderr))
            for rel in staged:
                with open(os.path.join(tmp, rel), encoding='utf-8') as f:
                    staged[rel] = f.read()
            # A patch may add files.
            for dirpath, _, files in os.walk(tmp):
                for name in files:
                    rel = os.path.relpath(os.path.join(dirpath, name), tmp)
                    if rel not in staged:
                        with open(os.path.join(dirpath, name), encoding='utf-8') as f:
                            staged[rel] = f.read()
    for rel, text in staged.items():
        write_if_changed(os.path.join(out_root, rel), text.encode('utf-8'))
    print('prepare_source.py: %d files, %d checks of 64-bit layouts relaxed, %d patches' %
          (len(staged), relaxed, len(patches)))


if __name__ == '__main__':
    main()
