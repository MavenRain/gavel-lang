/*
 * metatool: offline verifier for the S19 discovery and funding metadata.
 *
 * The tool reads server.json, openapi.yaml, llms.txt, funding.json and
 * .github/FUNDING.yml. Start it in the repository root. It uses libc and
 * POSIX only: no network, no shell, no child process, no temporary file.
 *
 *   metatool --unit            Do the 6 unit checks of the helper functions.
 *   metatool --check           Verify the files and print 4 result rows.
 *   metatool --negative KIND   Change one file in memory. The verifier must
 *                              reject the changed text.
 *
 * Exit status of --unit and --check: 0 = pass, 1 = fail.
 * Exit status of --negative: 1 = the changed text was rejected (the correct
 * result, with a "FAIL: meta negative KIND: ..." line), 0 = the changed text
 * was accepted (a verifier defect), 2 = the change was not possible.
 *
 * The prices, the networks, the USDC contracts and the server version come
 * from src/x402.c and src/serve.h. Thus a change of the runtime tables
 * without a change of openapi.yaml makes --check fail.
 */
#define _POSIX_C_SOURCE 200809L

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "front/base.h"
#include "jsonin.h"
#include "serve.h"
#include "x402.h"

#define FILE_MAX ((size_t)1048576)
#define SERVER_MAX ((size_t)131072)
#define ARENA_LIMIT ((size_t)16 * 1024 * 1024)
#define SEG_MAX 128
#define LLMS_NAME 128
#define LLMS_PATH 256
#define SECTION_MAX 8
#define LINK_MAX 64
#define ROUTE_COUNT (2 + (int)X402_TOOL_COUNT)

#define REPO_URL "https://github.com/MavenRain/gavel-lang"
#define SPONSOR_URL "https://github.com/sponsors/MavenRain"
#define SERVER_SCHEMA "https://static.modelcontextprotocol.io/schemas/2025-12-11/server.schema.json"
#define SERVER_NAME "io.github.MavenRain/gavel-lang"
#define FUNDING_SCHEMA "https://fundingjson.org/schema/v1.1.1.json"
#define META_VERSION "0.1.0"
#define LICENSE_ID "MIT OR Apache-2.0"

#define REF_S "#/components/schemas/"
#define REF_H "#/components/headers/"
#define REF_SIG "#/components/parameters/PaymentSignatureHeader"
#define REF_MCP_VER "#/components/parameters/McpProtocolVersionHeader"
#define JSON_BODY "content/application~1json/schema/$ref"

#define ARRAY_LEN(a) (sizeof(a) / sizeof((a)[0]))
#define IN(s, list) one_of((s), (list), ARRAY_LEN(list))

/* The result of one check. Only the first failure message is kept. */
typedef struct {
    int failed;
    char msg[512];
} Ck;

typedef int (*TextCheck)(const char *text, size_t len, Ck *ck);
typedef int (*RuleFn)(Arena *arena, const char *text, size_t len, Ck *ck);

static void ck_reset(Ck *ck)
{
    ck->failed = 0;
    ck->msg[0] = '\0';
}

/* Returns cond. When cond is 0, the function records the message. */
static int need(Ck *ck, int cond, const char *fmt, ...)
{
    va_list ap;

    if (cond || ck->failed) {
        return cond;
    }
    ck->failed = 1;
    va_start(ap, fmt);
    vsnprintf(ck->msg, sizeof ck->msg, fmt, ap);
    va_end(ap);
    return 0;
}

#define ck_fail(ck, ...) need((ck), 0, __VA_ARGS__)

static const char *text_or(const char *s)
{
    return s != NULL ? s : "(none)";
}

/* ---- Text and pattern checks ---- */

static int ch_lower(char c)
{
    return c >= 'a' && c <= 'z';
}

static int ch_upper(char c)
{
    return c >= 'A' && c <= 'Z';
}

static int ch_digit(char c)
{
    return c >= '0' && c <= '9';
}

static int ch_hex(char c)
{
    return ch_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

/* Accepts only printable ASCII bytes (0x20 to 0x7E) in a decoded string or key. */
static int ascii_bytes(const char *what, const char *s, size_t n, Ck *ck)
{
    size_t i;

    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];

        if (c < 0x20 || c > 0x7E) {
            return ck_fail(ck, "%s: decoded byte 0x%02X is not printable ASCII", what, (unsigned)c);
        }
    }
    return 1;
}

/* Accepts only LF and printable ASCII. The last byte must be LF. */
static int text_clean(const char *what, const char *text, size_t len, Ck *ck)
{
    unsigned long line = 1;
    size_t i;

    if (len == 0 || text[len - 1] != '\n') {
        return ck_fail(ck, "%s: the last byte is not LF", what);
    }
    for (i = 0; i < len; i++) {
        unsigned char c = (unsigned char)text[i];

        if (c == '\n') {
            line++;
            continue;
        }
        if (c < 0x20 || c > 0x7E) {
            return ck_fail(ck, "%s: line %lu: byte 0x%02X is not printable ASCII", what, line, (unsigned)c);
        }
    }
    return 1;
}

/* funding.json guid and tag pattern: ^[a-z0-9-]+$ with 32 characters maximum. */
static int guid_ok(const char *s)
{
    size_t n = strlen(s);
    size_t i;

    if (n == 0 || n > 32) {
        return 0;
    }
    for (i = 0; i < n; i++) {
        if (!ch_lower(s[i]) && !ch_digit(s[i]) && s[i] != '-') {
            return 0;
        }
    }
    return 1;
}

/* ISO 4217 pattern: ^[A-Z]{3}$ */
static int currency_ok(const char *s)
{
    return strlen(s) == 3 && ch_upper(s[0]) && ch_upper(s[1]) && ch_upper(s[2]);
}

static int name_char(char c, int underscore)
{
    return ch_lower(c) || ch_upper(c) || ch_digit(c) || c == '.' || c == '-' || (underscore && c == '_');
}

/* MCP Registry name pattern: ^[a-zA-Z0-9.-]+/[a-zA-Z0-9._-]+$ with 3 to 200 characters. */
static int server_name_ok(const char *s)
{
    const char *slash = strchr(s, '/');
    size_t n = strlen(s);
    const char *p;

    if (slash == NULL || slash == s || slash[1] == '\0' || n < 3 || n > 200) {
        return 0;
    }
    for (p = s; p < slash; p++) {
        if (!name_char(*p, 0)) {
            return 0;
        }
    }
    for (p = slash + 1; *p != '\0'; p++) {
        if (!name_char(*p, 1)) {
            return 0;
        }
    }
    return 1;
}

/* Reads one numeric version part without a leading zero. Returns its end, or NULL. */
static const char *ver_part(const char *p)
{
    const char *q = p;

    while (ch_digit(*q)) {
        q++;
    }
    if (q == p || (*p == '0' && q - p > 1)) {
        return NULL;
    }
    return q;
}

/* Accepts MAJOR.MINOR.PATCH with an optional "-" or "+" tail. Rejects ranges and "latest". */
static int version_ok(const char *s)
{
    const char *p = ver_part(s);
    int i;

    for (i = 0; i < 2; i++) {
        if (p == NULL || *p != '.') {
            return 0;
        }
        p = ver_part(p + 1);
    }
    if (p == NULL) {
        return 0;
    }
    if (*p == '\0') {
        return 1;
    }
    if (*p != '-' && *p != '+') {
        return 0;
    }
    for (p++; *p != '\0'; p++) {
        if (!name_char(*p, 0) && *p != '+') {
            return 0;
        }
    }
    return name_char(p[-1], 0) && p[-1] != '.' && p[-1] != '-';
}

/* Accepts a URL that starts with prefix, has more text, no space and 250 characters maximum. */
static int url_ok(const char *s, const char *prefix)
{
    size_t n = strlen(s);
    size_t k = strlen(prefix);
    size_t i;

    if (n <= k || n > 250 || strncmp(s, prefix, k) != 0) {
        return 0;
    }
    for (i = 0; i < n; i++) {
        if ((unsigned char)s[i] <= 0x20 || (unsigned char)s[i] > 0x7E) {
            return 0;
        }
    }
    return 1;
}

static int one_of(const char *s, const char *const *list, size_t count)
{
    size_t i;

    for (i = 0; i < count; i++) {
        if (strcmp(s, list[i]) == 0) {
            return 1;
        }
    }
    return 0;
}

/* Is the text of n bytes one of the verified USDC contracts of src/x402.c? */
static int asset_known(const char *addr, size_t n)
{
    size_t i;

    for (i = 0; i < X402_NETWORK_COUNT; i++) {
        const X402Network *net = x402_network_at(i);

        if (net != NULL && strlen(net->asset) == n && memcmp(net->asset, addr, n) == 0) {
            return 1;
        }
    }
    return 0;
}

/* OI-5: "0x" and 40 or more hex digits is permitted only for a verified USDC contract. */
static int oi5_scan(const char *what, const char *text, size_t len, Ck *ck)
{
    size_t i = 0;

    while (i + 1 < len) {
        size_t n = 0;

        if (text[i] != '0' || (text[i + 1] != 'x' && text[i + 1] != 'X')) {
            i++;
            continue;
        }
        while (i + 2 + n < len && ch_hex(text[i + 2 + n])) {
            n++;
        }
        if (n >= 40 && !(n == 40 && asset_known(text + i, 42))) {
            return ck_fail(ck, "%s: OI-5: the %lu-digit hex address at byte %lu is not a verified USDC contract", what,
                           (unsigned long)n, (unsigned long)i);
        }
        i += 2 + n;
    }
    return 1;
}

/* ---- JSON helpers ---- */

static const char *jv_text(const JsonValue *v)
{
    return (v != NULL && v->kind == JSON_STRING) ? json_get_string(v) : NULL;
}

static int is_array(const JsonValue *v)
{
    return v != NULL && v->kind == JSON_ARRAY;
}

static size_t jv_count(const JsonValue *v)
{
    const JsonValue *c;
    size_t n = 0;

    if (v == NULL || (v->kind != JSON_ARRAY && v->kind != JSON_OBJECT)) {
        return 0;
    }
    for (c = v->first; c != NULL; c = c->next) {
        n++;
    }
    return n;
}

static int key_is(const JsonValue *c, const char *key)
{
    size_t n = strlen(key);

    return c->key != NULL && c->key_len == n && memcmp(c->key, key, n) == 0;
}

static const JsonValue *jv_member(const JsonValue *v, const char *key)
{
    const JsonValue *c;

    if (v == NULL || v->kind != JSON_OBJECT) {
        return NULL;
    }
    for (c = v->first; c != NULL; c = c->next) {
        if (key_is(c, key)) {
            return c;
        }
    }
    return NULL;
}

static const JsonValue *jv_index(const JsonValue *v, size_t index)
{
    const JsonValue *c;

    if (!is_array(v)) {
        return NULL;
    }
    for (c = v->first; c != NULL && index > 0; c = c->next) {
        index--;
    }
    return c;
}

/* Copies one pointer segment to buf and decodes ~1 and ~0. Returns the segment end, or NULL. */
static const char *seg_decode(const char *p, char *buf)
{
    size_t n = 0;

    while (*p != '\0' && *p != '/') {
        char c = *p++;

        if (n + 1 >= SEG_MAX) {
            return NULL;
        }
        if (c == '~' && *p != '0' && *p != '1') {
            return NULL;
        }
        if (c == '~') {
            c = (*p == '1') ? '/' : '~';
            p++;
        }
        buf[n++] = c;
    }
    buf[n] = '\0';
    return p;
}

/* One step: a decimal index into an array, or a member of an object. */
static const JsonValue *seg_step(const JsonValue *v, const char *seg)
{
    size_t index = 0;
    const char *p;

    if (!is_array(v)) {
        return jv_member(v, seg);
    }
    if (*seg == '\0' || (seg[0] == '0' && seg[1] != '\0')) {
        return NULL;
    }
    for (p = seg; *p != '\0'; p++) {
        if (!ch_digit(*p) || index > 100000) {
            return NULL;
        }
        index = index * 10 + (size_t)(*p - '0');
    }
    return jv_index(v, index);
}

/* Follows a JSON Pointer without the first "/", for example "paths/~1health/get". */
static const JsonValue *jv_walk(const JsonValue *v, const char *ptr)
{
    char seg[SEG_MAX];

    for (;;) {
        if (v == NULL) {
            return NULL;
        }
        ptr = seg_decode(ptr, seg);
        if (ptr == NULL) {
            return NULL;
        }
        v = seg_step(v, seg);
        if (*ptr != '/') {
            return v;
        }
        ptr++;
    }
}

/* Resolves a local "#/..." reference string against root. */
static const JsonValue *jv_ref(const JsonValue *root, const JsonValue *v)
{
    const char *s = jv_text(v);

    if (s == NULL || strncmp(s, "#/", 2) != 0) {
        return NULL;
    }
    return jv_walk(root, s + 2);
}

static const char *jv_str(const JsonValue *v, const char *ptr)
{
    return jv_text(jv_walk(v, ptr));
}

static int jv_is(const JsonValue *v, const char *ptr, const char *want)
{
    const char *s = jv_str(v, ptr);

    return s != NULL && strcmp(s, want) == 0;
}

/* Compares the source text of a number with a decimal integer. */
static int jv_num_is(const JsonValue *v, const char *ptr, long want)
{
    const JsonValue *n = jv_walk(v, ptr);
    char buf[32];

    if (n == NULL || n->kind != JSON_NUMBER) {
        return 0;
    }
    snprintf(buf, sizeof buf, "%ld", want);
    return n->len == strlen(buf) && memcmp(n->text, buf, n->len) == 0;
}

static int jv_is_false(const JsonValue *v, const char *ptr)
{
    const JsonValue *b = jv_walk(v, ptr);

    return b != NULL && b->kind == JSON_FALSE;
}

static size_t jv_arr_count_str(const JsonValue *arr, const char *s)
{
    const JsonValue *c;
    size_t n = 0;

    if (!is_array(arr)) {
        return 0;
    }
    for (c = arr->first; c != NULL; c = c->next) {
        const char *t = jv_text(c);

        n += (t != NULL && strcmp(t, s) == 0) ? 1 : 0;
    }
    return n;
}

static int jv_arr_has(const JsonValue *arr, const char *s)
{
    return jv_arr_count_str(arr, s) > 0;
}

static int jv_arr_unique(const JsonValue *arr)
{
    const JsonValue *c;

    if (!is_array(arr)) {
        return 0;
    }
    for (c = arr->first; c != NULL; c = c->next) {
        const char *t = jv_text(c);

        if (t == NULL || jv_arr_count_str(arr, t) != 1) {
            return 0;
        }
    }
    return 1;
}

static int arr_exact(const JsonValue *arr, const char *const *items, size_t count)
{
    size_t i;

    if (!is_array(arr) || jv_count(arr) != count) {
        return 0;
    }
    for (i = 0; i < count; i++) {
        if (jv_arr_count_str(arr, items[i]) != 1) {
            return 0;
        }
    }
    return 1;
}

static int keys_only(const JsonValue *obj, const char *const *allowed, size_t count, const char *what, Ck *ck)
{
    const JsonValue *c;

    if (!need(ck, obj != NULL && obj->kind == JSON_OBJECT, "%s: expected an object", what)) {
        return 0;
    }
    for (c = obj->first; c != NULL; c = c->next) {
        char key[SEG_MAX];

        if (!need(ck, c->key_len < SEG_MAX, "%s: a key is too long", what)) {
            return 0;
        }
        memcpy(key, c->key, c->key_len);
        key[c->key_len] = '\0';
        if (!need(ck, one_of(key, allowed, count), "%s: the key %s is not ruled", what, key)) {
            return 0;
        }
    }
    return 1;
}

/* Walks decoded JSON keys and strings for printable ASCII and OI-5 rules. */
static int json_clean_tree(const char *what, const JsonValue *v, Ck *ck)
{
    int is_object = v->kind == JSON_OBJECT;
    const JsonValue *c;

    if (v->kind == JSON_STRING) {
        return ascii_bytes(what, v->text, v->len, ck) && oi5_scan(what, v->text, v->len, ck);
    }
    if (!is_object && v->kind != JSON_ARRAY) {
        return 1;
    }
    for (c = v->first; c != NULL; c = c->next) {
        if (is_object && (!ascii_bytes(what, c->key, c->key_len, ck) || !oi5_scan(what, c->key, c->key_len, ck))) {
            return 0;
        }
        if (!json_clean_tree(what, c, ck)) {
            return 0;
        }
    }
    return 1;
}

static int str_in(const JsonValue *v, const char *ptr, size_t min, size_t max)
{
    const char *s = jv_str(v, ptr);

    return s != NULL && strlen(s) >= min && strlen(s) <= max;
}

/* An optional string: absent, or a string of max characters or less. */
static int opt_str(const JsonValue *v, const char *ptr, size_t max)
{
    return jv_walk(v, ptr) == NULL || str_in(v, ptr, 0, max);
}

/* An array of min to max strings, each accepted by item_ok. */
static int strings_ok(const JsonValue *arr, size_t min, size_t max, int (*item_ok)(const char *))
{
    const JsonValue *c;

    if (!is_array(arr) || jv_count(arr) < min || jv_count(arr) > max) {
        return 0;
    }
    for (c = arr->first; c != NULL; c = c->next) {
        const char *s = jv_text(c);

        if (s == NULL || !item_ok(s)) {
            return 0;
        }
    }
    return 1;
}

/* Each "$ref" must resolve in the document. Keys that start with "x-" are not permitted. */
static int tree_check(const char *what, const JsonValue *root, const JsonValue *v, Ck *ck)
{
    int is_object = v->kind == JSON_OBJECT;
    const JsonValue *c;

    if (!is_object && v->kind != JSON_ARRAY) {
        return 1;
    }
    for (c = v->first; c != NULL; c = c->next) {
        if (is_object && c->key_len >= 2 && memcmp(c->key, "x-", 2) == 0) {
            return ck_fail(ck, "%s: the extension key %.*s is not permitted", what, (int)c->key_len, c->key);
        }
        if (is_object && key_is(c, "$ref") && jv_ref(root, c) == NULL) {
            return ck_fail(ck, "%s: the $ref %s does not resolve", what, text_or(jv_text(c)));
        }
        if (!tree_check(what, root, c, ck)) {
            return 0;
        }
    }
    return 1;
}

/* Reads a file of cap bytes maximum. The result has a NUL after the last byte. */
static char *meta_read(const char *path, size_t cap, size_t *len, Ck *ck)
{
    FILE *f = fopen(path, "rb");
    char *buf;
    size_t n;

    if (f == NULL) {
        ck_fail(ck, "%s: cannot open the file", path);
        return NULL;
    }
    buf = malloc(cap + 2);
    if (buf == NULL) {
        fclose(f);
        ck_fail(ck, "%s: out of memory", path);
        return NULL;
    }
    n = fread(buf, 1, cap + 1, f);
    fclose(f);
    if (n > cap) {
        free(buf);
        ck_fail(ck, "%s: the file is larger than %lu bytes", path, (unsigned long)cap);
        return NULL;
    }
    buf[n] = '\0';
    *len = n;
    return buf;
}

static int meta_parse(const char *what, Arena *arena, const char *text, size_t len, JsonValue *root, Ck *ck)
{
    Diag diag;

    diag_init(&diag);
    while (len > 0 && text[len - 1] == '\n') {
        len--;
    }
    if (!json_parse(arena, text, len, root, &diag)) {
        return ck_fail(ck, "%s: JSON: %s", what, diag.msg);
    }
    return need(ck, root->kind == JSON_OBJECT, "%s: the root is not an object", what)
        && json_clean_tree(what, root, ck);
}

static int run_rules(RuleFn rules, const char *text, size_t len, Ck *ck)
{
    Arena arena;
    int ok;

    arena_init(&arena, ARENA_LIMIT);
    ok = rules(&arena, text, len, ck);
    arena_release(&arena);
    return ok;
}

/* ---- server.json ---- */

static const char *const SERVER_KEYS[] = {
    "$schema", "name", "title", "description", "version", "repository", "websiteUrl",
};
static const char *const SERVER_REPO_KEYS[] = {"url", "source"};

static int server_rules(Arena *arena, const char *text, size_t len, Ck *ck)
{
    JsonValue root;
    const char *name;
    const char *version;
    const char *website;

    if (!need(ck, len <= SERVER_MAX, "server.json: the file is larger than %lu bytes", (unsigned long)SERVER_MAX)
        || !text_clean("server.json", text, len, ck) || !oi5_scan("server.json", text, len, ck)
        || !meta_parse("server.json", arena, text, len, &root, ck)
        || !keys_only(&root, SERVER_KEYS, ARRAY_LEN(SERVER_KEYS), "server.json", ck)
        || !keys_only(jv_member(&root, "repository"), SERVER_REPO_KEYS, ARRAY_LEN(SERVER_REPO_KEYS),
                      "server.json: repository", ck)) {
        return 0;
    }
    name = text_or(jv_str(&root, "name"));
    version = text_or(jv_str(&root, "version"));
    website = text_or(jv_str(&root, "websiteUrl"));
    return need(ck, jv_is(&root, "$schema", SERVER_SCHEMA), "server.json: $schema is not %s", SERVER_SCHEMA)
        && need(ck, server_name_ok(name) && strcmp(name, SERVER_NAME) == 0, "server.json: name is not %s", SERVER_NAME)
        && need(ck, str_in(&root, "description", 1, 100), "server.json: description must have 1 to 100 characters")
        && need(ck, jv_is(&root, "title", "gavel-lang"), "server.json: title is not gavel-lang")
        && need(ck, version_ok(version) && strcmp(version, META_VERSION) == 0,
                "server.json: version is not %s", META_VERSION)
        && need(ck, jv_is(&root, "repository/url", REPO_URL) && jv_is(&root, "repository/source", "github"),
                "server.json: repository is not %s with the source github", REPO_URL)
        && need(ck, url_ok(website, "https://") && strcmp(website, REPO_URL) == 0,
                "server.json: websiteUrl is not %s", REPO_URL);
}

static int check_server(const char *text, size_t len, Ck *ck)
{
    return run_rules(server_rules, text, len, ck);
}

/* ---- openapi.yaml (OpenAPI 3.1.0 in JSON syntax) ---- */

typedef const char *(*NetField)(const X402Network *net);

typedef struct {
    const char *tool;
    const char *required; /* NULL: the tool has no required argument */
} ToolArg;

/* The required argument of each tool on the HTTP routes (docs/MCP.md with allow_path = 0). */
static const ToolArg TOOL_ARGS[] = {
    {"check", "source"}, {"fmt", "source"}, {"explain", "code"},
    {"list-base", NULL}, {"show-law", NULL},
};

/* The number of routes that passed in the last check_openapi call. */
static int openapi_routes;

static const char *net_caip2(const X402Network *net)
{
    return net->caip2;
}

static const char *net_asset(const X402Network *net)
{
    return net->asset;
}

static const char *net_name(const X402Network *net)
{
    return net->eip712_name;
}

/* The array has one string for each network of src/x402.c and no other item. */
static int net_enum_ok(const JsonValue *arr, NetField field)
{
    size_t i;

    if (jv_count(arr) != X402_NETWORK_COUNT) {
        return 0;
    }
    for (i = 0; i < X402_NETWORK_COUNT; i++) {
        const X402Network *net = x402_network_at(i);

        if (net == NULL || !jv_arr_has(arr, field(net))) {
            return 0;
        }
    }
    return 1;
}

/* Tells if every tool price in src/x402.c matches the single constant amount. */
static int amount_const_ok(const char *amount)
{
    size_t i;

    if (amount == NULL) {
        return 0;
    }
    for (i = 0; i < X402_TOOL_COUNT; i++) {
        const X402Price *price = x402_price_at(i);

        if (price == NULL || strcmp(price->amount, amount) != 0) {
            return 0;
        }
    }
    return 1;
}

static int refs_have(const JsonValue *arr, const char *ref)
{
    const JsonValue *c;

    if (!is_array(arr)) {
        return 0;
    }
    for (c = arr->first; c != NULL; c = c->next) {
        if (jv_is(c, "$ref", ref)) {
            return 1;
        }
    }
    return 0;
}

#define REF_R "#/components/responses/"
#define MCP_PROTOCOL_TEXT "protocol 2025-11-25"

typedef struct {
    const char *code;
    const char *component; /* NULL: the operation has the reply text */
} StatusRow;

/* The reply codes that src/serve.c can send (docs/SERVE.md). */
static const StatusRow HEALTH_STATUS[] = {
    {"200", NULL}, {"400", "BadRequest"}, {"405", "MethodNotAllowed"}, {"414", "UriTooLong"},
    {"431", "HeaderFieldsTooLarge"}, {"501", "NotImplemented"}, {"505", "VersionNotSupported"},
};
static const StatusRow PAID_STATUS[] = {
    {"200", NULL}, {"400", "BadRequest"}, {"402", NULL}, {"405", "MethodNotAllowed"},
    {"411", "LengthRequired"}, {"413", "ContentTooLarge"}, {"414", "UriTooLong"},
    {"415", "UnsupportedMediaType"}, {"431", "HeaderFieldsTooLarge"}, {"500", "InternalError"},
    {"501", "NotImplemented"}, {"502", "BadGateway"}, {"505", "VersionNotSupported"},
};
static const StatusRow STATUS_202 = {"202", NULL};
static const StatusRow STATUS_403 = {"403", "Forbidden"};

/* One reply code of a route: the key is there, and an error code refers to its own shared response. */
static int status_row_ok(const char *route, const JsonValue *responses, const StatusRow *row, Ck *ck)
{
    const JsonValue *reply = jv_member(responses, row->code);
    char want[SEG_MAX];

    if (!need(ck, reply != NULL, "openapi.yaml: %s: no %s reply", route, row->code)) {
        return 0;
    }
    if (row->component == NULL) {
        return need(ck, jv_member(reply, "$ref") == NULL && jv_str(reply, "description") != NULL,
                    "openapi.yaml: %s: the %s reply must be in the operation", route, row->code);
    }
    snprintf(want, sizeof want, REF_R "%s", row->component);
    return need(ck, jv_is(reply, "$ref", want), "openapi.yaml: %s: the %s reply does not refer to %s", route,
                row->code, want);
}

/* The reply codes of a route must be exactly the table rows and the given extra rows. */
static int status_set_ok(const char *route, const JsonValue *op, const StatusRow *rows, size_t count, int has_202,
                         int has_403, Ck *ck)
{
    const JsonValue *responses = jv_member(op, "responses");
    unsigned long want = (unsigned long)count + (has_202 ? 1UL : 0UL) + (has_403 ? 1UL : 0UL);
    unsigned long got = (unsigned long)jv_count(responses);
    size_t i;

    if (!need(ck, got == want, "openapi.yaml: %s: there are %lu reply codes, not %lu", route, got, want)) {
        return 0;
    }
    for (i = 0; i < count; i++) {
        if (!status_row_ok(route, responses, &rows[i], ck)) {
            return 0;
        }
    }
    return (!has_202 || status_row_ok(route, responses, &STATUS_202, ck))
        && (!has_403 || status_row_ok(route, responses, &STATUS_403, ck));
}

/* Tells if the JSON-RPC error code list is the list of src/mcp.c. */
static int rpc_codes_ok(const JsonValue *codes)
{
    return jv_count(codes) == 5 && jv_num_is(codes, "0", -32700L) && jv_num_is(codes, "1", -32600L)
        && jv_num_is(codes, "2", -32601L) && jv_num_is(codes, "3", -32602L) && jv_num_is(codes, "4", -32603L);
}

static const char *const ERROR_RESPONSES[] = {
    "BadRequest", "Forbidden", "MethodNotAllowed", "LengthRequired", "ContentTooLarge", "UriTooLong",
    "UnsupportedMediaType", "HeaderFieldsTooLarge", "InternalError", "NotImplemented", "BadGateway",
    "VersionNotSupported",
};
static const char *const PAY_REQ_FIELDS[] = {
    "scheme", "network", "amount", "asset", "payTo", "maxTimeoutSeconds", "extra",
};
static const char *const PAY_BODY_FIELDS[] = {"x402Version", "error", "resource", "accepts"};
static const char *const PAY_RESOURCE_FIELDS[] = {"url", "description", "mimeType"};
static const char *const HEALTH_FIELDS[] = {"status", "version"};

/* Each shared error response must give a description and ErrorResponse; 405 also gives Allow. */
static int error_responses_ok(const JsonValue *root, Ck *ck)
{
    const JsonValue *resps = jv_walk(root, "components/responses");
    size_t i;

    if (!need(ck, jv_count(resps) == ARRAY_LEN(ERROR_RESPONSES),
              "openapi.yaml: components.responses must have %lu entries", (unsigned long)ARRAY_LEN(ERROR_RESPONSES))) {
        return 0;
    }
    for (i = 0; i < ARRAY_LEN(ERROR_RESPONSES); i++) {
        const char *name = ERROR_RESPONSES[i];
        const JsonValue *r = jv_member(resps, name);
        int is_405 = strcmp(name, "MethodNotAllowed") == 0;

        if (!need(ck, r != NULL && str_in(r, "description", 1, 500) && jv_is(r, JSON_BODY, REF_S "ErrorResponse"),
                  "openapi.yaml: components.responses.%s is not an ErrorResponse object", name)
            || !need(ck, !is_405 || jv_is(r, "headers/Allow/$ref", REF_H "Allow"),
                     "openapi.yaml: components.responses.MethodNotAllowed has no Allow header")) {
            return 0;
        }
    }
    return 1;
}

/* The component schemas that the runtime fixes (src/serve.c, src/mcp.c, src/x402.c). */
static int openapi_fixed(const JsonValue *root, Ck *ck)
{
    const JsonValue *s = jv_walk(root, "components/schemas");
    const JsonValue *hdrs = jv_walk(root, "components/headers");
    const JsonValue *allow = jv_walk(hdrs, "Allow/schema/enum");
    const JsonValue *result = jv_walk(s, "ToolResult");
    const char *mcp_sum = text_or(jv_str(root, "paths/~1mcp/post/summary"));
    const char *mcp_desc = text_or(jv_str(root, "paths/~1mcp/post/description"));

    return error_responses_ok(root, ck)
        && need(ck, str_in(hdrs, "PaymentRequired/description", 1, 500)
                        && jv_is(hdrs, "PaymentRequired/schema/type", "string")
                        && jv_is(hdrs, "PaymentRequired/schema/contentEncoding", "base64")
                        && jv_is(hdrs, "PaymentRequired/schema/contentMediaType", "application/json"),
                "openapi.yaml: components.headers.PaymentRequired is not a base64 JSON string header")
        && need(ck, str_in(hdrs, "PaymentResponse/description", 1, 500)
                        && str_in(hdrs, "CacheControlNoStore/description", 1, 500)
                        && str_in(hdrs, "Allow/description", 1, 500),
                "openapi.yaml: a component header has no description")
        && need(ck, jv_count(jv_walk(s, "ErrorResponse/required")) == 1
                        && jv_is(s, "ErrorResponse/required/0", "error")
                        && jv_is(s, "ErrorResponse/properties/error/type", "string"),
                "openapi.yaml: ErrorResponse is not an object with the required string error")
        && need(ck, jv_is(result, "properties/isError/type", "boolean")
                        && jv_is(result, "properties/content/items/properties/type/const", "text")
                        && jv_count(jv_member(result, "required")) == 2
                        && jv_arr_has(jv_member(result, "required"), "content")
                        && jv_arr_has(jv_member(result, "required"), "isError"),
                "openapi.yaml: ToolResult is not text content with a boolean isError")
        && need(ck, arr_exact(jv_walk(s, "PaymentRequired/properties/resource/required"), PAY_RESOURCE_FIELDS,
                              ARRAY_LEN(PAY_RESOURCE_FIELDS))
                        && jv_is(s, "PaymentRequired/properties/resource/properties/mimeType/const",
                                 "application/json"),
                "openapi.yaml: PaymentRequired resource fields or mimeType are not valid")
        && need(ck, rpc_codes_ok(jv_walk(s, "JsonRpcError/properties/code/enum")),
                "openapi.yaml: JsonRpcError code differs from src/mcp.c")
        && need(ck, jv_count(allow) == 2 && jv_arr_has(allow, "GET") && jv_arr_has(allow, "POST"),
                "openapi.yaml: the Allow header is not GET or POST")
        && need(ck, strstr(mcp_sum, "$0.01 USDC") != NULL,
                "openapi.yaml: /mcp: the summary does not give $0.01 USDC")
        && need(ck, strstr(mcp_desc, MCP_PROTOCOL_TEXT) != NULL && strstr(mcp_desc, "$0.01") != NULL
                        && strstr(mcp_desc, "10000") != NULL,
                "openapi.yaml: /mcp: the description does not give %s and $0.01 (10000)",
                MCP_PROTOCOL_TEXT);
}

static int openapi_global(const JsonValue *root, Ck *ck)
{
    const JsonValue *pay_req = jv_walk(root, "components/schemas/PaymentRequirements");
    const JsonValue *req = jv_member(pay_req, "properties");
    const JsonValue *pay_body = jv_walk(root, "components/schemas/PaymentRequired");
    const JsonValue *pay = jv_member(pay_body, "properties");
    const JsonValue *sig = jv_walk(root, "components/parameters/PaymentSignatureHeader");
    const JsonValue *mcp_ver = jv_walk(root, "components/parameters/McpProtocolVersionHeader");
    const X402Network *net0 = x402_network_at(0);
    const char *pay_desc = text_or(jv_str(pay_body, "description"));

    return need(ck, jv_is(root, "openapi", "3.1.0"), "openapi.yaml: openapi is not 3.1.0")
        && need(ck, str_in(root, "info/title", 1, 200), "openapi.yaml: info.title is absent or too long")
        && need(ck, jv_is(root, "info/version", META_VERSION), "openapi.yaml: info.version is not %s", META_VERSION)
        && need(ck, jv_is(root, "info/license/name", LICENSE_ID) && jv_is(root, "info/license/identifier", LICENSE_ID)
                        && jv_walk(root, "info/license/url") == NULL,
                "openapi.yaml: info.license must have name and identifier %s with no url", LICENSE_ID)
        && need(ck, jv_count(jv_member(root, "servers")) == 1
                        && jv_is(root, "servers/0/url", "http://{bind}:{port}")
                        && jv_is(root, "servers/0/variables/bind/default", "127.0.0.1")
                        && jv_is(root, "servers/0/variables/port/default", "8080"),
                "openapi.yaml: servers[0] does not match the local listener defaults")
        && tree_check("openapi.yaml", root, root, ck)
        && need(ck, jv_count(jv_walk(root, "paths")) == (size_t)ROUTE_COUNT,
                "openapi.yaml: paths must have %d routes", ROUTE_COUNT)
        && need(ck, jv_is(sig, "name", "PAYMENT-SIGNATURE") && jv_is(sig, "in", "header")
                        && jv_is_false(sig, "required"),
                "openapi.yaml: PaymentSignatureHeader is not an optional PAYMENT-SIGNATURE header")
        && need(ck, jv_num_is(sig, "schema/maxLength", (long)X402_HEADER_MAX),
                "openapi.yaml: PaymentSignatureHeader maxLength differs from src/x402.h")
        && need(ck, jv_is(mcp_ver, "name", "MCP-Protocol-Version") && jv_is(mcp_ver, "in", "header")
                        && jv_is_false(mcp_ver, "required")
                        && jv_is(mcp_ver, "schema/type", "string")
                        && jv_is(mcp_ver, "schema/const", MCP_PROTOCOL_VERSION),
                "openapi.yaml: McpProtocolVersionHeader differs from src/mcp.h")
        && need(ck, jv_num_is(root, "components/headers/PaymentResponse/schema/maxLength",
                              (long)X402_RESPONSE_HEADER_MAX),
                "openapi.yaml: PaymentResponse maxLength differs from src/x402.h")
        && need(ck, jv_is(root, "components/headers/CacheControlNoStore/schema/const", "no-store"),
                "openapi.yaml: CacheControlNoStore is not the constant no-store")
        && need(ck, arr_exact(jv_member(pay_req, "required"), PAY_REQ_FIELDS, ARRAY_LEN(PAY_REQ_FIELDS)),
                "openapi.yaml: PaymentRequirements.required is not the 7 x402 fields")
        && need(ck, jv_is(req, "payTo/type", "string") && jv_is(req, "payTo/pattern", "^0x[0-9a-fA-F]{40}$"),
                "openapi.yaml: PaymentRequirements.payTo is not a 40-hex address pattern")
        && need(ck, jv_is(req, "scheme/const", "exact"), "openapi.yaml: PaymentRequirements scheme is not exact")
        && need(ck, net_enum_ok(jv_walk(req, "network/enum"), net_caip2),
                "openapi.yaml: PaymentRequirements network differs from src/x402.c")
        && need(ck, net_enum_ok(jv_walk(req, "asset/enum"), net_asset),
                "openapi.yaml: PaymentRequirements asset differs from src/x402.c")
        && need(ck, jv_is(req, "amount/type", "string") && amount_const_ok(jv_str(req, "amount/const")),
                "openapi.yaml: PaymentRequirements amount differs from src/x402.c")
        && need(ck, jv_num_is(req, "maxTimeoutSeconds/const", (long)X402_MAX_TIMEOUT_SECONDS),
                "openapi.yaml: PaymentRequirements maxTimeoutSeconds differs from src/x402.h")
        && need(ck, net_enum_ok(jv_walk(req, "extra/properties/name/enum"), net_name),
                "openapi.yaml: PaymentRequirements extra.name differs from src/x402.c")
        && need(ck, net0 != NULL && jv_is(req, "extra/properties/version/const", net0->eip712_version),
                "openapi.yaml: PaymentRequirements extra.version differs from src/x402.c")
        && need(ck, arr_exact(jv_member(pay_body, "required"), PAY_BODY_FIELDS, ARRAY_LEN(PAY_BODY_FIELDS)),
                "openapi.yaml: PaymentRequired.required is not the 4 x402 fields")
        && need(ck, jv_num_is(pay, "x402Version/const", (long)X402_VERSION),
                "openapi.yaml: PaymentRequired x402Version differs from src/x402.h")
        && need(ck, jv_num_is(pay, "accepts/minItems", 1L) && jv_num_is(pay, "accepts/maxItems", 1L)
                        && jv_is(pay, "accepts/items/$ref", REF_S "PaymentRequirements"),
                "openapi.yaml: PaymentRequired accepts does not refer to 1 PaymentRequirements item")
        && need(ck, strstr(pay_desc, "$0.01 USDC") != NULL && strstr(pay_desc, "10000") != NULL,
                "openapi.yaml: PaymentRequired description does not give $0.01 USDC (10000)")
        && openapi_fixed(root, ck);
}

static int route_health(const JsonValue *root, Ck *ck)
{
    const JsonValue *item = jv_walk(root, "paths/~1health");
    const JsonValue *op = jv_member(item, "get");
    const JsonValue *health = jv_walk(root, "components/schemas/HealthResponse");
    const JsonValue *props = jv_member(health, "properties");

    return need(ck, op != NULL && jv_count(item) == 1, "openapi.yaml: /health: GET must be the only method")
        && need(ck, jv_is(op, "responses/200/" JSON_BODY, REF_S "HealthResponse"),
                "openapi.yaml: /health: the 200 body is not HealthResponse")
        && need(ck, arr_exact(jv_member(health, "required"), HEALTH_FIELDS, ARRAY_LEN(HEALTH_FIELDS))
                        && jv_is(props, "status/const", "ok") && jv_is(props, "version/const", SERVE_VERSION),
                "openapi.yaml: /health: HealthResponse is not status ok with version %s", SERVE_VERSION)
        && status_set_ok("/health", op, HEALTH_STATUS, ARRAY_LEN(HEALTH_STATUS), 0, 0, ck);
}

/* The x402 parts that the /mcp route and each tool route must have. */
static int paid_parts_ok(const char *route, const JsonValue *op, Ck *ck)
{
    return need(ck, refs_have(jv_member(op, "parameters"), REF_SIG),
                "openapi.yaml: %s: no PAYMENT-SIGNATURE parameter", route)
        && need(ck, jv_is(op, "responses/200/headers/PAYMENT-RESPONSE/$ref", REF_H "PaymentResponse"),
                "openapi.yaml: %s: the 200 reply has no PAYMENT-RESPONSE header", route)
        && need(ck, jv_is(op, "responses/402/headers/PAYMENT-REQUIRED/$ref", REF_H "PaymentRequired"),
                "openapi.yaml: %s: the 402 reply has no PAYMENT-REQUIRED header", route)
        && need(ck, jv_is(op, "responses/402/headers/Cache-Control/$ref", REF_H "CacheControlNoStore"),
                "openapi.yaml: %s: the 402 reply has no Cache-Control: no-store header", route);
}

static int route_mcp(const JsonValue *root, Ck *ck)
{
    static const char *const param_types[] = {"object", "array"};
    const JsonValue *item = jv_walk(root, "paths/~1mcp");
    const JsonValue *op = jv_member(item, "post");
    const JsonValue *params_type = jv_walk(root, "components/schemas/JsonRpcRequest/properties/params/type");

    return need(ck, op != NULL && jv_count(item) == 1, "openapi.yaml: /mcp: POST must be the only method")
        && paid_parts_ok("/mcp", op, ck)
        && need(ck, refs_have(jv_member(op, "parameters"), REF_MCP_VER),
                "openapi.yaml: /mcp: no MCP-Protocol-Version parameter")
        && need(ck, jv_is(op, "requestBody/" JSON_BODY, REF_S "JsonRpcRequest"),
                "openapi.yaml: /mcp: the request body is not JsonRpcRequest")
        && need(ck, arr_exact(params_type, param_types, ARRAY_LEN(param_types)),
                "openapi.yaml: /mcp: JSON-RPC params must allow objects and arrays")
        && need(ck, jv_is(op, "responses/200/" JSON_BODY, REF_S "JsonRpcResponse"),
                "openapi.yaml: /mcp: the 200 body is not JsonRpcResponse")
        && status_set_ok("/mcp", op, PAID_STATUS, ARRAY_LEN(PAID_STATUS), 1, 1, ck)
        && need(ck, jv_is(op, "responses/402/" JSON_BODY, REF_S "PaymentRequired"),
                "openapi.yaml: /mcp: the 402 body is not PaymentRequired");
}

static const ToolArg *tool_arg(const char *tool)
{
    size_t i;

    for (i = 0; i < ARRAY_LEN(TOOL_ARGS); i++) {
        if (strcmp(TOOL_ARGS[i].tool, tool) == 0) {
            return &TOOL_ARGS[i];
        }
    }
    return NULL;
}

static int required_ok(const JsonValue *args, const char *required)
{
    const JsonValue *list = jv_member(args, "required");
    char ptr[SEG_MAX];

    if (required == NULL) {
        return list == NULL;
    }
    snprintf(ptr, sizeof ptr, "properties/%s/type", required);
    return jv_count(list) == 1 && jv_arr_has(list, required) && jv_is(args, ptr, "string");
}

/* The HTTP routes enforce additionalProperties: false and refuse path (src/mcp.c:89-106). */
static int shape_ok(const JsonValue *args, const char *tool)
{
    const JsonValue *props = jv_member(args, "properties");

    if (!jv_is_false(args, "additionalProperties")) {
        return 0;
    }
    if (strcmp(tool, "check") == 0 || strcmp(tool, "fmt") == 0) {
        return jv_count(props) == 1 && jv_count(jv_walk(args, "not/required")) == 1
            && jv_is(args, "not/required/0", "path");
    }
    if (strcmp(tool, "list-base") == 0) {
        return props != NULL && props->kind == JSON_OBJECT && jv_count(props) == 0
            && jv_member(args, "not") == NULL;
    }
    if (strcmp(tool, "show-law") == 0) {
        return jv_count(props) == 1 && jv_is(args, "properties/law/type", "string")
            && jv_member(args, "not") == NULL;
    }
    return jv_count(props) == 1 && jv_member(args, "not") == NULL;
}

static int route_tool(const JsonValue *root, const X402Price *price, Ck *ck)
{
    const ToolArg *arg = tool_arg(price->tool);
    char route[SEG_MAX];
    char ptr[SEG_MAX];
    char summary[SEG_MAX];
    const JsonValue *item;
    const JsonValue *op;
    const JsonValue *args;
    const char *desc;
    const char *pay_desc;
    const char *pay_amt;

    snprintf(route, sizeof route, "/v1/tools/%s", price->tool);
    snprintf(ptr, sizeof ptr, "paths/~1v1~1tools~1%s", price->tool);
    snprintf(summary, sizeof summary, "Tool %s (%s USDC)", price->tool, price->usd);
    item = jv_walk(root, ptr);
    op = jv_member(item, "post");
    args = jv_ref(root, jv_walk(op, "requestBody/" JSON_BODY));
    desc = text_or(jv_str(op, "description"));
    pay_desc = text_or(jv_str(root, "components/schemas/PaymentRequired/description"));
    pay_amt = text_or(jv_str(root, "components/schemas/PaymentRequirements/properties/amount/const"));
    return need(ck, arg != NULL, "openapi.yaml: %s: the tool is not in the argument table", route)
        && need(ck, op != NULL && jv_count(item) == 1, "openapi.yaml: %s: POST must be the only method", route)
        && paid_parts_ok(route, op, ck)
        && need(ck, jv_is(op, "responses/402/" JSON_BODY, REF_S "PaymentRequired"),
                "openapi.yaml: %s: the 402 body is not PaymentRequired", route)
        && need(ck, strcmp(pay_amt, price->amount) == 0, "openapi.yaml: %s: the 402 amount is %s, not %s",
                route, pay_amt, price->amount)
        && need(ck, strstr(pay_desc, price->usd) != NULL && strstr(pay_desc, price->amount) != NULL,
                "openapi.yaml: %s: PaymentRequired description does not give %s (%s)", route, price->usd,
                price->amount)
        && need(ck, strstr(desc, price->usd) != NULL && strstr(desc, price->amount) != NULL,
                "openapi.yaml: %s: the description does not give the price %s (%s)", route, price->usd, price->amount)
        && need(ck, jv_is(op, "responses/200/" JSON_BODY, REF_S "ToolResult"),
                "openapi.yaml: %s: the 200 body is not ToolResult", route)
        && need(ck, jv_is(op, "summary", summary), "openapi.yaml: %s: the summary is not `%s`", route, summary)
        && status_set_ok(route, op, PAID_STATUS, ARRAY_LEN(PAID_STATUS), 0, 0, ck)
        && need(ck, jv_is(args, "type", "object"), "openapi.yaml: %s: the request body is not an object schema", route)
        && need(ck, required_ok(args, arg->required),
                "openapi.yaml: %s: the required arguments differ from docs/MCP.md", route)
        && need(ck, shape_ok(args, price->tool),
                "openapi.yaml: %s: the argument schema or the path refusal is not correct", route);
}

static int openapi_rules(Arena *arena, const char *text, size_t len, Ck *ck)
{
    JsonValue root;
    size_t i;

    openapi_routes = 0;
    if (!text_clean("openapi.yaml", text, len, ck) || !oi5_scan("openapi.yaml", text, len, ck)
        || !meta_parse("openapi.yaml", arena, text, len, &root, ck) || !openapi_global(&root, ck)
        || !route_health(&root, ck)) {
        return 0;
    }
    openapi_routes++;
    if (!route_mcp(&root, ck)) {
        return 0;
    }
    openapi_routes++;
    for (i = 0; i < X402_TOOL_COUNT; i++) {
        const X402Price *price = x402_price_at(i);

        if (price == NULL || !route_tool(&root, price, ck)) {
            return ck_fail(ck, "openapi.yaml: the price table has no row %lu", (unsigned long)i);
        }
        openapi_routes++;
    }
    return 1;
}

static int check_openapi(const char *text, size_t len, Ck *ck)
{
    return run_rules(openapi_rules, text, len, ck);
}

/* ---- llms.txt ---- */

typedef struct {
    char title[LLMS_NAME];
    int summary;
    size_t section_count;
    char sections[SECTION_MAX][LLMS_NAME];
    size_t section_links[SECTION_MAX];
    size_t link_count;
    char links[LINK_MAX][LLMS_PATH];
} Llms;

static const char *const LLMS_SECTIONS[] = {
    "Tools and HTTP API", "Domain and Targets", "Reference and Funding",
};

/* The documents that llms.txt must link. */
static const char *const LLMS_CORE[] = {
    "skills/gavel-lang/SKILL.md", "docs/MCP.md", "docs/SERVE.md", "openapi.yaml", "server.json",
    "funding.json", "domain/domain.lang", "docs/PLAN.md", "docs/TOKEN-BASELINE.md", "README.md",
    "AGENTS.md",
};

/* The S22 drafts that llms.txt must not link. */
static const char *const LLMS_DRAFTS[] = {
    "SPEC.md", "docs/STATUS.md", "docs/VALIDATION.md",
};

/* Copies n bytes and adds a NUL. Returns 0 when the text is empty or too long. */
static int copy_text(char *dst, size_t cap, const char *src, size_t n)
{
    if (n == 0 || n >= cap) {
        return 0;
    }
    memcpy(dst, src, n);
    dst[n] = '\0';
    return 1;
}

static int starts(const char *line, size_t n, const char *prefix)
{
    size_t k = strlen(prefix);

    return n >= k && memcmp(line, prefix, k) == 0;
}

/* Finds needle in a line of n bytes, from the offset from. Returns the offset, or n. */
static size_t find_in(const char *line, size_t n, size_t from, const char *needle)
{
    size_t k = strlen(needle);
    size_t i;

    for (i = from; i + k <= n; i++) {
        if (memcmp(line + i, needle, k) == 0) {
            return i;
        }
    }
    return n;
}

/* Tells if the line has the Markdown link mark "](". */
static int has_link_mark(const char *line, size_t n)
{
    size_t i;

    for (i = 0; i + 1 < n; i++) {
        if (line[i] == ']' && line[i + 1] == '(') {
            return 1;
        }
    }
    return 0;
}

/* A line in a section: "- [title](path)" with an optional ": text" tail. */
static int llms_link(Llms *out, const char *line, size_t n, unsigned long lineno, Ck *ck)
{
    size_t mid = find_in(line, n, 3, "](");
    size_t end = find_in(line, n, mid, ")");

    if (!need(ck, starts(line, n, "- [") && mid > 3 && mid < n && end < n,
              "llms.txt: line %lu: a section line is not `- [title](path)`", lineno)
        || !need(ck, end + 1 == n || (end + 3 < n && line[end + 1] == ':' && line[end + 2] == ' '),
                 "llms.txt: line %lu: the text after the link does not start with `: `", lineno)
        || !need(ck, !has_link_mark(line + end + 1, n - end - 1),
                 "llms.txt: line %lu: an extra link in the description tail is not permitted", lineno)
        || !need(ck, out->link_count < LINK_MAX
                         && copy_text(out->links[out->link_count], LLMS_PATH, line + mid + 2, end - mid - 2),
                 "llms.txt: line %lu: the link path is empty or too long, or there are too many links", lineno)) {
        return 0;
    }
    out->section_links[out->section_count - 1]++;
    out->link_count++;
    return 1;
}

static int llms_section(Llms *out, const char *line, size_t n, unsigned long lineno, Ck *ck)
{
    size_t i = out->section_count;

    if (!need(ck, out->summary, "llms.txt: line %lu: a section comes before the `> ` summary", lineno)
        || !need(ck, i == 0 || out->section_links[i - 1] > 0,
                 "llms.txt: line %lu: the section before this line has no links", lineno)
        || !need(ck, i < SECTION_MAX && copy_text(out->sections[i], LLMS_NAME, line + 3, n - 3),
                 "llms.txt: line %lu: the section name is empty or too long, or there are too many sections",
                 lineno)) {
        return 0;
    }
    out->section_links[i] = 0;
    out->section_count++;
    return 1;
}

static int llms_line(Llms *out, const char *line, size_t n, unsigned long lineno, Ck *ck)
{
    if (lineno == 1) {
        return need(ck, starts(line, n, "# ") && copy_text(out->title, LLMS_NAME, line + 2, n - 2),
                    "llms.txt: line 1 is not `# title`");
    }
    if (n == 0) {
        return 1;
    }
    if (starts(line, n, "# ") || starts(line, n, "###")) {
        return ck_fail(ck, "llms.txt: line %lu: only one H1 line and H2 sections are permitted", lineno);
    }
    if (starts(line, n, "## ")) {
        return llms_section(out, line, n, lineno, ck);
    }
    if (out->section_count > 0) {
        return llms_link(out, line, n, lineno, ck);
    }
    if (!out->summary) {
        out->summary = 1;
        return need(ck, starts(line, n, "> ") && n > 2 && !has_link_mark(line, n),
                    "llms.txt: line %lu: the first text after the title is not a `> ` summary without a link", lineno);
    }
    return need(ck, !has_link_mark(line, n), "llms.txt: line %lu: a link before the first section is not permitted",
                lineno);
}

/* Reads the llms.txt structure. This function does not look at the file system. */
static int llms_parse(const char *text, size_t len, Llms *out, Ck *ck)
{
    unsigned long lineno = 0;
    size_t pos = 0;

    memset(out, 0, sizeof *out);
    while (pos < len) {
        size_t end = pos;

        while (end < len && text[end] != '\n') {
            end++;
        }
        lineno++;
        if (!llms_line(out, text + pos, end - pos, lineno, ck)) {
            return 0;
        }
        pos = end + 1;
    }
    return need(ck, out->title[0] != '\0' && out->summary, "llms.txt: the title or the `> ` summary is absent")
        && need(ck, out->section_count > 0 && out->section_links[out->section_count - 1] > 0,
                "llms.txt: there are no sections, or the last section has no links");
}

static int regular_file(const char *path)
{
    struct stat st;

    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

static int link_seg_char(char c)
{
    unsigned char u = (unsigned char)c;

    return u > 0x20 && u <= 0x7E && c != '\\' && c != ':' && c != '#' && c != '?';
}

/* Accepts only canonical repository-relative paths: no leading or trailing "/", no "//", no "." or "..". */
static int link_relative(const char *p)
{
    size_t seg_len = 0;
    const char *seg_start = p;

    if (*p == '\0' || *p == '/') {
        return 0;
    }
    for (;; p++) {
        int sep = (*p == '\0' || *p == '/');

        if (!sep && !link_seg_char(*p)) {
            return 0;
        }
        if (!sep) {
            seg_len++;
            continue;
        }
        if (seg_len == 0 || (seg_len == 1 && seg_start[0] == '.')
            || (seg_len == 2 && seg_start[0] == '.' && seg_start[1] == '.')) {
            return 0;
        }
        if (*p == '\0') {
            return 1;
        }
        seg_start = p + 1;
        seg_len = 0;
    }
}

static size_t llms_link_count(const Llms *doc, const char *path)
{
    size_t i;
    size_t n = 0;

    for (i = 0; i < doc->link_count; i++) {
        n += (strcmp(doc->links[i], path) == 0) ? 1 : 0;
    }
    return n;
}

static int llms_linked(const Llms *doc, const char *path)
{
    return llms_link_count(doc, path) > 0;
}

static int llms_facts_ok(const char *text, Ck *ck)
{
    return need(ck, strstr(text, "2025-11-25") != NULL, "llms.txt: the MCP protocol 2025-11-25 is absent")
        && need(ck, strstr(text, "5 tools") != NULL && strstr(text, "7 routes") != NULL,
                "llms.txt: the 5 tools and 7 routes counts are absent")
        && need(ck, strstr(text, "$0.01 USDC") != NULL, "llms.txt: the x402 price $0.01 USDC is absent")
        && need(ck, strstr(text, SERVER_NAME) != NULL && strstr(text, LICENSE_ID) != NULL
                        && strstr(text, "v1.1.1") != NULL && strstr(text, "3.1.0") != NULL,
                "llms.txt: a core metadata fact is absent");
}

static int check_llms(const char *text, size_t len, Ck *ck)
{
    Llms doc;
    size_t i;

    if (!text_clean("llms.txt", text, len, ck) || !oi5_scan("llms.txt", text, len, ck)
        || !llms_parse(text, len, &doc, ck)
        || !need(ck, strcmp(doc.title, "gavel-lang") == 0, "llms.txt: the title is not gavel-lang")
        || !need(ck, doc.section_count == ARRAY_LEN(LLMS_SECTIONS), "llms.txt: there must be %lu sections",
                 (unsigned long)ARRAY_LEN(LLMS_SECTIONS))) {
        return 0;
    }
    for (i = 0; i < ARRAY_LEN(LLMS_SECTIONS); i++) {
        if (!need(ck, strcmp(doc.sections[i], LLMS_SECTIONS[i]) == 0, "llms.txt: section %lu is not `%s`",
                  (unsigned long)(i + 1), LLMS_SECTIONS[i])) {
            return 0;
        }
    }
    for (i = 0; i < doc.link_count; i++) {
        const char *p = doc.links[i];

        if (!need(ck, link_relative(p), "llms.txt: the link %s is not a canonical repository-relative path", p)
            || !need(ck, !IN(p, LLMS_DRAFTS), "llms.txt: the link %s goes to an S0 draft", p)
            || !need(ck, llms_link_count(&doc, p) == 1, "llms.txt: the link %s appears more than once", p)
            || !need(ck, regular_file(p), "llms.txt: the link %s is not a regular file", p)) {
            return 0;
        }
    }
    for (i = 0; i < ARRAY_LEN(LLMS_CORE); i++) {
        if (!need(ck, llms_linked(&doc, LLMS_CORE[i]), "llms.txt: there is no link to %s", LLMS_CORE[i])) {
            return 0;
        }
    }
    return llms_facts_ok(text, ck);
}

/* ---- funding.json ---- */

static const char *const ENTITY_TYPES[] = {"individual", "group", "organisation", "other"};
static const char *const ENTITY_ROLES[] = {"owner", "steward", "maintainer", "contributor", "other"};
static const char *const CHANNEL_TYPES[] = {"bank", "payment-provider", "cheque", "cash", "other"};
static const char *const PLAN_STATUS[] = {"active", "inactive"};
static const char *const PLAN_FREQUENCY[] = {"one-time", "weekly", "fortnightly", "monthly", "yearly", "other"};
static const char *const FUNDING_ROOT_KEYS[] = {"$schema", "version", "entity", "projects", "funding"};
static const char *const FUNDING_ENTITY_KEYS[] = {"type", "role", "name", "email", "description", "webpageUrl"};
static const char *const FUNDING_URL_KEYS[] = {"url"};
static const char *const FUNDING_PROJECT_KEYS[] = {
    "guid", "name", "description", "webpageUrl", "repositoryUrl", "licenses", "tags",
};
static const char *const FUNDING_BODY_KEYS[] = {"channels", "plans"};
static const char *const FUNDING_CHANNEL_KEYS[] = {"guid", "type", "address", "description"};
static const char *const FUNDING_PLAN_KEYS[] = {
    "guid", "status", "name", "description", "amount", "currency", "frequency", "channels",
};

#define ENTITY_URL "https://github.com/MavenRain"

static int license_ok(const char *s)
{
    return strncmp(s, "spdx:", 5) == 0 && strlen(s) > 5 && strlen(s) <= 256;
}

/* The number of objects in the array that have this guid. */
static size_t guid_count(const JsonValue *arr, const char *guid)
{
    const JsonValue *c;
    size_t n = 0;

    if (!is_array(arr)) {
        return 0;
    }
    for (c = arr->first; c != NULL; c = c->next) {
        n += jv_is(c, "guid", guid) ? 1 : 0;
    }
    return n;
}

static int funding_entity(const JsonValue *root, Ck *ck)
{
    const JsonValue *e = jv_member(root, "entity");

    return keys_only(e, FUNDING_ENTITY_KEYS, ARRAY_LEN(FUNDING_ENTITY_KEYS), "funding.json: entity", ck)
        && keys_only(jv_member(e, "webpageUrl"), FUNDING_URL_KEYS, ARRAY_LEN(FUNDING_URL_KEYS),
                     "funding.json: entity.webpageUrl", ck)
        && need(ck, IN(text_or(jv_str(e, "type")), ENTITY_TYPES), "funding.json: entity.type is not valid")
        && need(ck, IN(text_or(jv_str(e, "role")), ENTITY_ROLES), "funding.json: entity.role is not valid")
        && need(ck, str_in(e, "name", 1, 250), "funding.json: entity.name must have 1 to 250 characters")
        && need(ck, str_in(e, "email", 0, 250), "funding.json: entity.email must be a string of 250 characters maximum")
        && need(ck, str_in(e, "description", 1, 2000),
                "funding.json: entity.description must have 1 to 2000 characters")
        && need(ck, url_ok(text_or(jv_str(e, "webpageUrl/url")), "https://"),
                "funding.json: entity.webpageUrl.url is not an https URL");
}

static int funding_project(const JsonValue *p, Ck *ck)
{
    const char *guid = text_or(jv_str(p, "guid"));

    return keys_only(p, FUNDING_PROJECT_KEYS, ARRAY_LEN(FUNDING_PROJECT_KEYS), "funding.json: project", ck)
        && keys_only(jv_member(p, "webpageUrl"), FUNDING_URL_KEYS, ARRAY_LEN(FUNDING_URL_KEYS),
                     "funding.json: project.webpageUrl", ck)
        && keys_only(jv_member(p, "repositoryUrl"), FUNDING_URL_KEYS, ARRAY_LEN(FUNDING_URL_KEYS),
                     "funding.json: project.repositoryUrl", ck)
        && need(ck, guid_ok(guid), "funding.json: the project guid %s is not valid", guid)
        && need(ck, str_in(p, "name", 1, 250) && str_in(p, "description", 1, 2000),
                "funding.json: project %s: the name or the description length is not valid", guid)
        && need(ck, url_ok(text_or(jv_str(p, "webpageUrl/url")), "https://")
                        && url_ok(text_or(jv_str(p, "repositoryUrl/url")), "https://"),
                "funding.json: project %s: webpageUrl or repositoryUrl is not an https URL", guid)
        && need(ck, strings_ok(jv_member(p, "licenses"), 1, 20, license_ok),
                "funding.json: project %s: licenses must be 1 to 20 `spdx:` entries", guid)
        && need(ck, strings_ok(jv_member(p, "tags"), 1, 10, guid_ok),
                "funding.json: project %s: tags must be 1 to 10 lower-case tags", guid);
}

static int funding_channel(const JsonValue *channels, const JsonValue *c, Ck *ck)
{
    const char *guid = text_or(jv_str(c, "guid"));

    return keys_only(c, FUNDING_CHANNEL_KEYS, ARRAY_LEN(FUNDING_CHANNEL_KEYS), "funding.json: channel", ck)
        && need(ck, guid_ok(guid), "funding.json: the channel guid %s is not valid", guid)
        && need(ck, guid_count(channels, guid) == 1, "funding.json: the channel guid %s is not unique", guid)
        && need(ck, IN(text_or(jv_str(c, "type")), CHANNEL_TYPES), "funding.json: channel %s: the type is not valid",
                guid)
        && need(ck, opt_str(c, "address", 250) && opt_str(c, "description", 500),
                "funding.json: channel %s: the address or the description is too long", guid);
}

/* Each channel of a plan must be a unique guid of one channel in funding.channels. */
static int plan_channels_ok(const JsonValue *channels, const JsonValue *plan, const char *guid, Ck *ck)
{
    const JsonValue *list = jv_member(plan, "channels");
    const JsonValue *c;

    if (!need(ck, is_array(list) && jv_count(list) >= 1 && jv_arr_unique(list),
              "funding.json: plan %s: channels must be a non-empty list of unique strings", guid)) {
        return 0;
    }
    for (c = list->first; c != NULL; c = c->next) {
        const char *ref = text_or(jv_text(c));

        if (!need(ck, guid_count(channels, ref) == 1, "funding.json: plan %s: unknown channel %s", guid, ref)) {
            return 0;
        }
    }
    return 1;
}

static int amount_ok(const JsonValue *v)
{
    return v != NULL && v->kind == JSON_NUMBER && v->len > 0 && v->text[0] != '-';
}

static int funding_plan(const JsonValue *channels, const JsonValue *plans, const JsonValue *p, Ck *ck)
{
    const char *guid = text_or(jv_str(p, "guid"));

    return keys_only(p, FUNDING_PLAN_KEYS, ARRAY_LEN(FUNDING_PLAN_KEYS), "funding.json: plan", ck)
        && need(ck, guid_ok(guid), "funding.json: the plan guid %s is not valid", guid)
        && need(ck, guid_count(plans, guid) == 1, "funding.json: the plan guid %s is not unique", guid)
        && need(ck, IN(text_or(jv_str(p, "status")), PLAN_STATUS), "funding.json: plan %s: the status is not valid",
                guid)
        && need(ck, str_in(p, "name", 1, 250) && opt_str(p, "description", 500),
                "funding.json: plan %s: the name or the description length is not valid", guid)
        && need(ck, amount_ok(jv_member(p, "amount")), "funding.json: plan %s: the amount is not a number of 0 or more",
                guid)
        && need(ck, currency_ok(text_or(jv_str(p, "currency"))),
                "funding.json: plan %s: the currency is not an ISO 4217 code", guid)
        && need(ck, IN(text_or(jv_str(p, "frequency")), PLAN_FREQUENCY),
                "funding.json: plan %s: the frequency is not valid", guid)
        && plan_channels_ok(channels, p, guid, ck);
}

/* The USER rulings Q-S19-2 (a): one entity, one project, GitHub Sponsors only, no email. */
/* The ruled project tags. Each one is in the FLOSS tag list of funding.json v1.1.1. */
static const char *const FUNDING_TAGS[] = {"cryptography", "privacy", "programming", "developer-tools", "server"};

/* Tells if the project has exactly the ruled tags. */
static int tags_ruled(const JsonValue *tags)
{
    return arr_exact(tags, FUNDING_TAGS, ARRAY_LEN(FUNDING_TAGS));
}

static int funding_ruled(const JsonValue *root, Ck *ck)
{
    const JsonValue *p = jv_walk(root, "projects/0");
    const JsonValue *c = jv_walk(root, "funding/channels/0");
    const JsonValue *pl = jv_walk(root, "funding/plans/0");

    return need(ck, jv_is(root, "entity/type", "individual") && jv_is(root, "entity/role", "owner")
                        && jv_is(root, "entity/name", "MavenRain") && jv_is(root, "entity/email", "")
                        && jv_is(root, "entity/webpageUrl/url", ENTITY_URL),
                "funding.json: the entity must be owner individual MavenRain at %s with an empty email", ENTITY_URL)
        && need(ck, jv_count(jv_member(root, "projects")) == 1 && jv_is(p, "guid", "gavel-lang")
                        && jv_is(p, "name", "gavel-lang"),
                "funding.json: there must be 1 project named gavel-lang")
        && need(ck, jv_is(p, "repositoryUrl/url", REPO_URL) && jv_is(p, "webpageUrl/url", REPO_URL),
                "funding.json: the project URLs are not %s", REPO_URL)
        && need(ck, jv_count(jv_member(p, "licenses")) == 1 && jv_is(p, "licenses/0", "spdx:" LICENSE_ID),
                "funding.json: the only license must be spdx:%s", LICENSE_ID)
        && need(ck, tags_ruled(jv_member(p, "tags")), "funding.json: the project tags are not the 5 ruled tags")
        && need(ck, jv_count(jv_walk(root, "funding/channels")) == 1 && jv_is(c, "guid", "github-sponsors")
                        && jv_is(c, "type", "payment-provider") && jv_is(c, "address", SPONSOR_URL),
                "funding.json: the only channel must be github-sponsors at %s", SPONSOR_URL)
        && need(ck, jv_count(jv_walk(root, "funding/plans")) == 1 && jv_is(pl, "guid", "general-sponsorship")
                        && jv_is(pl, "status", "active") && jv_num_is(pl, "amount", 0L)
                        && jv_is(pl, "currency", "USD") && jv_is(pl, "frequency", "other")
                        && jv_count(jv_member(pl, "channels")) == 1 && jv_is(pl, "channels/0", "github-sponsors"),
                "funding.json: the only plan must be active general-sponsorship (0 USD, other, github-sponsors)");
}

static int funding_rules(Arena *arena, const char *text, size_t len, Ck *ck)
{
    JsonValue root;
    const JsonValue *projects;
    const JsonValue *channels;
    const JsonValue *plans;
    const JsonValue *c;

    if (!text_clean("funding.json", text, len, ck) || !oi5_scan("funding.json", text, len, ck)
        || !meta_parse("funding.json", arena, text, len, &root, ck)
        || !keys_only(&root, FUNDING_ROOT_KEYS, ARRAY_LEN(FUNDING_ROOT_KEYS), "funding.json", ck)
        || !keys_only(jv_member(&root, "funding"), FUNDING_BODY_KEYS, ARRAY_LEN(FUNDING_BODY_KEYS),
                      "funding.json: funding", ck)) {
        return 0;
    }
    projects = jv_member(&root, "projects");
    channels = jv_walk(&root, "funding/channels");
    plans = jv_walk(&root, "funding/plans");
    if (!need(ck, jv_is(&root, "$schema", FUNDING_SCHEMA) && jv_is(&root, "version", "v1.1.1"),
              "funding.json: $schema or version is not v1.1.1")
        || !funding_entity(&root, ck)
        || !need(ck, is_array(projects) && is_array(channels) && is_array(plans),
                 "funding.json: projects, funding.channels and funding.plans must be arrays")) {
        return 0;
    }
    for (c = projects->first; c != NULL; c = c->next) {
        if (!funding_project(c, ck)) {
            return 0;
        }
    }
    for (c = channels->first; c != NULL; c = c->next) {
        if (!funding_channel(channels, c, ck)) {
            return 0;
        }
    }
    for (c = plans->first; c != NULL; c = c->next) {
        if (!funding_plan(channels, plans, c, ck)) {
            return 0;
        }
    }
    return funding_ruled(&root, ck);
}

static int check_funding(const char *text, size_t len, Ck *ck)
{
    return run_rules(funding_rules, text, len, ck);
}

/* ---- .github/FUNDING.yml ---- */

typedef struct {
    size_t keys;
    char github[LLMS_NAME];
} FundYml;

/* The platform keys that GitHub accepts in FUNDING.yml. */
static const char *const FUNDYML_KEYS[] = {
    "github", "patreon", "open_collective", "ko_fi", "tidelift", "community_bridge", "liberapay",
    "issuehunt", "lfx_crowdfunding", "polar", "buy_me_a_coffee", "thanks_dev", "custom",
};

/* One line: empty, a "#" comment, or "key: value" with a platform key and space after ":". */
static int fundyml_line(FundYml *out, const char *line, size_t n, unsigned long lineno, Ck *ck)
{
    size_t colon = find_in(line, n, 0, ":");
    size_t from = colon + 1;
    char key[LLMS_NAME];
    char value[LLMS_NAME];

    if (n == 0 || line[0] == '#') {
        return 1;
    }
    if (!need(ck, colon < n && colon + 1 < n && line[colon + 1] == ' ',
              ".github/FUNDING.yml: line %lu: a key must be followed by `: `", lineno)) {
        return 0;
    }
    while (from < n && line[from] == ' ') {
        from++;
    }
    if (!need(ck, copy_text(key, sizeof key, line, colon) && IN(key, FUNDYML_KEYS),
              ".github/FUNDING.yml: line %lu: there is no platform key", lineno)
        || !need(ck, from < n && copy_text(value, sizeof value, line + from, n - from),
                 ".github/FUNDING.yml: line %lu: the value is empty or too long", lineno)) {
        return 0;
    }
    out->keys++;
    if (strcmp(key, "github") == 0) {
        memcpy(out->github, value, strlen(value) + 1);
    }
    return 1;
}

static int fundyml_parse(const char *text, size_t len, FundYml *out, Ck *ck)
{
    unsigned long lineno = 0;
    size_t pos = 0;

    memset(out, 0, sizeof *out);
    while (pos < len) {
        size_t end = pos;

        while (end < len && text[end] != '\n') {
            end++;
        }
        lineno++;
        if (!fundyml_line(out, text + pos, end - pos, lineno, ck)) {
            return 0;
        }
        pos = end + 1;
    }
    return 1;
}

static int check_fundyml(const char *text, size_t len, Ck *ck)
{
    FundYml doc;

    return text_clean(".github/FUNDING.yml", text, len, ck) && oi5_scan(".github/FUNDING.yml", text, len, ck)
        && fundyml_parse(text, len, &doc, ck)
        && need(ck, doc.keys == 1 && strcmp(doc.github, "[MavenRain]") == 0,
                ".github/FUNDING.yml: the file must have only `github: [MavenRain]`");
}

/* Q-S0-31 (a): the repository has no ai-donate.json file. */
static int absent_ok(Ck *ck)
{
    struct stat st;

    return need(ck, stat(".well-known/ai-donate.json", &st) != 0 && stat("ai-donate.json", &st) != 0,
                "ai-donate.json must not be in the repository");
}

/* ---- --unit ---- */

static int clean_ok(const char *s)
{
    Ck ck;

    ck_reset(&ck);
    return text_clean("unit", s, strlen(s), &ck);
}

/* The 2 last inputs are the UTF-8 bytes of U+2014 and U+2013. */
static int unit_text(void)
{
    return clean_ok("a\n") && clean_ok("a b~\n\n") && !clean_ok("") && !clean_ok("a") && !clean_ok("a\r\n")
        && !clean_ok("a\tb\n") && !clean_ok("a\x7F" "\n") && !clean_ok("a\xE2\x80\x94" "\n")
        && !clean_ok("a\xE2\x80\x93" "\n");
}

static int unit_patterns(void)
{
    return guid_ok("gavel-lang") && guid_ok("a123456789b123456789c123456789d1") && !guid_ok("")
        && !guid_ok("Gavel") && !guid_ok("a_b") && !guid_ok("a123456789b123456789c123456789d12")
        && currency_ok("USD") && !currency_ok("usd") && !currency_ok("USDC") && !currency_ok("US")
        && server_name_ok(SERVER_NAME) && !server_name_ok("no-slash") && !server_name_ok("a/b/c")
        && !server_name_ok("/x") && !server_name_ok("a/") && !server_name_ok("a_b/c")
        && version_ok("0.1.0") && version_ok("1.2.3-rc.1") && version_ok("10.20.30+build.5") && !version_ok("latest")
        && !version_ok("^1.2.3") && !version_ok("1.x") && !version_ok("1.2") && !version_ok(">=1.0.0")
        && !version_ok("01.2.3") && !version_ok("1.2.3-") && !version_ok("1.2.3 ")
        && url_ok(REPO_URL, "https://") && !url_ok("http://example.com", "https://") && !url_ok("https://", "https://")
        && !url_ok("https://a b", "https://");
}

/* The scan must also see an address with the prefix 0X. The text is made here: no address is in this file. */
static int oi5_upper_rejected(void)
{
    char text[42];
    Ck ck;

    memset(text, '1', sizeof text);
    text[0] = '0';
    text[1] = 'X';
    ck_reset(&ck);
    return !oi5_scan("unit", text, sizeof text, &ck);
}

static int oi5_ok(const char *s)
{
    Ck ck;

    ck_reset(&ck);
    return oi5_scan("unit", s, strlen(s), &ck);
}

/* Parses a document and does the tree check. */
static int tree_ok(const char *doc)
{
    Arena arena;
    JsonValue root;
    Ck ck;
    int ok;

    ck_reset(&ck);
    arena_init(&arena, ARENA_LIMIT);
    ok = meta_parse("unit", &arena, doc, strlen(doc), &root, &ck) && tree_check("unit", &root, &root, &ck);
    arena_release(&arena);
    return ok;
}

static int unit_oi5(void)
{
    const X402Network *net = x402_network_at(0);
    char ones[42];
    char known[96];
    char fake[96];
    char longer[96];
    char shorter[96];
    char escaped[96];

    if (net == NULL) {
        return 0;
    }
    memset(ones, '1', 41);
    ones[41] = '\0';
    snprintf(known, sizeof known, "{\"a\": \"%s\"}\n", net->asset);
    snprintf(fake, sizeof fake, "{\"a\": \"0x%.40s\"}\n", ones);
    snprintf(longer, sizeof longer, "{\"a\": \"%sA\"}\n", net->asset);
    snprintf(shorter, sizeof shorter, "{\"a\": \"0x%.39s\"}\n", ones);
    snprintf(escaped, sizeof escaped, "{\"a\": \"0\\u0078%.40s\"}", ones);
    return oi5_ok(known) && !oi5_ok(fake) && !oi5_ok(longer) && oi5_ok(shorter) && oi5_ok("^0x[0-9a-fA-F]{40}$\n")
        && oi5_ok("no address\n") && oi5_upper_rejected() && !tree_ok(escaped) && !tree_ok("{\"a\": \"\\u2014\"}");
}

static const char UNIT_DOC[] =
    "{\"a\": {\"b~c\": [10, {\"d/e\": \"v\"}]}, \"r\": {\"$ref\": \"#/a/b~0c/1\"}, \"n\": 60}";

static int unit_ref(void)
{
    Arena arena;
    JsonValue root;
    Ck ck;
    int ok;

    ck_reset(&ck);
    arena_init(&arena, ARENA_LIMIT);
    ok = meta_parse("unit", &arena, UNIT_DOC, strlen(UNIT_DOC), &root, &ck)
        && jv_is(&root, "a/b~0c/1/d~1e", "v") && jv_num_is(&root, "a/b~0c/0", 10) && jv_num_is(&root, "n", 60)
        && !jv_num_is(&root, "n", 6) && jv_walk(&root, "a/zz") == NULL && jv_walk(&root, "a/b~0c/7") == NULL
        && jv_count(jv_walk(&root, "a/b~0c")) == 2 && jv_ref(&root, jv_walk(&root, "r/$ref")) != NULL
        && jv_ref(&root, jv_walk(&root, "r/$ref")) == jv_walk(&root, "a/b~0c/1");
    arena_release(&arena);
    return ok && tree_ok(UNIT_DOC) && !tree_ok("{\"x\": {\"$ref\": \"#/nope\"} }")
        && !tree_ok("{\"x\": {\"$ref\": \"#/\"} }") && !tree_ok("{\"a\": 1, \"x\": {\"$ref\": \"#/a/\"} }")
        && !tree_ok("{\"a\": 1, \"x\": {\"$ref\": \"#/a~2b\"} }") && !tree_ok("{\"a\": 1, \"x\": {\"$ref\": \"#/a~\"} }")
        && !tree_ok("{\"a\": [1, 2], \"x\": {\"$ref\": \"#/a/01\"} }")
        && !tree_ok("{\"a\": [{\"x-note\": 1}]}") && !tree_ok("[1]") && !tree_ok("{\"a\": 1, \"a\": 2}");
}

static int llms_ok(const char *s, Llms *out)
{
    Ck ck;

    ck_reset(&ck);
    return llms_parse(s, strlen(s), out, &ck);
}

static int unit_llms(void)
{
    static const char GOOD[] =
        "# t\n\n> sum\n\nNote.\n\n## A\n\n- [x](a/b.md): text\n- [y](c.txt)\n\n## B\n\n- [z](d.md)\n";
    Llms doc;
    Llms bad;

    return llms_ok(GOOD, &doc) && strcmp(doc.title, "t") == 0 && doc.section_count == 2 && doc.link_count == 3
        && strcmp(doc.sections[1], "B") == 0 && doc.section_links[0] == 2 && strcmp(doc.links[0], "a/b.md") == 0
        && strcmp(doc.links[2], "d.md") == 0
        && !IN("AGENTS.md", LLMS_DRAFTS) && !IN("README.md", LLMS_DRAFTS) && IN("SPEC.md", LLMS_DRAFTS)
        && IN("docs/STATUS.md", LLMS_DRAFTS) && IN("docs/VALIDATION.md", LLMS_DRAFTS)
        && IN("skills/gavel-lang/SKILL.md", LLMS_CORE) && IN("docs/TOKEN-BASELINE.md", LLMS_CORE)
        && IN("README.md", LLMS_CORE) && IN("AGENTS.md", LLMS_CORE)
        && link_relative("docs/MCP.md") && !link_relative("./SPEC.md") && !link_relative("docs//STATUS.md")
        && !link_relative("docs/./VALIDATION.md") && !link_relative("docs/") && !link_relative("../a")
        && !link_relative("/a")
        && !llms_ok("t\n\n> s\n\n## A\n\n- [x](a)\n", &bad)
        && !llms_ok("# t\n\nNot a summary.\n\n## A\n\n- [x](a)\n", &bad)
        && !llms_ok("# t\n\n> s\n\n# u\n\n## A\n\n- [x](a)\n", &bad)
        && !llms_ok("# t\n\n> s\n\n## A\n\n### B\n\n- [x](a)\n", &bad)
        && !llms_ok("# t\n\n> s\n\n## A\n\n## B\n\n- [x](a)\n", &bad)
        && !llms_ok("# t\n\n> s\n\n## A\n\nfree text\n", &bad)
        && !llms_ok("# t\n\n> s\n\n## A\n\n- [x](\n", &bad)
        && !llms_ok("# t\n\n> s\n\n## A\n\n- [](a)\n", &bad)
        && !llms_ok("# t\n\n> s\n\n## A\n\n- [x](a) text\n", &bad)
        && !llms_ok("# t\n\n> s\n\n## A\n\n- [x](a): see [y](b)\n", &bad)
        && !llms_ok("# t\n\n> s\n\n[x](a)\n\n## A\n\n- [x](a)\n", &bad)
        && !llms_ok("# t\n\n> s [x](a)\n\n## A\n\n- [x](a)\n", &bad)
        && !llms_ok("# t\n\n> s\n", &bad);
}

static int fundyml_ok(const char *s, FundYml *out)
{
    Ck ck;

    ck_reset(&ck);
    return fundyml_parse(s, strlen(s), out, &ck);
}

static int unit_fundyml(void)
{
    FundYml doc;
    FundYml two;
    FundYml bad;
    Ck ck;
    Ck good;
    Ck other;
    Ck extra;
    const char *one = "github: [MavenRain]\n";
    const char *handle = "github: [Other]\n";
    const char *keys = "github: [MavenRain]\nko_fi: a\n";
    char ones[41];
    char tip[96];

    memset(ones, '1', 40);
    ones[40] = '\0';
    snprintf(tip, sizeof tip, "# tip 0x%s\ngithub: [MavenRain]\n", ones);
    ck_reset(&ck);
    ck_reset(&good);
    ck_reset(&other);
    ck_reset(&extra);
    return fundyml_ok("github: [MavenRain]\n", &doc) && doc.keys == 1 && strcmp(doc.github, "[MavenRain]") == 0
        && fundyml_ok("# note\n\ngithub: a\nko_fi: b\n", &two) && two.keys == 2 && strcmp(two.github, "a") == 0
        && !fundyml_ok("github:[MavenRain]\n", &bad) && !fundyml_ok("bogus: x\n", &bad)
        && !fundyml_ok("github:\n", &bad) && !fundyml_ok("github [x]\n", &bad) && !fundyml_ok(": x\n", &bad)
        && !check_fundyml(tip, strlen(tip), &ck) && check_fundyml(one, strlen(one), &good)
        && !check_fundyml(handle, strlen(handle), &other) && !check_fundyml(keys, strlen(keys), &extra);
}

typedef struct {
    const char *name;
    int (*fn)(void);
} Unit;

static const Unit UNITS[] = {
    {"text", unit_text}, {"patterns", unit_patterns}, {"oi5", unit_oi5},
    {"ref", unit_ref}, {"llms", unit_llms}, {"fundyml", unit_fundyml},
};

static int run_unit(void)
{
    size_t passed = 0;
    size_t i;

    for (i = 0; i < ARRAY_LEN(UNITS); i++) {
        if (UNITS[i].fn()) {
            passed++;
            continue;
        }
        fprintf(stderr, "FAIL: meta unit: %s\n", UNITS[i].name);
    }
    if (passed != ARRAY_LEN(UNITS)) {
        return 1;
    }
    printf("meta unit: %lu passed\n", (unsigned long)passed);
    return 0;
}

/* ---- --check ---- */

static int file_check(const char *path, TextCheck check, Ck *ck)
{
    size_t len = 0;
    char *text = meta_read(path, FILE_MAX, &len, ck);
    int ok;

    if (text == NULL) {
        return 0;
    }
    ok = check(text, len, ck);
    free(text);
    return ok;
}

/* Prints one result row. A failure also gives a FAIL line on stderr. */
static int row(const char *name, int ok, int passed, int total, const Ck *ck)
{
    if (!ok) {
        fprintf(stderr, "FAIL: meta %s: %s\n", name, ck->msg);
    }
    printf("meta %s: %d of %d\n", name, passed, total);
    return ok;
}

static int run_check(void)
{
    Ck ck;
    int ok;
    int all = 1;

    ck_reset(&ck);
    ok = file_check("server.json", check_server, &ck);
    all &= row("server", ok, ok, 1, &ck);
    ck_reset(&ck);
    ok = file_check("openapi.yaml", check_openapi, &ck);
    all &= row("openapi", ok, openapi_routes, ROUTE_COUNT, &ck);
    ck_reset(&ck);
    ok = file_check("llms.txt", check_llms, &ck);
    all &= row("llms", ok, ok, 1, &ck);
    ck_reset(&ck);
    ok = file_check("funding.json", check_funding, &ck) && file_check(".github/FUNDING.yml", check_fundyml, &ck)
        && absent_ok(&ck);
    all &= row("funding", ok, ok, 1, &ck);
    return all ? 0 : 1;
}

/* ---- --negative ---- */

typedef struct {
    const char *kind;
    const char *path;
    TextCheck check;
    const char *needle; /* NULL: the first verified USDC contract */
    const char *with;   /* NULL: an address that is not verified */
    int last;           /* 1: change the last occurrence of needle */
} Negative;

#define X25 "xxxxxxxxxxxxxxxxxxxxxxxxx"

static const Negative NEGATIVES[] = {
    {"bad-server", "server.json", check_server, "\"description\": \"",
     "\"description\": \"" X25 X25 X25 X25 "x", 0},
    {"bad-openapi-price", "openapi.yaml", check_openapi, "\"const\": \"10000\"", "\"const\": \"20000\"", 0},
    {"bad-llms-link", "llms.txt", check_llms, "(docs/MCP.md)", "(docs/NO-SUCH-FILE.md)", 0},
    {"bad-funding-channel", "funding.json", check_funding, "\"github-sponsors\"", "\"no-such-channel\"", 1},
    {"bad-oi5-address", "openapi.yaml", check_openapi, NULL, NULL, 0},
};

static const Negative *negative_find(const char *kind)
{
    size_t i;

    for (i = 0; i < ARRAY_LEN(NEGATIVES); i++) {
        if (strcmp(NEGATIVES[i].kind, kind) == 0) {
            return &NEGATIVES[i];
        }
    }
    return NULL;
}

/* Returns a copy of text with one occurrence of needle replaced, or NULL. */
static char *mutate(const char *text, size_t len, const char *needle, const char *with, int last, size_t *out_len)
{
    const char *hit = strstr(text, needle);
    const char *next = hit;
    size_t nlen = strlen(needle);
    size_t wlen = strlen(with);
    size_t head;
    char *out;

    while (last && next != NULL) {
        hit = next;
        next = strstr(next + 1, needle);
    }
    if (hit == NULL || nlen == 0) {
        return NULL;
    }
    head = (size_t)(hit - text);
    out = malloc(len - nlen + wlen + 1);
    if (out == NULL) {
        return NULL;
    }
    memcpy(out, text, head);
    memcpy(out + head, with, wlen);
    memcpy(out + head + wlen, hit + nlen, len - head - nlen);
    *out_len = len - nlen + wlen;
    out[*out_len] = '\0';
    return out;
}

static int run_negative(const char *kind)
{
    const Negative *neg = negative_find(kind);
    const X402Network *net = x402_network_at(0);
    char fake[43];
    size_t len = 0;
    size_t mutant_len = 0;
    char *text;
    char *mutant;
    Ck ck;
    int ok;

    if (neg == NULL || net == NULL) {
        fprintf(stderr, "metatool: unknown negative kind %s\n", kind);
        return 2;
    }
    fake[0] = '0';
    fake[1] = 'x';
    memset(fake + 2, '1', 40);
    fake[42] = '\0';
    ck_reset(&ck);
    text = meta_read(neg->path, FILE_MAX, &len, &ck);
    mutant = (text == NULL) ? NULL
        : mutate(text, len, neg->needle != NULL ? neg->needle : net->asset, neg->with != NULL ? neg->with : fake,
                 neg->last, &mutant_len);
    free(text);
    if (mutant == NULL) {
        fprintf(stderr, "metatool: negative %s: the change is not possible in %s\n", kind, neg->path);
        return 2;
    }
    ok = neg->check(mutant, mutant_len, &ck);
    free(mutant);
    if (ok) {
        printf("meta negative %s: accepted\n", kind);
        return 0;
    }
    fprintf(stderr, "FAIL: meta negative %s: %s\n", kind, ck.msg);
    return 1;
}

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "--unit") == 0) {
        return run_unit();
    }
    if (argc == 2 && strcmp(argv[1], "--check") == 0) {
        return run_check();
    }
    if (argc == 3 && strcmp(argv[1], "--negative") == 0) {
        return run_negative(argv[2]);
    }
    fprintf(stderr, "usage: metatool --unit | --check | --negative KIND\n");
    return 2;
}
