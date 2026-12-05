/*
 * Zerocart - listing folders for the built-in file browser
 *
 * Written in 2026 by the Zerocart contributors.
 * To the extent possible under law, the author(s) have dedicated all copyright
 * and related and neighboring rights to this software to the public domain
 * worldwide. This software is distributed without any warranty.
 * See the LICENSE file or <https://creativecommons.org/publicdomain/zero/1.0/>.
 */
#ifndef ZEROCART_FILES_H
#define ZEROCART_FILES_H

#include <stddef.h>

typedef struct file_entry {
    char name[256];
    int is_dir;
} file_entry;

typedef struct file_list {
    file_entry *entries;
    int count;
} file_list;

/* Lists folders and .nes files in `dir`, folders first, both sorted.
 * An empty `dir` lists the drives on Windows and "/" elsewhere.
 * Returns 0 if the folder can't be read. */
int files_list(const char *dir, file_list *out);
void files_free(file_list *list);

/* Path helpers. `out` has room for `size` bytes. */
void files_join(char *out, size_t size, const char *dir, const char *name);
void files_parent(char *dir);          /* in place; "" above the top */
void files_current_dir(char *out, size_t size);

/* Creates a folder if it doesn't exist yet. Returns 1 if it exists after. */
int files_make_dir(const char *path);

#endif /* ZEROCART_FILES_H */
