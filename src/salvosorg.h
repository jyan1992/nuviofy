// ORGANIZING THE SAVED ITEMS: the person's categories and the way the panel is seen.
//
// The request (owner, 01/10/2026): in the Saved/Social panel (salvospainel.c) the person creates OWN categories
// ("Fim de semana", "Kids"), moves saved titles into them, and chooses how the list is sorted, grouped and drawn.
//
// WHY A SEPARATE MODULE, and not new columns in salvos.txt. The saved list is the UNION of three sources (local
// list, Trakt watchlist, account library: see salvos.h), and only the first lives in a file of ours. A title that
// came from Trakt can also go into "Kids", and there is no salvos.txt row for it. So the category is a MAP
// title -> category, next to the list, and salvos.txt stays exactly as it was: no earlier version of the app reads
// a field it does not know, and the saved sync does not change at all.
//
// PER PROFILE. "Kids" is the organization of whoever is on the sofa, and the living room TV has several profiles:
// the file is salvos-org-p<perfil>.txt (the same scheme as the agenda), re-read when perfis_ativo() changes.
//
// THE FORMAT IS VERSIONED AND TOLERANT: "# nuvio salvos-org v1" on the first line, one key per line separated by
// TAB, and an unknown key is skipped. A future version that adds a key does not invalidate the file of whoever
// already uses it, and an earlier version that reads a new file just ignores what it does not know. Written by
// dados_gravar (temporary + rename).
//
// MAIN THREAD only.
#ifndef NV_SALVOSORG_H
#define NV_SALVOSORG_H

// Order within each group. The FIRST one is the usual one (the order in which the list already appeared: the local
// one in insertion order, then what only the catalog has), so that nobody opens the panel after an update and finds
// everything shuffled.
enum { SORG_ORDEM_SALVOU = 0, SORG_ORDEM_RECENTES, SORG_ORDEM_NOME,
       SORG_ORDEM_ANO, SORG_ORDEM_NOTA, SORG_ORDEM_RESTANTE, SORG_ORDEM_N };
// Groups. The default is the usual one: "Continuar" on top, "Não começados" at the bottom.
enum { SORG_GRUPO_PROGRESSO = 0, SORG_GRUPO_TIPO, SORG_GRUPO_CATEGORIA,
       SORG_GRUPO_NENHUM, SORG_GRUPO_N };
enum { SORG_ESTILO_LISTA = 0, SORG_ESTILO_GRADE, SORG_ESTILO_PAISAGEM,
       SORG_ESTILO_N };
// Social tab: the recommendations in arrival order (default) or by person.
enum { SORG_SOCIAL_RECENTES = 0, SORG_SOCIAL_PESSOA, SORG_SOCIAL_N };

#define SORG_CAT_MAX   32
#define SORG_NOME_MAX  32   // bytes, com o NUL; o teclado limita a 24 letras

// Reads the active profile's file if it has not been read yet or if the profile changed. Cheap when nothing
// changed (an integer comparison): it can be called per frame.
void sorg_carregar(void);
void sorg_recarregar(void);
// Goes up on every change (read, preference, category, move). The panel reorganizes by it, as it does with
// salvos_revisao.
unsigned sorg_revisao(void);

int  sorg_ordem(void);
int  sorg_grupo(void);
int  sorg_estilo(void);
int  sorg_social(void);
void sorg_definir_ordem(int v);
void sorg_definir_grupo(int v);
void sorg_definir_estilo(int v);
void sorg_definir_social(int v);

// Categories, in the order they were created. The `id` is stable (renaming does not change it) and is never 0:
// 0 means "no category".
int         sorg_n_categorias(void);
int         sorg_categoria_id(int i);
const char *sorg_categoria_nome_id(int id);   // NULL if it does not exist
int         sorg_categoria_indice(int id);    // -1 if it does not exist
// Creates and returns the id; with a name that already exists (case-insensitive), returns the id of the existing
// one. 0 = empty name or full list.
int  sorg_criar_categoria(const char *nome);
int  sorg_renomear_categoria(int id, const char *nome);
// The titles that were in it go back to "no category": they stay saved.
void sorg_excluir_categoria(int id);

// Category of the title (TITLE id; "tt123:1:2" counts as "tt123"), 0 = none.
int  sorg_categoria_de(const char *imdb);
// Puts the title in category `id` (0 removes it from any). Saves.
void sorg_mover(const char *imdb, int id);

// Normalizes what came from the keyboard: trims spaces at the ends, joins repeated spaces and capitalizes the first
// letter ("  fim  de semana" -> "Fim de semana"). Returns the final size.
int  sorg_nome_limpo(const char *in, char *out, int tam);

// Apaga a organizacao de todos os perfis. Chamar de sync_esquecer_usuario,
// junto de salvos_esquecer: as categorias sao tao pessoais quanto a lista.
void sorg_esquecer(void);

#endif
