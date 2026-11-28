/* Minimal reproducer for a NULL-pointer dereference in parson.
 *
 * Target:  kgabis/parson @ ec53fb6528b45811df9db0db22cab96a94a96a11 (also current master)
 * Bug:     json_parse_string_with_comments(NULL) dereferences NULL inside strlen(),
 *          while json_parse_string(NULL) safely returns NULL.
 *
 * Build (from the repo root, with parson/ checked out):
 *     clang -g -O0 -fsanitize=address findings/null_deref_parse_with_comments.c \
 *         parson/parson.c -Iparson -o /tmp/repro_null
 *     /tmp/repro_null
 *
 * Expected: the first call prints "(ok)"; the second crashes with
 *     AddressSanitizer: SEGV ... in strlen -> parson_strdup (parson.c:286)
 *                                           -> json_parse_string_with_comments (parson.c:1404)
 */
#include "parson.h"
#include <stdio.h>

int main(void) {
    /* Safe: json_parse_string guards against NULL and returns NULL. */
    JSON_Value *a = json_parse_string(NULL);
    printf("json_parse_string(NULL) = %p (ok, no crash)\n", (void *)a);

    /* Crash: json_parse_string_with_comments has no NULL guard; it calls
     * parson_strdup(NULL) -> parson_strndup(NULL, strlen(NULL)). */
    JSON_Value *b = json_parse_string_with_comments(NULL);
    printf("json_parse_string_with_comments(NULL) = %p (never reached)\n", (void *)b);
    return 0;
}
