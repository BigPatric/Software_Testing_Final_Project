/* parson accepts a lone minus sign at the top level and returns the number 0.
 * Known upstream: kgabis/parson PR #232 (open, not merged at commit ec53fb6).
 *
 * Build and run from the repo root:
 *   clang -g -fsanitize=address findings/bare_minus_parses_as_zero.c parson/parson.c -o /tmp/minus && /tmp/minus
 * Expected (RFC 8259): every input below is rejected (NULL).
 * Actual: each top-level case parses as the number 0. */
#include "../parson/parson.h"
#include <stdio.h>

int main(void) {
    const char *inputs[] = { "-", "--------", "-abc", "- 1", "[-]" };
    int bad = 0;
    for (size_t i = 0; i < sizeof inputs / sizeof *inputs; i++) {
        JSON_Value *v = json_parse_string(inputs[i]);
        if (v) {
            printf("%-10s -> accepted, type %d, number %g   (should be rejected)\n",
                   inputs[i], json_value_get_type(v), json_value_get_number(v));
            bad++;
        } else {
            printf("%-10s -> rejected\n", inputs[i]);
        }
        json_value_free(v);
    }
    return bad ? 1 : 0;
}
