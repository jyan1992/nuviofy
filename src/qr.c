#include "qr.h"
#include <string.h>

// --------------------------------------------------------------- tables
//
// Versions 1..6, error correction L. Each line: total codewords, error-correction
// codewords PER BLOCK, and number of blocks. ISO 18004 numbers. Version 6 is the
// only one of these that splits into two blocks, which is why the interleaving
// below is generic instead of assuming a single block.
static const struct { int total, ecPorBloco, blocos; } VER[7] = {
  { 0,   0,  0 },
  { 26,  7,  1 },
  { 44, 10,  1 },
  { 70, 15,  1 },
  { 100,20,  1 },
  { 134,26,  1 },
  { 172,18,  2 }
};

// Centre of the single alignment pattern of each version (the other centre is
// always 6, and the three combinations with it fall on top of the finder patterns).
static const int ALINHA[7] = { 0, 0, 18, 22, 26, 30, 34 };

// --------------------------------------------------------------- GF(256)

static unsigned char gfExp[512], gfLog[256];

static void gfIniciar(void) {
  int i, x = 1;
  if (gfExp[0]) return;
  for (i = 0; i < 255; i++) {
    gfExp[i] = (unsigned char)x;
    gfLog[x] = (unsigned char)i;
    x <<= 1;
    if (x & 0x100) x ^= 0x11D;   // polinomio primitivo do QR
  }
  for (i = 255; i < 512; i++) gfExp[i] = gfExp[i - 255];
}

static unsigned char gfMul(unsigned char a, unsigned char b) {
  if (!a || !b) return 0;
  return gfExp[gfLog[a] + gfLog[b]];
}

// Divisao polinomial: o resto sao os codewords de correcao.
static void rs(const unsigned char *dados, int nDados, int nEc, unsigned char *saida) {
  unsigned char ger[32], resto[32];
  int i, j, grau = 1;
  gfIniciar();
  memset(ger, 0, sizeof ger);
  ger[0] = 1;
  // Generator = product of (x - a^i). Built in place, from degree 1 upwards.
  for (i = 0; i < nEc; i++) {
    for (j = grau; j > 0; j--) ger[j] = (unsigned char)(ger[j - 1] ^ gfMul(ger[j], gfExp[i]));
    ger[0] = gfMul(ger[0], gfExp[i]);
    grau++;
  }
  memset(resto, 0, sizeof resto);
  for (i = 0; i < nDados; i++) {
    unsigned char fator = (unsigned char)(dados[i] ^ resto[0]);
    memmove(resto, resto + 1, (size_t)nEc - 1);
    resto[nEc - 1] = 0;
    for (j = 0; j < nEc; j++) resto[j] ^= gfMul(ger[nEc - 1 - j], fator);
  }
  memcpy(saida, resto, (size_t)nEc);
}

// --------------------------------------------------------------- matriz

// `func` marks the FUNCTION modules (finders, timing, format): they receive no data
// and no mask. Without this separate mark, the mask would invert the timing pattern
// and no reader would find the symbol.
static unsigned char func[QR_MAX_LADO * QR_MAX_LADO];

static void por(Qr *q, int x, int y, int v) {
  if (x < 0 || y < 0 || x >= q->lado || y >= q->lado) return;
  q->m[y * q->lado + x] = (unsigned char)(v ? 1 : 0);
}
static int pegar(const Qr *q, int x, int y) { return q->m[y * q->lado + x]; }
static void marcar(const Qr *q, int x, int y) {
  if (x < 0 || y < 0 || x >= q->lado || y >= q->lado) return;
  func[y * q->lado + x] = 1;
}
static int ehFuncao(const Qr *q, int x, int y) { return func[y * q->lado + x]; }

static void localizador(Qr *q, int cx, int cy) {
  int dx, dy;
  // Includes the separator band (radius 4), which is light and is also a function.
  for (dy = -4; dy <= 4; dy++) {
    for (dx = -4; dx <= 4; dx++) {
      int x = cx + dx, y = cy + dy;
      int d = (dx < 0 ? -dx : dx) > (dy < 0 ? -dy : dy) ? (dx < 0 ? -dx : dx) : (dy < 0 ? -dy : dy);
      if (x < 0 || y < 0 || x >= q->lado || y >= q->lado) continue;
      por(q, x, y, d != 2 && d != 4);
      marcar(q, x, y);
    }
  }
}

static void alinhamento(Qr *q, int cx, int cy) {
  int dx, dy;
  for (dy = -2; dy <= 2; dy++) {
    for (dx = -2; dx <= 2; dx++) {
      int d = (dx < 0 ? -dx : dx) > (dy < 0 ? -dy : dy) ? (dx < 0 ? -dx : dx) : (dy < 0 ? -dy : dy);
      por(q, cx + dx, cy + dy, d != 1);
      marcar(q, cx + dx, cy + dy);
    }
  }
}

static void padroes(Qr *q, int versao) {
  int i, n = q->lado;
  memset(func, 0, sizeof func);
  memset(q->m, 0, sizeof q->m);

  localizador(q, 3, 3);
  localizador(q, n - 4, 3);
  localizador(q, 3, n - 4);

  for (i = 8; i < n - 8; i++) {          // padroes de tempo
    por(q, i, 6, !(i & 1)); marcar(q, i, 6);
    por(q, 6, i, !(i & 1)); marcar(q, 6, i);
  }
  if (versao >= 2) alinhamento(q, ALINHA[versao], ALINHA[versao]);

  por(q, 8, n - 8, 1); marcar(q, 8, n - 8);   // modulo escuro fixo

  // Format area: reserved now, written after the mask is chosen.
  for (i = 0; i <= 8; i++) { marcar(q, i, 8); marcar(q, 8, i); }
  for (i = 0; i < 8; i++)  { marcar(q, n - 1 - i, 8); marcar(q, 8, n - 1 - i); }
}

// --------------------------------------------------------------- mascara

static int mascara(int m, int x, int y) {
  switch (m) {
    case 0: return ((y + x) & 1) == 0;
    case 1: return (y & 1) == 0;
    case 2: return (x % 3) == 0;
    case 3: return ((y + x) % 3) == 0;
    case 4: return (((y / 2) + (x / 3)) & 1) == 0;
    case 5: return ((y * x) % 2 + (y * x) % 3) == 0;
    case 6: return (((y * x) % 2 + (y * x) % 3) & 1) == 0;
    default:return (((y + x) % 2 + (y * x) % 3) & 1) == 0;
  }
}

// The four penalties of the standard. Without them the symbol is still valid, but it
// chooses bad masks, and reading fails at an angle or in low light.
static int penalidade(const Qr *q) {
  int n = q->lado, p = 0, x, y, escuros = 0;

  for (y = 0; y < n; y++) {          // N1: runs of 5 or more
    int corrida = 1;
    for (x = 1; x < n; x++) {
      if (pegar(q, x, y) == pegar(q, x - 1, y)) { corrida++; }
      else { if (corrida >= 5) p += 3 + (corrida - 5); corrida = 1; }
    }
    if (corrida >= 5) p += 3 + (corrida - 5);
  }
  for (x = 0; x < n; x++) {
    int corrida = 1;
    for (y = 1; y < n; y++) {
      if (pegar(q, x, y) == pegar(q, x, y - 1)) { corrida++; }
      else { if (corrida >= 5) p += 3 + (corrida - 5); corrida = 1; }
    }
    if (corrida >= 5) p += 3 + (corrida - 5);
  }
  for (y = 0; y + 1 < n; y++)        // N2: blocos 2x2 da mesma cor
    for (x = 0; x + 1 < n; x++) {
      int v = pegar(q, x, y);
      if (v == pegar(q, x + 1, y) && v == pegar(q, x, y + 1) && v == pegar(q, x + 1, y + 1))
        p += 3;
    }
  // N3: the 1:1:3:1:1 pattern with four light modules on one side: the same drawing
  // as the finder, which would confuse the reader if it appeared in the middle of the data.
  for (y = 0; y < n; y++)
    for (x = 0; x < n; x++) {
      static const int alvo[7] = { 1, 0, 1, 1, 1, 0, 1 };
      int k, bate;
      if (x + 7 <= n) {
        bate = 1;
        for (k = 0; k < 7; k++) if (pegar(q, x + k, y) != alvo[k]) { bate = 0; break; }
        if (bate) {
          int antes = 1, depois = 1;
          for (k = 1; k <= 4; k++) if (x - k < 0 || pegar(q, x - k, y)) { antes = 0; break; }
          for (k = 0; k < 4; k++) if (x + 7 + k >= n || pegar(q, x + 7 + k, y)) { depois = 0; break; }
          if (antes || depois) p += 40;
        }
      }
      if (y + 7 <= n) {
        bate = 1;
        for (k = 0; k < 7; k++) if (pegar(q, x, y + k) != alvo[k]) { bate = 0; break; }
        if (bate) {
          int antes = 1, depois = 1;
          for (k = 1; k <= 4; k++) if (y - k < 0 || pegar(q, x, y - k)) { antes = 0; break; }
          for (k = 0; k < 4; k++) if (y + 7 + k >= n || pegar(q, x, y + 7 + k)) { depois = 0; break; }
          if (antes || depois) p += 40;
        }
      }
      if (pegar(q, x, y)) escuros++;
    }
  { int total = n * n;               // N4: desequilibrio entre claro e escuro
    int pct = escuros * 100 / total;
    int k = (pct >= 50 ? pct - 50 : 50 - pct) / 5;
    p += k * 10; }
  return p;
}

// --------------------------------------------------------------- formato

static void escreverFormato(Qr *q, int m) {
  int n = q->lado, i;
  // L = 01. BCH(15,5) with generator 0x537 and final mask 0x5412: both numbers come
  // from the standard; the final XOR exists so the format never comes out all zeros,
  // which would be indistinguishable from a blank area.
  unsigned dados = (unsigned)((1 << 3) | m);
  unsigned bch = dados << 10;
  for (i = 14; i >= 10; i--) if (bch & (1u << i)) bch ^= 0x537u << (i - 10);
  { unsigned f = ((dados << 10) | bch) ^ 0x5412u;
    // ORDER: the first position gets the MOST significant bit, not the least. This was
    // the mistake that cost the most time: written backwards, the symbol draws perfectly,
    // the finders are right, the eye sees nothing, and NO reader decodes it. Checked by
    // reading the format of a symbol generated by another implementation and comparing
    // it with the value computed here.
    #define BIT_F(k) ((f >> (14 - (k))) & 1)
    for (i = 0; i <= 5; i++)  por(q, i, 8, BIT_F(i));
    por(q, 7, 8, BIT_F(6));
    por(q, 8, 8, BIT_F(7));
    por(q, 8, 7, BIT_F(8));
    for (i = 9; i <= 14; i++) por(q, 8, 14 - i, BIT_F(i));
    // Second copy: the first 7 bits go down COLUMN 8 from the bottom, and the last 8 run
    // along ROW 8 to the right edge. The split is NOT 8+7 as in the first copy.
    for (i = 0; i <= 6; i++)  por(q, 8, n - 1 - i, BIT_F(i));
    for (i = 7; i <= 14; i++) por(q, n - 15 + i, 8, BIT_F(i));
    #undef BIT_F
  }
}

// --------------------------------------------------------------- geracao

int qr_gerar(Qr *q, const char *texto) {
  unsigned char bits[200], blocos[172], saida[172];
  int nTexto, versao, nDados, i, j, b;
  int nBits = 0;

  if (!q || !texto) return 0;
  memset(q, 0, sizeof *q);
  nTexto = (int)strlen(texto);
  if (nTexto <= 0) return 0;

  // Smallest version that fits. The byte-mode header costs 12 bits (4 mode + 8 count),
  // which makes 1.5 bytes; that is why the count uses bits and not bytes.
  for (versao = 1; versao <= 6; versao++) {
    nDados = VER[versao].total - VER[versao].ecPorBloco * VER[versao].blocos;
    if (4 + 8 + nTexto * 8 <= nDados * 8) break;
  }
  if (versao > 6) return 0;
  nDados = VER[versao].total - VER[versao].ecPorBloco * VER[versao].blocos;

  // --- fluxo de bits
  memset(bits, 0, sizeof bits);
  { int k;
    #define POR_BITS(valor, quantos) \
      for (k = (quantos) - 1; k >= 0; k--) { \
        if (((valor) >> k) & 1) bits[nBits >> 3] |= (unsigned char)(0x80 >> (nBits & 7)); \
        nBits++; }
    POR_BITS(4, 4);            // modo byte
    POR_BITS(nTexto, 8);       // contagem (8 bits ate a versao 9)
    for (i = 0; i < nTexto; i++) { POR_BITS((unsigned char)texto[i], 8); }
    // Terminator of up to 4 zeros and byte alignment; then the standard's alternating padding.
    { int falta = nDados * 8 - nBits;
      int term = falta > 4 ? 4 : falta;
      POR_BITS(0, term); }
    while (nBits & 7) { POR_BITS(0, 1); }
    #undef POR_BITS
  }
  { int nBytes = nBits / 8, alterna = 0;
    while (nBytes < nDados) bits[nBytes++] = (alterna++ & 1) ? 0x11 : 0xEC; }

  // --- blocos e entrelacamento
  { int nBlocos = VER[versao].blocos, nEc = VER[versao].ecPorBloco;
    int curto = nDados / nBlocos, resto = nDados % nBlocos;
    int off = 0, maxLen = 0;
    unsigned char ec[8][32];
    int tam[8], ini[8];
    for (b = 0; b < nBlocos; b++) {
      tam[b] = curto + (b >= nBlocos - resto ? 1 : 0);
      ini[b] = off;
      off += tam[b];
      if (tam[b] > maxLen) maxLen = tam[b];
      rs(bits + ini[b], tam[b], nEc, ec[b]);
    }
    off = 0;
    for (i = 0; i < maxLen; i++)
      for (b = 0; b < nBlocos; b++)
        if (i < tam[b]) blocos[off++] = bits[ini[b] + i];
    for (i = 0; i < nEc; i++)
      for (b = 0; b < nBlocos; b++)
        blocos[off++] = ec[b][i];
    memcpy(saida, blocos, (size_t)off);
  }

  // --- matriz
  q->lado = 17 + 4 * versao;
  padroes(q, versao);

  // Zigzag from bottom to top, in pairs of columns, skipping column 6 (the vertical
  // timing pattern).
  { int bit = 0, total = VER[versao].total * 8;
    int col, linha, cima = 1;
    for (col = q->lado - 1; col > 0; col -= 2) {
      if (col == 6) col--;
      for (i = 0; i < q->lado; i++) {
        linha = cima ? q->lado - 1 - i : i;
        for (j = 0; j < 2; j++) {
          int x = col - j;
          if (ehFuncao(q, x, linha)) continue;
          if (bit < total) {
            por(q, x, linha, (saida[bit >> 3] >> (7 - (bit & 7))) & 1);
            bit++;
          }
        }
      }
      cima = !cima;
    }
  }

  // --- mask: applies all 8, scores them, keeps the best
  { int melhor = -1, melhorP = 0;
    unsigned char base[QR_MAX_LADO * QR_MAX_LADO];
    memcpy(base, q->m, sizeof base);
    for (i = 0; i < 8; i++) {
      int p, x, y;
      memcpy(q->m, base, sizeof base);
      for (y = 0; y < q->lado; y++)
        for (x = 0; x < q->lado; x++)
          if (!ehFuncao(q, x, y) && mascara(i, x, y))
            q->m[y * q->lado + x] ^= 1;
      escreverFormato(q, i);
      p = penalidade(q);
      if (melhor < 0 || p < melhorP) { melhor = i; melhorP = p; }
    }
    memcpy(q->m, base, sizeof base);
    { int x, y;
      for (y = 0; y < q->lado; y++)
        for (x = 0; x < q->lado; x++)
          if (!ehFuncao(q, x, y) && mascara(melhor, x, y))
            q->m[y * q->lado + x] ^= 1; }
    escreverFormato(q, melhor);
  }
  return 1;
}
