#!/usr/bin/env python3
# Casa (06/12/2026): checks that C/C++/Kotlin/Java files differ from a git
# revision only inside comments. Used when comments are translated, so code,
# strings and preprocessor lines can never change by mistake.
#
#   python3 tools/so_comentarios.py [--rev HEAD] [files...]
#   python3 tools/so_comentarios.py --pt [files...]   # Portuguese comment lines per file
#
# With no files it checks every modified tracked file with a known extension.
import re
import subprocess
import sys

EXT = ('.c', '.h', '.inc', '.cpp', '.kt', '.java', '.m', '.mm')


def tokens(src):
    """Code with comments removed: whitespace collapsed outside literals,
    end of preprocessor lines kept as a marker."""
    out = []
    i, n = 0, len(src)
    linha_pp = False   # inside a preprocessor directive
    inicio = True      # only whitespace since the last newline
    buf = []

    def flush():
        if buf:
            out.append(''.join(buf))
            buf.clear()

    while i < n:
        ch = src[i]
        if ch == '/' and i + 1 < n and src[i + 1] == '/':
            j = src.find('\n', i)
            i = n if j < 0 else j
            continue
        if ch == '/' and i + 1 < n and src[i + 1] == '*':
            j = src.find('*/', i + 2)
            i = n if j < 0 else j + 2
            flush()
            continue
        if ch in '"\'':
            # raw Kotlin/Java text blocks and plain literals
            if src.startswith('"""', i):
                j = src.find('"""', i + 3)
                j = n if j < 0 else j + 3
            else:
                j = i + 1
                while j < n and src[j] != ch:
                    if src[j] == '\\':
                        j += 1
                    elif src[j] == '\n':
                        break
                    j += 1
                j += 1
            flush()
            out.append(src[i:j])
            i = j
            inicio = False
            continue
        if ch == '\\' and i + 1 < n and src[i + 1] == '\n':
            i += 2
            continue
        if ch == '\n':
            flush()
            if linha_pp:
                out.append('<EOL>')
                linha_pp = False
            inicio = True
            i += 1
            continue
        if ch in ' \t\r\f\v':
            flush()
            i += 1
            continue
        if ch == '#' and inicio:
            linha_pp = True
        inicio = False
        buf.append(ch)
        i += 1
    flush()
    return out


def git_show(rev, path):
    r = subprocess.run(['git', 'show', f'{rev}:{path}'], capture_output=True)
    if r.returncode:
        return None
    return r.stdout.decode('utf-8', 'replace')


PT = re.compile(r'\b(n[aã]o|est[aá]|tamb[eé]m|quando|ent[aã]o|porque|isso|esse|essa|aqui|fileira|t[ií]tulo|usu[aá]rio|tela|j[aá]|s[oó]|depois|antes|mesmo|ainda|cada|pela|pelo|nenhum|sem|uma|fica|vai|precisa|enquanto|ilha|padr[aã]o|aparelho)\b', re.I)


def linhas_comentario(src):
    for m in re.finditer(r'//[^\n]*|/\*.*?\*/', src, re.S):
        for l in m.group(0).split('\n'):
            yield l


def main(argv):
    rev = 'HEAD'
    pt = False
    files = []
    it = iter(argv)
    for a in it:
        if a == '--rev':
            rev = next(it)
        elif a == '--pt':
            pt = True
        else:
            files.append(a)
    if not files:
        r = subprocess.run(['git', 'diff', '--name-only', rev], capture_output=True, text=True)
        files = [f for f in r.stdout.split() if f.endswith(EXT)]
    if pt:
        tot = 0
        res = []
        for f in files:
            try:
                s = open(f, encoding='utf-8', errors='replace').read()
            except OSError:
                continue
            k = sum(1 for l in linhas_comentario(s) if len(PT.findall(l)) >= 2)
            if k:
                res.append((k, f))
                tot += k
        for k, f in sorted(res, reverse=True):
            print(f'{k:6d} {f}')
        print(f'{tot:6d} total')
        return 0
    bad = 0
    for f in files:
        old = git_show(rev, f)
        if old is None:
            print(f'new   {f}')
            continue
        new = open(f, encoding='utf-8', errors='replace').read()
        a, b = tokens(old), tokens(new)
        if a != b:
            bad += 1
            k = next((i for i, (x, y) in enumerate(zip(a, b)) if x != y), min(len(a), len(b)))
            print(f'CODE  {f}: {" ".join(a[max(0, k - 4):k + 4])!r} -> {" ".join(b[max(0, k - 4):k + 4])!r}')
        else:
            print(f'ok    {f}')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
