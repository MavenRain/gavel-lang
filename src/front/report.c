/* The lines of `langc report` (S11, T5). See report.h and docs/REPORT-JSON.md.
   The pattern is ratify-lang 08cfe5d src/front/report.c. */
#include <stdio.h>
#include <string.h>

#include "front/report.h"
#include "jsonout.h"

/* Law count table from docs/PLAN.md section 6 ("Count at S8b", Q-S11-8 (a)). */
#define LAWS_TOTAL 31
#define LAWS_DISCHARGED 10
#define LAWS_AT_TARGET 2
#define LAWS_ASSUMED 13
#define LAWS_EXTERNAL 6
#define JCS_MAX_INT 9007199254740991ull

typedef struct {
  uint32_t fam_size;
  uint32_t fam_amount;
  uint32_t fam_rule;
  uint32_t fam_slot;
  uint32_t fam_height;
  uint32_t fam_members;
  uint32_t fam_committee;
  uint32_t fam_params;
  uint32_t fam_outcome;
  uint32_t fam_entry;
  uint32_t fam_log;
  uint32_t fam_reason;
  uint32_t fam_verdict;
  uint32_t fam_verdicts;
  uint32_t def_replay;
} Ids;

typedef struct {
  const char *name;
  int sale;
  int64_t winner;
  int64_t price;
} OutcomeRec;

typedef struct {
  ParamsRec params;
  const char *entry;
  int valid;
  const char *reason;
} HeightRec;

typedef struct {
  const char *name;
  uint32_t length;
  HeightRec *heights;
} LogRec;

typedef struct {
  ParamsRec *params;
  uint32_t param_count;
  OutcomeRec *outcomes;
  uint32_t outcome_count;
  LogRec *logs;
  uint32_t log_count;
} Report;

/* Adds the integer V as a JSON number (Q-S11-2 (a)). */
static int out_int(JsonOut *out, int64_t v) {
  char buf[24];
  int n = snprintf(buf, sizeof buf, "%lld", (long long)v);
  return n > 0 && (size_t)n < sizeof buf && out_put(out, buf, (size_t)n);
}

/* Adds ,"KEY": and the integer V. */
static int out_key_int(JsonOut *out, const char *key, int64_t v) {
  return out_text(out, ",\"") && out_text(out, key) && out_text(out, "\":") && out_int(out, v);
}

static int find_family(const Machine *m, const char *name, uint32_t *out) {
  uint32_t i;
  for (i = 0u; i < m->family_count; i++) {
    if (strcmp(m->families[i].name, name) == 0) {
      *out = i;
      return 1;
    }
  }
  return 0;
}

static int find_domain_def(const Machine *m, const char *name, uint32_t *out) {
  uint32_t i;
  for (i = 0u; i < m->def_count; i++) {
    if (m->defs[i].origin == ORIGIN_DOMAIN && strcmp(m->defs[i].name, name) == 0) {
      *out = i;
      return 1;
    }
  }
  return 0;
}

static int find_ids(Machine *m, Ids *ids) {
  int ok = find_family(m, "Size", &ids->fam_size) &&
           find_family(m, "Amount", &ids->fam_amount) &&
           find_family(m, "Rule", &ids->fam_rule) &&
           find_family(m, "Slot", &ids->fam_slot) &&
           find_family(m, "Height", &ids->fam_height) &&
           find_family(m, "Members", &ids->fam_members) &&
           find_family(m, "Committee", &ids->fam_committee) &&
           find_family(m, "Params", &ids->fam_params) &&
           find_family(m, "Outcome", &ids->fam_outcome) &&
           find_family(m, "Entry", &ids->fam_entry) &&
           find_family(m, "Log", &ids->fam_log) &&
           find_family(m, "Reason", &ids->fam_reason) &&
           find_family(m, "Verdict", &ids->fam_verdict) &&
           find_family(m, "Verdicts", &ids->fam_verdicts) &&
           find_domain_def(m, "replay", &ids->def_replay);
  return ok ? 1 : diag_fail(m->diag, "INTERNAL", "report", "missing domain declaration");
}

/* 1 when type T is family FAM with ARGC arguments (params + indices). */
static int is_family(const Value *t, uint32_t fam, uint32_t argc) {
  return t != NULL && val_is(t, OP_FAMILY) && t->inst == fam && t->argc == argc;
}

/* 1 when V is constructor OFF of family FAM. */
static int ctor_at(const Machine *m, const Value *v, uint32_t fam, uint32_t off) {
  const FamilyInfo *f = &m->families[fam];
  return v != NULL && val_is(v, OP_CTOR) && off < f->ctor_count && v->inst == f->first_ctor + off;
}

/* 1 when V is any named constructor of family FAM. */
static int ctor_of(const Machine *m, const Value *v, uint32_t fam) {
  const FamilyInfo *f = &m->families[fam];
  return v != NULL && val_is(v, OP_CTOR) && v->inst >= f->first_ctor &&
         v->inst < f->first_ctor + f->ctor_count && m->ctors[v->inst].name != NULL;
}

/* Decodes a closed unary word family (Size or Amount) using word_chain. */
static int dec_word(const Machine *m, uint32_t fam, const Value *v, int64_t *out) {
  uint64_t n = 0;
  const Value *rest = NULL;
  if (v == NULL || !word_chain(m, fam, v, &n, &rest) || rest != NULL || n > JCS_MAX_INT)
    return 0;
  *out = (int64_t)n;
  return 1;
}

static int dec_size(const Machine *m, const Ids *ids, const Value *v, int64_t *out) {
  return dec_word(m, ids->fam_size, v, out);
}

static int dec_amount(const Machine *m, const Ids *ids, const Value *v, int64_t *out) {
  return dec_word(m, ids->fam_amount, v, out);
}

/* Length of a closed Members spine (mbLen cmMembers). */
static int dec_members_len(const Machine *m, const Ids *ids, const Value *v, int64_t *out) {
  int64_t n = 0;
  while (ctor_at(m, v, ids->fam_members, 1u) && v->argc == 2u) {
    n++;
    v = v->args[1];
  }
  if (!ctor_at(m, v, ids->fam_members, 0u) || v->argc != 0u)
    return 0;
  *out = n;
  return 1;
}

/* Decodes a closed Params value (domain.lang:1597). */
static int dec_params(const Machine *m, const Ids *ids, const Value *v, ParamsRec *out) {
  const Value *rule;
  const Value *com;
  const Value *slot;
  const Value *stamp;
  const Value *rel;
  if (!ctor_at(m, v, ids->fam_params, 0u) || v->argc != 9u)
    return 0;
  rule = v->args[0];
  com = v->args[2];
  slot = v->args[4];
  stamp = v->args[5];
  rel = v->args[6];
  if (!ctor_of(m, rule, ids->fam_rule) || rule->argc != 0u)
    return 0;
  if (!ctor_at(m, com, ids->fam_committee, 0u) || com->argc != 5u)
    return 0;
  if (!ctor_at(m, slot, ids->fam_slot, 0u) || slot->argc != 1u)
    return 0;
  if (!ctor_at(m, stamp, ids->fam_height, 0u) || stamp->argc != 1u)
    return 0;
  if (!ctor_at(m, rel, ids->fam_height, 0u) || rel->argc != 1u)
    return 0;
  out->rule = m->ctors[rule->inst].name;
  return dec_amount(m, ids, v->args[1], &out->reserve) &&
         dec_members_len(m, ids, com->args[0], &out->n) &&
         dec_size(m, ids, com->args[1], &out->t) &&
         dec_size(m, ids, com->args[2], &out->f) &&
         dec_size(m, ids, v->args[3], &out->ta) &&
         dec_size(m, ids, slot->args[0], &out->slot) &&
         dec_size(m, ids, stamp->args[0], &out->stamp_end) &&
         dec_size(m, ids, rel->args[0], &out->release);
}

/* Decodes a closed Outcome value (domain.lang:418). */
static int dec_outcome(const Machine *m, const Ids *ids, const Value *v, OutcomeRec *out) {
  if (ctor_at(m, v, ids->fam_outcome, 0u) && v->argc == 0u) {
    out->sale = 0;
    out->winner = 0;
    out->price = 0;
    return 1;
  }
  if (!ctor_at(m, v, ids->fam_outcome, 1u) || v->argc != 2u)
    return 0;
  out->sale = 1;
  return dec_size(m, ids, v->args[0], &out->winner) &&
         dec_amount(m, ids, v->args[1], &out->price);
}

/* Entry kind string from an Entry constructor (domain.lang:1762). */
static const char *dec_entry(const Machine *m, const Ids *ids, const Value *v) {
  static const char *const NAMES[] = {"amend", "slash", "admit"};
  const FamilyInfo *f = &m->families[ids->fam_entry];
  uint32_t idx;
  if (v == NULL || !val_is(v, OP_CTOR) || v->inst < f->first_ctor || v->inst >= f->first_ctor + f->ctor_count)
    return NULL;
  idx = v->inst - f->first_ctor;
  if (idx >= 3u || v->argc != m->ctors[v->inst].field_count)
    return NULL;
  return NAMES[idx];
}

/* Decodes one Verdict value (domain.lang:1662). */
static int dec_verdict(const Machine *m, const Ids *ids, const Value *v, HeightRec *out) {
  const Value *why;
  if (ctor_at(m, v, ids->fam_verdict, 0u) && v->argc == 0u) {
    out->valid = 1;
    out->reason = NULL;
    return 1;
  }
  if (!ctor_at(m, v, ids->fam_verdict, 1u) || v->argc != 1u)
    return 0;
  why = v->args[0];
  if (!ctor_of(m, why, ids->fam_reason) || why->argc != 0u)
    return 0;
  out->valid = 0;
  out->reason = m->ctors[why->inst].name;
  return 1;
}

/* Decodes the Verdicts spine of replay P Q l into HEIGHTS[1..LEN]. */
static int dec_verdicts(const Machine *m, const Ids *ids, const Value *v, uint32_t len, HeightRec *heights) {
  uint32_t h;
  for (h = 1u; h <= len; h++) {
    if (!ctor_at(m, v, ids->fam_verdicts, 1u) || v->argc != 2u)
      return 0;
    if (!dec_verdict(m, ids, v->args[0], &heights[h]))
      return 0;
    v = v->args[1];
  }
  return ctor_at(m, v, ids->fam_verdicts, 0u) && v->argc == 0u;
}

/* Decodes a closed Log P Q value and evaluates replay P Q l once.
   Height 0 = lgFrom of cons 1 (or lgNilOf of an empty log); height h >= 1 =
   lgMid of cons h, with entry ctor and verdict h of replay (Q-S11-1 (a)). */
static int dec_log(Machine *m, const Ids *ids, const Value *type, const Value *l, LogRec *out) {
  const Value *v;
  const Value *rep;
  uint32_t len = 0u;
  uint32_t h = 0u;
  int ok;
  for (v = l; ctor_at(m, v, ids->fam_log, 1u) && v->argc == 5u; v = v->args[4])
    len++;
  if (!ctor_at(m, v, ids->fam_log, 0u) || v->argc != 1u)
    return 0;
  out->length = len;
  out->heights = arena_alloc(m->arena, ((size_t)len + 1u) * sizeof *out->heights);
  if (out->heights == NULL)
    return diag_fail(m->diag, "OOM", out->name, "out of memory");
  /* args[0] is lgNilOf when len == 0, and lgFrom of cons 1 when len >= 1. */
  ok = dec_params(m, ids, l->args[0], &out->heights[0].params);
  for (v = l; ok && ctor_at(m, v, ids->fam_log, 1u) && v->argc == 5u; v = v->args[4]) {
    HeightRec *at = &out->heights[h + 1u];
    at->entry = dec_entry(m, ids, v->args[3]);
    ok = at->entry != NULL && dec_params(m, ids, v->args[1], &at->params);
    h++;
  }
  if (!ok)
    return 0;
  m->fuel = EVAL_FUEL_STEPS;
  rep = def_value(m, ids->def_replay);
  rep = rep != NULL ? apply_value(m, rep, type->args[0]) : NULL;
  rep = rep != NULL ? apply_value(m, rep, type->args[1]) : NULL;
  rep = rep != NULL ? apply_value(m, rep, l) : NULL;
  return rep != NULL && dec_verdicts(m, ids, rep, len, out->heights);
}

static void collect_def(Machine *m, const Ids *ids, uint32_t i, Report *r) {
  const DefInfo *d = &m->defs[i];
  const Value *v;
  if (d->origin != ORIGIN_PROGRAM)
    return;
  if (is_family(d->type, ids->fam_params, 0u)) {
    ParamsRec *rec = &r->params[r->param_count];
    m->def = d->name;
    m->fuel = EVAL_FUEL_STEPS;
    v = def_value(m, i);
    rec->name = d->name;
    r->param_count += dec_params(m, ids, v, rec) ? 1u : 0u;
    return;
  }
  if (is_family(d->type, ids->fam_outcome, 0u)) {
    OutcomeRec *rec = &r->outcomes[r->outcome_count];
    m->def = d->name;
    m->fuel = EVAL_FUEL_STEPS;
    v = def_value(m, i);
    rec->name = d->name;
    r->outcome_count += dec_outcome(m, ids, v, rec) ? 1u : 0u;
    return;
  }
  if (is_family(d->type, ids->fam_log, 2u)) {
    LogRec *rec = &r->logs[r->log_count];
    m->def = d->name;
    m->fuel = EVAL_FUEL_STEPS;
    v = def_value(m, i);
    rec->name = d->name;
    r->log_count += dec_log(m, ids, d->type, v, rec) ? 1u : 0u;
  }
}

static int out_params_fields(JsonOut *out, const ParamsRec *p) {
  int64_t g1 = p->t - p->f;
  int64_t g2 = p->n - p->f - p->t;
  int64_t g3 = 2 * p->ta - p->n - p->f;
  return out_text(out, ",\"rule\":") && out_string(out, p->rule) &&
         out_key_int(out, "reserve", p->reserve) &&
         out_key_int(out, "n", p->n) &&
         out_key_int(out, "t", p->t) &&
         out_key_int(out, "f", p->f) &&
         out_key_int(out, "ta", p->ta) &&
         out_key_int(out, "g1_margin", g1) &&
         out_key_int(out, "g2_margin", g2) &&
         out_key_int(out, "g3_margin", g3) &&
         out_key_int(out, "slot", p->slot) &&
         out_key_int(out, "stamp_end", p->stamp_end) &&
         out_key_int(out, "release", p->release);
}

static int out_program_line(Machine *m, const Report *r, FILE *file) {
  JsonOut out = {m->arena, m->diag, "report", NULL, 0, 0};
  return out_text(&out, "{\"gavel\":1,\"kind\":\"program\"") &&
         out_key_int(&out, "params", (int64_t)r->param_count) &&
         out_key_int(&out, "outcomes", (int64_t)r->outcome_count) &&
         out_key_int(&out, "logs", (int64_t)r->log_count) &&
         out_key_int(&out, "laws_total", LAWS_TOTAL) &&
         out_key_int(&out, "laws_discharged", LAWS_DISCHARGED) &&
         out_key_int(&out, "laws_at_target", LAWS_AT_TARGET) &&
         out_key_int(&out, "laws_assumed", LAWS_ASSUMED) &&
         out_key_int(&out, "laws_external", LAWS_EXTERNAL) &&
         out_text(&out, ",\"leaks\":[\"OI-10\",\"OI-14\"]}") &&
         out_line(&out, file);
}

static int out_params_line(Machine *m, const ParamsRec *p, FILE *file) {
  JsonOut out = {m->arena, m->diag, p->name, NULL, 0, 0};
  return out_text(&out, "{\"gavel\":1,\"kind\":\"params\",\"name\":") &&
         out_string(&out, p->name) &&
         out_params_fields(&out, p) &&
         out_text(&out, "}") && out_line(&out, file);
}

static int out_outcome_line(Machine *m, const OutcomeRec *o, FILE *file) {
  JsonOut out = {m->arena, m->diag, o->name, NULL, 0, 0};
  int ok = out_text(&out, "{\"gavel\":1,\"kind\":\"outcome\",\"name\":") &&
           out_string(&out, o->name) &&
           out_text(&out, ",\"result\":") &&
           out_string(&out, o->sale ? "sale" : "noSale");
  if (ok && o->sale)
    ok = out_key_int(&out, "winner", o->winner) && out_key_int(&out, "price", o->price);
  return ok && out_text(&out, "}") && out_line(&out, file);
}

static int out_height_line(Machine *m, const char *log_name, uint32_t h, const HeightRec *at, FILE *file) {
  JsonOut out = {m->arena, m->diag, log_name, NULL, 0, 0};
  int ok = out_text(&out, "{\"gavel\":1,\"kind\":\"height\",\"log\":") &&
           out_string(&out, log_name) &&
           out_key_int(&out, "height", (int64_t)h) &&
           out_params_fields(&out, &at->params);
  if (ok && h > 0u)
    ok = out_text(&out, ",\"entry\":") && out_string(&out, at->entry) &&
         out_text(&out, ",\"verdict\":") && out_string(&out, at->valid ? "valid" : "invalid");
  if (ok && h > 0u && !at->valid)
    ok = out_text(&out, ",\"reason\":") && out_string(&out, at->reason);
  return ok && out_text(&out, "}") && out_line(&out, file);
}

static int out_log_lines(Machine *m, const LogRec *l, FILE *file) {
  JsonOut out = {m->arena, m->diag, l->name, NULL, 0, 0};
  uint32_t h;
  int ok = out_text(&out, "{\"gavel\":1,\"kind\":\"log\",\"name\":") &&
           out_string(&out, l->name) &&
           out_key_int(&out, "length", (int64_t)l->length) &&
           out_text(&out, "}") && out_line(&out, file);
  for (h = 0u; ok && h <= l->length; h++)
    ok = out_height_line(m, l->name, h, &l->heights[h], file);
  return ok;
}

static void collect_param_def(Machine *m, const Ids *ids, uint32_t i, ParamsRec *params, uint32_t *count) {
  const DefInfo *d = &m->defs[i];
  const Value *v;
  ParamsRec *rec;
  if (d->origin != ORIGIN_PROGRAM || !is_family(d->type, ids->fam_params, 0u))
    return;
  rec = &params[*count];
  m->def = d->name;
  m->fuel = EVAL_FUEL_STEPS;
  v = def_value(m, i);
  rec->name = d->name;
  *count += dec_params(m, ids, v, rec) ? 1u : 0u;
}

int report_params(Machine *m, ParamsRec **out, uint32_t *count) {
  Ids ids;
  size_t cap = (size_t)m->def_count + 1u;
  ParamsRec *params;
  uint32_t i;
  uint32_t n = 0u;
  if (!find_ids(m, &ids))
    return 0;
  params = arena_alloc(m->arena, cap * sizeof *params);
  if (params == NULL)
    return diag_fail(m->diag, "OOM", "report", "out of memory");
  for (i = 0u; i < m->def_count && !m->diag->set; i++)
    collect_param_def(m, &ids, i, params, &n);
  m->def = "report";
  if (m->diag->set)
    return 0;
  *out = params;
  *count = n;
  return 1;
}

int report_program(Machine *m, FILE *file) {
  Ids ids;
  Report r;
  size_t cap = (size_t)m->def_count + 1u;
  uint32_t i;
  int ok;
  if (!find_ids(m, &ids))
    return 0;
  memset(&r, 0, sizeof r);
  r.params = arena_alloc(m->arena, cap * sizeof *r.params);
  r.outcomes = arena_alloc(m->arena, cap * sizeof *r.outcomes);
  r.logs = arena_alloc(m->arena, cap * sizeof *r.logs);
  if (r.params == NULL || r.outcomes == NULL || r.logs == NULL)
    return diag_fail(m->diag, "OOM", "report", "out of memory");
  for (i = 0u; i < m->def_count && !m->diag->set; i++)
    collect_def(m, &ids, i, &r);
  m->def = "report";
  if (m->diag->set)
    return 0;
  ok = out_program_line(m, &r, file);
  for (i = 0u; ok && i < r.param_count; i++)
    ok = out_params_line(m, &r.params[i], file);
  for (i = 0u; ok && i < r.outcome_count; i++)
    ok = out_outcome_line(m, &r.outcomes[i], file);
  for (i = 0u; ok && i < r.log_count; i++)
    ok = out_log_lines(m, &r.logs[i], file);
  return ok;
}
