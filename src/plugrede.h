// HTTP transport for the Nuvio plugins (F09). Same contract as rede_pedir (N01,
// rede.h), RedePedido/RedeResposta, limits checked before allocating,
// RedeJob with generation/cancellation, with one more adapter for the .wgt.
//
// NATIVE (Android, LG, TPK, Mac): it is rede_pedir, with nothing on top.
//
// WGT (Samsung, wasm): N01 refuses (REDE_INDISPONIVEL) because the synchronous XHR does
// not cut the body while it arrives and does not abort. The plugins accept a SMALLER
// contract, which this adapter delivers without overreaching:
//   * only off the main thread (a pthread worker). On the main thread it refuses, with
//     no XHR, there the synchronous XHR would freeze the drawing and does not accept a timeout;
//   * deadline through xhr.timeout (allowed on a worker's synchronous XHR): the browser
//     cuts the wait at the deadline, including DNS/connection;
//   * body/header cap checked BEFORE copying to the wasm heap (the browser has already
//     downloaded the body into ITS heap; ours does not grow);
//   * cancellation and generation are checked before sending and on return: an XHR in
//     progress is NOT interrupted, the late result is discarded;
//   * the browser ALWAYS follows redirects (seguir=0 does not work) and refuses the
//     forbidden headers (User-Agent, Referer, Origin, Cookie): a real limit.
// rede_pedido_capacidades stays 0 in the WGT; plugrede_capacidades says what this
// adapter fulfills.
#ifndef NV_PLUGREDE_H
#define NV_PLUGREDE_H
#include "rede.h"

#define PR_CAP_REDE       1u   // ha transporte
#define PR_CAP_PRAZO      2u   // o prazo corta a espera em curso
#define PR_CAP_ABORTAR    4u   // cancelar interrompe a transferencia em curso
#define PR_CAP_REDIRECT   8u   // seguir=0 devolve o 3xx (redirect manual)
#define PR_CAP_CAB_LIVRES 16u  // User-Agent/Referer/Cookie passam

unsigned plugrede_capacidades(void);
// BLOQUEIA. Mesmo retorno de rede_pedir (1 = houve resposta HTTP).
int plugrede_pedir(const RedePedido *q, RedeResposta *r);

#endif
