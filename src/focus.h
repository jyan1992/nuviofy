// Spatial focus manager with COLUMN MEMORY per row.
//
// Column memory is the detail that separates good navigation from irritating navigation:
// going down from row 1 (column 5) to row 2 and back, the focus must return to
// column 5, not to column 0. tvOS does this; without it the user
// loses their place every time they change row.
#ifndef NV_FOCUS_H
#define NV_FOCUS_H

// WAS 32, and the Library grid is one focus row PER LINE of posters:
// 30 lines x 6 = 180 navigable titles, and in list display (1 column) only
// 30. Whatever went beyond that existed in the counter and never showed on screen: the
// other half of Owlphibia29's issue. 700 lines cover the whole Library grid
// (CAT_MAX + SALVOS_MAX = 4000 titles / 6). The home has its own cap
// (MAX_FIL, 32) and so does search (BU_MAX_FILEIRAS), so this only costs memory:
// ~5.6 KB per Focus, and there are five in the app.
// ANDROID: CAT_MAX there is 8000 (unlimited rows), and the grid needs
// (8000 + 2000) / 6 = 1667 lines. ~13.6 KB per Focus, never on the stack.
#ifdef NV_ANDROID
#define FOCUS_MAX_FILEIRAS 1700
#else
#define FOCUS_MAX_FILEIRAS 700
#endif

typedef struct {
  int fileira;
  int coluna;
  int colunaLembrada[FOCUS_MAX_FILEIRAS];
  int nFileiras;
  int nColunas[FOCUS_MAX_FILEIRAS];
} Foco;

void focus_iniciar(Foco *f, int nFileiras, const int *nColunas);
int  focus_mover(Foco *f, int dx, int dy);   // 1 se moveu

// GRID: up and down KEEPING the column, without memory per row.
//
// The column memory above is right for CONTENT ROWS, where each has its own
// length and the person "keeps the place" in each. In a GRID
// it is a visible defect: the search keyboard has 6 columns per row, and
// going down from the letter "f" (column 5) fell to column 0 of the next row, because
// that was where the cursor had last been IN THAT row: on "g" instead of
// "l". From the sofa this reads exactly like the report in issue #4: "if I move
// down or up, it jumps to a random letter". The Library poster grid has the
// same defect, for the same reason.
//
// Here the column is PRESERVED and only clamped to the end of the target row
// when that row is shorter (the last keyboard row has 3 keys, not 6).
int  focus_mover_grade(Foco *f, int dx, int dy);

int  focus_indice(const Foco *f, int fileira, int coluna);

#endif
