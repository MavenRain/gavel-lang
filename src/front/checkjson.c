/* The JSON output of `langc check --json` (S16, A2). See checkjson.h and
   docs/CHECK-JSON.md. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "front/checkjson.h"
#include "front/codes.h"
#include "jsonout.h"

static int out_int(JsonOut *out, int64_t n) {
  char buf[32];
  snprintf(buf, sizeof buf, "%lld", (long long)n);
  return out_text(out, buf);
}

static int out_span(JsonOut *out, const char *path, Span span) {
  if (span.line <= 0)
    return out_text(out, "null");
  return out_text(out, "{\"col\":") && out_int(out, span.col) &&
         out_text(out, ",\"end_col\":") && out_int(out, span.end_col) &&
         out_text(out, ",\"end_line\":") && out_int(out, span.end_line) &&
         out_text(out, ",\"file\":") && out_string(out, path) &&
         out_text(out, ",\"line\":") && out_int(out, span.line) &&
         out_text(out, "}");
}

static int out_diag_obj(JsonOut *out, const char *path, const Diag *diag) {
  const char *def = diag->def[0] == '\0' || strcmp(diag->def, "-") == 0 ? NULL : diag->def;
  const char *expected = diag->has_expected ? diag->expected : NULL;
  const char *found = diag->has_found ? diag->found : NULL;
  const char *fix = diag->code != NULL ? code_fix(diag->code) : NULL;
  return out_text(out, "{\"code\":") && out_string(out, diag->code) &&
         out_text(out, ",\"def\":") && out_string(out, def) &&
         out_text(out, ",\"expected\":") && out_string(out, expected) &&
         out_text(out, ",\"fix\":") && out_string(out, fix) &&
         out_text(out, ",\"found\":") && out_string(out, found) &&
         out_text(out, ",\"message\":") && out_string(out, diag->msg) &&
         out_text(out, ",\"span\":") && out_span(out, path, diag->span) &&
         out_text(out, "}");
}

static int out_progress(JsonOut *out, const CheckProgress *p) {
  return out_text(out, "{\"laws_assumed\":") && out_int(out, p->laws_assumed) &&
         out_text(out, ",\"laws_at_target\":") && out_int(out, p->laws_at_target) &&
         out_text(out, ",\"laws_discharged\":") && out_int(out, p->laws_discharged) &&
         out_text(out, ",\"laws_external\":") && out_int(out, p->laws_external) &&
         out_text(out, ",\"laws_total\":") && out_int(out, p->laws_total) &&
         out_text(out, ",\"parsed\":") && out_int(out, (int64_t)p->parsed) &&
         out_text(out, ",\"typed\":") && out_int(out, (int64_t)p->typed) &&
         out_text(out, "}");
}

int check_json_write(Arena *arena, FILE *file, const char *path,
                     const Diag *diag, const CheckProgress *progress,
                     Diag *out_diag) {
  CheckProgress zero = {0};
  const CheckProgress *p = progress != NULL ? progress : &zero;
  int has_diag = diag != NULL && diag->set;
  JsonOut out = {arena, out_diag, "check", NULL, 0, 0};
  return out_text(&out, "{\"diagnostics\":[") &&
         (!has_diag || out_diag_obj(&out, path, diag)) &&
         out_text(&out, "],\"progress\":") &&
         out_progress(&out, p) &&
         out_text(&out, "}") &&
         out_line(&out, file);
}
