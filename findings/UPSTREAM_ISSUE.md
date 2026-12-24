# Draft upstream issue for kgabis/parson

> This is a draft to file at https://github.com/kgabis/parson/issues — it is **not**
> submitted yet. Review the wording, then file it from your own GitHub account.

---

**Title:** `json_parse_string_with_comments(NULL)` crashes (NULL dereference), unlike `json_parse_string(NULL)`

**Version / commit:** `ec53fb6528b45811df9db0db22cab96a94a96a11` (current `master` as of this writing)

### Summary

`json_parse_string(NULL)` checks its argument and returns `NULL`, but
`json_parse_string_with_comments(NULL)` has no such guard and dereferences the NULL
pointer inside `strlen()`, crashing the process. The two entry points should behave
consistently.

### Steps to reproduce

```c
#include "parson.h"
int main(void) {
    json_parse_string(NULL);                 /* returns NULL, fine */
    json_parse_string_with_comments(NULL);   /* crashes */
    return 0;
}
```

```
clang -g -O0 -fsanitize=address repro.c parson.c -o repro && ./repro
```

### Observed result

```
AddressSanitizer: SEGV on unknown address 0x000000000000
    #0 ... in strlen
    #1 ... in parson_strdup parson.c:286
    #2 ... in json_parse_string_with_comments parson.c:1404
```

### Root cause

`json_parse_string` guards NULL:

```c
JSON_Value * json_parse_string(const char *string) {
    if (string == NULL) {
        return NULL;
    }
    ...
}
```

`json_parse_string_with_comments` does not, and calls `parson_strdup(string)` straight
away:

```c
JSON_Value * json_parse_string_with_comments(const char *string) {
    JSON_Value *result = NULL;
    char *string_mutable_copy = NULL, *string_mutable_copy_ptr = NULL;
    string_mutable_copy = parson_strdup(string);   /* parson.c:1404 */
    ...
}
```

`parson_strdup` -> `parson_strndup(string, strlen(string))` dereferences the NULL at
`strlen()` (parson.c:286).

### Suggested fix

Add the same guard `json_parse_string` already uses:

```diff
 JSON_Value * json_parse_string_with_comments(const char *string) {
     JSON_Value *result = NULL;
     char *string_mutable_copy = NULL, *string_mutable_copy_ptr = NULL;
+    if (string == NULL) {
+        return NULL;
+    }
     string_mutable_copy = parson_strdup(string);
```

### Impact / severity

Low. It requires the caller to pass `NULL` (e.g. forwarding an unchecked `getenv`/IO
result). There is no attacker-controlled input path here; the concern is the
inconsistency with `json_parse_string` and the hard crash instead of a clean `NULL`
return.

### How it was found

Differential testing of parson's public API under AFL++ + AddressSanitizer. A minimal
reproducer is at `findings/null_deref_parse_with_comments.c` in our test harness repo.
