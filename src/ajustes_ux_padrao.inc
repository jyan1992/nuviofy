  // Casa (2026-12-13): the factory values of Nuviofy are the owner's own setup of today, at his
  // request ("as a base I would keep settings like mine; only the language changes"). Left out on
  // purpose: interface and TMDB language (they follow the device), the audio offset (his TV only),
  // rows, accounts and keys. A few older notes below describe the values of the original app.
  0, 0, 0,          /* qualidade, DV, Atmos */
  0,                /* idioma de legenda: 0 = seguir a conta */
  // AUDIO NO ORIGINAL POR PADRAO (LING_OPC_ORIGINAL, o indice do "~" em
  // OPCOES_COD em linguas.c). Ele NAO e mais o ultimo item: os idiomas novos
  // entram depois dele justamente para este indice nao mudar, porque este
  // arquivo grava o INDICE da opcao e mover o "~" reinterpreta ajustes.txt ja
  // salvo. Ver o comentario em linguas.c.
  // Pedido do dono: "o que eu quero que seja padrao e tocar o audio na
  // linguagem original". Antes era 0 = "Da conta", e uma conta com "Portugues"
  // salvo fazia o app pular para a dublagem sem ninguem ter pedido naquele
  // filme.
  //
  // SO VALE PARA INSTALACAO NOVA: quem ja tem ajustes.txt continua com o que
  // esta gravado la, porque o arquivo ganha do padrao — de proposito, senao
  // toda atualizacao desfaria escolha de usuario.
  // Casa (2026-12-12): back to 0 = the account's language. With "Original" here an
  // Italian account heard English in files that had the Italian track. The original
  // language is still the last resort of audioesc_escolher.
  0,                /* idioma de audio: 0 = seguir a conta */
  0,                /* painel ao pausar: ligado (o default do web) */
  1,                /* escolher a fonte ao reproduzir: DESLIGADO (V_LIGA: 1 = Desligado) */
  0,                /* fonte automatica: melhor fonte (a regra de sempre) */
  2,                /* outra fonte se falhar: ate 2 (eram 7 fixas ate a 1.4.3) */
  0,                /* texto das fontes: do Nuvio */

  1,                /* landscape posters: Off */
  0,                /* fundo em tela cheia: LIGADO (perfil; fabrica: desligado) */
  0,                /* background do hero: seleção automática */
  1,                /* destaque com outra arte: DESLIGADO (mesma foto do card, 19/09) */
  1,                /* trailer no destaque: DESLIGADO (V_LIGA: 1 = Desligado) */

  FIL_LIMITE_PADRAO,/* row limit: 7 on TVs, 16 on Android (mirror of fileiras.h) */
  0,                /* ordenar fileiras: acao */
  // AQUI HAVIA `1, /* resetar foco ao iniciar */`, UMA OPCAO QUE NAO EXISTE
  // no enum (entrou em 876742e so neste vetor). Esta lista e POSICIONAL: cada
  // padrao de AJ_RAIL ate AJ_RESOLUCAO caia na opcao SEGUINTE, e so voltava
  // a alinhar porque faltava o de AJ_TEMA la embaixo. Quem instalava do zero
  // nascia com barra fixa, barra moderna ligada, animacoes reduzidas e o
  // cartao com largura 0 e ARREDONDAMENTO 126 dp — a "pilula" que o dono viu
  // na janela do tests/heroarte_shot.sh (22/09), que roda sem ajustes.txt.
  // Quem ja tem ajustes.txt nao muda: o arquivo ganha do padrao.
  // tests/ajustes_padroes.sh confere os padroes desta faixa um a um.

  0,                /* barra lateral: recolhida (perfil; fabrica: fixa) */
  1,                /* barra lateral moderna: desligada */
  0,                /* desfoque da barra moderna: ligado (perfil) */
  0,                /* mostrar destaque: ligado */
  0,                /* catalogos do destaque: leitura */
  0,                /* fundo da escolha de perfil: automatico (padrao de fabrica, #90) */
  1,                /* Discover location: second option */
  // DESLIGADO por padrao: o cartaz ja traz o titulo impresso na arte, e repetir
  // o nome logo abaixo e a mesma informacao duas vezes ocupando altura de
  // fileira. Continua sendo ajuste — quem quiser o rotulo liga em Ajustes.
  0,                /* poster labels: On */
  1,                /* add-on name: Off */
  0,                /* tipo de conteudo: ligado */
  1,                /* ocultar nao lancados: desligado */
  0,                /* avaliacoes gerais: mostrar (SHOW_ALL) */
  1,                /* gradiente de foco classico: desligado */

  0,                /* continuar assistindo: ligado */
  0,                /* OK no card: retomar (cwOkLocal; 1 = abrir pagina) */
  0,                /* fonte do continuar: ambas (o comportamento de sempre) */
  1,                /* Continue watching card style: second option */
  0,                /* miniatura do episodio: ligada */
  1,                /* desfocar proximo: desligado */
  0,                /* proximo do episodio mais alto: ligado */
  1,                /* show unaired next up: Off */
  0,                /* ordenacao: padrao */

  1,                /* desfocar nao assistidos: desligado */
  0,                /* botao de trailer: ligado */
  0,                /* metadados externos: ligado */
  1,                /* full release date: Off */
  100,              /* escurecimento do fundo do titulo: vinheta inteira */
  0,                /* trailer automatico na pagina de titulo: ligado */
  1,                /* trailer quality: second option */
  0,                /* proporcao do trailer: zoom cinema */
  0,                /* fonte do trailer: automatico (Apple -> IMDb -> YouTube) */

  0,                /* expandir poster ao focar: ligado (DEFAULT do web) */
  0,                /* expand delay: none */
  1,                /* navegacao horizontal rapida: desligada (fabrica) */
  0,                /* borda no cartaz em foco: ligada (o foco de sempre) */

  0,                /* efeito de profundidade: ligado (2.0.5: e o reflexo do foco) */
  0,                /* brilho da borda (sem uso desde a 2.0.5; so a conta) */
  26,               /* focus reflection strength */
  0,                /* cobertura da borda */
  0, 0, 0, 0, 0,    /* profundidade em posters, cw, episodios, elenco, trailers */

  160,              /* item width, dp */
  5,                /* corner radius, dp */
  1,                /* qualidade da imagem: Padrão (0 Baixa, 1 Padrão, 2 Alta) */

  // Idioma 0 = Automatico: a conta (tmdb_language, depois o idioma de legenda),
  // depois o idioma da TV, depois English. O padrao NAO e o do dono do pacote:
  // quem instala vem do release publico, e ler uma interface em portugues sem
  // ter escolhido e pior do que ler em ingles sem ter escolhido — por isso o
  // ultimo degrau e o ingles. Quem prefere outro troca em Ajustes -> Interface,
  // e a escolha fica gravada (e desliga o automatico).
  0, 2, 0,          /* language, animations Automatic, resolution Automatic */
  0,                /* tema (cor de destaque): Casa (07/12/2026) white by default, as on Netflix; red and Da arte stay a choice */
  0,                /* cor da logo (so com tema dinamico): ligada */
  // O COMENTARIO ANTIGO AQUI ESTAVA ERRADO, e o erro so nao machucou por sorte.
  // Ele dizia `0, 0, /* versao, espaco */` logo depois do idioma, mas esta
  // lista e POSICIONAL: entre AJ_ANIM e AJ_VERSAO_I existem SETE opcoes de
  // conta (perfil, sync, addons, onde o + salva, trakt, simkl, sair). Aqueles
  // dois zeros caiam em AJ_PERFIL_ATIVO e AJ_SYNC, nao em versao e espaco — e
  // versao e espaco ficavam com o zero da inicializacao parcial, que por acaso
  // e o valor certo para uma linha de leitura. A primeira opcao com padrao
  // DIFERENTE de zero nesta faixa (a de agora) teria caido no lugar errado.
  // Explicitados um a um, e nao contados de cabeca.
  0, 0, 0,          /* perfil, sincronizacao, addons: linhas de leitura/acao */
  // AS SETE DO STALKER E DO XTREAM FALTAVAM AQUI (#149). Elas entraram no enum
  // entre os addons e "onde o + salva" sem entrar nesta lista, e dali para
  // baixo cada padrao caiu sete casas antes: o 1 de "envio sozinho" pousava em
  // "onde o + salva" (que por acaso tambem nasce 1, e por isso nada se viu), e
  // o envio ficava no 0 da inicializacao parcial. O remendo que forcava o
  // desligado em ajustes_iniciar apagava a escolha da pessoa a cada abertura
  // da tela, que e o #149.
  0, 0, 0,          /* portal Stalker, MAC, remover: acoes */
  0, 0, 0, 0,       /* servidor, usuario, senha Xtream, remover: acoes */
  0, 0,             /* conta Xtream (leitura); grade: automatica */
  1,                /* onde o + salva: watchlist do Trakt (ver V_SALVOS) */
  0, 0, 0,          /* trakt, simkl, sair: acoes */
  // ENVIO SOZINHO LIGADO DE FABRICA (dono, 26/09/2026: "melhor deixar
  // automatico o log, isso que ajuda a gente"). O registro nao leva senha nem
  // chave, e e dele que sai a triagem. No Tizen o cartao de consentimento
  // (telemetria.c) continua perguntando na primeira abertura, e o nao grava.
  0, 0, 0, 0,       /* versao, atualizar, registro, envio sozinho: LIGADO */
  0,                /* espaco */
  0,                /* memoria para imagens: automatico */

  // Integracoes — TMDB. Tudo LIGADO de fabrica neste app: o enriquecimento por
  // TMDB sempre foi incondicional aqui, e nascer desligado removeria da tela
  // dados que o usuario ja ve (elenco com foto, ficha, trailers). A escolha da
  // conta continua mandando quando a chave chega no blob — este e so o ponto
  // de partida de quem nunca abriu o ajuste em lugar nenhum.
  0,                /* tmdb ligado */
  0,                /* idioma: da interface */
  0, 0, 0, 0, 0, 0, 0, /* arte, basico, ficha, datas, elenco, produtoras, redes */
  0, 0, 0, 0,       /* episodios, trailers, mais como este, colecoes */
  0,                /* enriquecer continuar assistindo */
  // MDBList: idem — a conta que traz a chave, e a consulta sempre correu.
  0,                /* mdblist ligado */
  0,                /* chave: leitura */
  0, 0, 0, 1, 0, 0, 1, 0, /* trakt, imdb, tmdb, letterboxd (Off), tomatoes,
                           audience, metacritic (Off), mal */
  0,                /* chave do fanart.tv: acao (o valor mora em fanart.txt) */
  0,                /* diagnostico */
  0,                /* teste de velocidade: acao */
  0, 0, 0, 0,       /* explorar, guia, agenda, perfil na barra lateral: ligados */
  2,                /* trailer of the focused card: third mode (AJ_TRAILER_CARTAZ_*) */
  0,                /* itens por fileira: 12, como sempre foi (ver V_ITENS_FIL) */
  TXT_FAMILIA_INTER,/* fonte da interface: independente da legenda */
  0,                /* efeitos visuais do .tpk: automatico (adaptativo, ate o nivel 1) */
  0,                /* glass interface: On */
  1,                /* servidor P2P: DESLIGADO (V_LIGA: 1 = Desligado) */
  0, 0,             /* endereco, testar: acoes */
  0,                /* posteres personalizados: DESLIGADO (indice 0) */
  0, 0, 0, 0, 0, 0,/* endereco, token, parametros, chave, modelo, testar: acoes */
  // Casa (2026-12-19): Opera is the home of a fresh install (owner: "di default nelle nuove installazioni"). A saved
  // file keeps its homeLayoutLocal, so whoever already picked or got Nuviofy stays on it.
  HOME_LAYOUT_OPERA, /* Home layout: Opera */
  0, 0, 0, 0, 0, 0, 0, 0, /* chaves e testes de debrid: acoes */
  1,                /* usar sempre o Cinemeta: DESLIGADO (V_LIGA: 1 = Desligado) -> catalogo primeiro */
  // Notas na linha do titulo. V_LIGA: 0 = Ligado.
  // Casa (2026-12-18): all Off from the factory: the green thumb (the average of the ratings, polegar.h) is the only
  // rating shown by default on the home hero, the title page and the episode cards (owner). Each source is opt-in;
  // older files keep the choices people made (notaTituloMigrar in ajustes.c).
  1, 1, 1, 1, 1,   /* imdb, tomates, popcornmeter, metacritic, metacritic usuarios */
  1, 1, 1, 1, 1, 1,/* trakt, tmdb, letterboxd, mal, ebert, nota do mdblist */
  1,                /* perfil pesquisavel: DESLIGADO (V_LIGA: 1 = Desligado). Padrao de todo mundo. */
  0,                /* meu perfil publico: acao */
  0,                /* glass contour: On (aesthetic, never automatic) */
#ifdef __ANDROID__
  0,                /* Casa: som do trailer LIGADO no Android (dono, 01/12/2026: "sui trailer non c'e' l'audio") */
#else
  1,                /* som do trailer no destaque: DESLIGADO (V_LIGA: 1 = Desligado) */
#endif
  30,               /* hero trailer delay: 3.0 s (tenths of a second) */
  90,               /* percentual assistido: 90%, o numero fixo de antes */
  1,                /* addons do perfil principal: DESLIGADO (V_LIGA: 1); dono 09/10 */
  0,                /* transicao do destaque: Deslizar */
  // Arte do addon: todas DESLIGADAS (V_LIGA: 1 = Desligado) — o visual de antes.
  1, 1, 1, 1,       /* posteres, fundo, logo do addon; arte das pastas da conta */
  // LIGADO: e o que o oficial mostra com o pacote de selos da wiki importado,
  // e o pedido do #198. Quem prefere a fileira branca de antes desliga.
  1,                /* selos coloridos: DESLIGADO (V_LIGA: 1 = Desligado); Glass UI = todos brancos */
  1,                /* som do trailer na pagina do titulo: DESLIGADO (V_LIGA: 1 = Desligado) */
  0, 0, 0,          /* Live TV: resolucao, formato do Xtream e espera automaticos */
  0,                /* diagnostico da Live TV: acao */
  0,                /* modo do player da Live TV: A, o load de sempre */
  0,                /* proxy de TS da Live TV: LIGADO (V_LIGA: 0 = Ligado) */
  0,                /* relogio na tela: LIGADO (V_LIGA: 0 = Ligado), o de sempre */
  0,                /* posicao do relogio: Automatica, a de sempre */
  0,                /* selo de assistido nos posteres: LIGADO (V_LIGA: 0 = Ligado) */
  // Seekr DESLIGADO (V_LIGA: 1 = Desligado): sem chave nao ha o que mostrar, e
  // cada titulo aberto gasta uma consulta da cota diaria da pessoa.
  0,                /* Seekr thumbnails: On, does nothing until a key is entered */
  0, 0,             /* chave e teste do Seekr: acoes */
  0,                /* thumbnail strip: On */
  0,                /* sincronia da miniatura: 0 s (a documentacao: nada automatico) */
  0,                /* ao sair do player: a home, minimizando na ilha (com o relogio) */
  0,                /* perguntar o que achou nos creditos: LIGADO (V_LIGA: 0 = Ligado) */
  2,                /* espera pelos add-ons: 5 s (#221; indice 2 da lista do #202) */
  0,                /* ver o registro na tela: acao */
  0,                /* medidor de desempenho: DESLIGADO (V_MEDIDOR: 0 = Desligado) */
  0,                /* guia de uso: acao */
  0, 0, 0,          /* pacote de selos (espelho de selospacote_ativo), adicionar e remover: o embutido */
  UI_SIZE_AUTO,     /* Untouched interface size follows the physical panel. */
  2,                /* fundo: Frost desde a 2.0 (FUNDO_FROST; dono, 05/10/2026) */
  0,                /* glass opacity: 60%, owner default */
  2,                /* frosted glass: Automatic */

  0, /* app icon: Original */

  0, /* Discord action; appended to preserve option indices */
  2, /* Settings size: 100%, independent of global UI zoom */
  1, /* hide corner logo during trailer: Desligado (V_LIGA: 1 = Desligado) */
  0, /* second subtitle language: Da conta (F04) */
  1, /* subtitle sync by audio: Desligado (V_LIGA: 1 = Desligado) (F06) */
  1, /* seek cache on disk: first size */
  1, /* experimental trailer zoom, .tpk only: Desligado (V_LIGA: 1 = Desligado) (#241) */
  0, /* plugins: action (state lives in plugins.c, F09) */
  1, 0, 0, 0, /* personal servers (F11): OFF (V_LIGA: 1 = Desligado); actions */
  1, /* show advanced options (R6): Desligado (V_LIGA: 1 = Desligado) */
  0, 0, 0, 0, 0, /* second subtitle (R4): No topo; Automatico; Igual a principal x3 */
  0, 0, 0, 0, 0, 0, /* Emby (address, sign in, sign out) and Plex (sign in, server, sign out): actions */
  0, 2, /* automatic source (R9b): Balance; HDR and Dolby Vision: third option */
  0, 0, /* 2.0 (N1): app logo: Novo; app opening: Padrao */
  0, /* receive polls (N3): Ligado (V_LIGA: 0 = Ligado) */
  0, /* search Cinemeta (#231): Ligado (V_LIGA: 0 = Ligado), as before */
  0, /* rest screen delay: Casa (05/12/2026): off by default */
  1, /* player UI brightness (OLED): 80% */
  0, /* 2.0 guide (Sobre e ajuda › Novidades 2.0): action */
  0, /* keep the video ready on exit: On */
  0, /* rest screen style: Vitrine */
  0, /* showcase titles: Catalogo */
  0, /* clock format: 24 horas */
  0, 0, /* automatic source size range: max and min, Sem limite */
  0, /* support the project (Sobre e ajuda): action */
  0, /* forced subtitle when the audio is in your language (#287): Ligado (V_LIGA: 0 = Ligado) */
  0, /* content rating in the player: Ligado (V_LIGA: 0) */
  0, /* auto-play scope (#202): Todas as fontes (ALL_SOURCES, the official default) */
  0, 0, /* allowed add-ons / plugins: actions (lists live in fonteregra.c; empty = all) */
  0, /* use the others when the allowed have none: Ligado (V_LIGA: 0 = Ligado) */
  0, /* regex match: Desligada */
  0, 0, /* regex pattern (action) and preset mirror (Personalizado) */
  100, 100, /* Home spacing: between rows and between titles, 100% = as measured */
  0, /* default aspect ratio: Ultimo usado */
  0, /* also in Continue watching (2.0.2). Casa: Ligado (V_LIGA 0), o titulo fica tambem na fileira */
  0, /* continue on the profile picker (#303): Ligado (V_LIGA: 0 = Ligado) = as before */
#ifdef NV_TPK
  1, /* DTS/TrueHD on the Samsung .tpk: 5.1 (Dolby Digital) (0 = off, 2 = stereo AAC) */
#else
  0, /* DTS converted to: Estereo (AAC) = the proven path */
#endif
  1, /* Dolby Vision in MKV (2.0.2, experimental): Desligado */
  0, /* send history to the Nuvio account (2.0.2, per profile): Ligado */
  1, /* social features: Off */
  0, 0, /* add-on order (action; list lives in fonteregra.c) and use of it: Nao */
  0, /* play while verifying the first auto source (2.0.2): Ligado */
  0, /* warm connections when a title opens (2.0.2): Ligado */
  0, /* check several sources at once (2.0.2; only sources ready on the debrid): Ligado */
  1, /* prepare the source when a title opens (2.0.2): Desligado */
  0, /* next episode in Continue watching (#203): On. Casa (2026-12-13): it was Off, so a series never came back with its new episodes */
  0, 0, /* search (#311): Nuvio results First; show the source on result groups: Ligado */
  0, /* Settings layout (#339): Painel = the card grid and the art beside the list */
  0, /* P2P space limit (#334): Automatico */
  0, /* P2P cache location (#205): Interno */
  0, /* Source display order (#400): Por qualidade, local */
  0, /* Sincronia automática da legenda: Ligado, local */
  0, /* Mostrar no player (#425): Só meus idiomas; sem preferencia, todas */
  0, /* Aviso legal: acao */
  0, /* Brilho da interface em HDR (#205): Automatico, local */
  0, /* Tela de abertura do video (#205): Cinema, local */
  1, /* minimum progress to enter Continue watching (#326): 1% */
  0, /* player buffer size (#338, Android only): Automatico */
  1, 1, /* auto-skip intro and recap (#329): Desligado */
  0, /* next episode auto-play: On */
  1, /* auto-skip credits, only with a real start+end marker: Desligado */
  10, /* next episode countdown, seconds */
  2, /* interface mode: Auto; saved TV=0 and Mobile=1 retain their meaning */
  0, /* Mic button in search (.tpk): Automatico, local */
  0, /* menu position (#461): Na lateral, the rail as always */
  0, /* collection tabs style (#205): Chips, as always */
  0, /* Android keyboard: Automatico, the IME opens by itself as always */
  0, /* subtitle outline colour (#475): Preto, as always */
  1, 0, /* provider failover off; order action */
  3, 3, 3, 3, /* total links per native provider */
  1, 0, 3, /* addon failover off; instance order action; total links */
  0, 0, /* #492: warm resume ON; keep-alive duration 2 minutes */
  0, /* live statistics size (#338): remember the last one */
  1, /* hide watched movies (#366): Desligado, per profile on this device */
  0, /* live statistics side: Direita */
  0, /* remote tips: action */
  0, /* show genre under the hero logo: Ligado, as always */
  1, /* addon name on the Cinema opening (#205): Desligado, local */
  0, 0, 0, 0, /* hero synopsis/ratings/year/runtime: Ligado, the look as always */
  0, /* curation address (#205): action; the URL lives in curadoria.txt */
  1, /* opening screen backdrop (#508): Arte (sharp + veil, A3), local */
  1, /* hero synopsis size: Large */
  1, /* episode card size (#205): Medio, as always */
  1, /* video preload and next episode buffer: Desligado, independent source setting */
  0, /* provider setup: shared legacy accounts; choice itself belongs to this profile */
  0, /* Mural tile titles (#521): Ligado, as always, local */
  0, /* friends row: Feed (9A) */
  1, /* audio language in the automatic choice: Off */
  0, /* second audio language: Da conta */
#ifdef NV_ANDROID
  0, /* Baixar registro: acao local, sem preferencia gravada */
#endif
  0, 0, 0, /* shared exclusions parent, max-size view, release-group editor */
  120, 0, 0, 0, 0, 3, 1, 0, 1, 0, 0, /* primary style views; player.txt is authoritative */
  0, 0, 0, 0, 0, 0, 0, /* secondary appearance inherits primary, manual delay0 */
  0, /* collection default view (#362): Automatic, existing layout */
  0, /* external player (#501): Internal */
  0, /* trailer audio: Automatic */
  0, /* anime player (#205): Same as Player */
  0, /* opening screen style (#205): Center (A3) */
  0, /* poster menu: Full, device-local */
  0, /* row title style (#205): Classic */
  0, /* glass quality: Automatica */
  0, /* Dynamic layout background (#205): Gray */
  12, /* Dynamic layout background colour (#205): Ocean */
  2, /* text and component scale: 100% */
  0, 0, /* prefer binge group (the hand pick for the whole show + the auto memory) Ligado, across sessions Ligado */
  0, 5, /* reuse last link: Ligado (owner, 16/10), 24 h */
  1, /* title page row spacing: Normal */
  1, /* accent focus: Off (gray plate) */
  0, /* title line rating order: Default */
  0, /* art tone: Vivid, identical to existing art colors */
  0, /* Modern Stage background: Black */
  0, 0, 0, 0, /* URL lists and guides (Guia de TV, M9): choice (none) and three actions */
  0, /* episode card rating: follow the title line */
  0, /* suggest Live TV categories: On, names only */
  0, /* #578: audio presentation offset, unchanged by default */
  0, /* Xtream limited connections: Auto; account storage owns the value. */
  2, /* interface scaling: Automatic */
  0, 0, 0, 0, 0, /* guide source, refresh and M3U actions */

  0, 0, 0, 0, 0, 0, 0, /* native Live TV account registry views/actions */
  0, 0, 0, /* saved accounts by provider type */
  0, 0, 0, 0, /* account actions, confirmation, Save and Cancel */
  0, 0, /* guide category/account order and account reorder action */
  0, 0, /* EPG memory policy and hidden-category editor */
  1, /* #507: Library row on Home: Off */
  0, /* upscaling algorithm: Automatic (default) */
  2, /* upscaling RCAS sharpness, 0..4 */
  0, /* experimental HDR menus: Off */
  0, /* clear cache action */
  0, /* tunneled playback: Off */
  1, /* experimental P7 conversion: Off until explicitly enabled */
  1, /* log page on the local network (logrede.h): Desligado */
  4, /* player format style: Desligado (V_PLR_FORMATO). Casa (2026-12-13): resolution and audio stay in Sources and Audio */
  1, /* kids profile: Desligado (V_LIGA: 1); the state lives in perfilinfantil.c */
  1, /* Trakt comments on the pause panel: Off */
  0, /* ratings on the pause panel: On (V_LIGA 0) */
  0, /* cast on the pause panel: On (V_LIGA 0), Casa 11/12/2026 */
  1, /* player format position: Original, the top corner (V_PLR_FORMATO_POS 1) */
  1, /* show the audio codec in the format row: Off */
  0, /* gradient smoothing: Automatic */
  2, /* hero logo and information size: third option */
  0, /* folder hero details: On (V_LIGA 0) */
  0, /* Casa: player button style: Netflix (PLR_ESTILO_NETFLIX) */
  0, /* Casa (06/12/2026): Floppy sign-in, an action with no stored value */
  1, /* Casa (11/12/2026): pause panel delay, second option */
  1, /* Casa (2026-12-11): loading animation, second option */
  0, /* Casa (2026-12-12): audio test, an action with no stored value */
  0, /* Casa (2026-12-13): TMDB key, an action; the value is in tmdb-chave.txt */
  0, /* Casa (2026-12-14): Xtream from the phone, an action with no stored value */
  1, /* Casa (2026-12-14): search layout, unified (the owner asked for it as the factory choice) */
  1, /* Casa (2026-12-14): MDBList watch tracking, off (V_LIGA: 1 = off) */
  0, /* Casa (2026-12-14): refresh rate follows the video only when seamless */
  1, /* Casa (2026-12-14): remember last profile, off (V_LIGA: 1 = off) */
  0, /* Casa (2026-12-14): WeTrakr sign-in, an action with no stored value */
  0, /* Casa (2026-12-14): update channel, Beta (V_CANAL_ATUAL 0) */
  1, /* Casa (2026-12-15): "Resume now" off by default in every layout, owner's request (V_LIGA 1 = off) */
  0, /* Casa (2026-12-14): Nuviofy hero style, Floating carousel (V_HERO_ESTILO 0) */
  3, /* Casa (2026-12-15): Nuviofy Continue watching, Zoom (V_CW_VISUAL 3), the owner's new shape (was Pills) */
  0, /* Casa (2026-12-14): the hero follows Continue watching, on (V_LIGA 0) */
  0, /* Casa (2026-12-15): tinted page, on (V_LIGA 0) */
  0, /* Casa (2026-12-15): Up/Down on a live channel zap (V_LIVE_SETAS 0) */
  0, /* Casa (2026-12-15): "Report a problem", an action with no stored value */
  0, /* Casa (2026-12-15): item 52, Details age badge, old TV badges (V_SELO_ESTILO 0) */
  0, /* Casa (2026-12-15): Details content icons, on (V_LIGA 0) */
  1, /* Casa (2026-12-16): surround to stereo, off (V_LIGA 1 = off) */
  0, /* Casa (2026-12-17): age badge, on (V_LIGA 0) */
  1, /* Casa (2026-12-17): static highlight, off (V_LIGA 1 = off) */
  1, /* Casa (2026-12-17): poster size of the Nuviofy home, medium */
  0, /* Casa (2026-12-18): Sources grouped by language, on (V_LIGA 0) */
  0, /* Casa (2026-12-18): names under the Nuviofy home posters, never */
  1, /* Casa (2026-12-18): source summary pills on the Title page, off (V_LIGA 1 = off) */
