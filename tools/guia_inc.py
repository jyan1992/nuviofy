#!/usr/bin/env python3
"""Gera src/ajustes_ux_guia_dados.inc a partir de design/guia-de-uso/guia.json.

Casa (2026-12-15): the usage guide was rewritten for Nuviofy. Everything an
entry needs now lives in the JSON (the old ALVO/TELA/EXEMPLO/VISUAL tables of
this script described Legacy's 104 entries and are gone):

    caps      id, t (title), ic (Lucide icon), sub (one sentence, shown in the
              list header and in the inspector of the chapter)
    entradas  id, cap, t, ic, novo, txt, onde, prova and optionally
              alvo    the Settings option "Abrir em Ajustes" focuses (AJ_*)
              tela    the screen the button opens (GT_*)
              exemplo the demo scene of "Ver exemplo" (GX_*)
              visual  the inspector picture (GV_*); without it the inspector
                      shows the preview of the alvo, below the text

    python3 tools/guia_inc.py

i18n: every text goes through i18n() when drawn; the keys are the Portuguese
of the JSON. "onde" alternatives are separated by " | " and the pieces by
" › "; each piece is a key (mostly existing Settings names).
"""
import json, pathlib

RAIZ = pathlib.Path(__file__).resolve().parent.parent
JSON = RAIZ / "design" / "guia-de-uso" / "guia.json"
SAIDA = RAIZ / "src" / "ajustes_ux_guia_dados.inc"
ICONES = RAIZ / "deploy" / "app" / "art" / "icones"

TELAS = {"GT_NADA", "GT_GUIA_TV", "GT_BIBLIOTECA", "GT_AGENDA", "GT_EXPLORAR", "GT_PERFIL"}
EXEMPLOS = {"GX_NADA", "GX_N180_FONTES", "GX_N180_ILHA", "GX_N170_ILHA", "GX_N170_SPOT"}
VISUAIS = {"GV_NADA", "GV_GUIA", "GV_LAYOUTS", "GV_FILEIRAS", "GV_FONTES", "GV_ILHA", "GV_ASS",
           "GV_VIDRO", "GV_N170_SPOT", "GV_N170_ILHA"}


def c(s):
    return '"' + s.replace("\\", "\\\\").replace('"', '\\"') + '"'


def icone(nome):
    assert (ICONES / ("aj_" + nome + ".png")).exists(), "icone ausente: aj_%s.png" % nome
    return c("aj_" + nome)


def main():
    g = json.loads(JSON.read_text(encoding="utf-8"))
    caps = g["caps"]
    ids = [k["id"] for k in caps]
    ent = g["entradas"]
    # ajustes_ux_secoes.inc reads GUIA_CAPS[0..5]; the "Algum problema?" card opens
    # the chapter whose icon is aj_life-buoy (guiaIrCapitulo).
    assert len(caps) >= 6, len(caps)
    assert any(k["ic"] == "life-buoy" for k in caps), "falta o capitulo aj_life-buoy"
    assert len(set(e["id"] for e in ent)) == len(ent), "ids repetidos"
    out = ["// GERADO por tools/guia_inc.py a partir de design/guia-de-uso/guia.json.",
           "// NAO EDITE A MAO: mude o JSON e rode de novo.",
           "static const GuiaCap GUIA_CAPS[] = {"]
    for k in caps:
        out.append("  { %s, %s, %s }," % (c(k["t"]), icone(k["ic"]), c(k["sub"])))
    out.append("};")
    out.append("static const GuiaEnt GUIA_ENT[] = {")
    for e in ent:
        assert e["cap"] in ids, e["id"]
        alvo = e.get("alvo") or "-1"
        tela = e.get("tela") or "GT_NADA"
        ex = e.get("exemplo") or "GX_NADA"
        vis = e.get("visual") or "GV_NADA"
        assert alvo == "-1" or alvo.startswith("AJ_"), e["id"]
        assert tela in TELAS and ex in EXEMPLOS and vis in VISUAIS, e["id"]
        trilhas = [[p.strip() for p in t.split(" › ")] for t in e["onde"].split(" | ")]
        onde = " | ".join(" › ".join(t) for t in trilhas)
        out.append("  { %d, %s, %s, %d, %s,\n    %s,\n    %s, %s, %s, %s, %s }," % (
            ids.index(e["cap"]), c(e["t"]), icone(e["ic"]), 1 if e.get("novo") else 0,
            c(e["id"]), c(e["txt"]), c(onde), alvo, tela, ex, vis))
    out.append("};")
    out.append("#define GUIA_NCAPS %d" % len(caps))
    out.append("#define GUIA_NENT %d" % len(ent))
    out.append("")
    SAIDA.write_text("\n".join(out), encoding="utf-8")
    print("%s: %d capitulos, %d recursos, %d novos" % (SAIDA.relative_to(RAIZ), len(caps), len(ent),
          sum(1 for e in ent if e.get("novo"))))


if __name__ == "__main__":
    main()
