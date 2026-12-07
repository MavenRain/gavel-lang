/* gaveld: the gavel-lang T1 host, replay mode (S10 U2, Q-S10-3 (a),
 * Q-S10-8 (a)). It reads one case file of hex records, runs the T1
 * entries on the engine, and prints one verdict line per entry.
 *
 * Usage: gaveld MODULE CASE. MODULE is the t1r module (`langc --kit build
 * domain/t1.lang`). CASE has one record on each line: `KIND G G ...`, with
 * G = `B:H,H,...`. B is a decimal byte offset (a multiple of 8). Each H is
 * one u64 word in 1 to 16 hex digits. The first record is `params`, with B
 * relative to the Params image. The other records are `amend`, `slash`,
 * `admit`, `release`, `outcome` or `share`, with B absolute in the entry call
 * and inside the field span of the kind (Q-S10-13 (a), Q-S13-4 (a)). An
 * outcome record has 2 decimal call args before its groups: `outcome FLAG
 * RESERVE G ...` (1 to 19 digits each). Release, outcome and share are
 * standalone: they change no state (Q-S10-18 (a), Q-S13-4 (a)). Before each
 * call, gaveld clears all the memory
 * (as test/enginetool.c does for a slot call) and writes the state words
 * and the groups of the record.
 *
 * Exit 0: one line `N KIND VERDICT` for each entry that runs (VERDICT is
 * valid, invalid REASON, stop or refused; for outcome, the 3 out words
 * W0 W1 W2 in decimal), or the one line `- invalid malformed`. Exit 1:
 * `gaveld: load: MSG` or `gaveld: N KIND: MSG` on stderr. Exit 2: usage. */
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "engine.h"
#include "wrk_net.h"

enum {
  P_WORDS = 16393, HS_WORDS = 8193,
  P_BYTES = 8 * P_WORDS, HS_BYTES = 8 * HS_WORDS,
  PAT_G = 64, PAT_P = 72, PAT_LO = 131216, PAT_IMAGE = 794864,
  RP_HS = 64, RP_LO = 65608, RP_IMAGE = 66888,
  AD_P = 64, AD_HS = 131208, AD_LO = 196752, AD_END = 525160,
  RL_LO = 64, RL_END = 1130664, OC_LO = 64, OC_END = 8264,
  SH_LO = 64, SH_END = 656, KIND_COUNT = 7,
  REASON_COUNT = 8, ENTRY_MAX = 4096, POOL_MAX = 1 << 20,
  GROUP_MAX = 1 << 16, LINE_CAP = 1 << 21
};
typedef enum { KIND_PARAMS, KIND_AMEND, KIND_SLASH, KIND_ADMIT, KIND_RELEASE, KIND_OUTCOME, KIND_SHARE } Kind;
typedef enum { STEP_VALID, STEP_INVALID, STEP_STOP, STEP_REFUSED, STEP_WORDS, STEP_ERROR } Step;
typedef struct { uint64_t off; uint32_t first; uint32_t count; } Group;
typedef struct { Kind kind; uint32_t first; uint32_t count; uint64_t arg[2]; } Record;
typedef struct { const char *name; const char *entry; uint64_t lo; uint64_t hi; } KindInfo;

static const KindInfo kinds[KIND_COUNT] = {
  {"params", NULL, 0, P_BYTES}, {"amend", "paramsAtT1", PAT_LO, PAT_IMAGE},
  {"slash", "replayT1", RP_LO, RP_IMAGE}, {"admit", "admitT1", AD_LO, AD_END},
  {"release", "releaseT1", RL_LO, RL_END}, {"outcome", "outcomeT1", OC_LO, OC_END},
  {"share", "shareVrfT1", SH_LO, SH_END}};
static const char *const reasons[REASON_COUNT] = {"badCert", "badProof",
  "late", "early", "slashed", "notAccepted", "wrongHeight", "malformed"};

static char line[LINE_CAP];
static uint64_t pool[POOL_MAX];
static Group groups[GROUP_MAX];
static Record records[ENTRY_MAX];
static unsigned char p_img[P_BYTES], hs_img[HS_BYTES];
static uint32_t n_pool, n_groups, n_records;
static const char *fault;

/* One u64 word of the N hex digits at S (1 <= N <= 16). */
static int hex_word(const char *s, size_t n, uint64_t *v) {
  static const char digits[] = "0123456789abcdef";
  size_t i;
  uint64_t w = 0;
  int ok = n >= 1 && n <= 16;
  for (i = 0; ok && i < n; i++) {
    const char *d = s[i] != '\0' ? strchr(digits, tolower((unsigned char)s[i])) : NULL;
    ok = d != NULL;
    w = (w << 4) | (uint64_t)(ok ? d - digits : 0);
  }
  *v = w;
  return ok;
}

/* One u64 word of the decimal T (1 to 19 digits, so no overflow). */
static int dec_word(const char *t, uint64_t *v) {
  size_t n = t != NULL ? strlen(t) : 0;
  int ok = n >= 1 && n <= 19 && strspn(t, "0123456789") == n;
  *v = ok ? strtoull(t, NULL, 10) : 0;
  return ok;
}

/* B:H,H,...: appends one group of words at the byte B, inside [LO, HI). */
static int parse_group(char *t, uint64_t lo, uint64_t hi) {
  char *colon = strchr(t, ':');
  char *end = NULL;
  const char *p = NULL;
  size_t n = 0;
  uint64_t off = 0, w = 0;
  uint32_t first = n_pool;
  int ok = colon != NULL && isdigit((unsigned char)t[0]) && n_groups < GROUP_MAX;
  off = ok ? strtoull(t, &end, 10) : 0;
  ok = ok && end == colon && off % 8 == 0 && off >= lo && off < hi;
  for (p = ok ? colon + 1 : NULL; ok && p != NULL; p = p[n] == ',' ? p + n + 1 : NULL) {
    n = strcspn(p, ",");
    ok = n_pool < POOL_MAX && hex_word(p, n, &w);
    if (ok)
      pool[n_pool++] = w;
  }
  ok = ok && n_pool - first <= (hi - off) / 8;
  if (ok) {
    groups[n_groups].off = off;
    groups[n_groups].first = first;
    groups[n_groups].count = n_pool - first;
    n_groups++;
  }
  return ok;
}

/* The index of the kind named T in kinds, or -1. */
static int kind_of(const char *t) {
  int i, k = -1;
  for (i = 0; t != NULL && i < KIND_COUNT; i++)
    k = k < 0 && strcmp(t, kinds[i].name) == 0 ? i : k;
  return k;
}

/* KIND G G ...: appends one record. FIRST: the record must be params. An
 * outcome record has its 2 decimal call args before the groups. */
static int parse_line(char *text, int first) {
  char *t = strtok(text, " ");
  int k = kind_of(t);
  uint32_t start = n_groups, a;
  uint64_t arg[2] = {0, 0};
  int ok = k >= 0 && (k == KIND_PARAMS) == first && n_records < ENTRY_MAX;
  for (a = 0; ok && k == KIND_OUTCOME && a < 2; a++)
    ok = dec_word(strtok(NULL, " "), &arg[a]);
  for (t = strtok(NULL, " "); ok && t != NULL; t = strtok(NULL, " "))
    ok = parse_group(t, kinds[k].lo, kinds[k].hi);
  if (ok) {
    records[n_records].kind = (Kind)k;
    records[n_records].first = start;
    records[n_records].count = n_groups - start;
    records[n_records].arg[0] = arg[0];
    records[n_records].arg[1] = arg[1];
    n_records++;
  }
  return ok;
}

/* 1 when the case file F is good, else 0 (malformed). */
static int parse_case(FILE *f) {
  int c;
  size_t len = 0;
  while ((c = getc(f)) != EOF) {
    if (c == '\0' || len == LINE_CAP - 1)
      return 0;
    if (c == '\n') {
      line[len] = '\0';
      if (!parse_line(line, n_records == 0))
        return 0;
      len = 0;
    } else {
      line[len++] = (char)c;
    }
  }
  line[len] = '\0';
  return !ferror(f) && (len == 0 || parse_line(line, n_records == 0)) && n_records > 0;
}

static unsigned char *read_file(const char *path, size_t *size) {
  FILE *f = fopen(path, "rb");
  long n = -1;
  unsigned char *buf = NULL;
  *size = 0;
  if (f == NULL)
    return NULL;
  n = fseek(f, 0, SEEK_END) == 0 ? ftell(f) : -1;
  buf = n > 0 && fseek(f, 0, SEEK_SET) == 0 ? malloc((size_t)n) : NULL;
  *size = buf != NULL && fread(buf, 1, (size_t)n, f) == (size_t)n ? (size_t)n : 0;
  fclose(f);
  return buf;
}

/* Zero all the memory, as test/enginetool.c does before a slot call, so no
 * word of an earlier call stays in a field, an image or the scratch. */
static int clear_memory(Engine *e) {
  if (e->memory != NULL)
    memset(e->memory, 0, (size_t)e->memory_size);
  return e->memory != NULL;
}

static int put_groups(Engine *e, const Record *r) {
  uint32_t g, k;
  int ok = 1;
  for (g = r->first; ok && g < r->first + r->count; g++)
    for (k = 0; ok && k < groups[g].count; k++)
      ok = engine_put_word(e, groups[g].off + 8 * (uint64_t)k, pool[groups[g].first + k]);
  return ok;
}

/* The groups of R into p_img, little endian (parse_group checked the span). */
static void set_params(const Record *r) {
  uint32_t g, k, b;
  for (g = r->first; g < r->first + r->count; g++)
    for (k = 0; k < groups[g].count; k++)
      for (b = 0; b < 8; b++)
        p_img[groups[g].off + 8 * (uint64_t)k + b] = (unsigned char)(pool[groups[g].first + k] >> (8 * b));
}

/* The step of a call: ZERO for status 0, refused for 1, TWO for 2. */
static Step settle(int ok, uint64_t status, Step zero, Step two) {
  const Step by[3] = {zero, STEP_REFUSED, two};
  return ok && status < 3 ? by[status] : STEP_ERROR;
}

static Step step_amend(Engine *e, unsigned fn, const Record *r) {
  uint64_t status = 9;
  const unsigned char *img = NULL;
  int ok = clear_memory(e) && engine_put_word(e, PAT_G, 1)
    && engine_put_bytes(e, PAT_P, P_BYTES, p_img) && put_groups(e, r)
    && engine_call(e, fn, NULL, 0, &status) == ENGINE_OK;
  int got = ok && status == 0 && engine_bytes(e, PAT_IMAGE, P_BYTES, &img);
  if (got)
    memcpy(p_img, img, P_BYTES);
  fault = ok ? "bad status or result words" : NULL;
  return settle(ok, status, got ? STEP_VALID : STEP_ERROR, STEP_STOP);
}

/* rpValid (inr unit = valid), rpWhy, rpNext; rpNext is the next hs on
 * either verdict (t1.lang:26-29). */
static Step step_slash(Engine *e, unsigned fn, const Record *r, uint64_t *why) {
  static const Step tagged[2] = {STEP_INVALID, STEP_VALID};
  uint64_t status = 9, tag = 9;
  const unsigned char *next = NULL;
  int ok = clear_memory(e) && engine_put_bytes(e, RP_HS, HS_BYTES, hs_img)
    && put_groups(e, r) && engine_call(e, fn, NULL, 0, &status) == ENGINE_OK;
  int got = ok && status == 0 && engine_word(e, RP_IMAGE, &tag)
    && engine_word(e, RP_IMAGE + 8, why) && (tag == 1 || (tag == 0 && *why < REASON_COUNT))
    && engine_bytes(e, RP_IMAGE + 16, HS_BYTES, &next);
  if (got)
    memcpy(hs_img, next, HS_BYTES);
  fault = ok ? "bad status or result words" : NULL;
  return settle(ok, status, got ? tagged[tag] : STEP_ERROR, STEP_ERROR);
}

/* The out words: the Verdict tag (0 valid, 1 invalid) and the Reason. */
static Step step_admit(Engine *e, unsigned fn, const Record *r, uint64_t *why) {
  static const Step tagged[2] = {STEP_VALID, STEP_INVALID};
  uint64_t status = 9, tag = 9;
  int ok = clear_memory(e) && engine_put_bytes(e, AD_P, P_BYTES, p_img)
    && engine_put_bytes(e, AD_HS, HS_BYTES, hs_img) && put_groups(e, r)
    && engine_call(e, fn, NULL, 0, &status) == ENGINE_OK;
  int got = ok && status == 0 && engine_word(e, 0, &tag) && engine_word(e, 8, why)
    && (tag == 0 || (tag == 1 && *why < REASON_COUNT));
  fault = ok ? "bad status or result words" : NULL;
  return settle(ok, status, got ? tagged[tag] : STEP_ERROR, STEP_REFUSED);
}

/* No state words; status 0 is valid, 2 (inl unit) is refused, as admit.
 * gaveld does not read the out word. */
static Step step_release(Engine *e, unsigned fn, const Record *r) {
  uint64_t status = 9;
  int ok = clear_memory(e) && put_groups(e, r)
    && engine_call(e, fn, NULL, 0, &status) == ENGINE_OK;
  fault = ok ? "bad status or result words" : NULL;
  return settle(ok, status, STEP_VALID, STEP_REFUSED);
}

/* Call args g (Flag) and r (Amount); out words W0 W1 W2 at 0, 8, 16. */
static Step step_outcome(Engine *e, unsigned fn, const Record *r, uint64_t w[3]) {
  uint64_t status = 9;
  int ok = clear_memory(e) && put_groups(e, r)
    && engine_call(e, fn, r->arg, 2, &status) == ENGINE_OK;
  int got = ok && status == 0 && engine_word(e, 0, &w[0]) && engine_word(e, 8, &w[1])
    && engine_word(e, 16, &w[2]);
  fault = ok ? "bad status or result words" : NULL;
  return settle(ok, status, got ? STEP_WORDS : STEP_ERROR, STEP_ERROR);
}

/* No state words; out words are the Verdict tag (0 valid, 1 invalid) and
 * the Reason (Q-S13-4 (a)). */
static Step step_share(Engine *e, unsigned fn, const Record *r, uint64_t *why) {
  static const Step tagged[2] = {STEP_VALID, STEP_INVALID};
  uint64_t status = 9, tag = 9;
  int ok = clear_memory(e) && put_groups(e, r)
    && engine_call(e, fn, NULL, 0, &status) == ENGINE_OK;
  int got = ok && status == 0 && engine_word(e, 0, &tag) && engine_word(e, 8, why)
    && (tag == 0 || (tag == 1 && *why < REASON_COUNT));
  fault = ok ? "bad status or result words" : NULL;
  return settle(ok, status, got ? tagged[tag] : STEP_ERROR, STEP_ERROR);
}

static void print_step(const Engine *e, uint32_t n, Kind k, Step s, uint64_t why, const uint64_t w[3]) {
  switch (s) {
  case STEP_VALID:
    printf("%u %s valid\n", (unsigned)n, kinds[k].name);
    break;
  case STEP_INVALID:
    printf("%u %s invalid %s\n", (unsigned)n, kinds[k].name, reasons[why]);
    break;
  case STEP_STOP:
    printf("%u %s stop\n", (unsigned)n, kinds[k].name);
    break;
  case STEP_REFUSED:
    printf("%u %s refused\n", (unsigned)n, kinds[k].name);
    break;
  case STEP_WORDS:
    printf("%u %s %llu %llu %llu\n", (unsigned)n, kinds[k].name, (unsigned long long)w[0],
      (unsigned long long)w[1], (unsigned long long)w[2]);
    break;
  case STEP_ERROR:
    fflush(stdout);
    fprintf(stderr, "gaveld: %u %s: %s\n", (unsigned)n, kinds[k].name, fault != NULL ? fault : engine_message(e));
    break;
  }
}

/* 0 when the fold ends (all records or a stop), 1 at an engine error. */
static int run_fold(Engine *e, const unsigned fn[KIND_COUNT]) {
  uint32_t i;
  Step s = STEP_VALID;
  for (i = 1; i < n_records && s != STEP_STOP && s != STEP_ERROR; i++) {
    const Record *r = &records[i];
    uint64_t why = 0, w[3] = {0, 0, 0};
    switch (r->kind) {
    case KIND_PARAMS:
      s = STEP_ERROR;
      fault = "params after the first record";
      break;
    case KIND_AMEND:
      s = step_amend(e, fn[KIND_AMEND], r);
      break;
    case KIND_SLASH:
      s = step_slash(e, fn[KIND_SLASH], r, &why);
      break;
    case KIND_ADMIT:
      s = step_admit(e, fn[KIND_ADMIT], r, &why);
      break;
    case KIND_RELEASE:
      s = step_release(e, fn[KIND_RELEASE], r);
      break;
    case KIND_OUTCOME:
      s = step_outcome(e, fn[KIND_OUTCOME], r, w);
      break;
    case KIND_SHARE:
      s = step_share(e, fn[KIND_SHARE], r, &why);
      break;
    }
    print_step(e, i, r->kind, s, why, w);
  }
  return s == STEP_ERROR;
}

int main(int argc, char **argv) {
  static Engine e;
  unsigned fn[KIND_COUNT] = {0, 0, 0, 0, 0, 0, 0};
  size_t size = 0;
  unsigned char *bytes = NULL;
  FILE *f = NULL;
  EngineResult r = ENGINE_REFUSE;
  const char *msg = "cannot read";
  int good = 0, found = 1, i, rc = 0;
  if (argc >= 2 && strcmp(argv[1], "member") == 0)
    return gaveld_member_main(argc - 1, argv + 1);
  f = argc == 3 ? fopen(argv[2], "r") : NULL;
  if (argc != 3) {
    fprintf(stderr, "usage: gaveld MODULE CASE\n");
    return 2;
  }
  if (f == NULL) {
    fprintf(stderr, "gaveld: load: cannot read %s\n", argv[2]);
    return 1;
  }
  good = parse_case(f);
  fclose(f);
  if (!good) {
    puts("- invalid malformed");
    return 0;
  }
  bytes = read_file(argv[1], &size);
  r = size ? engine_load(&e, bytes, size, NULL) : ENGINE_REFUSE;
  msg = size ? engine_message(&e) : msg;
  for (i = 1; i < KIND_COUNT; i++)
    found = found && r == ENGINE_OK && engine_find(&e, kinds[i].entry, &fn[i]);
  if (!found) {
    fprintf(stderr, "gaveld: load: %s\n", r == ENGINE_OK ? "no T1 entry" : msg);
    free(bytes);
    return 1;
  }
  set_params(&records[0]);
  rc = run_fold(&e, fn);
  fflush(stdout);
  engine_free(&e);
  free(bytes);
  return rc;
}
