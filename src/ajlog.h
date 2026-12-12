// SETTING CHANGE LOG: one compact line per change made by the person,
//   [ajustes] mudou <chave>: <antigo> -> <novo> (origem=ajustes|central|primeira|outro)
// so that the most touched settings can be ranked in production logs.
//
// RULES. Only changes started by the person (loading, migration and values coming from
// the account do not pass through here). Never free text or secrets: a text setting
// records only "<texto>" or "<vazio>"; a key with a secret/address/PIN name records
// "<oculto>" even if the value is a number. The same key touched again within
// AJLOG_RAJADA_MS (holding the arrow on a slider) becomes ONE line: the old value from
// the first touch, the new one from the last, printed when the burst calms down
// (ajlog_vazar) or when another key takes its turn.
#ifndef AJLOG_H
#define AJLOG_H

#define AJLOG_RAJADA_MS 2000

typedef enum { AJLOG_AJUSTES = 1, AJLOG_CENTRAL, AJLOG_PRIMEIRA, AJLOG_OUTRO } AjlogOrigem;

// 1 if the key name indicates a secret, address, PIN, name or e-mail.
int  ajlog_chave_sensivel(const char *chave);
// Mudanca de um ajuste numerico (escolha, numero, interruptor).
void ajlog_mudou(const char *chave, int antigo, int novo, AjlogOrigem origem, unsigned agora_ms);
// Change of a text setting: the content never leaves here.
void ajlog_mudou_texto(const char *chave, const char *antigo, const char *novo,
                       AjlogOrigem origem, unsigned agora_ms);
// Prints the bursts that have been still for AJLOG_RAJADA_MS or more (call every frame).
void ajlog_vazar(unsigned agora_ms);
// Prints everything that is pending (app exit).
void ajlog_vazar_tudo(void);
// Where the lines go (tests); NULL goes back to printf.
void ajlog_saida(void (*fn)(const char *linha));

#endif
