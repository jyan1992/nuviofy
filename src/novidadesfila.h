// THE FIRST-TIME QUEUE FROM 1.8.0 ON: a single card.
//
// Up to 1.7, each news card recorded its own mark (dados_gravar) and app.c chained all the *_primeira_vez(): whoever installed from scratch got the whole queue, from 1.1 to 1.7, one card after another. From 1.8.0 on, the Guia de uso (Ajustes › Sobre e ajuda) explains the whole app, and the owner approved that it replaces this queue: a new install sees ONLY the 1.8.0 card (with "Boas-vindas ao Nuvio"), and whoever updates also sees only that one (with "Novidades da 1.8.0").
//
// HOW: before any *_primeira_vez() of the queue, novidadesfila_preparar() looks at the old marks. None = new install; some = update. In both cases it records ALL the missing ones, with the same content that the card owning each one records, and the old queue has nothing left to show. With the 1.8.0 mark already recorded it does nothing (the card has already been seen).
//
// WHAT GOES IN: the version cards (novidades*.c) and the explainers whose subject the guide covers: the Salvos key one (salvosintro.c), the registry one (registro.c), the social screen one (recintro.c) and the diagnostic presentation (diagnostico.c). WHAT DOES NOT GO IN: the telemetry question (consent, it must be asked) and the PiP one (it appears in the player, when its subject comes up).
#ifndef NV_NOVIDADESFILA_H
#define NV_NOVIDADESFILA_H

enum {
  NF_NADA = 0,       // the 1.8.0 card has already been seen: nothing to do
  NF_ATUALIZOU = 1,  // havia marca antiga: "Novidades da 1.8.0"
  NF_NOVA = 2        // nenhuma marca: instalacao nova, "Boas-vindas ao Nuvio"
};

// The mark of the 1.8.0 card (recorded by novidades180.c on close).
#define NF_ARQ_180 "novidades-180-ui.txt"

// Decides and records the old marks. Call ONCE, before the queue.
int novidadesfila_preparar(void);
// How many old marks the queue knows, and the name of the i-th one (for the test).
int novidadesfila_n(void);
const char *novidadesfila_arquivo(int i);
#endif
