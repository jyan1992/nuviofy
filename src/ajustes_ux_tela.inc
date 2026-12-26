// Catalogo de apresentacao. Incluir depois de Item/SEC/ROT/OPC/MAIS.
// A ordem do enum, CHAVE e valor[] nao participa deste mapa: reordenar aqui nao
// mexe em nada que esta no disco ou na conta.
//
// 2.0.3 (estudo ajustes-ux, aprovado pelo dono em 07/10): as categorias seguem
// com os NOMES que a comunidade conhece, mas na ordem da tarefa — Assistir
// (Reproducao, Idiomas e legendas, Fontes e addons, TV ao vivo), Telas (Tela
// inicial, Aparencia, Pagina do titulo, Cartazes e trailers) e Conta e sistema
// (Conta e servicos, Esta TV, Sobre e ajuda). O que e tecnico fica DEPOIS do
// MAIS() da categoria: uma linha "Mais opcoes · N" fechada no fim da lista, que
// o OK abre no lugar (sem terceira tela). A pilula "Avancadas" do indice abre
// todas de uma vez. uxAvancada() le esta tabela; nao ha outra lista.
// Casa (01/12/2026): grupos pela tarefa, e TODO o tecnico num grupo so no fim
// ("Avançadas"), sem "Mais opcoes" dentro de cada categoria. A escolha da fonte
// voltou para Fontes e addons; os trailers e o cartaz em foco foram para a tela
// onde aparecem. Os nomes das categorias antigas ficaram (novidades*.c abre por
// nome). Mesmas opcoes de antes, cada uma uma vez (tests/ajustes_secoes.sh).
// Casa (07/12/2026): scene families (AJS_*), used by SEC/ROTA below and by the
// scenes and sample art (ajustes_ux_visual.inc). They are the eleven old
// categories; the screen now has five sections, and each block says which
// family it came from. AJS_CARTAZES and AJS_TRAILERS are scenes only.
enum { AJS_CONTAS = 0, AJS_HOME, AJS_APARENCIA, AJS_TITULO,
       AJS_REPRODUCAO, AJS_IDIOMAS, AJS_FONTES, AJS_TVAOVIVO,
       AJS_DESEMPENHO, AJS_SOBRE, AJS_AVANCADAS, AJS_N,
       AJS_CARTAZES = AJS_N, AJS_TRAILERS };

// Casa (07/12/2026): five sections (owner, 06/12: "più ordinate e con logica",
// preview docs/anteprime/impostazioni.jpg). The old "Avançadas" category is
// gone: what is technical sits after the MAIS() of the section it belongs to.
static const Item TELA[] = {
  // ---- VOCE ----------------------------------------------------------------------
  SEC("Você", "Perfil, sincronização, Trakt, Simkl e avisos", "aj_user-round", AJS_CONTAS),
    ROTA("Perfil", AJS_CONTAS, 23),
      OPC(AJ_PERFIL_ATIVO), OPC(AJ_LEMBRAR_PERFIL), OPC(AJ_SYNC),
      OPC(AJ_PERFIL_PESQ), OPC(AJ_PERFIL_EDITAR), OPC(AJ_PERFIL_INFANTIL), OPC(AJ_SAIR),
    ROTA("Trakt e Simkl", AJS_CONTAS, 33),
      OPC(AJ_TRAKT), OPC(AJ_SIMKL), OPC(AJ_FLOPPY), OPC(AJ_WETRAKR), OPC(AJ_SALVOS_DEST), OPC(AJ_HIST_CONTA), OPC(AJ_SOCIAL), OPC(AJ_DISCORD),
    ROTA("Notificações", AJS_CONTAS, 8), OPC(AJ_ENQUETES),

  // ---- TELA INICIAL E APARENCIA --------------------------------------------------
  SEC("Tela inicial e aparência", "Estilo da home, fileiras, cores, cartazes e página do título", "aj_layout-dashboard", AJS_HOME),
    // Casa (07/12/2026): only the everyday rows stay in view (owner: "Home e
    // aspetto" had a hundred rows against the few of the preview). The rest
    // moved after MAIS() under the same headings, so each row keeps its scene
    // family and sample art.
    ROTA("Estilo", AJS_HOME, 12),
      OPC(AJ_HOME_LAYOUT), OPC(AJ_HERO_ESTILO), OPC(AJ_FUNDO_NUV), OPC(AJ_LANDSCAPE), OPC(AJ_HERO), OPC(AJ_HERO_PARADO), OPC(AJ_HERO_SINOPSE),   // Casa (2026-12-17): + static highlight
    ROTA("Tamanhos", AJS_HOME, 12),
      OPC(AJ_HERO_TAMANHO), OPC(AJ_CARTAZ_TAM), OPC(AJ_TITULOS_CARTAZ), OPC(AJ_HERO_SINOPSE_TAM), OPC(AJ_ITENS_FILEIRA), OPC(AJ_TAMANHO_UI),   // Casa (2026-12-17): + poster size; Casa (2026-12-18): + titles under the posters
    ROTA("Cartaz em foco", AJS_HOME, 13),
      OPC(AJ_EXPANDIR), OPC(AJ_BORDA_FOCO),
    ROTA("Fileiras", AJS_HOME, 0),
      OPC(AJ_FIL_ORDEM), OPC(AJ_ABAS_ESTILO), OPC(AJ_SELO_VISTO), OPC(AJ_OCULTAR_FILMES_VISTOS), OPC(AJ_BIB_HOME),
    ROTA("Continuar assistindo", AJS_HOME, 20),
      OPC(AJ_CW_LIGADO), OPC(AJ_CW_VISUAL), OPC(AJ_HERO_CW), OPC(AJ_CW_ESTILO), OPC(AJ_CW_THUMB), OPC(AJ_CW_PROXIMO), OPC(AJ_CW_ORDEM),
    ROTA("Barra lateral", AJS_HOME, 1),
      OPC(AJ_MENU_TOPO), OPC(AJ_MENU_EXPLORAR),
#if defined(NV_TOUCH_UI) || defined(NV_TECLADO_SIS)
    ROTA("Teclado e controle", AJS_APARENCIA, 9),
#endif
#ifdef NV_TOUCH_UI
    OPC(AJ_INTERFACE_MODO),
#endif
#ifdef NV_TECLADO_SIS
    OPC(AJ_TECLADO_ANDROID),
#endif
    ROTA("Cores e vidro", AJS_APARENCIA, 9),
      OPC(AJ_TEMA), OPC(AJ_FUNDO), OPC(AJ_VIDRO),
    ROTA("Texto e tamanho", AJS_APARENCIA, 38), OPC(AJ_FONTE_UI),
    ROTA("Forma dos cartazes", AJS_APARENCIA, 35), OPC(AJ_RAIO_DP),
    ROTA("Movimento e relógio", AJS_APARENCIA, 6), OPC(AJ_ANIM), OPC(AJ_RELOGIO),
    ROTA("Tela de descanso", AJS_APARENCIA, 11), OPC(AJ_ESMAECER), OPC(AJ_DESCANSO_ESTILO),
    ROTA("Página do título", AJS_TITULO, 3), OPC(AJ_DET_BLUR_NAO_VISTOS), OPC(AJ_EP_TAMANHO),
      OPC(AJ_SELO_IDADE), OPC(AJ_SELO_ESTILO), OPC(AJ_SELO_ICONES), OPC(AJ_RESUMO_FONTES),   // Casa (2026-12-15): item 52, a taste choice, so in the basic list; 2026-12-17: + age badge on/off
    // NOTAS (owner's decision, 07/10): only the eleven "Notas no titulo". The
    // eight AJ_MDB_* (which rating MDBList fetches) left the screen and stay in
    // the enum and the account: turning a rating on turns its pair and MDBList
    // on underneath (notaLigarPar).
    ROTA("Notas", AJS_TITULO, 4),
      // Casa (11/12/2026): the eleven per-source rows became one sheet, "Quais notas ver".
      OPC(AJ_NT_ORDEM), OPC(AJ_MDB_CHAVE), OPC(AJ_MDB_VISTO),
  MAIS(),
    ROTA("Estilo", AJS_HOME, 12),
      OPC(AJ_HERO_CHEIO), OPC(AJ_FUNDO_DIN), OPC(AJ_FUNDO_DIN_COR), OPC(AJ_HERO_CATALOGOS),
      OPC(AJ_HERO_GENERO), OPC(AJ_HERO_NOTAS), OPC(AJ_HERO_ANO), OPC(AJ_HERO_DURACAO),
      OPC(AJ_HERO_PASTA_DETALHES), OPC(AJ_HERO_TRANSICAO),
    ROTA("Tamanhos", AJS_HOME, 12),
      OPC(AJ_LARGURA_DP), OPC(AJ_ESPACO_FILEIRAS), OPC(AJ_ESPACO_TITULOS), OPC(AJ_ESCALA_TEXTO),
    ROTA("Cartaz em foco", AJS_HOME, 13), OPC(AJ_EXPANDIR_ATRASO), OPC(AJ_MENU_CARTAZ),
    ROTA("Fileiras", AJS_HOME, 0),
      OPC(AJ_FIL_LIMITE), OPC(AJ_OCULTAR_NLANC), OPC(AJ_NOTAS_HOME), OPC(AJ_AMIGOS_ESTILO),
      // The curation of the Hero row (#205): the source of the single card.
      OPC(AJ_CURADORIA_URL), OPC(AJ_TITULO_FIL), OPC(AJ_PALCO_FUNDO),
      OPC(AJ_ROTULOS), OPC(AJ_NOME_ADDON), OPC(AJ_SUFIXO_TIPO),
#if (defined(NV_TPK) || defined(__EMSCRIPTEN__)) && !defined(NV_TPK40)
      OPC(AJ_MIC_BUSCA),
#endif
    ROTA("Coleções", AJS_HOME, 29), OPC(AJ_COLECAO_EXIBICAO),
    ROTA("Continuar assistindo", AJS_HOME, 20),
      OPC(AJ_CW_OK), OPC(AJ_CW_FONTE), OPC(AJ_CW_BLUR_PROX), OPC(AJ_CW_NAO_EXIBIDOS),
      OPC(AJ_RETOMAR_AGORA),   // Casa (2026-12-14): next to its sibling "also in Continue watching"
      OPC(AJ_CW_RETIDO_TAMBEM), OPC(AJ_CW_FURTHEST),
    ROTA("Barra lateral", AJS_HOME, 1),
      OPC(AJ_RAIL_MODERNA), OPC(AJ_RAIL), OPC(AJ_RAIL_BLUR),
      OPC(AJ_MENU_GUIA), OPC(AJ_MENU_AGENDA), OPC(AJ_MENU_PERFIL),
    ROTA("Escolha de perfil", AJS_HOME, 31), OPC(AJ_PS_FUNDO), OPC(AJ_PS_CONTINUAR),
    ROTA("Cores e vidro", AJS_APARENCIA, 9),
      OPC(AJ_ARTE_TOM), OPC(AJ_COR_LOGO), OPC(AJ_VIDRO_CONTORNO), OPC(AJ_FOCO_ACENTO), OPC(AJ_SUAVIZAR_DEGRADES),
      OPC(AJ_VIDRO_OPAC), OPC(AJ_VIDRO_FOSCO), OPC(AJ_VIDRO_QUALIDADE),
      OPC(AJ_GRAD_CLASSICO), OPC(AJ_MURAL_TITULOS),
    ROTA("Texto e tamanho", AJS_APARENCIA, 38),
      OPC(AJ_DET_ESPACO), OPC(AJ_TAMANHO_AJUSTES), OPC(AJ_LAYOUT_AJUSTES),
    ROTA("Forma dos cartazes", AJS_APARENCIA, 35), OPC(AJ_PROF), OPC(AJ_PROF_BRILHO),
    ROTA("Movimento e relógio", AJS_APARENCIA, 6), OPC(AJ_RELOGIO_12H),
    ROTA("Logo e abertura", AJS_APARENCIA, 39), OPC(AJ_LOGO_APP), OPC(AJ_ABERTURA), OPC(AJ_ICONE_APP),
    ROTA("Tela de descanso", AJS_APARENCIA, 11), OPC(AJ_DESCANSO_FONTE),
    ROTA("Página do título", AJS_TITULO, 3), OPC(AJ_DET_VEU), OPC(AJ_DET_DATA_CHEIA),
    ROTA("Notas", AJS_TITULO, 4),
      OPC(AJ_NT_EP), OPC(AJ_MDB_LIGADO),
    ROTA("Dados do título", AJS_TITULO, 17),
      OPC(AJ_TMDB_LIGADO), OPC(AJ_TMDB_CHAVE), OPC(AJ_TMDB_ARTE), OPC(AJ_TMDB_BASICO),
      OPC(AJ_TMDB_FICHA), OPC(AJ_TMDB_DATAS), OPC(AJ_TMDB_ELENCO),
      OPC(AJ_TMDB_PROD), OPC(AJ_TMDB_REDES), OPC(AJ_TMDB_EPS),
      OPC(AJ_TMDB_TRAILERS), OPC(AJ_TMDB_MAIS), OPC(AJ_TMDB_COL), OPC(AJ_TMDB_CW),
      OPC(AJ_DET_META_EXT), OPC(AJ_DET_SO_CINEMETA),

  // ---- REPRODUCAO ----------------------------------------------------------------
  SEC("Reprodução", "Qualidade, player, idiomas, legendas, trailers e próximo episódio", "aj_circle-play", AJS_REPRODUCAO),
    ROTA("Imagem e som", AJS_REPRODUCAO, 18),
      OPC(AJ_QUALIDADE), OPC(AJ_FONTE_HDR), OPC(AJ_DV), OPC(AJ_ATMOS),
#if defined(NV_TPK) || defined(__ANDROID__)
      OPC(AJ_AUDIO_OFFSET),
#endif
#ifdef __ANDROID__
      OPC(AJ_AUDIO_PROVA),   // Casa (2026-12-12)
#endif
      OPC(AJ_PROPORCAO_PADRAO),
    // Casa (01/12/2026): "Durante o video" had nineteen rows in a row; split by
    // what each one changes on screen.
    ROTA("Comandos do player", AJS_REPRODUCAO, 22),
      OPC(AJ_PLR_ESTILO), OPC(AJ_SAIDA_PLAYER),
    ROTA("Tela de pausa", AJS_REPRODUCAO, 22),
      OPC(AJ_PAUSA_OVERLAY),
    ROTA("Abertura do vídeo", AJS_REPRODUCAO, 22),
      OPC(AJ_TELA_ABERTURA), OPC(AJ_ABERTURA_ANIM),
    ROTA("Pular e próximo episódio", AJS_REPRODUCAO, 32),
      OPC(AJ_PULAR_ABERTURA), OPC(AJ_PULAR_RESUMO),
      OPC(AJ_PULAR_CREDITOS), OPC(AJ_PROXIMO_AUTO), OPC(AJ_PROXIMO_CONTAGEM),
    ROTA("Miniatura ao avançar", AJS_REPRODUCAO, 7),
      OPC(AJ_SEEKR_LIGADO),
    ROTA("Idiomas", AJS_IDIOMAS, 21),
      OPC(AJ_IDIOMA), OPC(AJ_AUD_LINGUA), OPC(AJ_AUD_LINGUA2), OPC(AJ_LEG_LINGUA), OPC(AJ_LEG_FORCADA),
      OPC(AJ_LEG_MOSTRAR), OPC(AJ_LEG_SYNC_AUTO),
#ifdef NV_ANDROID
      // Sync by audio (F06): only the Android player delivers the PCM. On LG and
      // Samsung the row would only say "not available on this platform" (owner's
      // decision, 04/10).
      OPC(AJ_LEG_SYNC_AUDIO),
#endif
    ROTA("Legenda principal", AJS_IDIOMAS, 34),
      OPC(AJ_LEG1_TAMANHO), OPC(AJ_LEG1_FONTE), OPC(AJ_LEG1_COR),
      OPC(AJ_LEG1_FUNDO), OPC(AJ_LEG1_POSICAO),
    ROTA("Segunda legenda", AJS_IDIOMAS, 24),
      OPC(AJ_LEG_LINGUA2),
    // Casa (07/12/2026): every trailer row in one block (Home and title page).
    ROTA("Trailers", AJS_HOME, 15),
      OPC(AJ_HERO_TRAILER), OPC(AJ_FOCO_TRAILER), OPC(AJ_HERO_TRAILER_SOM), OPC(AJ_TRAILER_FONTE),
#if defined(__EMSCRIPTEN__) || defined(NV_ANDROID)
      OPC(AJ_TRAILER_AUDIO),   // on Android the YouTube trailer is playable (trailerytb.c)
#endif
#ifdef NV_TPK
      OPC(AJ_TRAILER_ZOOM_TPK),
#endif
      OPC(AJ_LOGO_TRAILER),
      OPC(AJ_DET_TRAILER_AUTO), OPC(AJ_DET_TRAILER),
  MAIS(),
    // Casa (2026-12-12): the owner asked for everyday rows in view and the rest closed
    // under "Avançadas"; moved from above, under the same headings.
    ROTA("Imagem e som", AJS_REPRODUCAO, 18),
      OPC(AJ_BRILHO_PLAYER), OPC(AJ_HDR_UI),
    ROTA("Comandos do player", AJS_REPRODUCAO, 22),
      OPC(AJ_PLR_FORMATO), OPC(AJ_PLR_FORMATO_POS), OPC(AJ_PLR_CODEC), OPC(AJ_PLR_CLASSIF),
    ROTA("Tela de pausa", AJS_REPRODUCAO, 22),
      OPC(AJ_PAUSA_ESPERA), OPC(AJ_PAUSA_COMENTARIOS), OPC(AJ_PAUSA_NOTAS), OPC(AJ_PAUSA_ELENCO),
    ROTA("Abertura do vídeo", AJS_REPRODUCAO, 22),
      OPC(AJ_ABERTURA_ADDON), OPC(AJ_ABERTURA_FUNDO), OPC(AJ_ABERTURA_ESTILO),
    ROTA("Estatísticas", AJS_REPRODUCAO, 22),
      OPC(AJ_ESTAT_TAMANHO), OPC(AJ_ESTAT_LADO),
    ROTA("Pular e próximo episódio", AJS_REPRODUCAO, 32),
      OPC(AJ_REACAO_CREDITOS), OPC(AJ_CW_CONCLUIDO), OPC(AJ_CW_MINIMO),
    ROTA("Miniatura ao avançar", AJS_REPRODUCAO, 7),
      OPC(AJ_SEEKR_CHAVE), OPC(AJ_SEEKR_TESTAR), OPC(AJ_SEEKR_FITA),
    ROTA("Legenda principal", AJS_IDIOMAS, 34),
      OPC(AJ_LEG1_OPACIDADE), OPC(AJ_LEG1_BORDA), OPC(AJ_LEG1_COR_BORDA), OPC(AJ_LEG1_NEGRITO),
      OPC(AJ_LEG1_ATRASO), OPC(AJ_LEG1_RESTAURAR),
    ROTA("Segunda legenda", AJS_IDIOMAS, 24),
      OPC(AJ_LEG2_TAMANHO), OPC(AJ_LEG2_FONTE), OPC(AJ_LEG2_COR), OPC(AJ_LEG2_OPACIDADE),
      OPC(AJ_LEG2_FUNDO), OPC(AJ_LEG2_POSICAO), OPC(AJ_LEG2_BORDA), OPC(AJ_LEG2_COR_BORDA),
      OPC(AJ_LEG2_NEGRITO), OPC(AJ_LEG2_ATRASO), OPC(AJ_LEG2_RESTAURAR), OPC(AJ_LEG2_POS),
      OPC(AJ_LEG_CONTORNO_COR),
    ROTA("Som e vídeo desta TV", AJS_REPRODUCAO, 18),
      OPC(AJ_DTS_AC3),
#ifdef NV_ANDROID
      OPC(AJ_TUNNELING), OPC(AJ_TAXA_FILME), OPC(AJ_DOWNMIX),   // Casa (2026-12-16): + downmix
#endif
#if !defined(NV_TPK) && !defined(NV_ANDROID)
      OPC(AJ_DV_MKV),
#ifdef NV_DV7_CONVERSION
      OPC(AJ_DV7),
#endif
#endif
      OPC(AJ_CACHE_SEEK), OPC(AJ_MANTER_VIDEO), OPC(AJ_RETOMADA_MORNA), OPC(AJ_MANTER_PRAZO), OPC(AJ_SEEKR_AJUSTE),
#if defined(NV_ANDROID) || (!defined(NV_TPK) && !defined(__EMSCRIPTEN__))
      OPC(AJ_BUFFER),   // webOS: DTS/Dolby Vision conversion read-ahead
#endif
#ifdef NV_ANDROID
      OPC(AJ_PLAYER_EXTERNO),
      OPC(AJ_PLAYER_ANIME),
#endif
    ROTA("Idiomas", AJS_IDIOMAS, 21), OPC(AJ_TMDB_IDIOMA),
    ROTA("Trailers", AJS_HOME, 15),
      OPC(AJ_HERO_TRAILER_ESPERA), OPC(AJ_TRAILER_QUAL), OPC(AJ_TRAILER_ASPECTO),

  // ---- FONTES E ADDONS -----------------------------------------------------------
  // Everything that decides WHERE the video and the art come from: the source
  // choice, the addons, debrid, the servers, the image providers and live TV.
  SEC("Fontes e addons", "Escolha da fonte, addons, debrid, servidores e TV ao vivo", "aj_puzzle", AJS_FONTES),
    ROTA("Escolha da fonte", AJS_FONTES, 7),
      OPC(AJ_FONTE_MANUAL), OPC(AJ_FONTE_PRIORIDADE), OPC(AJ_FONTE_IDIOMA_AUDIO),
      OPC(AJ_TAM_MAX),
    ROTA("Addons", AJS_FONTES, 5),
      OPC(AJ_ADDONS), OPC(AJ_PLUGINS),
      OPC(AJ_BUSCA_ESTILO),   // Casa (2026-12-14): the search layout is a taste choice, so it sits in the basic list
    ROTA("Debrid", AJS_FONTES, 37),
      OPC(AJ_PROVEDORES_ESCOPO), OPC(AJ_DEBRID_RD), OPC(AJ_DEBRID_TB), OPC(AJ_DEBRID_PM), OPC(AJ_DEBRID_AD),
      OPC(AJ_DEBRID_AD_TESTAR), OPC(AJ_DEBRID_RD_TESTAR),
      OPC(AJ_DEBRID_TB_TESTAR), OPC(AJ_DEBRID_PM_TESTAR),
    ROTA("Servidores pessoais", AJS_FONTES, 10),
      OPC(AJ_JF_LIGADO), OPC(AJ_JF_SERVIDOR), OPC(AJ_JF_ENTRAR), OPC(AJ_JF_SAIR),
      OPC(AJ_EM_SERVIDOR), OPC(AJ_EM_ENTRAR), OPC(AJ_EM_SAIR),
      OPC(AJ_PX_ENTRAR), OPC(AJ_PX_SERVIDOR), OPC(AJ_PX_SAIR),
    ROTA("De onde vem a arte", AJS_FONTES, 27),
      OPC(AJ_HERO_FUNDO), OPC(AJ_POSTER_PROV),
    ROTA("Contas de TV ao vivo", AJS_TVAOVIVO, 2),
      OPC(AJ_IPTV_ORDEM), OPC(AJ_IPTV_CONTA), OPC(AJ_IPTV_CELULAR), OPC(AJ_IPTV_NOME), OPC(AJ_IPTV_ATIVA),
      OPC(AJ_IPTV_LISTA_STALKER), OPC(AJ_IPTV_ADD_STALKER),
      OPC(AJ_IPTV_LISTA_XTREAM), OPC(AJ_IPTV_ADD_XTREAM),
      OPC(AJ_IPTV_LISTA_M3U), OPC(AJ_IPTV_ADD_M3U),
      OPC(AJ_IPTV_REMOVER), OPC(AJ_IPTV_ACOES), OPC(AJ_IPTV_EXCLUIR),
      OPC(AJ_XTREAM_SERVIDOR), OPC(AJ_XTREAM_USUARIO), OPC(AJ_XTREAM_SENHA),
      OPC(AJ_XTREAM_CONTA), OPC(AJ_XTREAM_CONEXOES), OPC(AJ_XTREAM_LIMPAR), OPC(AJ_STALKER_PORTAL),
      OPC(AJ_STALKER_MAC), OPC(AJ_STALKER_LIMPAR),
      OPC(AJ_M3U_URL), OPC(AJ_M3U_EPG), OPC(AJ_M3U_LIMPAR),
      OPC(AJ_IPTV_SALVAR), OPC(AJ_IPTV_CANCELAR),
    ROTA("Guia de TV", AJS_TVAOVIVO, 19),
      OPC(AJ_GUIA_ORDEM), OPC(AJ_GUIA_FONTE), OPC(AJ_GUIA_RECARREGAR), OPC(AJ_EPG_PAIS), OPC(AJ_GUIA_CATEGORIAS),
      OPC(AJ_LIVE_SETAS),   // Casa (2026-12-15): an everyday choice, so in the basic list
      OPC(AJ_URL_LISTA), OPC(AJ_URL_M3U_ADD), OPC(AJ_URL_XMLTV_ADD), OPC(AJ_URL_REM),
  MAIS(),
    // Casa (2026-12-12): the owner asked for everyday rows in view and the rest closed
    // under "Avançadas"; moved from above, under the same headings.
    ROTA("Escolha da fonte", AJS_FONTES, 7),
      OPC(AJ_FONTE_PRAZO), OPC(AJ_FONTE_REPOR), OPC(AJ_FONTE_GRUPO), OPC(AJ_FONTE_GRUPO_SESSOES),
      OPC(AJ_LINK_REUSAR), OPC(AJ_LINK_PRAZO),
    ROTA("Addons", AJS_FONTES, 5),
      OPC(AJ_ADDONS_PRINCIPAL), OPC(AJ_BUSCA_CINEMETA), OPC(AJ_BUSCA_NUVIO), OPC(AJ_BUSCA_ORIGEM),   // #311
    ROTA("Falha na reprodução", AJS_FONTES, 28),
      OPC(AJ_FILTROS_FONTES), OPC(AJ_FALHA_PROVEDORES), OPC(AJ_FALHA_PROVEDOR_ORDEM),
      OPC(AJ_FALHA_ADDONS), OPC(AJ_FALHA_ADDON_ORDEM), OPC(AJ_FALHA_ADDON_LIMITE),
    ROTA("De onde vem a arte", AJS_FONTES, 27),
      OPC(AJ_HERO_ARTE_DIF), OPC(AJ_FANART_CHAVE),
    ROTA("Guia de TV", AJS_TVAOVIVO, 19),
      OPC(AJ_EPG_MEMORIA), OPC(AJ_LIVETV_SUGERIR),
    ROTA("Se o canal não abre", AJS_TVAOVIVO, 14),
      OPC(AJ_LIVETV_RES), OPC(AJ_LIVETV_ESPERA),   // Casa (11/12/2026): the check moved to "Algum problema?" in System
    ROTA("Escolha da fonte", AJS_REPRODUCAO, 7),
      // #310: the official app's "Auto-play streams" (fonteregra.h).
      OPC(AJ_FONTE_REGEX), OPC(AJ_FONTE_REGEX_PADRAO), OPC(AJ_FONTE_REGEX_MODELO),
      OPC(AJ_FONTE_ESCOPO), OPC(AJ_FONTE_ADDONS_PERM), OPC(AJ_FONTE_PLUGINS_PERM),
      OPC(AJ_FONTE_ORDEM), OPC(AJ_FONTE_ORDEM_USO), OPC(AJ_FONTE_OUTROS),
      OPC(AJ_FONTE_AUTO), OPC(AJ_FONTE_TOCAR_CONFERINDO), OPC(AJ_FONTE_AQUECER),
      OPC(AJ_FONTE_CONFERIR_VARIAS), OPC(AJ_FONTE_PREPARAR),
#ifdef NV_ANDROID
      OPC(AJ_FONTE_PRECARREGAR),   // only Android has the player preload
#endif
      OPC(AJ_TAM_MIN), OPC(AJ_FONTE_TEXTO), OPC(AJ_FONTE_ORDEM_ADDON), OPC(AJ_FONTE_GRUPO_IDIOMA), OPC(AJ_SELOS_CORES),   // Casa (2026-12-18): + language groups
      OPC(AJ_SELOS_PACOTE), OPC(AJ_SELOS_PACOTE_ADD), OPC(AJ_SELOS_PACOTE_REM),
    ROTA("De onde vem a arte", AJS_FONTES, 27),
      OPC(AJ_ADDON_POSTER), OPC(AJ_ADDON_FUNDO), OPC(AJ_ADDON_LOGO),
      OPC(AJ_COL_ARTE_CONTA), OPC(AJ_POSTER_INST), OPC(AJ_POSTER_TOKEN),
      OPC(AJ_POSTER_EXTRA), OPC(AJ_POSTER_CHAVE), OPC(AJ_POSTER_MODELO),
      OPC(AJ_POSTER_TESTAR),
    ROTA("TV ao vivo", AJS_TVAOVIVO, 14),
      OPC(AJ_LIVETV_FORMATO), OPC(AJ_LIVETV_MODO), OPC(AJ_LIVETV_PROXY),

  // ---- SISTEMA -------------------------------------------------------------------
  SEC("Sistema", "Esta TV, guia, versão, atualização e registros", "aj_monitor-cog", AJS_SOBRE),
    // Casa (11/12/2026): "Hai problemi?" was spread over five places (a v2 card
    // unreachable from the 5-group view, Esta TV, Fontes, the guide chapter and
    // the log panel). One block first in System, one problem per row, each
    // row its one fixing action (labels in rotuloNovo).
    ROTSA("Algum problema?", "escolha o que está acontecendo", AJS_SOBRE, 30),
      OPC(AJ_LIVETV_DIAG), OPC(AJ_VELOCIDADE), OPC(AJ_DIAGNOSTICO),
#ifdef NV_ANDROID
      OPC(AJ_LIMPAR_CACHE),
#endif
      OPC(AJ_VER_REGISTRO), OPC(AJ_ENVIAR_LOG), OPC(AJ_ATUALIZAR),
    ROTA("Esta TV", AJS_DESEMPENHO, 26),
      OPC(AJ_RESOLUCAO), OPC(AJ_QUALIDADE_IMG),
      OPC(AJ_NAV_RAPIDA), OPC(AJ_ESPACO),
    ROTA("Sobre e ajuda", AJS_SOBRE, 30),
      OPC(AJ_GUIA),
      OPC(AJ_SEGNALA),   // Casa (2026-12-15): "Report a problem", QR to the short log
      OPC(AJ_NOVIDADES20), OPC(AJ_DICASCONTROLE),
      OPC(AJ_APOIAR),
      OPC(AJ_AVISO_LEGAL),
    ROTSA("App", "", AJS_SOBRE, 30), OPC(AJ_VERSAO_I),
      OPC(AJ_CANAL_ATUAL),   // Casa (2026-12-14): Beta / Alpha, under the version it decides
  MAIS(),
    // Casa (2026-12-12): the owner asked for everyday rows in view and the rest closed
    // under "Avançadas"; moved from above, under the same headings.
    ROTA("Esta TV", AJS_DESEMPENHO, 26),
      OPC(AJ_GPU_EFEITOS), OPC(AJ_AMPLIAR_UI), OPC(AJ_AMPLIACAO_ALGO), OPC(AJ_AMPLIACAO_NITIDEZ),
      OPC(AJ_HDR_INTERFACE), OPC(AJ_MEDIDOR),
    ROTSA("Registro", "para quem faz o app", AJS_SOBRE, 25),
      OPC(AJ_ENVIO_AUTO), OPC(AJ_LOG_REDE),
#ifdef NV_ANDROID
      OPC(AJ_BAIXAR_REGISTRO),
#endif
    ROTA("Memória", AJS_DESEMPENHO, 26), OPC(AJ_TEX_MB),
#ifndef __EMSCRIPTEN__
    // .wgt: no TCP/UDP socket in the browser, no engine; P2P hidden (a8e7685d).
    // #205: Android also lists the USB stick (NuvioActivity.volumesExternos).
    ROTA("P2P", AJS_REPRODUCAO, 26), OPC(AJ_P2P_LIGADO), OPC(AJ_P2P_URL), OPC(AJ_P2P_TESTAR),
#if !defined(NV_ANDROID) || defined(NV_P2P_MOTOR)
    OPC(AJ_P2P_LIMITE), OPC(AJ_P2P_DESTINO),
#endif
#endif
};
#define AJ_N_TELA (int)(sizeof TELA / sizeof *TELA)
#define AJ_MAX_SECOES 16

// Texto exibido no painel ao selecionar uma categoria. Mesma ordem dos SECs.
static const char *SECAO_AJUDA[] = {
  "Perfil desta TV, sincronização, Trakt, Simkl e notificações.",
  "Estilo da home, fileiras, cores, cartazes e página do título",
  "Qualidade, player, idiomas, legendas, trailers e próximo episódio",
  "Escolha da fonte, addons, debrid, servidores e TV ao vivo",
  "Esta TV, guia, versão, atualização e registros",
};

// AVANCADA = vem depois do MAIS() da propria categoria. Calculado uma vez em
// montarTela (ajustes.c); a busca e os atalhos perguntam por aqui.
static unsigned char uxAvancadaTab[AJ_N];
static void montarTela(void);
static int uxAvancada(int op) {
  montarTela();
  return op >= 0 && op < AJ_N && uxAvancadaTab[op];
}
