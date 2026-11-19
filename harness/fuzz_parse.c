// Harness over (nearly) all of parson's public API.
//  - afl-clang-fast: AFL++ persistent mode (__AFL_LOOP)
//  - plain clang (coverage build): replays each file named in argv
// Input layout: byte 0 = option flags, bytes 1-2 = fault-injection index (12 bits used),
// bytes 3.. = JSON text.
#include "../parson/parson.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define MAX_DEPTH 40
#define HEADER_LEN 3

/* ---- Allocation fault injection and leak check -------------------------------------
 * parson allocates through two global function pointers. We install this wrapper pair
 * once at startup and never swap it, because swapping while parson values are alive would
 * free memory with the wrong function. What changes per input is only the state below. */
static size_t g_alloc_n;    /* parson allocations so far in this input */
static size_t g_fail_at;    /* make the Nth allocation fail; 0 = never fail */
static long   g_live;       /* parson allocations not yet freed */

static void *fi_malloc(size_t n) {
    if (g_fail_at && ++g_alloc_n == g_fail_at) return NULL;   /* exactly one failure */
    void *p = malloc(n);
    if (p) g_live++;
    return p;
}
static void fi_free(void *p) { if (p) { g_live--; free(p); } }

/* Own `val` again if a call that normally takes ownership of it failed. parson's setters
 * and appenders leave the value with the caller on failure. */
static void own(JSON_Status st, JSON_Value *val) { if (st != JSONSuccess) json_value_free(val); }

/* Dereference the first byte of a returned string so ASan notices a bad pointer.
 * NULL is allowed (parson returns NULL on type mismatch). */
static void touch_str(const char *s) { if (s) { volatile char c = s[0]; (void)c; } }

/* Remaining number of strings walk() may feed to feed_strings() for the current input,
 * so a document with thousands of strings does not slow every execution. */
static int g_feed_budget;

/* Pass fuzz-derived bytes through every parson call that takes a caller-supplied string:
 * json_value_init_string*, object set/dotset (as both key and value), array append/replace.
 * These calls run parson's UTF-8 validator (is_valid_utf8), which the parse path does not,
 * so this is the only way the fuzzer can reach it. Invalid UTF-8 is expected and must be
 * rejected cleanly. `str` may contain NUL bytes; `len` excludes the terminator. */
static void feed_strings(const char *str, size_t len) {
    if (!str || len > 4096) return;
    char *z = malloc(len + 1);                  // NUL-terminated copy for the non-_with_len calls
    memcpy(z, str, len); z[len] = 0;

    JSON_Value *a = json_value_init_string_with_len(str, len);   // NULL if not valid UTF-8
    if (a) { json_free_serialized_string(json_serialize_to_string(a)); json_value_free(a); }
    JSON_Value *b = json_value_init_string(z);
    if (b) { json_free_serialized_string(json_serialize_to_string(b)); json_value_free(b); }

    JSON_Value *ov = json_value_init_object();
    JSON_Object *o = json_value_get_object(ov);
    json_object_set_string_with_len(o, z, str, len);
    json_object_set_string(o, "k", z);
    json_object_dotset_string_with_len(o, z, str, len);
    json_object_dotset_string(o, "a.b", z);
    json_object_set_number(o, z, 1);
    json_free_serialized_string(json_serialize_to_string(ov));
    json_value_free(ov);

    JSON_Value *av = json_value_init_array();
    JSON_Array *ar = json_value_get_array(av);
    json_array_append_string_with_len(ar, str, len);
    json_array_append_string(ar, z);
    json_array_replace_string_with_len(ar, 0, str, len);
    json_array_replace_string(ar, 1, z);
    json_free_serialized_string(json_serialize_to_string(av));
    json_value_free(av);

    free(z);
}

/* Forward declaration: walk() and walk_object()/walk_array() are mutually recursive. */
static void walk(const JSON_Value *v, int depth);

/* Call every object getter on up to 64 members of `o`, using each member's own key
 * (plain and dotted lookups, has_value checks), then a few fixed dotted paths.
 * Recurses into children via walk(). */
static void walk_object(const JSON_Object *o, int depth) {
    size_t n = json_object_get_count(o);
    json_object_get_wrapping_value(o);
    for (size_t i = 0; i < n && i < 64; i++) {
        const char *k = json_object_get_name(o, i);
        if (!k) continue;
        if (g_feed_budget > 0) { g_feed_budget--; feed_strings(k, strlen(k)); }
        json_object_get_value_at(o, i);
        json_object_has_value(o, k);
        json_object_has_value_of_type(o, k, JSONString);
        json_object_dothas_value(o, k);
        json_object_dothas_value_of_type(o, k, JSONNumber);
        touch_str(json_object_get_string(o, k));
        json_object_get_string_len(o, k);
        json_object_get_number(o, k);
        json_object_get_boolean(o, k);
        json_object_get_object(o, k);
        json_object_get_array(o, k);
        JSON_Value *c = json_object_get_value(o, k);
        // dot-path getters using the key as-is (keys containing '.' hit the dotted code path)
        json_object_dotget_value(o, k);
        touch_str(json_object_dotget_string(o, k));
        json_object_dotget_string_len(o, k);
        json_object_dotget_number(o, k);
        json_object_dotget_boolean(o, k);
        json_object_dotget_object(o, k);
        json_object_dotget_array(o, k);
        if (c) walk(c, depth + 1);
    }
    // fixed dotted paths
    json_object_dotget_string(o, "a.b");
    json_object_dotget_number(o, "a.0.c");
    json_object_dotget_value(o, "a.b.c.d.e");
    json_object_dotget_value(o, ".");
    json_object_dotget_value(o, "a..b");
}

/* Call every array getter on up to 64 elements of `a`, plus one out-of-range index,
 * and recurse into each element via walk(). */
static void walk_array(const JSON_Array *a, int depth) {
    size_t n = json_array_get_count(a);
    json_array_get_wrapping_value(a);
    for (size_t i = 0; i < n + 1 && i < 64; i++) {  // include one out-of-range index
        touch_str(json_array_get_string(a, i));
        json_array_get_string_len(a, i);
        json_array_get_number(a, i);
        json_array_get_boolean(a, i);
        json_array_get_object(a, i);
        json_array_get_array(a, i);
        JSON_Value *c = json_array_get_value(a, i);
        if (c) walk(c, depth + 1);
    }
}

/* Dispatch on the value's type and call the matching getters (value_get_*, json_*).
 * Stops at MAX_DEPTH so deeply nested input does not overflow the harness's own stack. */
static void walk(const JSON_Value *v, int depth) {
    if (!v || depth > MAX_DEPTH) return;
    json_value_get_parent(v);
    json_type(v);
    switch (json_value_get_type(v)) {
    case JSONObject: walk_object(json_value_get_object(v), depth); json_object(v); break;
    case JSONArray:  walk_array(json_value_get_array(v), depth);  json_array(v);  break;
    case JSONString: if (g_feed_budget > 0) { g_feed_budget--; feed_strings(json_value_get_string(v), json_value_get_string_len(v)); }
                     touch_str(json_value_get_string(v)); json_value_get_string_len(v);
                     touch_str(json_string(v)); json_string_len(v); break;
    case JSONNumber: json_value_get_number(v); json_number(v); break;
    case JSONBoolean: json_value_get_boolean(v); json_boolean(v); break;
    default: break;
    }
}

/* Serialize `v` every supported way: to string, pretty string, and to a buffer
 * (exact size, and too small, which must fail cleanly). Skips buffers of 1 MiB or more. */
static void serialize_all(const JSON_Value *v) {
    char *s = json_serialize_to_string(v);
    json_free_serialized_string(s);
    char *p = json_serialize_to_string_pretty(v);
    json_free_serialized_string(p);

    size_t sz = json_serialization_size(v);
    if (sz > 0 && sz < (1u << 20)) {
        char *buf = malloc(sz);
        json_serialize_to_buffer(v, buf, sz);
        json_serialize_to_buffer(v, buf, sz - 1);      // too small: must fail cleanly
        free(buf);
    }
    size_t psz = json_serialization_size_pretty(v);
    if (psz > 0 && psz < (1u << 20)) {
        char *buf = malloc(psz);
        json_serialize_to_buffer_pretty(v, buf, psz);
        json_serialize_to_buffer_pretty(v, buf, psz / 2);
        free(buf);
    }
}

/* Exercise the modifying API on `v`: set/dotset/remove/clear for objects, and
 * append/replace/remove/clear for arrays, on both new and existing keys and indexes.
 * Empties the container at the end. Does nothing for scalar values. */
static void mutate(JSON_Value *v) {
    JSON_Object *o = json_value_get_object(v);
    JSON_Array *a = json_value_get_array(v);
    if (o) {
        json_object_set_string(o, "s", "str");
        json_object_set_string_with_len(o, "sl", "a\0b", 3);
        json_object_set_number(o, "n", 1.5);
        json_object_set_boolean(o, "b", 1);
        json_object_set_null(o, "z");
        { JSON_Value *nv = json_value_init_array(); own(json_object_set_value(o, "v", nv), nv); }
        json_object_dotset_string(o, "x.y.s", "str");
        json_object_dotset_string_with_len(o, "x.y.sl", "abc", 3);
        json_object_dotset_number(o, "x.y.n", -2);
        json_object_dotset_boolean(o, "x.y.b", 0);
        json_object_dotset_null(o, "x.y.z");
        { JSON_Value *nv = json_value_init_object(); own(json_object_dotset_value(o, "x.w", nv), nv); }
        // use existing keys: overwrite and remove them
        size_t n = json_object_get_count(o);
        if (n > 0) {
            char *k = NULL;
            const char *k0 = json_object_get_name(o, 0);
            if (k0) { k = strdup(k0); }
            if (k) {
                json_object_set_number(o, k, 7);
                json_object_dotset_string(o, k, "dot");
                json_object_dotremove(o, k);
                json_object_remove(o, k);
                free(k);
            }
        }
        json_object_remove(o, "nope");
        json_object_dotremove(o, "x.nope");
        json_object_clear(o);
    } else if (a) {
        json_array_append_string(a, "str");
        json_array_append_string_with_len(a, "ab", 2);
        json_array_append_number(a, 3);
        json_array_append_boolean(a, 0);
        json_array_append_null(a);
        { JSON_Value *nv = json_value_init_object(); own(json_array_append_value(a, nv), nv); }
        size_t n = json_array_get_count(a);
        if (n > 0) {
            json_array_replace_string(a, 0, "r");
            json_array_replace_string_with_len(a, 0, "rr", 2);
            json_array_replace_number(a, 0, 9);
            json_array_replace_boolean(a, 0, 1);
            json_array_replace_null(a, 0);
            { JSON_Value *nv = json_value_init_string("v"); own(json_array_replace_value(a, 0, nv), nv); }
            json_array_remove(a, 0);
        }
        json_array_replace_null(a, 1000);
        json_array_remove(a, 1000);
        json_array_clear(a);
    }
}

/* Build one value of every kind from scratch (json_value_init_*), serialize it, and free it.
 * Also tries NULL string and NaN number, which parson must reject. */
static void init_values(void) {
    JSON_Value *vs[] = {
        json_value_init_object(), json_value_init_array(), json_value_init_string("x"),
        json_value_init_string_with_len("a\0b", 3), json_value_init_number(1e308),
        json_value_init_boolean(1), json_value_init_null(),
    };
    for (size_t i = 0; i < sizeof vs / sizeof *vs; i++) { serialize_all(vs[i]); json_value_free(vs[i]); }
    json_value_free(json_value_init_string(NULL));
    json_value_free(json_value_init_number(__builtin_nan("")));   // invalid number -> NULL
}

/* Compare and validate `v` against values it is not a copy of: fixed documents of every type,
 * and a copy of itself with one element changed or removed. Reaches the type-mismatch,
 * element-differs and missing-key branches of json_value_equals and json_validate. */
static void cross_compare(const JSON_Value *v) {
    static const char *docs[] = {
        "{\"a\":1}", "[1,2,3]", "\"s\"", "1", "true", "null",
        "{\"a\":2,\"b\":[1]}", "[1,[2],{\"k\":\"v\"}]",
    };
    for (size_t i = 0; i < sizeof docs / sizeof *docs; i++) {
        JSON_Value *o = json_parse_string(docs[i]);
        if (!o) continue;
        json_value_equals(v, o); json_value_equals(o, v);
        json_validate(v, o);     json_validate(o, v);
        json_value_free(o);
    }
    JSON_Value *c = json_value_deep_copy(v);
    if (!c) return;
    JSON_Object *o = json_value_get_object(c);
    JSON_Array *a = json_value_get_array(c);
    if (o && json_object_get_count(o) > 0) {
        const char *k0 = json_object_get_name(o, 0);
        char *k = k0 ? strdup(k0) : NULL;
        if (k) {
            json_object_set_number(o, k, 424242.5);          // same key, different value
            json_value_equals(v, c); json_validate(v, c); json_validate(c, v);
            json_object_remove(o, k);                        // key now missing from the value
            json_validate(v, c); json_value_equals(v, c);
            free(k);
        }
    } else if (a && json_array_get_count(a) > 0) {
        json_array_replace_number(a, 0, 424242.5);           // same index, different element
        json_value_equals(v, c); json_validate(v, c); json_validate(c, v);
        json_array_remove(a, 0);
        json_validate(v, c); json_value_equals(v, c);
    }
    json_value_free(c);
}

/* Out-of-range indexes and non-finite numbers on freshly built containers.
 * parson must refuse these cleanly and free anything it was handed. */
static void oob_and_nan(void) {
    JSON_Value *ov = json_value_init_object();
    JSON_Value *av = json_value_init_array();
    JSON_Object *o = json_value_get_object(ov);
    JSON_Array *a = json_value_get_array(av);
    json_array_append_number(a, 1);
    json_array_append_string(a, "s");
    json_object_set_number(o, "n", 1);
    size_t n = json_array_get_count(a) + 5;                  // past the end
    json_array_replace_string(a, n, "x");
    json_array_replace_string_with_len(a, n, "x", 1);
    json_array_replace_number(a, n, 1);
    json_array_replace_boolean(a, n, 1);
    json_array_replace_null(a, n);
    json_array_remove(a, n);
    json_object_get_name(o, 99);
    json_object_get_value_at(o, 99);
    double bad[] = { __builtin_nan(""), __builtin_inf(), -__builtin_inf() };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        json_array_replace_number(a, 0, bad[i]);
        json_array_append_number(a, bad[i]);
        json_object_set_number(o, "x", bad[i]);
        json_object_dotset_number(o, "p.q", bad[i]);
    }
    json_value_free(ov);
    json_value_free(av);
}

/* Call API entry points that guard against NULL arguments, with NULL. Only functions whose
 * source checks for NULL are listed, so a crash here points at parson, not at misuse. */
static void null_args(void) {
    const char *path = "/tmp/fuzz_parson_null.json";   // never created: calls fail before fopen
    json_parse_string(NULL);
    /* Not json_parse_string_with_comments(NULL): it calls strdup(NULL) and crashes, unlike
     * json_parse_string(NULL). Known parson inconsistency, left out so the fuzzer can go on. */
    json_object_get_name(NULL, 0);
    json_object_get_value_at(NULL, 0);
    json_object_get_wrapping_value(NULL);
    json_array_get_wrapping_value(NULL);
    json_value_init_string_with_len(NULL, 0);
    json_value_deep_copy(NULL);
    json_free_serialized_string(json_serialize_to_string(NULL));
    json_free_serialized_string(json_serialize_to_string_pretty(NULL));
    json_serialize_to_file(NULL, path);
    json_serialize_to_file_pretty(NULL, path);
    json_array_clear(NULL);
    json_array_append_value(NULL, NULL);
    json_array_append_string(NULL, "x");
    json_array_append_string_with_len(NULL, "x", 1);
    json_array_append_number(NULL, 1);
    json_array_append_boolean(NULL, 1);
    json_array_append_null(NULL);
    json_object_set_number(NULL, "k", 1);
    json_object_set_boolean(NULL, "k", 1);
    json_object_set_null(NULL, "k");
    json_object_clear(NULL);
    json_object_remove(NULL, "k");
    json_validate(NULL, NULL);
    JSON_Value *nv = json_value_init_object();
    own(json_object_dotset_value(NULL, "a.b", nv), nv);
}

/* File-system error paths: missing file, empty file, unopenable output path, and a full disk
 * (/dev/full accepts the open but fails the flush). */
static void file_errors(void) {
    char path[64];
    snprintf(path, sizeof path, "/tmp/fuzz_parson_%d_empty.json", (int)getpid());
    json_value_free(json_parse_file("/nonexistent/fuzz.json"));
    json_value_free(json_parse_file_with_comments("/nonexistent/fuzz.json"));
    FILE *f = fopen(path, "w");
    if (f) {
        fclose(f);
        json_value_free(json_parse_file(path));                 // zero bytes read
        json_value_free(json_parse_file_with_comments(path));
        unlink(path);
    }
    JSON_Value *fv = json_value_init_object();
    json_object_set_number(json_value_get_object(fv), "k", 1);
    json_serialize_to_file(fv, "/nonexistent/dir/fuzz.json");
    json_serialize_to_file_pretty(fv, "/nonexistent/dir/fuzz.json");
    json_serialize_to_file(fv, "/dev/full");
    json_serialize_to_file_pretty(fv, "/dev/full");
    json_value_free(fv);
}

/* Custom number serializer for numser_hook(): fails on negative numbers so the serializer's
 * error returns run. "%.3g" is at most about 10 bytes, well inside parson's 64-byte buffer. */
static int fi_numser(double d, char *buf) {
    if (d < 0) return -1;
    return sprintf(buf, "%.3g", d);
}

/* Serialize with the custom number serializer installed, then remove it again. */
static void numser_hook(const JSON_Value *v) {
    json_set_number_serialization_function(fi_numser);
    JSON_Value *av = json_parse_string("[1,-1,2.5,-0.5,{\"x\":-3}]");
    if (av) { serialize_all(av); json_value_free(av); }
    if (v) serialize_all(v);
    json_set_number_serialization_function(NULL);
}

/* Run one fuzz input: byte 0 is the flags byte, bytes 1-2 pick which parson allocation
 * fails (12 bits, 0 = none), the rest is JSON text (see DECISION.md).
 * Parses it, walks the tree, serializes, deep-copies, compares, validates, and optionally
 * mutates or round-trips through a file, depending on the flags. After everything is freed
 * it aborts if any parson allocation is still live (a leak, typically on an error path). */
static void test_one(const unsigned char *data, size_t len) {
    if (len < HEADER_LEN) return;
    unsigned flags = data[0];
    g_alloc_n = 0;
    g_fail_at = data[1] | ((size_t)(data[2] & 0x0F) << 8);
    data += HEADER_LEN; len -= HEADER_LEN;
    char *s = malloc(len + 1);              // parson needs a NUL-terminated string
    memcpy(s, data, len); s[len] = 0;

    g_feed_budget = 16;
    feed_strings(s, len);                   // raw input bytes, even when it is not valid JSON

    json_set_escape_slashes(flags & 1);
    json_set_float_serialization_format((flags & 2) ? "%.17g" : NULL);

    JSON_Value *v = (flags & 4) ? json_parse_string_with_comments(s) : json_parse_string(s);
    if (v) {
        walk(v, 0);
        serialize_all(v);

        JSON_Value *copy = json_value_deep_copy(v);
        if (copy) {
            json_value_equals(v, copy);
            json_validate(v, copy);              // v as schema, copy as value
            json_validate(copy, v);
            if (flags & 8) mutate(copy);
            json_value_equals(v, copy);
            json_validate(v, copy);
            serialize_all(copy);
            json_value_free(copy);
        }
        if (flags & 16) {                        // file round trip (rare: slower)
            char path[64];
            snprintf(path, sizeof path, "/tmp/fuzz_parson_%d.json", (int)getpid());
            if (json_serialize_to_file(v, path) == JSONSuccess) {
                JSON_Value *r = json_parse_file(path); json_value_free(r);
                r = json_parse_file_with_comments(path); json_value_free(r);
            }
            json_serialize_to_file_pretty(v, path);
            unlink(path);
        }
        if (flags & 32) mutate(v);
        if (flags & 128) { cross_compare(v); numser_hook(v); }
        json_value_free(v);
    }
    if (flags & 64) init_values();
    if (flags & 128) {
        oob_and_nan();
        null_args();
        if (flags & 16) file_errors();       // file-system calls: only with the file flag
    }
    free(s);

    json_set_float_serialization_format(NULL);   // frees parson's global copy of the format
    if (g_live != 0) {
        fprintf(stderr, "LEAK: %ld parson allocation(s) still live (fail_at=%zu)\n", g_live, g_fail_at);
        abort();
    }
}

#ifdef __AFL_FUZZ_TESTCASE_LEN
__AFL_FUZZ_INIT();
/* AFL++ build: persistent mode. AFL++ places each test case in shared memory and
 * __AFL_LOOP re-runs test_one() up to 10000 times per process before restarting. */
int main(void) {
    json_set_allocation_functions(fi_malloc, fi_free);   // once, before any parson allocation
    __AFL_INIT();
    unsigned char *buf = __AFL_FUZZ_TESTCASE_BUF;
    while (__AFL_LOOP(10000)) {
        int len = __AFL_FUZZ_TESTCASE_LEN;
        test_one(buf, len);
    }
    return 0;
}
#else
/* Coverage build (plain clang): replay each file named in argv through test_one(). */
int main(int argc, char **argv) {
    json_set_allocation_functions(fi_malloc, fi_free);
    for (int i = 1; i < argc; i++) {
        FILE *f = fopen(argv[i], "rb");
        if (!f) continue;
        fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
        unsigned char *b = malloc(n > 0 ? n : 1);
        size_t got = fread(b, 1, n > 0 ? n : 0, f); fclose(f);
        test_one(b, got); free(b);
    }
    return 0;
}
#endif
