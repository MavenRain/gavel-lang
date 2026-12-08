/* The langc command line. SHARED by the tcc kits.
   Exit 0: ok. Exit 1: the program is refused. Exit 2: usage or IO. */
#include <signal.h>
#include <stdio.h>
#include <string.h>

#include "front/check.h"
#include "front/checkjson.h"
#include "front/codes.h"
#include "front/fmt.h"
#include "front/front.h"
#include "front/lower.h"
#include "front/noir.h"
#include "front/plantab.h"
#include "front/report.h"
#include "front/tfhe.h"
#include "front/bristol.h"
#include "mcp.h"
#include "serve.h"
#include "target.h"

#define ARENA_LIMIT_BYTES ((size_t)1 << 30)

typedef enum {
  CMD_CHECK,
  CMD_EVAL,
  CMD_IR,
  CMD_ABI,
  CMD_BUILD,
  CMD_REPORT,
  CMD_NOIR,
  CMD_TFHE,
  CMD_BRISTOL,
  CMD_FMT,
  CMD_EXPLAIN,
  CMD_LIST_BASE,
  CMD_SHOW_LAW,
  CMD_MCP,
  CMD_SERVE,
} Command;

typedef struct {
  Command command;
  const char *prog_path;
  const char *entry;
  char **args;
  int arg_count;
  const char *out_path;
  int runtime;
  int json;
  int fmt_check; /* fmt --check (S15, Q-S15-2 (a)) */
  const char *code; /* explain CODE (S17) */
  const char *law;  /* show-law [LAW] (S17) */
  uint32_t tfhe_bids;
  uint32_t tfhe_bits;
  BristolKind bristol_kind;
  const char *bristol_params;
  uint32_t bristol_bids;
  uint32_t bristol_bits;
  CheckMode mode; /* orbit-lang S3: --kit selects the kit mode */
} Options;

static const struct {
  const char *word;
  Command command;
} COMMANDS[] = {
  {"check", CMD_CHECK},
  {"eval", CMD_EVAL},
  {"ir", CMD_IR},
  {"abi", CMD_ABI},
  {"build", CMD_BUILD},
  {"report", CMD_REPORT},
  {"noir", CMD_NOIR},
  {"tfhe", CMD_TFHE},
  {"bristol", CMD_BRISTOL},
  {"fmt", CMD_FMT},
  {"explain", CMD_EXPLAIN},
  {"list-base", CMD_LIST_BASE},
  {"show-law", CMD_SHOW_LAW},
  {"mcp", CMD_MCP},
  {"serve", CMD_SERVE},
};

static int usage(FILE *err) {
  fputs("usage: langc [--kit] check [--json] PROG\n"
        "       langc [--kit] eval PROG NAME [ARGS...]\n"
        "       langc [--kit] ir PROG\n"
        "       langc [--kit] abi PROG [--text]\n"
        "       langc [--kit] build PROG -o OUT [--runtime]\n"
        "       langc [--kit] report PROG\n"
        "       langc [--kit] noir PROG\n"
        "       langc [--kit] tfhe PROG [--bids M] [--bits W]\n"
        "       langc [--kit] bristol PROG [--kind auction|tally] [--params NAME] [--bids M] [--bits W]\n"
        "       langc [--kit] fmt [--check] PROG\n"
        "       langc [--kit] explain CODE\n"
        "       langc [--kit] list-base\n"
        "       langc [--kit] show-law [LAW]\n"
        "       langc [--kit] mcp\n"
        "       langc serve --pay-to ADDR --facilitator URL --network NAME [--bind IP] [--port PORT] [--public-url URL] [--count-log PATH] [--max-requests N]\n"
        "--kit: the kit mode, the trusted test scope of the kit gate\n", err);
  return 2;
}

static int find_command(const char *word, Command *out) {
  for (size_t i = 0; i < sizeof COMMANDS / sizeof COMMANDS[0]; i++) {
    if (strcmp(COMMANDS[i].word, word) == 0) {
      *out = COMMANDS[i].command;
      return 1;
    }
  }
  return 0;
}

static int parse_build_options(int argc, char **argv, Options *opt, Diag *diag) {
  for (int i = 3; i < argc; i++) {
    int is_out = strcmp(argv[i], "-o") == 0 && i + 1 < argc;
    int is_runtime = strcmp(argv[i], "--runtime") == 0;
    if (!is_out && !is_runtime) return diag_fail(diag, "USAGE", NULL, "unknown build argument '%s'", argv[i]);
    opt->out_path = is_out ? argv[i + 1] : opt->out_path;
    opt->runtime |= is_runtime;
    i += is_out;
  }
  return opt->out_path != NULL ? 1 : diag_fail(diag, "USAGE", NULL, "build needs -o OUT");
}

static int parse_u32_range(const char *s, uint32_t lo, uint32_t hi, uint32_t *out) {
  uint32_t v = 0u;
  size_t i;
  if (s[0] == '\0' || s[0] == '0')
    return 0;
  for (i = 0u; s[i] != '\0'; i++) {
    unsigned char c = (unsigned char)s[i];
    if (c < '0' || c > '9')
      return 0;
    if (v > (hi - (uint32_t)(c - '0')) / 10u)
      return 0;
    v = v * 10u + (uint32_t)(c - '0');
  }
  if (v < lo || v > hi)
    return 0;
  *out = v;
  return 1;
}

static int parse_tfhe_one(int argc, char **argv, int *i, int *seen,
                          uint32_t lo, uint32_t hi, const char *flag,
                          uint32_t *out, Diag *diag) {
  if (*seen)
    return diag_fail(diag, "USAGE", NULL, "duplicate %s option", flag);
  if (*i + 1 >= argc)
    return diag_fail(diag, "USAGE", NULL, "%s needs a value", flag);
  if (!parse_u32_range(argv[*i + 1], lo, hi, out))
    return diag_fail(diag, "USAGE", NULL, "%s must be in %u..%u", flag, lo, hi);
  *seen = 1;
  *i += 1;
  return 1;
}

static int parse_tfhe_arg(int argc, char **argv, int *i, Options *opt,
                          int *seen_bids, int *seen_bits, Diag *diag) {
  if (strcmp(argv[*i], "--bids") == 0)
    return parse_tfhe_one(argc, argv, i, seen_bids, TFHE_BIDS_MIN, TFHE_BIDS_MAX,
                          "--bids", &opt->tfhe_bids, diag);
  if (strcmp(argv[*i], "--bits") == 0)
    return parse_tfhe_one(argc, argv, i, seen_bits, TFHE_BITS_MIN, TFHE_BITS_MAX,
                          "--bits", &opt->tfhe_bits, diag);
  return diag_fail(diag, "USAGE", NULL, "unknown tfhe argument '%s'", argv[*i]);
}

static int parse_tfhe_options(int argc, char **argv, Options *opt, Diag *diag) {
  int seen_bids = 0;
  int seen_bits = 0;
  int i;
  opt->tfhe_bids = TFHE_BIDS_DEF;
  opt->tfhe_bits = TFHE_BITS_DEF;
  for (i = 3; i < argc; i++) {
    if (!parse_tfhe_arg(argc, argv, &i, opt, &seen_bids, &seen_bits, diag))
      return 0;
  }
  return 1;
}

typedef struct {
  int kind;
  int params;
  int bids;
  int bits;
} BristolSeen;

static int parse_bristol_kind(int argc, char **argv, int *i, int *seen,
                              Options *opt, Diag *diag) {
  const char *v;
  if (*seen)
    return diag_fail(diag, "USAGE", NULL, "duplicate --kind option");
  if (*i + 1 >= argc)
    return diag_fail(diag, "USAGE", NULL, "--kind needs a value");
  v = argv[*i + 1];
  if (strcmp(v, "auction") != 0 && strcmp(v, "tally") != 0)
    return diag_fail(diag, "USAGE", NULL, "--kind must be auction or tally");
  opt->bristol_kind = strcmp(v, "tally") == 0 ? BRISTOL_TALLY : BRISTOL_AUCTION;
  *seen = 1;
  *i += 1;
  return 1;
}

static int parse_bristol_params(int argc, char **argv, int *i, int *seen,
                                Options *opt, Diag *diag) {
  if (*seen)
    return diag_fail(diag, "USAGE", NULL, "duplicate --params option");
  if (*i + 1 >= argc || argv[*i + 1][0] == '\0' || argv[*i + 1][0] == '-')
    return diag_fail(diag, "USAGE", NULL, "--params needs a name");
  opt->bristol_params = argv[*i + 1];
  *seen = 1;
  *i += 1;
  return 1;
}

static int parse_bristol_arg(int argc, char **argv, int *i, Options *opt,
                             BristolSeen *seen, Diag *diag) {
  if (strcmp(argv[*i], "--kind") == 0)
    return parse_bristol_kind(argc, argv, i, &seen->kind, opt, diag);
  if (strcmp(argv[*i], "--params") == 0)
    return parse_bristol_params(argc, argv, i, &seen->params, opt, diag);
  if (strcmp(argv[*i], "--bids") == 0)
    return parse_tfhe_one(argc, argv, i, &seen->bids, BRISTOL_BIDS_MIN, BRISTOL_BIDS_MAX,
                          "--bids", &opt->bristol_bids, diag);
  if (strcmp(argv[*i], "--bits") == 0)
    return parse_tfhe_one(argc, argv, i, &seen->bits, BRISTOL_BITS_MIN, BRISTOL_BITS_MAX,
                          "--bits", &opt->bristol_bits, diag);
  return diag_fail(diag, "USAGE", NULL, "unknown bristol argument '%s'", argv[*i]);
}

static int parse_bristol_options(int argc, char **argv, Options *opt, Diag *diag) {
  BristolSeen seen = {0, 0, 0, 0};
  int i;
  opt->bristol_kind = BRISTOL_AUCTION;
  opt->bristol_params = NULL;
  opt->bristol_bids = BRISTOL_BIDS_DEF;
  opt->bristol_bits = BRISTOL_BITS_DEF;
  for (i = 3; i < argc; i++) {
    if (!parse_bristol_arg(argc, argv, &i, opt, &seen, diag))
      return 0;
  }
  if (opt->bristol_kind == BRISTOL_TALLY && (seen.bids || seen.bits))
    return diag_fail(diag, "USAGE", NULL, "--bids and --bits are not valid for --kind tally");
  return 1;
}

static int parse_options(int argc, char **argv, Options *opt, Diag *diag) {
  int needs_prog;
  memset(opt, 0, sizeof *opt);
  if (argc < 2 || !find_command(argv[1], &opt->command)) {
    return diag_fail(diag, "USAGE", NULL, "expected a command and a program path");
  }
  needs_prog = opt->command != CMD_EXPLAIN
            && opt->command != CMD_LIST_BASE
            && opt->command != CMD_SHOW_LAW
            && opt->command != CMD_MCP
            && opt->command != CMD_SERVE;
  if (needs_prog && argc < 3) {
    return diag_fail(diag, "USAGE", NULL, "expected a command and a program path");
  }
  opt->prog_path = argc >= 3 ? argv[2] : NULL;
  switch (opt->command) {
    case CMD_CHECK:
      /* check [--json] PROG (S16, Q-S16-3 (a)), or check PROG --json. */
      opt->json = strcmp(argv[2], "--json") == 0;
      if (opt->json && argc < 4) return diag_fail(diag, "USAGE", NULL, "check --json needs a program path");
      opt->prog_path = argv[2 + opt->json];
      if (!opt->json && argc == 4 && strcmp(argv[3], "--json") == 0) opt->json = 1;
      if (opt->json && opt->prog_path[0] == '-') return diag_fail(diag, "USAGE", NULL, "check needs a program path, got '%s'", opt->prog_path);
      return argc == 3 + opt->json ? 1 : diag_fail(diag, "USAGE", NULL, "check takes only --json and a program path");
    case CMD_IR:
    case CMD_REPORT:
    case CMD_NOIR:
      return argc == 3 ? 1 : diag_fail(diag, "USAGE", NULL, "too many arguments");
    case CMD_ABI:
      /* The JSON ABI is the default; --text gives the C-K4-16 lines (C-c7-1). */
      opt->json = argc == 3;
      return argc == 3 || (argc == 4 && strcmp(argv[3], "--text") == 0) ? 1
        : diag_fail(diag, "USAGE", NULL, "abi takes only --text after the program");
    case CMD_EVAL:
      if (argc < 4) return diag_fail(diag, "USAGE", NULL, "eval needs a definition name");
      opt->entry = argv[3];
      opt->args = argv + 4;
      opt->arg_count = argc - 4;
      return 1;
    case CMD_BUILD:
      return parse_build_options(argc, argv, opt, diag);
    case CMD_TFHE:
      return parse_tfhe_options(argc, argv, opt, diag);
    case CMD_BRISTOL:
      return parse_bristol_options(argc, argv, opt, diag);
    case CMD_FMT:
      /* fmt [--check] PROG (S15, Q-S15-2 (a)), or fmt PROG --check as in
         pontoon-lang. */
      opt->fmt_check = strcmp(argv[2], "--check") == 0;
      if (opt->fmt_check && argc < 4) return diag_fail(diag, "USAGE", NULL, "fmt --check needs a program path");
      opt->prog_path = argv[2 + opt->fmt_check];
      if (opt->prog_path[0] == '-') return diag_fail(diag, "USAGE", NULL, "fmt needs a program path, got '%s'", opt->prog_path);
      if (!opt->fmt_check && argc == 4 && strcmp(argv[3], "--check") == 0) opt->fmt_check = 1;
      return argc == 3 + opt->fmt_check ? 1 : diag_fail(diag, "USAGE", NULL, "fmt takes only --check and a program path");
    case CMD_EXPLAIN:
      opt->code = opt->prog_path;
      return argc == 3 ? 1 : diag_fail(diag, "USAGE", NULL, "explain takes one code");
    case CMD_LIST_BASE:
      return argc == 2 ? 1 : diag_fail(diag, "USAGE", NULL, "list-base takes no arguments");
    case CMD_SHOW_LAW:
      opt->law = opt->prog_path;
      return argc <= 3 ? 1 : diag_fail(diag, "USAGE", NULL, "show-law takes at most one law id");
    case CMD_MCP:
      return argc == 2 ? 1 : diag_fail(diag, "USAGE", NULL, "mcp takes no arguments");
    case CMD_SERVE:
      return 1;
  }
  return 0;
}

static int read_source(Arena *arena, const char *path, char **out, size_t *len, Diag *diag) {
  FILE *file = fopen(path, "rb");
  if (file == NULL) return diag_fail(diag, "IO", NULL, "cannot open %s", path);
  char *buf = arena_alloc(arena, SOURCE_MAX_BYTES + 1);
  size_t count = buf == NULL ? 0 : fread(buf, 1, SOURCE_MAX_BYTES + 1, file);
  int read_error = ferror(file);
  fclose(file);
  if (buf == NULL) return diag_fail(diag, "OOM", NULL, "no memory for %s", path);
  if (read_error) return diag_fail(diag, "IO", NULL, "cannot read %s", path);
  if (count > SOURCE_MAX_BYTES) return diag_fail(diag, "IO_SIZE", NULL, "%s is larger than %zu bytes", path, SOURCE_MAX_BYTES);
  *out = buf;
  *len = count;
  return 1;
}

/* Lowers the entries, then runs the ir, abi or build command. */
static int run_target(const Options *opt, Machine *machine, Diag *diag) {
  IrProgram prog;
  FILE *out;
  size_t i;
  int ok = 1;
  if (!lower_program(machine, &prog)) return 1;
  switch (opt->command) {
    case CMD_IR:
      ir_print(&prog, stdout);
      return 0;
    case CMD_ABI:
      for (i = 0; i < prog.func_count && ok; i++) ok = target_abi_line(&prog.funcs[i], stdout, stderr);
      return ok ? 0 : 1;
    case CMD_CHECK:
    case CMD_EVAL:
    case CMD_BUILD:
    case CMD_REPORT:
    case CMD_NOIR:
    case CMD_TFHE:
    case CMD_BRISTOL:
    case CMD_FMT:
    case CMD_EXPLAIN:
    case CMD_LIST_BASE:
    case CMD_SHOW_LAW:
    case CMD_MCP:
    case CMD_SERVE:
      break;
  }
  out = fopen(opt->out_path, "wb");
  if (out == NULL) return diag_fail(diag, "IO", NULL, "cannot write '%s'", opt->out_path) + 1;
  ok = target_write(&prog, opt->runtime ? TARGET_PART_RUNTIME : TARGET_PART_MAIN, out, stderr);
  ok = fclose(out) == 0 && ok;
  /* S9b u7b (Q-S9b-u7-4 (a)): the file opens before the emit (138), so
     an emit refusal (WASM_LOCALS) removes it: no truncated -o file. */
  if (!ok) remove(opt->out_path);
  return ok ? 0 : 1;
}

static int run(const Options *opt, Arena *arena, Diag *diag) {
  char *text = NULL;
  size_t len = 0;
  if (!read_source(arena, opt->prog_path, &text, &len, diag)) return 2;
  DeclList decls;
  if (!front_load(arena, opt->prog_path, text, len, &decls, diag)) return 1;
  Machine machine;
  if (!check_program(arena, &decls, &machine, diag, opt->mode)) return 1;
  switch (opt->command) {
    case CMD_CHECK:
      puts("ok");
      return 0;
    case CMD_EVAL:
      return eval_command(&machine, opt->entry, opt->args, opt->arg_count, stdout, stderr);
    case CMD_REPORT:
#ifdef SIGPIPE
      /* Report a closed pipe as an I/O error from the stream. */
      if (signal(SIGPIPE, SIG_IGN) == SIG_ERR) {
        diag_fail(diag, "IO", "report", "cannot ignore SIGPIPE");
        return 1;
      }
#endif
      return report_program(&machine, stdout) ? 0 : 1;
    case CMD_NOIR:
#ifdef SIGPIPE
      /* Report a closed pipe as an I/O error from the stream. */
      if (signal(SIGPIPE, SIG_IGN) == SIG_ERR) {
        diag_fail(diag, "IO", "noir", "cannot ignore SIGPIPE");
        return 1;
      }
#endif
      return report_noir(&machine, stdout) ? 0 : 1;
    case CMD_TFHE:
#ifdef SIGPIPE
      /* Report a closed pipe as an I/O error from the stream. */
      if (signal(SIGPIPE, SIG_IGN) == SIG_ERR) {
        diag_fail(diag, "IO", "tfhe", "cannot ignore SIGPIPE");
        return 1;
      }
#endif
      return report_tfhe(&machine, opt->tfhe_bids, opt->tfhe_bits, stdout) ? 0 : 1;
    case CMD_BRISTOL:
#ifdef SIGPIPE
      /* Report a closed pipe as an I/O error from the stream. */
      if (signal(SIGPIPE, SIG_IGN) == SIG_ERR) {
        diag_fail(diag, "IO", "bristol", "cannot ignore SIGPIPE");
        return 1;
      }
#endif
      return report_bristol(&machine, opt->bristol_kind, opt->bristol_params,
                            opt->bristol_bids, opt->bristol_bits, stdout) ? 0 : 1;
    case CMD_IR:
    case CMD_ABI:
    case CMD_BUILD:
    case CMD_FMT:
    case CMD_EXPLAIN:
    case CMD_LIST_BASE:
    case CMD_SHOW_LAW:
    case CMD_MCP:
    case CMD_SERVE:
      break;
  }
  return run_target(opt, &machine, diag);
}

/* The line of the first byte where TEXT and the canonical text CANON
   differ (1 + the newlines in the common prefix), or 0 when they are equal. */
static size_t first_diff_line(const char *text, size_t len, const FmtText *canon) {
  size_t same = 0;
  size_t line = 1;
  for (; same < len && same < canon->len && text[same] == canon->data[same]; same++) line += text[same] == '\n' ? 1u : 0u;
  return same == len && same == canon->len ? 0 : line;
}

/* langc fmt (S15, Q-S15-2 (a), ported from pontoon-lang): lexes and parses
   the program only (no domain, no check), then prints the canonical text.
   With --check it prints nothing when the file is canonical, else
   `PROG:LINE: not canonical` on stderr at the first line that differs
   (exit 1). */
static int fmt_canon(Arena *arena, const char *path, const char *text, size_t len, FmtText *out, Diag *diag) {
  TokenList toks;
  DeclList decls = {0};
  if (!lex_source(arena, path, text, len, &toks, diag)) return 1;
  if (!parse_source(arena, path, ORIGIN_PROGRAM, &toks, &decls, diag)) return 1;
  fmt_text_init(out, arena);
  if (!fmt_program(out, decls.items, decls.count, &toks)) {
    return diag_fail(diag, "OOM", NULL, "no memory for the canonical text of %s", path) + 2;
  }
  if (!fmt_validate(out, path, diag)) return strcmp(diag->code, "OOM") == 0 ? 2 : 1;
  return 0;
}

static int fmt_text(Arena *arena, FILE *out, const char *path, const char *text, size_t len, Diag *diag) {
  FmtText canon;
  int rc = fmt_canon(arena, path, text, len, &canon, diag);
  size_t written;
  if (rc != 0) return rc;
  written = canon.len == 0 ? 0 : fwrite(canon.data, 1u, canon.len, out);
  if (written != canon.len || fflush(out) != 0) return diag_fail(diag, "IO", NULL, "cannot write the canonical text") + 2;
  return 0;
}

static int run_fmt_check(const Options *opt, Arena *arena, const char *text, size_t len, Diag *diag) {
  FmtText canon;
  int rc = fmt_canon(arena, opt->prog_path, text, len, &canon, diag);
  size_t line;
  if (rc != 0) return rc;
  line = first_diff_line(text, len, &canon);
  if (line != 0) fprintf(stderr, "%s:%zu: not canonical\n", opt->prog_path, line);
  return line != 0;
}

static int run_fmt(const Options *opt, Arena *arena, Diag *diag) {
  char *text = NULL;
  size_t len = 0;
  if (!read_source(arena, opt->prog_path, &text, &len, diag)) return 2;
  return opt->fmt_check ? run_fmt_check(opt, arena, text, len, diag)
                        : fmt_text(arena, stdout, opt->prog_path, text, len, diag);
}

static int is_oom_diag(const Diag *d) {
  return !d->set || (d->code != NULL && strcmp(d->code, "OOM") == 0);
}

static int copy_oom_diag(Diag *dst, const Diag *src) {
  if (src->set) *dst = *src;
  diag_fail(dst, "OOM", NULL, "out of memory");
  return 2;
}

static int ignore_sigpipe(Diag *diag, const char *def) {
#ifdef SIGPIPE
  if (signal(SIGPIPE, SIG_IGN) == SIG_ERR)
    return diag_fail(diag, "IO", def, "cannot ignore SIGPIPE");
#else
  (void)diag;
  (void)def;
#endif
  return 1;
}

static int check_json_text(Arena *arena, FILE *out, const char *path,
                           const char *text, size_t len, CheckMode mode, Diag *diag) {
  DeclList decls;
  Machine machine;
  CheckProgress progress = {0};
  Diag check_diag;
  int ok;
  diag_init(&check_diag);
  ok = front_load(arena, path, text, len, &decls, &check_diag);
  if (ok) ok = check_program_progress(arena, &decls, &machine, &check_diag, mode, &progress);
  if (!ok && is_oom_diag(&check_diag)) return copy_oom_diag(diag, &check_diag);
  if (!check_json_write(arena, out, path, ok ? NULL : &check_diag, &progress, diag)) return 2;
  return ok ? 0 : 1;
}

/* langc [--kit] check --json PROG (S16, Q-S16-1..4 (a)): writes one RFC 8785
   (JCS) JSON line to stdout on accept (exit 0) or lex/parse/check refusal
   (exit 1, empty stderr). USAGE, IO, IO_SIZE, OOM and stdout write errors
   return exit 2 with a text diagnostic on stderr. */
static int run_check_json(const Options *opt, Arena *arena, Diag *diag) {
  char *text = NULL;
  size_t len = 0;
  if (!read_source(arena, opt->prog_path, &text, &len, diag)) return 2;
  if (!ignore_sigpipe(diag, "check")) return 2;
  return check_json_text(arena, stdout, opt->prog_path, text, len, opt->mode, diag);
}

static int run_explain(FILE *out, const char *code, Diag *diag) {
  const char *fix = code_fix(code);
  if (fix == NULL)
    return diag_fail(diag, "USAGE", NULL, "'%s' is not a code of src/front/codes.c", code) + 2;
  if (fprintf(out, "%s: %s\n", code, fix) < 0 || fflush(out) != 0)
    return diag_fail(diag, "IO", NULL, "cannot write explanation") + 2;
  return 0;
}

static int load_embedded_domain(Arena *arena, DeclList *decls, Diag *diag) {
  return front_load_domain(arena, "domain/domain.lang", "", "", 0u, decls, diag);
}

static int find_decl_index(const DeclList *decls, const char *name, size_t *out) {
  size_t i;
  for (i = 0; i < decls->count; i++) {
    if (strcmp(decls->items[i].name, name) == 0) {
      *out = i;
      return 1;
    }
  }
  return 0;
}

static const char *decl_kind_name(DeclKind kind) {
  switch (kind) {
    case DECL_DEF: return "def";
    case DECL_AXIOM: return "axiom";
    case DECL_FAMILY: return "family";
    case DECL_COFAMILY: return "cofamily";
  }
  return "def";
}

static const char *base_sort_name(BaseSort sort) {
  switch (sort) {
    case BASE_TYPE: return "type";
    case BASE_OP: return "op";
  }
  return "type";
}

static int run_list_base(Arena *arena, FILE *out, Diag *diag) {
  DeclList decls;
  size_t i;
  size_t n = base_count();
  if (!load_embedded_domain(arena, &decls, diag))
    return 2;
  for (i = 0; i < n; i++) {
    const BaseRow *row = base_row(i);
    size_t idx = 0;
    const Decl *d;
    if (!find_decl_index(&decls, row->name, &idx))
      return diag_fail(diag, "INTERNAL", NULL, "missing domain declaration '%s'", row->name) + 2;
    d = &decls.items[idx];
    if (fprintf(out, "%s %s %s domain/domain.lang:%d\n",
                row->name, base_sort_name(row->sort), decl_kind_name(d->kind), d->line) < 0)
      return diag_fail(diag, "IO", NULL, "cannot write base names") + 2;
  }
  return fflush(out) == 0 ? 0 : diag_fail(diag, "IO", NULL, "cannot write base names") + 2;
}

static int print_proof_decl(Arena *arena, const DeclList *decls, const char *name, FILE *out, Diag *diag) {
  size_t idx = 0;
  FmtText text;
  if (!find_decl_index(decls, name, &idx))
    return diag_fail(diag, "INTERNAL", NULL, "missing domain declaration '%s'", name);
  fmt_text_init(&text, arena);
  fmt_decl(&text, decls->items, idx);
  if (text.oom)
    return diag_fail(diag, "OOM", NULL, "no memory for declaration '%s'", name);
  if (fprintf(out, "-- %s (domain/domain.lang:%d)\n", name, decls->items[idx].line) < 0)
    return diag_fail(diag, "IO", NULL, "cannot write law proof");
  if ((text.len > 0 && fwrite(text.data, 1u, text.len, out) != text.len) || fputc('\n', out) == EOF)
    return diag_fail(diag, "IO", NULL, "cannot write law proof");
  return 1;
}

static int run_show_law_all(FILE *out, Diag *diag) {
  size_t i;
  size_t n = law_count();
  for (i = 0; i < n; i++) {
    const LawRow *row = law_row(i);
    if (fprintf(out, "%s | %s | %s | %s\n", row->id, row->statement, row->kind_text, row->how) < 0)
      return diag_fail(diag, "IO", NULL, "cannot write law rows") + 2;
  }
  return fflush(out) == 0 ? 0 : diag_fail(diag, "IO", NULL, "cannot write law rows") + 2;
}

static int run_show_law(Arena *arena, FILE *out, const char *law, Diag *diag) {
  const LawRow *row;
  DeclList decls;
  size_t j;
  if (law == NULL)
    return run_show_law_all(out, diag);
  row = law_find(law);
  if (row == NULL)
    return diag_fail(diag, "USAGE", NULL, "'%s' is not a law row of docs/PLAN.md section 6", law) + 2;
  if (fprintf(out, "%s | %s | %s | %s\n", row->id, row->statement, row->kind_text, row->how) < 0)
    return diag_fail(diag, "IO", NULL, "cannot write law row") + 2;
  if (row->proofs == NULL)
    return fflush(out) == 0 ? 0 : diag_fail(diag, "IO", NULL, "cannot write law row") + 2;
  if (!load_embedded_domain(arena, &decls, diag))
    return 2;
  for (j = 0; row->proofs[j] != NULL; j++) {
    if (!print_proof_decl(arena, &decls, row->proofs[j], out, diag))
      return 2;
  }
  return fflush(out) == 0 ? 0 : diag_fail(diag, "IO", NULL, "cannot write law proof") + 2;
}

static CheckMode mcp_mode;

static int mcp_check(Arena *arena, const McpArgs *args, FILE *out, Diag *diag) {
  char *text = NULL;
  size_t len = 0;
  if (args->source != NULL)
    return check_json_text(arena, out, "<source>", args->source, args->source_len, mcp_mode, diag);
  if (!read_source(arena, args->path, &text, &len, diag))
    return 2;
  return check_json_text(arena, out, args->path, text, len, mcp_mode, diag);
}

static int mcp_fmt(Arena *arena, const McpArgs *args, FILE *out, Diag *diag) {
  char *text = NULL;
  size_t len = 0;
  if (args->source != NULL)
    return fmt_text(arena, out, "<source>", args->source, args->source_len, diag);
  if (!read_source(arena, args->path, &text, &len, diag))
    return 2;
  return fmt_text(arena, out, args->path, text, len, diag);
}

static int mcp_tool(McpTool tool, const McpArgs *args, FILE *out, FILE *err) {
  Arena arena;
  Diag diag;
  int status = 2;
  diag_init(&diag);
  arena_init(&arena, ARENA_LIMIT_BYTES);
  switch (tool) {
    case MCP_TOOL_CHECK:
      status = mcp_check(&arena, args, out, &diag);
      break;
    case MCP_TOOL_FMT:
      status = mcp_fmt(&arena, args, out, &diag);
      break;
    case MCP_TOOL_EXPLAIN:
      status = run_explain(out, args->code, &diag);
      break;
    case MCP_TOOL_LIST_BASE:
      status = run_list_base(&arena, out, &diag);
      break;
    case MCP_TOOL_SHOW_LAW:
      status = run_show_law(&arena, out, args->law, &diag);
      break;
  }
  arena_release(&arena);
  if (status != 0 && diag.set)
    diag_print(&diag, err);
  return status;
}

static int run_mcp(const Options *opt, Diag *diag) {
  if (!ignore_sigpipe(diag, "mcp"))
    return 2;
  mcp_mode = opt->mode;
  return mcp_serve(stdin, stdout, mcp_tool);
}

static int run_serve(int argc, char **argv, Diag *diag) {
  if (!ignore_sigpipe(diag, "serve"))
    return 2;
  mcp_mode = CHECK_GUEST;
  return serve_main(argc, argv, mcp_tool);
}

int main(int argc, char **argv) {
  Diag diag;
  diag_init(&diag);
  Options opt;
  int kit = argc > 1 && strcmp(argv[1], "--kit") == 0;
  if (!parse_options(argc - kit, argv + kit, &opt, &diag)) {
    diag_print(&diag, stderr);
    return usage(stderr);
  }
  if (opt.command == CMD_SERVE && kit) {
    (void)diag_fail(&diag, "USAGE", "serve", "--kit is not valid with serve");
    diag_print(&diag, stderr);
    return 2;
  }
  if ((opt.command == CMD_EXPLAIN || opt.command == CMD_LIST_BASE || opt.command == CMD_SHOW_LAW) &&
      !ignore_sigpipe(&diag, argv[1 + kit])) {
    diag_print(&diag, stderr);
    return 2;
  }
  opt.mode = kit ? CHECK_KIT : CHECK_GUEST;
  Arena arena;
  arena_init(&arena, ARENA_LIMIT_BYTES);
  int status = opt.command == CMD_SERVE ? run_serve(argc - 1, argv + 1, &diag)
             : opt.command == CMD_MCP ? run_mcp(&opt, &diag)
             : opt.command == CMD_FMT ? run_fmt(&opt, &arena, &diag)
             : opt.command == CMD_CHECK && opt.json ? run_check_json(&opt, &arena, &diag)
             : opt.command == CMD_EXPLAIN ? run_explain(stdout, opt.code, &diag)
             : opt.command == CMD_LIST_BASE ? run_list_base(&arena, stdout, &diag)
             : opt.command == CMD_SHOW_LAW ? run_show_law(&arena, stdout, opt.law, &diag)
             : run(&opt, &arena, &diag);
  arena_release(&arena);
  if (status != 0 && diag.set) diag_print(&diag, stderr);
  return status;
}
