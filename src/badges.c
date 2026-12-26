#include "badges.h"
#include "js.h"
#include "gfx.h"
#include "text.h"
#include "tex_cache.h"
#include "ajustes.h"
#include "idioma.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <stdlib.h>
static const char *ids[]={"r-4k","r-1080","r-720","r-sd","q-remux","q-bluray","q-webdl","q-webrip","q-seadex","v-dv","v-hdr10plus","v-hdr10","v-hdr","v-hlg","v-imax-enhanced","v-imax","v-sdr","a-atmos-dv","a-atmos","a-truehd-dv","a-truehd","a-dtsx","a-dtshdma","a-dtshd","a-dts","a-dd-dv","a-ddp","a-dd","c-71","c-51","co-x265","co-x264","co-av1","p-netflix","p-prime","p-appletv","p-disney","p-max","p-hulu","p-peacock","p-paramount","p-crave","p-crunchyroll"};
#define NB (sizeof ids/sizeof ids[0])
static struct {char image[700],name[64];} art[NB];
// SEARCH FOR THE BIT REMEMBERED BY THE ADDRESS OF THE TEXT. The caller passes a literal
// ("r-4k", "v-dv"...), and the Sources sheet calls this thousands of times per frame
// (grupoRes/ehHdr/nivelHdr per source, 2-3 assemblies per frame). MEASURED on the Mac
// (06/10/2026) with 201 sources, 37% of the main thread in strcmp in here. The slot
// keeps only the INDEX (one byte), and the hit is checked by the content: an address
// reused with other text, or two threads writing the same slot, only fall into the
// usual scan, never a wrong bit.
#define NB_MEMO 128
static unsigned char bitMemo[NB_MEMO];
static uint64_t bit(const char *id){
  unsigned c=(unsigned)(((uintptr_t)id>>2)%NB_MEMO), k=bitMemo[c];
  if(k<NB&&!strcmp(id,ids[k]))return UINT64_C(1)<<k;
  for(size_t i=0;i<NB;i++)if(!strcmp(id,ids[i])){bitMemo[c]=(unsigned char)i;return UINT64_C(1)<<i;}
  return 0;}
static int token(const char *s,const char *t){size_t n=strlen(t);for(const char *p=s;(p=strstr(p,t));p++)if((p==s||!isalnum((unsigned char)p[-1]))&&!isalnum((unsigned char)p[n]))return 1;return 0;}
uint64_t badges_detectar(const char *metadata) {
  char s[4096];size_t n=0;for(;metadata&&metadata[n]&&n<sizeof s-1;n++)s[n]=(char)tolower((unsigned char)metadata[n]);s[n]=0;
  uint64_t m=0;
#define HAS(t) token(s,t)
#define ADD(id) (m|=bit(id))
  int dv=HAS("dv")||HAS("dovi")||HAS("dolbyvision")||HAS("dolby vision")||HAS("dolby.vision")||HAS("dolby-vision")||HAS("dolby_vision");
  int atmos=HAS("atmos"),thd=HAS("truehd")||HAS("true-hd")||HAS("true hd");
  int ddp=HAS("ddp")||strstr(s,"ddp5")||strstr(s,"ddp7")||HAS("dd+")||HAS("eac3")||HAS("eac-3")||HAS("e-ac-3");
  int dd=HAS("ac3")||HAS("ac-3")||HAS("dd5.1")||HAS("dd2.0");
  if((HAS("4k")||HAS("2160p")||HAS("2160")||HAS("uhd"))&&!HAS("1080p")&&!HAS("720p"))ADD("r-4k");
  if(HAS("1080p")||HAS("1080i")||HAS("1080"))ADD("r-1080");
  if(HAS("720p")||HAS("720"))ADD("r-720");
  if(HAS("remux"))ADD("q-remux");else if(HAS("bluray")||HAS("blu-ray"))ADD("q-bluray");
  if(HAS("web-dl")||HAS("webdl")||HAS("web.dl")||HAS("web dl"))ADD("q-webdl");
  if(HAS("webrip")||HAS("web-rip")||HAS("web.rip"))ADD("q-webrip");
  if(HAS("seadex"))ADD("q-seadex");
  if(HAS("hdr10+")||HAS("hdr10plus")||HAS("hdr10p"))ADD("v-hdr10plus");
  else if(HAS("hdr10"))ADD("v-hdr10");else if(HAS("hlg"))ADD("v-hlg");else if(HAS("hdr"))ADD("v-hdr");
  if(HAS("imax enhanced")||HAS("imax.enhanced"))ADD("v-imax-enhanced");else if(HAS("imax"))ADD("v-imax");
  if(HAS("sdr"))ADD("v-sdr");
  if(atmos)ADD(dv?"a-atmos-dv":"a-atmos");
  else if(thd)ADD(dv?"a-truehd-dv":"a-truehd");
  else if(ddp||dd)ADD(dv?"a-dd-dv":ddp?"a-ddp":"a-dd");
  else if(dv)ADD("v-dv");
  if(HAS("dts:x")||HAS("dts-x")||HAS("dts.x"))ADD("a-dtsx");
  else if(HAS("dts-hd ma")||HAS("dts-hd.ma")||HAS("dts.hd.ma")||HAS("dts-ma"))ADD("a-dtshdma");
  else if(HAS("dts-hd")||HAS("dts.hd"))ADD("a-dtshd");else if(HAS("dts"))ADD("a-dts");
  if(HAS("7.1")||HAS("7.0"))ADD("c-71");else if(HAS("5.1")||HAS("5.0"))ADD("c-51");
  if(HAS("hevc")||HAS("x265")||HAS("h265")||HAS("h.265"))ADD("co-x265");
  if(HAS("avc")||HAS("x264")||HAS("h264")||HAS("h.264"))ADD("co-x264");if(HAS("av1"))ADD("co-av1");
  if(HAS("netflix")||HAS("nflx"))ADD("p-netflix");
  if(HAS("amzn")||HAS("amazon")||HAS("prime video")||HAS("primevideo"))ADD("p-prime");
  if(HAS("atvp")||HAS("atv+")||HAS("apple tv")||HAS("appletv"))ADD("p-appletv");
  if(HAS("dsnp")||HAS("disney"))ADD("p-disney");if(HAS("hmax")||HAS("hbo")||HAS("max"))ADD("p-max");
  if(HAS("hulu"))ADD("p-hulu");if(HAS("pcok")||HAS("peacock"))ADD("p-peacock");
  if(HAS("pmtp")||HAS("paramount"))ADD("p-paramount");if(HAS("crave"))ADD("p-crave");
  if(HAS("crunchyroll"))ADD("p-crunchyroll");
#undef HAS
#undef ADD
  return m;
}
// Providers start at p-netflix; the count comes from the name and not from a hard-coded
// 31, which broke silently when v-hlg came into the middle of the table.
uint64_t badges_bit(const char *id){return bit(id);}
uint64_t badges_provedor(const char *name){
  static uint64_t dePartida;
  if(!dePartida){uint64_t b=bit("p-netflix");dePartida=~UINT64_C(0)<<__builtin_ctzll(b);}
  return badges_detectar(name)&dePartida;
}
// HDR mark that the SOURCE announces (not what the panel activated), or -1. It replaced
// badges_fonte_hdr, which returned the phrase "Fonte HDR10+" as text.
int badges_fonte_hdr_marca(uint64_t mask) {
  if (mask & bit("v-hdr10plus")) return FMT_HDR10P;
  if (mask & bit("v-hdr10")) return FMT_HDR10;
  if (mask & bit("v-hlg")) return FMT_HLG;
  if (mask & bit("v-hdr")) return FMT_HDR;
  return -1;
}

// --- FORMAT MARK, ONE SINGLE ENTRY POINT (29/09/2026) -----------------------------
//
// Owner's request: "we will always use the logos when we refer to HDR, HDR10+,
// Dolby Vision, Dolby Atmos, etc." Before, each screen wrote the word (the sources
// sheet "Dolby Vision · Atmos", the player "Dolby Vision", "HDR10", the Settings
// "DV"/"ATMOS"), and only the sheet's badge row used the artwork.
//
// The artworks are the same as badges/: white, with the shape in the ALPHA. So the
// drawing always goes through GFX_MARCA, which tints it with the requested colour: it
// follows the focus ink, the glass and the highlight, with no new file.
static const struct { const char *id; const char *texto; } FORMATOS[FMT_N] = {
  [FMT_4K]={"r-4k","4K"},[FMT_1080]={"r-1080","1080p"},[FMT_720]={"r-720","720p"},
  // SD was not in the marks package: r-sd.webp (29/09/2026) was drawn in the same box as
  // the 4K (glyph height 119 in 194, top at 37), so the resolution row has a single body.
  // badges_detectar does NOT light it: "sd" loose in a source's name is too much noise;
  // only whoever knows the resolution (the guide, the player) asks for FMT_SD.
  [FMT_SD]={"r-sd","SD"},
  [FMT_SDR]={"v-sdr","SDR"},[FMT_HDR]={"v-hdr","HDR"},[FMT_HDR10]={"v-hdr10","HDR10"},
  [FMT_HDR10P]={"v-hdr10plus","HDR10+"},[FMT_HLG]={"v-hlg","HLG"},
  [FMT_DV]={"v-dv","Dolby Vision"},[FMT_ATMOS]={"a-atmos","Dolby Atmos"},
  [FMT_DTS]={"a-dts","DTS"},[FMT_DTSX]={"a-dtsx","DTS:X"},[FMT_DTSHD]={"a-dtshd","DTS-HD"},
  [FMT_TRUEHD]={"a-truehd","Dolby TrueHD"},[FMT_DD]={"a-dd","Dolby Digital"},
  [FMT_DDP]={"a-ddp","Dolby Digital+"},[FMT_IMAX]={"v-imax","IMAX"},
  [FMT_IMAX_ENH]={"v-imax-enhanced","IMAX Enhanced"},[FMT_AV1]={"co-av1","AV1"},
  [FMT_HEVC]={"co-x265","HEVC"},[FMT_AVC]={"co-x264","AVC"},[FMT_REMUX]={"q-remux","Remux"},
};
static int indiceFormato(FormatoMarca f) {
  if ((int)f < 0 || f >= FMT_N) return -1;
  for (size_t i = 0; i < NB; i++) if (!strcmp(ids[i], FORMATOS[f].id)) return (int)i;
  return -1;
}
int marca_resolucao(const char *nome) {
  if (!nome || !nome[0]) return -1;
  if (!strcasecmp(nome, "4K") || !strcasecmp(nome, "UHD") || !strcasecmp(nome, "2160p")) return FMT_4K;
  if (!strcasecmp(nome, "1080p") || !strcasecmp(nome, "FHD")) return FMT_1080;
  if (!strcasecmp(nome, "720p") || !strcasecmp(nome, "HD")) return FMT_720;
  if (!strcasecmp(nome, "SD")) return FMT_SD;
  return -1;
}
const char *marca_formato_nome(FormatoMarca f) {
  return ((int)f >= 0 && f < FMT_N) ? FORMATOS[f].texto : "";
}
// Width without drawing, so the caller can align right or centre. With the texture not
// yet decoded, tex_aspecto is 0 and the width falls to the guess (2.2 x height): the next
// frame corrects it, and the mark appears in the right place.
float marca_formato_largura(FormatoMarca f, float altura) {
  int i = indiceFormato(f);
  float asp;
  if (i < 0) return 0.0f;
  if (!art[i].image[0]) return (float)txt_largura(TXT_MINI, FORMATOS[f].texto);
  asp = tex_aspecto(art[i].image);
  if (asp <= 0.0f) { tex_obter_larg(art[i].image, 128); asp = 2.2f; }
  { float w = altura * asp; return w > altura * 4.6f ? altura * 4.6f : w; }
}
float marca_formato(FormatoMarca f, float x, float y, float altura,
                    float r, float g, float b, float a) {
  int i = indiceFormato(f);
  GLuint t;
  float asp;
  if (i < 0) return 0.0f;
  if (art[i].image[0]) {
    // Decodes at the width of use: 128 covers the row marks, and the wide ones (DTS-HD at a
    // 44 px box goes past 180) need 256 so they do not blur.
    float w = altura * 4.6f;
    t = tex_obter_larg(art[i].image, altura * 4.16f > 128.0f ? 256.0f : 128.0f);
    asp = tex_aspecto(art[i].image);
    if (t && asp > 0.0f) {
      w = altura * asp;
      if (w > altura * 4.6f) w = altura * 4.6f;
      gfx_rect((GfxRect){ x, y + (altura - w / asp) * 0.5f, w, w / asp }, t,
               GFX_MARCA, 0, 0, 0, 0, r, g, b, a);
      return w;
    }
  }
  // NO ARTWORK (package without badges/, or still decoding): the name as text, in the same
  // colour. A word is better than a hole, and it disappears as soon as the texture arrives.
  { TxtLinha l = txt_linha(TXT_MINI, FORMATOS[f].texto, (int)(r * 255.0f), (int)(g * 255.0f),
                           (int)(b * 255.0f), 255);
    txt_desenhar_alpha(l, x, y + (altura - (float)l.h) * 0.5f, a);
    return (float)l.w; }
}
void badges_carregar(const char *dir) {
  char path[700];snprintf(path,sizeof path,"%s/badges/index.json",dir);FILE *f=fopen(path,"rb");if(!f)return;
  char body[24000];size_t n=fread(body,1,sizeof body-1,f);body[n]=0;fclose(f);
  for(const char *p=js_array(body,NULL,"badges");p;p=js_prox(js_fim(p))){char id[48],name[64],file[128];const char *e=js_fim(p);
    js_texto(p,e,"id",id,sizeof id);js_texto(p,e,"name",name,sizeof name);js_texto(p,e,"image",file,sizeof file);
    if(strchr(file,'/')||strstr(file,".."))continue;
    for(size_t i=0;i<NB;i++)if(!strcmp(ids[i],id)){snprintf(art[i].image,sizeof art[i].image,"%s/badges/%s",dir,file);snprintf(art[i].name,sizeof art[i].name,"%s",name);}
  }
}
// BADGE ROW, light or dark. The dark exists because since 16/09 the SELECTED row is a
// LIGHT surface (see the fill comment in streams.c): white artwork on a white row cannot
// be seen. Owner's report: "in the sources the lower badges ... did not change to black
// when selected".
//
// IT CAN BE TINTED because the 42 artworks in badges/ are WHITE MONOCHROME: the shape
// lives in the alpha and the RGB is 255 in all of them (checked file by file). So the
// dark goes through GFX_MARCA, which takes the shape from the alpha and the colour from uCor.
//
// THE LIGHT STAYS ON GFX_TEXTO on purpose. Both modes give the same pixel for opaque
// white artwork, but they diverge at the reduced edge (GFX_TEXTO filters the RGB too,
// GFX_MARCA does not), and the light one is what detail.c, home.c and vertudo.c already
// draw today. Changing their mode is not the reported defect.
static float fileira(uint64_t mask,float x,float y,float maxW,float h,float a,int escuro) {
  float start=x;
  // THE DARK INK IS THE REST SURFACE of the unselected row (.135,.135,.14 in streams.c).
  // On the light row it is the ink the app already uses, not a grey invented just for
  // this row.
  float cr=escuro?.135f:1.f,cg=escuro?.135f:1.f,cb=escuro?.14f:1.f;
  int t1=escuro?26:225,t2=escuro?28:228,t3=escuro?34:235;
  for(size_t i=0;i<NB;i++)if((mask&(UINT64_C(1)<<i))&&art[i].image[0]) {
    GLuint t=tex_obter_larg(art[i].image,128);float aspect=tex_aspecto(art[i].image),w=aspect>0?h*aspect:80;
    if(w>144)w=144;if(x+w>start+maxW)break;
    if(t&&aspect>0){float height=w/aspect;gfx_rect((GfxRect){x,y+(h-height)*.5f,w,height},t,escuro?GFX_MARCA:GFX_TEXTO,0,0,0,0,cr,cg,cb,a);}
    else {TxtLinha l=txt_linha_corta(TXT_MINI,art[i].name,t1,t2,t3,255,w);txt_desenhar_alpha(l,x,y+(h-l.h)*.5f,a);}
    x+=w+14;
  }return x-start;
}
float badges_desenhar(uint64_t mask,float x,float y,float maxW,float h,float a) {
  return fileira(mask,x,y,maxW,h,a,0);
}
float badges_desenhar_escura(uint64_t mask,float x,float y,float maxW,float h,float a) {
  return fileira(mask,x,y,maxW,h,a,1);
}
// THE SOURCES SHEET ROW: the same logos, TINTED by GFX_MARCA (the artwork is white and
// the shape lives in the alpha, see above) and with a smaller margin. The sheet uses them
// as the specification line, below the title, so they take a grey from the text
// hierarchy and not the full white of a poster seal. A seal without artwork falls back
// to the name, in the same ink.
float badges_desenhar_tom(uint64_t mask,float x,float y,float maxW,float h,float r,float g,float b,float a) {
  float start=x;int c=(int)(r*255.0f+.5f);
  for(size_t i=0;i<NB;i++)if(mask&(UINT64_C(1)<<i)) {
    GLuint t=art[i].image[0]?tex_obter_larg(art[i].image,128):0;
    float aspect=art[i].image[0]?tex_aspecto(art[i].image):0,w;
    if(t&&aspect>0){w=h*aspect;if(w>160)w=160;if(x+w>start+maxW)break;
      float height=w/aspect;gfx_rect((GfxRect){x,y+(h-height)*.5f,w,height},t,GFX_MARCA,0,0,0,0,r,g,b,a);}
    else{TxtLinha l=txt_linha(TXT_PG_FIM,art[i].name[0]?art[i].name:ids[i],c,c,c,255);w=(float)l.w;if(x+w>start+maxW)break;
      txt_desenhar_alpha(l,x,y+(h-l.h)*.5f,a);}
    x+=w+18;
  }
  return x>start?x-start-18:0;
}

// --- COLOURED SEALS (#198, 01/10/2026) --------------------------------------
//
// Owner's request in the issue: "coloured like the official Nuvio". The official one has
// NO colour of its own: NuvioTV (StreamBadgeChips.kt) and NuvioTVSmart
// (streamScreenHelpers-03-render-image-badge-chip.js) draw the image from the seal
// package the person imports, with tagColor/borderColor from that package itself;
// without a package there is no seal at all (rules.imports = [] by default). The colour
// the person sees there comes from the package.
//
// THE PALETTE IS THAT OF THE NUVIO WIKI'S STARTER PACKAGE (NuvioBadgeEditor.vue,
// starterBadge): one colour per GROUP, the fill at 20% of the colour (#33) and the
// border in the full colour, white artwork. The groups the starter package lacks come
// from NardBadges v3.5 (the full package the wiki uses as its image base): codec in its
// purple, and each service in its brand colour.
//
//   resolution  #FFBE01   origin     #27C04F   video (HDR/DV/IMAX)  #FF6B6B
//   audio       #45B7D1   channels   #FFD700   codec               #9C27B0
//
// "Atmos + Vision" and similar stay in the VIDEO group (as in NardBadges): DV is what
// weighs in the choice.
static void corSelo(size_t i, float *r, float *g, float *b) {
  static const struct { const char *id; unsigned cor; } MARCAS[] = {
    {"p-netflix",0xE50914},{"p-prime",0x00A8E1},{"p-appletv",0xA2AAAD},
    {"p-disney",0x113CCF},{"p-max",0xB100FF},{"p-hulu",0x1CE783},
    {"p-peacock",0xFFC72C},{"p-paramount",0x0064FF},{"p-crunchyroll",0xF47521},
  };
  const char *id = ids[i];
  unsigned c = 0x858283;   // NardBadges neutral (p-crave is not in the package)
  size_t k;
  if (!strncmp(id, "r-", 2)) c = 0xFFBE01;
  else if (!strncmp(id, "q-", 2)) c = 0x27C04F;
  else if (!strncmp(id, "v-", 2)) c = 0xFF6B6B;
  else if (!strncmp(id, "a-", 2)) c = strstr(id, "-dv") ? 0xFF6B6B : 0x45B7D1;
  else if (!strncmp(id, "c-", 2)) c = 0xFFD700;
  else if (!strncmp(id, "co-", 3)) c = 0x9C27B0;
  else for (k = 0; k < sizeof MARCAS / sizeof *MARCAS; k++)
    if (!strcmp(id, MARCAS[k].id)) { c = MARCAS[k].cor; break; }
  *r = (float)((c >> 16) & 255) / 255.0f;
  *g = (float)((c >> 8) & 255) / 255.0f;
  *b = (float)(c & 255) / 255.0f;
}
// Relative luminance (WCAG) without the exact curve: the square is enough to decide
// whether the border disappears on a dark background.
static float luz(float r, float g, float b) {
  return 0.2126f * r * r + 0.7152f * g * g + 0.0722f * b * b;
}
int badges_cor_selo(const char *id, float *r, float *g, float *b) {
  size_t i;
  for (i = 0; i < NB; i++) if (!strcmp(ids[i], id)) { corSelo(i, r, g, b); return 1; }
  return 0;
}
// EACH SEAL IS ONE PIECE: dark base, group ink at 20% on top, a 2 px border in the
// group colour, and the white artwork inside. THE DARK BASE is what makes the seal the
// SAME everywhere: the row at rest, the row in focus (which is light: full highlight
// colour) and the glass (translucent veil). The ink never falls directly on the
// background, so 20% yellow does not turn beige on the white row.
//
// LIGHT FLOOR FOR THE BORDER: Disney blue (#113CCF) over the dark base of the 2:1
// disappears at 3 m. Below ~0.12 luminance the border lightens toward white until it
// reaches there (~3:1, the minimum for component outlines); the ink follows the brand
// colour. Legibility comes from the white artwork over the dark base.
// Casa (2026-12-18): the inner margins became parameters so the title page can draw the chips as tall as the age and
// content circles (owner, Mi Box: "i badge hanno dimensioni diverse rispetto ai parental"); the sources sheet keeps 6/3.
static float selosInterno(uint64_t mask, float x, float y, float maxW, float h, float padX, float sobra, float a) {
  // Inner 6 px on the sides and 3 px at top and bottom, 6 px corner. Border 1.5 px at 60%
  // and ink at 16% (01/10, sheet "very crude"): the seal stays coloured, it just stops
  // shouting louder than the source name.
  const float ch = h + sobra * 2.0f, raio = 6.0f / ch;
  float start = x;
  size_t i;
  for (i = 0; i < NB; i++) if ((mask & (UINT64_C(1) << i)) && art[i].image[0]) {
    GLuint t = tex_obter_larg(art[i].image, 128);
    float aspect = tex_aspecto(art[i].image), w = aspect > 0 ? h * aspect : 80;
    float r, g, b, br, bg, bb, l;
    GfxRect p;
    TxtLinha nome = { 0 };
    int temArte = t && aspect > 0;
    if (w > 144) w = 144;
    if (!temArte) {
      nome = txt_linha_corta(TXT_MINI, art[i].name, 235, 235, 238, 255, 144);
      w = (float)nome.w;
    }
    if (x + w + padX * 2.0f > start + maxW) break;
    corSelo(i, &r, &g, &b);
    br = r; bg = g; bb = b;
    l = luz(r, g, b);
    if (l < 0.12f) {
      // Mixes with white up to the floor: solves k in luz(c + (1-c)k) ~ 0.12 by short steps
      // (there are at most about 8 per seal, and only for the dark ones).
      float k = 0.0f;
      while (k < 1.0f && luz(br, bg, bb) < 0.12f) {
        k += 0.08f;
        br = r + (1.0f - r) * k; bg = g + (1.0f - g) * k; bb = b + (1.0f - b) * k;
      }
    }
    p = (GfxRect){ x, y - sobra, w + padX * 2.0f, ch };
    if (ajustes_vidro()) gfx_vidro_chip(p, raio, 0.88f, a);
    else gfx_cor(p, raio, 0.10f, 0.11f, 0.13f, 0.88f * a);
    gfx_cor(p, raio, r, g, b, 0.16f * a);
    gfx_anel(p, raio, 1.5f, br, bg, bb, 0.60f * a);
    if (temArte) {
      float height = w / aspect;
      gfx_rect((GfxRect){ x + padX, y + (h - height) * 0.5f, w, height }, t, GFX_TEXTO,
               0, 0, 0, 0, 1, 1, 1, a);
    } else txt_desenhar_alpha(nome, x + padX, y + (h - (float)nome.h) * 0.5f, a);
    x += p.w + 8.0f;
  }
  return x > start ? x - start - 8.0f : 0.0f;
}

float badges_desenhar_selos(uint64_t mask, float x, float y, float maxW, float h, float a) {
  return selosInterno(mask, x, y, maxW, h, 6.0f, 3.0f, a);
}

// Casa (2026-12-18): chips `hChip` tall with their top at `yTopo` and the mark art `hArte` tall inside.
float badges_desenhar_selos_chip(uint64_t mask, float x, float yTopo, float maxW, float hChip, float hArte, float a) {
  const float sobra = (hChip - hArte) * 0.5f;
  return selosInterno(mask, x, yTopo + sobra, maxW, hArte, 12.0f, sobra, a);
}

// LABEL WITH THE FORMAT WORD SWAPPED FOR THE MARK ("Sem HDR" -> "Sem" + logo). The label
// is translated BEFORE the word is searched for: "Ohne HDR", "Без HDR" and "No HDR" come
// out of the same path, without hard-coding the language. Without the word in the
// translation, or without a space, it falls back to plain text.
static int partesRotulo(const char *rotulo, FormatoMarca f, char *ante, size_t na,
                        char *depois, size_t nd) {
  const char *t = i18n(rotulo), *nome = marca_formato_nome(f), *p;
  size_t ln = strlen(nome);
  ante[0] = depois[0] = 0;
  if (!ln || !(p = strstr(t, nome))) return 0;
  snprintf(ante, na, "%.*s", (int)(p - t), t);
  snprintf(depois, nd, "%s", p + ln);
  // The spaces around the word become the mark's breathing room (6 px).
  { size_t k = strlen(ante); while (k && ante[k - 1] == ' ') ante[--k] = 0; }
  { char *q = depois; while (*q == ' ') q++; memmove(depois, q, strlen(q) + 1); }
  return 1;
}
float marca_rotulo_largura(TxtEstilo est, const char *rotulo, FormatoMarca f, float altura) {
  char a[96], d[96];
  float w = 0.0f;
  if (!partesRotulo(rotulo, f, a, sizeof a, d, sizeof d))
    return (float)txt_linha(est, rotulo, 0, 0, 0, 255).w;
  if (a[0]) w += (float)txt_linha(est, a, 0, 0, 0, 255).w + 6.0f;
  w += marca_formato_largura(f, altura);
  if (d[0]) w += (float)txt_linha(est, d, 0, 0, 0, 255).w + 6.0f;
  return w;
}
float marca_rotulo(TxtEstilo est, const char *rotulo, FormatoMarca f, float x, float y,
                   float altura, int tinta, float a) {
  char an[96], de[96];
  float k = (float)tinta / 255.0f, x0 = x;
  if (!partesRotulo(rotulo, f, an, sizeof an, de, sizeof de)) {
    TxtLinha l = txt_linha(est, rotulo, tinta, tinta, tinta, 255);
    txt_desenhar_alpha(l, x, y, a);
    return (float)l.w;
  }
  {
    TxtLinha ref = txt_linha(est, an[0] ? an : de[0] ? de : "H", tinta, tinta, tinta, 255);
    float cy = y + (float)ref.h * 0.5f;
    if (an[0]) { txt_desenhar_alpha(ref, x, y, a); x += (float)ref.w + 6.0f; }
    x += marca_formato(f, x, cy - altura * 0.5f, altura, k, k, k, a);
    if (de[0]) {
      TxtLinha l = txt_linha(est, de, tinta, tinta, tinta, 255);
      x += 6.0f;
      txt_desenhar_alpha(l, x, y, a);
      x += (float)l.w;
    }
  }
  return x - x0;
}

// --- SELOS DE TEXTO ----------------------------------------------------------
float badge_largura(const char *texto) {
  TxtLinha l = txt_linha(TXT_CAPTION2, texto, 0, 0, 0, 255);
  return (float)l.w + BADGE_PADX * 2.0f;
}
float badge_desenhar(float x, float y, const char *texto, BadgeEstilo estilo, float a) {
  float fr = 0.10f, fg = 0.11f, fb = 0.13f, fa = 0.85f;
  int c = 235;
  TxtLinha l;
  GfxRect p;
  switch (estilo) {
    case BADGE_APAGADO: c = 170; break;
    case BADGE_REALCE:
      // 18% of the highlight colour over the dark panel: it reads as "lit" without competing
      // with the focused row, which is full highlight.
      ajustes_acento(&fr, &fg, &fb); fa = 0.18f; break;
    case BADGE_REALCE_CHEIO:
      c = (int)(ajustes_acento_tinta(&fr, &fg, &fb) * 255.0f + 0.5f); fa = 1.0f; break;
    case BADGE_SOBRE_REALCE: {
      float t = ajustes_acento_tinta(NULL, NULL, NULL);
      fr = fg = fb = t; fa = 0.12f; c = ajustes_tinta_foco2(); break; }
    default: break;
  }
  l = txt_linha(TXT_CAPTION2, texto, c, c, c, 255);
  p.x = x; p.y = y; p.w = (float)l.w + BADGE_PADX * 2.0f; p.h = BADGE_H;
  gfx_cor(p, 0.5f, fr, fg, fb, fa * a);
  txt_desenhar_alpha(l, x + BADGE_PADX, y + (BADGE_H - (float)l.h) * 0.5f, a);
  return p.w;
}
static void notaTexto(char *dst, size_t n, int nota) {
  // Decimal separator by language: "8,4" in Portuguese, "8.4" in English. In English the
  // comma reads as an interrupted thousands mark (see recomenda.c).
  snprintf(dst, n, idioma_ponto_decimal(ajustes_idioma()) ? "%d.%d" : "%d,%d", nota / 10, nota % 10);
}
static float imdbMarcaLargura(void) {
  TxtLinha l = txt_linha(TXT_MINI, "IMDb", 10, 10, 10, 255);
  float w = (float)l.w + 16.0f;
  return w > BADGE_IMDB_W ? w : BADGE_IMDB_W;
}
float badge_imdb_largura(int nota) {
  char t[8]; TxtLinha l;
  if (nota <= 0) return 0.0f;
  notaTexto(t, sizeof t, nota);
  l = txt_linha(TXT_CAPTION2, t, 0, 0, 0, 255);
  return imdbMarcaLargura() + BADGE_IMDB_GAP + (float)l.w;
}
float badge_imdb(float x, float y, int nota, int escuro, float a) {
  char t[8]; TxtLinha l, lm; GfxRect m;
  int c = escuro ? ajustes_tinta_foco() : 235;
  if (nota <= 0) return 0.0f;
  notaTexto(t, sizeof t, nota);
  l = txt_linha(TXT_CAPTION2, t, c, c, c, 255);
  m.x = x; m.y = y; m.w = imdbMarcaLargura(); m.h = BADGE_H;
  // #F5C518 is the brand yellow; the text is black because that is how it exists: it does
  // not follow the highlight or the row ink.
  gfx_cor(m, BADGE_IMDB_R / BADGE_H, 0.961f, 0.773f, 0.094f, a);
  lm = txt_linha(TXT_MINI, "IMDb", 10, 10, 10, 255);
  txt_desenhar_alpha(lm, m.x + (m.w - (float)lm.w) * 0.5f, m.y + (m.h - (float)lm.h) * 0.5f, a);
  txt_desenhar_alpha(l, x + m.w + BADGE_IMDB_GAP, y + (BADGE_H - (float)l.h) * 0.5f, a);
  return m.w + BADGE_IMDB_GAP + (float)l.w;
}

// WATCHED CHECK (U4, 205): ONE drawer for all card styles. A disc on the accent with the
// check in the contrast ink and a shallow shadow. `d` is the diameter; (cx,cy) the centre.
// The styles only change WHERE it falls.
void badges_check_disco(float cx, float cy, float d, float a) {
  float ar, ag, ab, tinta, ic = d * 0.60f;
  tinta = ajustes_acento_tinta(&ar, &ag, &ab);
  gfx_rect((GfxRect){ cx - d * 0.5f - 1, cy - d * 0.5f + 2, d + 2, d + 2 }, 0, GFX_DISCO, 0, 0, 0, 0,
           0, 0, 0, 0.30f * a);
  gfx_rect((GfxRect){ cx - d * 0.5f - 2, cy - d * 0.5f - 2, d + 4, d + 4 }, 0, GFX_DISCO, 0, 0, 0, 0,
           0.05f, 0.055f, 0.067f, 0.85f * a);
  gfx_rect((GfxRect){ cx - d * 0.5f, cy - d * 0.5f, d, d }, 0, GFX_DISCO, 0, 0, 0, 0, ar, ag, ab, a);
  gfx_icone((GfxRect){ cx - ic * 0.5f, cy - ic * 0.5f, ic, ic }, "check", tinta, tinta, tinta, a);
}

// Diametro relativo ao cartao (26..40).
static float checkDiametro(float w) {
  float d = w * 0.13f;
  return d < 26.0f ? 26.0f : d > 40.0f ? 40.0f : d;
}

// WRITTEN SEAL (option "Escrito"): the pill from before the single check (a8c59a84),
// unchanged: dark translucent, check on the accent and the word "Assistido". Height and
// inset follow the card's width (26..32); below 150 only the check.
// (mx,my) is the top left corner; returns the left edge.
static float seloEscritoEm(float mx, float my, float w, float a, int ancora_dir, float *largura) {
  float h = w * 0.13f, ic, pw, ar, ag, ab;
  int compacto = w < 150.0f;
  TxtLinha t = { 0 };
  if (h < 26.0f) h = 26.0f;
  if (h > 32.0f) h = 32.0f;
  ic = h * 0.58f;
  if (!compacto) t = txt_linha(TXT_CAPTION, i18n("Assistido"), 240, 240, 245, 255);
  pw = compacto ? h : h * 0.36f + ic + 6.0f + (float)t.w + h * 0.46f;
  if (largura) *largura = pw;
  if (ancora_dir) mx -= pw;
  ajustes_acento(&ar, &ag, &ab);
  gfx_cor((GfxRect){ mx, my + 3.0f, pw, h }, 0.5f, 0, 0, 0, 0.28f * a);
  gfx_vidro_ou_solido((GfxRect){ mx, my, pw, h }, 0.5f, GFX_VIDRO_DENS, a, 0.05f, 0.055f, 0.067f, 0.80f);
  { float ix = compacto ? mx + (h - ic) * 0.5f : mx + h * 0.36f;
    gfx_icone((GfxRect){ ix, my + (h - ic) * 0.5f, ic, ic }, "check", ar, ag, ab, a);
    if (!compacto) txt_desenhar_alpha(t, ix + ic + 6.0f, my + (h - t.h) * 0.5f, a); }
  return mx;
}

// Check on the `card` (the poster or disc rectangle). Round: at 45 degrees on the bottom
// right of the circumference; otherwise: top right corner, within the safe radius.
// Returns the left edge of the seal.
float badges_check_cartao(GfxRect card, int redondo, float a) {
  float d = checkDiametro(card.w), m = card.w * 0.06f;
  float cx, cy;
  if (m < 8.0f) m = 8.0f;
  if (m > 14.0f) m = 14.0f;
  if (ajustes_selo_visto_modo() == 2) {
    if (redondo) {   // pill anchored to the right at the same point at 45 degrees
      float r = card.w * 0.5f, pw;
      cy = card.y + r + r * 0.7071f - d * 0.1f;
      return seloEscritoEm(card.x + r + r * 0.7071f + d * 0.4f, cy - d * 0.5f, card.w, a, 1, &pw);
    }
    return seloEscritoEm(card.x + card.w - m, card.y + m, card.w, a, 1, NULL);
  }
  if (redondo) {
    float r = card.w * 0.5f;
    cx = card.x + r + r * 0.7071f - d * 0.1f;
    cy = card.y + r + r * 0.7071f - d * 0.1f;
  } else {
    cx = card.x + card.w - m - d * 0.5f;
    cy = card.y + m + d * 0.5f;
  }
  badges_check_disco(cx, cy, d, a);
  return cx - d * 0.5f;
}

// Casa (2026-12-15): release date pill for the "Upcoming movies" row ("12 Feb"). Top
// left of the card, same glass style and margin as the watched seal, fixed height,
// so it never changes size with focus or text. Pure drawing: the caller
// passes the already formatted date. Returns the right edge of the pill.
float badges_data_cartao(GfxRect card, const char *txt, float a) {
  // Casa (2026-12-15): fixed height and margin; scaled from card.w they changed by a couple of pixels as the
  // focused card grew.
  float h = 26.0f, m = 10.0f, pw;
  TxtLinha t;
  if (!txt || !*txt) return card.x;
  t = txt_linha(TXT_CAPTION, txt, 240, 240, 245, 255);
  pw = (float)t.w + h * 0.9f;
  if (pw > card.w - m * 2) pw = card.w - m * 2;
  gfx_cor((GfxRect){ card.x + m, card.y + m + 3.0f, pw, h }, 0.5f, 0, 0, 0, 0.28f * a);
  gfx_vidro_ou_solido((GfxRect){ card.x + m, card.y + m, pw, h }, 0.5f, GFX_VIDRO_DENS, a, 0.05f, 0.055f, 0.067f, 0.80f);
  txt_desenhar_alpha(t, card.x + m + (pw - (float)t.w) * 0.5f, card.y + m + (h - t.h) * 0.5f, a);
  return card.x + m + pw;
}

// Barra fina de "Parou em": rente a base do cartao, trilha escura + acento.
void badges_progresso(GfxRect card, float frac, float a) {
  float ar, ag, ab, h = 5.0f, m = card.w * 0.06f, w;
  if (frac <= 0.0f) return;
  if (frac > 1.0f) frac = 1.0f;
  if (m < 8.0f) m = 8.0f;
  if (m > 14.0f) m = 14.0f;
  w = card.w - m * 2;
  ajustes_acento(&ar, &ag, &ab);
  gfx_cor((GfxRect){ card.x + m, card.y + card.h - m - h, w, h }, 0.5f, 0, 0, 0, 0.55f * a);
  gfx_cor((GfxRect){ card.x + m, card.y + card.h - m - h, w * frac < h ? h : w * frac, h }, 0.5f, ar, ag, ab, a);
}

// WATCHED SEAL of the poster (Home and Library): the same check. Returns its left edge
// (the friends chip shifts aside).
float badges_selo_visto(float px, float py, float w, float a) {
  return badges_check_cartao((GfxRect){ px, py, w, w * 1.5f }, 0, a);
}
