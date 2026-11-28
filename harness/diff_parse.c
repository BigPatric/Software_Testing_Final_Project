/* Differential test: parson vs cJSON (the reference parser).
 *
 *  - afl-clang-fast: AFL++ persistent mode (__AFL_LOOP)
 *  - plain clang:     replays each file named in argv, prints a disagreement summary
 *
 * Input is raw JSON text (NO 3-byte header; unlike fuzz_parse.c). The seed files under
 * seeds/ are valid JSON, so fuzz with `-i seeds` directly.
 *
 * Oracle. We feed the same bytes to both parsers and classify:
 *   - both reject                -> agree, nothing to check
 *   - exactly one accepts        -> ACCEPT/REJECT disagreement. Counted, but NOT a crash by
 *                                   default: JSON parsers legitimately differ at the edges
 *                                   (nesting limits -- cJSON ~1000 vs parson 2048 -- duplicate
 *                                   keys, trailing data, leading zeros). Define DIFF_STRICT_ACCEPT
 *                                   to abort on these too, for a separate exploratory run.
 *   - both accept, trees differ  -> SEMANTIC disagreement. This is the high-signal case: two
 *                                   parsers that both say "valid" disagree on the value. Abort,
 *                                   so AFL++ records it as a crash.
 *
 * Comparison is tri-state: EQ (equal), NE (differ), SKIP (ambiguous -- e.g. an object with
 * duplicate keys, where "equal" is not well defined; we decline to judge rather than cry wolf).
 */
#include "../parson/parson.h"
#include "../cJSON/cJSON.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>   /* read(), used by the __AFL_FUZZ_TESTCASE_LEN macro */

enum { NE = 0, EQ = 1, SKIP = 2 };

static size_t g_accept_reject;   /* count of accept/reject disagreements (replay summary) */

/* Numbers: parson and cJSON both go through strtod, so values usually match exactly. Allow a
 * small relative slack for the last ULPs. Treat two non-finite values of the same sign as equal. */
static int num_equal(double a, double b) {
    if (isnan(a) || isnan(b)) return isnan(a) && isnan(b);
    if (isinf(a) || isinf(b)) return a == b;
    double diff = fabs(a - b), scale = fmax(1.0, fmax(fabs(a), fabs(b)));
    return diff <= 1e-9 * scale;
}

/* Does this parson object or cJSON object have a repeated key? Then "equal" is ambiguous. */
static int parson_has_dup_keys(const JSON_Object *o) {
    size_t n = json_object_get_count(o);
    if (n > 512) return 1;   /* don't spend O(n^2) on huge objects; decline to judge */
    for (size_t i = 0; i < n; i++) {
        const char *ki = json_object_get_name(o, i);
        for (size_t j = i + 1; j < n; j++) {
            const char *kj = json_object_get_name(o, j);
            if (ki && kj && strcmp(ki, kj) == 0) return 1;
        }
    }
    return 0;
}
static int cjson_has_dup_keys(const cJSON *o) {
    size_t n = 0;
    for (const cJSON *c = o->child; c; c = c->next) if (++n > 512) return 1;
    for (const cJSON *a = o->child; a; a = a->next)
        for (const cJSON *b = a->next; b; b = b->next)
            if (a->string && b->string && strcmp(a->string, b->string) == 0) return 1;
    return 0;
}

static int equal(const JSON_Value *pv, const cJSON *cv);

static int equal_array(const JSON_Array *pa, const cJSON *ca) {
    size_t n = json_array_get_count(pa);
    size_t m = (size_t)cJSON_GetArraySize(ca);
    if (n != m) return NE;
    size_t i = 0;
    for (const cJSON *c = ca->child; c; c = c->next, i++) {
        int r = equal(json_array_get_value(pa, i), c);
        if (r != EQ) return r;   /* NE or SKIP propagates up */
    }
    return EQ;
}

static int equal_object(const JSON_Object *po, const cJSON *co) {
    if (parson_has_dup_keys(po) || cjson_has_dup_keys(co)) return SKIP;
    size_t n = json_object_get_count(po);
    size_t m = 0;
    for (const cJSON *c = co->child; c; c = c->next) m++;
    if (n != m) return NE;
    for (size_t i = 0; i < n; i++) {
        const char *k = json_object_get_name(po, i);
        const cJSON *c = k ? cJSON_GetObjectItemCaseSensitive(co, k) : NULL;
        if (!c) return NE;                       /* key missing on the cJSON side */
        int r = equal(json_object_get_value_at(po, i), c);
        if (r != EQ) return r;
    }
    return EQ;
}

/* Compare one parson value against one cJSON value. */
static int equal(const JSON_Value *pv, const cJSON *cv) {
    if (!pv || !cv) return (pv == NULL && cv == NULL) ? EQ : NE;
    switch (json_value_get_type(pv)) {
    case JSONNull:    return cJSON_IsNull(cv) ? EQ : NE;
    case JSONBoolean: if (!cJSON_IsBool(cv)) return NE;
                      return (json_value_get_boolean(pv) != 0) == (cJSON_IsTrue(cv) != 0) ? EQ : NE;
    case JSONNumber:  if (!cJSON_IsNumber(cv)) return NE;
                      return num_equal(json_value_get_number(pv), cJSON_GetNumberValue(cv)) ? EQ : NE;
    case JSONString:  { if (!cJSON_IsString(cv)) return NE;
                        const char *a = json_value_get_string(pv), *b = cJSON_GetStringValue(cv);
                        if (!a || !b) return (a == b) ? EQ : NE;
                        return strcmp(a, b) == 0 ? EQ : NE; }
    case JSONArray:   return cJSON_IsArray(cv)  ? equal_array(json_value_get_array(pv), cv)  : NE;
    case JSONObject:  return cJSON_IsObject(cv) ? equal_object(json_value_get_object(pv), cv) : NE;
    default:          return SKIP;
    }
}

static void test_one(const char *data, size_t len) {
    char *s = (char *)malloc(len + 1);
    if (!s) return;
    memcpy(s, data, len);
    s[len] = 0;

    JSON_Value *pv = json_parse_string(s);
    cJSON *cv = cJSON_Parse(s);

    if ((pv != NULL) != (cv != NULL)) {
        g_accept_reject++;
#ifdef DIFF_STRICT_ACCEPT
        fprintf(stderr, "ACCEPT/REJECT: parson=%s cJSON=%s\n",
                pv ? "accept" : "reject", cv ? "accept" : "reject");
        abort();
#endif
    } else if (pv && cv) {
        if (equal(pv, cv) == NE) {
            fprintf(stderr, "SEMANTIC DISAGREEMENT: both parse, trees differ\n");
            abort();
        }
    }
    json_value_free(pv);
    cJSON_Delete(cv);
    free(s);
}

#ifdef __AFL_FUZZ_TESTCASE_LEN
__AFL_FUZZ_INIT();
int main(void) {
    __AFL_INIT();
    unsigned char *buf = __AFL_FUZZ_TESTCASE_BUF;
    while (__AFL_LOOP(10000)) {
        int len = __AFL_FUZZ_TESTCASE_LEN;
        test_one((const char *)buf, (size_t)len);
    }
    return 0;
}
#else
int main(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        FILE *f = fopen(argv[i], "rb");
        if (!f) continue;
        fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
        char *b = (char *)malloc(n > 0 ? (size_t)n : 1);
        size_t got = fread(b, 1, n > 0 ? (size_t)n : 0, f); fclose(f);
        test_one(b, got); free(b);
    }
    fprintf(stderr, "accept/reject disagreements: %zu\n", g_accept_reject);
    return 0;
}
#endif
