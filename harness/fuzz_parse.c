// Harness over parson's parse/serialize/dotget API.
//  - afl-clang-fast: AFL++ persistent mode (__AFL_LOOP)
//  - plain clang (coverage build): reads each file named in argv, one run per file
#include "../parson/parson.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void test_one(const unsigned char *data, size_t len) {
    char *s = malloc(len + 1);              // parson needs a NUL-terminated string
    memcpy(s, data, len); s[len] = 0;
    JSON_Value *v = json_parse_string(s);
    if (v) {
        char *out = json_serialize_to_string(v);
        json_free_serialized_string(out);
        JSON_Object *o = json_value_get_object(v);
        if (o) { json_object_dotget_string(o, "a.b"); json_object_dotget_number(o, "a.0.c"); }
        json_value_free(v);
    }
    free(s);
}

#ifdef __AFL_FUZZ_TESTCASE_LEN
__AFL_FUZZ_INIT();
int main(void) {
    __AFL_INIT();
    unsigned char *buf = __AFL_FUZZ_TESTCASE_BUF;
    while (__AFL_LOOP(10000)) {
        int len = __AFL_FUZZ_TESTCASE_LEN;
        test_one(buf, len);
    }
    return 0;
}
#else
int main(int argc, char **argv) {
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
