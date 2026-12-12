#!/usr/bin/env python3
# Casa (06/12/2026): extract Portuguese comments of a source file to a plain
# text list, and put the translated list back. Only comments are touched; run
# tools/so_comentarios.py afterwards to prove the code did not change.
#
#   python3 tools/comentarios_io.py extract src/home.c > /tmp/home.txt
#   (translate the text under each "@@" header, keep the headers)
#   python3 tools/comentarios_io.py apply src/home.c /tmp/home.txt
#
# Unit kinds in the header "@@ <id> <kind> <line>":
#   run    consecutive full-line // comments; write any number of lines, each
#          becomes "// <text>" with the original indentation (empty line = "//")
#   tail   a // comment after code; one line only
#   block  a /* */ comment, raw: must start with /* and end with */
import re
import sys

PT = re.compile(r'\b(n[aã]o|est[aá]|tamb[eé]m|quando|ent[aã]o|porque|isso|esse|essa|este|esta|aqui|fileira|t[ií]tulo|usu[aá]rio|tela|j[aá]|s[oó]|depois|antes|mesmo|ainda|cada|pela|pelo|pelos|nenhum|sem|uma|um|fica|vai|precisa|enquanto|ilha|padr[aã]o|aparelho|para|com|que|do|da|dos|das|no|na|nos|nas|ao|se|ou|mas|como|mais|menos|quem|onde|tudo|nada|sempre|nunca|volta|voltar|abre|fecha|mostra|guarda|chama|pega|faz|deve|pode|tem|ser|foi|sao|são|é)\b', re.I)
ACENTO = re.compile(r'ção|ções|ões|ã|õ|ç|ê|á|é|í|ó|ú|â|ô', re.I)
EN = re.compile(r'\b(the|and|when|with|this|that|is|are|not|from|for|only|but|it|of|to|on|in|be|was|we|so|if)\b', re.I)


def portugues(texto):
    pt = len(PT.findall(texto)) + 2 * len(ACENTO.findall(texto))
    en = len(EN.findall(texto))
    return pt >= 2 and pt > en


def unidades(src):
    """Yields (kind, start, end, text) for every comment, in order."""
    i, n = 0, len(src)
    while i < n:
        ch = src[i]
        if ch in '"\'':
            j = i + 1
            while j < n and src[j] != ch and src[j] != '\n':
                j += 2 if src[j] == '\\' else 1
            i = j + 1
            continue
        if src.startswith('/*', i):
            j = src.find('*/', i + 2)
            j = n if j < 0 else j + 2
            yield ('block', i, j, src[i:j])
            i = j
            continue
        if src.startswith('//', i):
            j = src.find('\n', i)
            j = n if j < 0 else j
            ini = src.rfind('\n', 0, i) + 1
            yield ('line', i, j, src[i:j], src[ini:i].strip() == '')
            i = j
            continue
        i += 1


def agrupar(src):
    """Groups consecutive full-line // comments into runs."""
    out = []
    for u in unidades(src):
        if u[0] == 'block':
            out.append(['block', u[1], u[2], [u[3]]])
            continue
        _, a, b, txt, sozinha = u
        corpo = txt[2:]
        if corpo.startswith(' '):
            corpo = corpo[1:]
        if sozinha:
            ant = out[-1] if out else None
            if ant and ant[0] == 'run' and src[ant[2]:a].count('\n') == 1 and src[ant[2]:a].strip() == '':
                ant[2] = b
                ant[3].append(corpo)
                continue
            out.append(['run', a, b, [corpo]])
        else:
            out.append(['tail', a, b, [corpo]])
    return out


def extrair(path):
    src = open(path, encoding='utf-8').read()
    for k, (kind, a, b, linhas) in enumerate(agrupar(src)):
        texto = '\n'.join(linhas)
        if not portugues(texto):
            continue
        if kind == 'block' and len(texto) > 4000:
            continue  # license headers and the like
        print(f'@@ {k} {kind} {src.count(chr(10), 0, a) + 1}')
        print(texto)


def aplicar(path, lista):
    src = open(path, encoding='utf-8').read()
    unid = agrupar(src)
    trad = {}
    atual = None
    for linha in open(lista, encoding='utf-8').read().split('\n'):
        m = re.match(r'^@@ (\d+) (run|tail|block)\b', linha)
        if m:
            atual = int(m.group(1))
            trad[atual] = (m.group(2), [])
        elif atual is not None:
            trad[atual][1].append(linha)
    for k in trad:
        while trad[k][1] and trad[k][1][-1] == '':
            trad[k][1].pop()
    erros = 0
    novo = []
    pos = 0
    for k, (kind, a, b, _) in enumerate(unid):
        if k not in trad:
            continue
        kk, linhas = trad[k]
        if kk != kind or not linhas:
            print(f'{path}: unit {k} kind {kk} != {kind} or empty', file=sys.stderr)
            erros += 1
            continue
        if kind == 'tail':
            if len(linhas) != 1:
                print(f'{path}: unit {k} tail must be one line', file=sys.stderr)
                erros += 1
                continue
            rep = '// ' + linhas[0].strip()
        elif kind == 'block':
            rep = '\n'.join(linhas)
            if not (rep.startswith('/*') and rep.endswith('*/')) or '*/' in rep[2:-2]:
                print(f'{path}: unit {k} block must start with /* and end with */', file=sys.stderr)
                erros += 1
                continue
        else:
            ini = src.rfind('\n', 0, a) + 1
            ind = src[ini:a]
            rep = ('\n' + ind).join(('// ' + l.rstrip()) if l.strip() else '//' for l in linhas)
        novo.append(src[pos:a])
        novo.append(rep)
        pos = b
    novo.append(src[pos:])
    if erros:
        print(f'{path}: {erros} errors, file not written', file=sys.stderr)
        return 1
    open(path, 'w', encoding='utf-8').write(''.join(novo))
    print(f'{path}: {len(trad)} comments applied')
    return 0


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'extract':
        extrair(sys.argv[2])
    elif len(sys.argv) >= 4 and sys.argv[1] == 'apply':
        sys.exit(aplicar(sys.argv[2], sys.argv[3]))
    else:
        print(__doc__ or 'usage: extract FILE | apply FILE LIST')
        sys.exit(2)
