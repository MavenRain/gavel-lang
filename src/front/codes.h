#ifndef LANG_FRONT_CODES_H
#define LANG_FRONT_CODES_H

#include <stddef.h>

/* The fix hint of each diagnostic code that langc can emit (PLAN section 7,
   A2). The table is sorted by code name in byte order. */

/* Returns the fix hint of CODE, or NULL when CODE is not in the table. */
const char *code_fix(const char *code);
/* Returns the number of rows in the table. */
size_t code_count(void);
/* Returns the code name of row INDEX, or NULL when INDEX is out of range. */
const char *code_name(size_t index);

#endif
