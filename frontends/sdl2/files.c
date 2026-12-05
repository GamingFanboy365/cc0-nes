/*
 * Zerocart - listing folders for the built-in file browser
 *
 * Written in 2026 by the Zerocart contributors.
 * To the extent possible under law, the author(s) have dedicated all copyright
 * and related and neighboring rights to this software to the public domain
 * worldwide. This software is distributed without any warranty.
 * See the LICENSE file or <https://creativecommons.org/publicdomain/zero/1.0/>.
 *
 * SDL2 has no folder listing, so this file has a POSIX and a Windows part.
 * Paths are UTF-8 strings everywhere, like SDL's own file functions expect.
 */
#include "files.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#define SEP '\\'
#else
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#define SEP '/'
#endif

static int lower(int c)
{
    return (c >= 'A' && c <= 'Z') ? c - 'A' + 'a' : c;
}

static int compare_names(const char *a, const char *b)
{
    while (*a && lower((unsigned char)*a) == lower((unsigned char)*b)) {
        a++;
        b++;
    }
    return lower((unsigned char)*a) - lower((unsigned char)*b);
}

static int compare_entries(const void *pa, const void *pb)
{
    const file_entry *a = (const file_entry *)pa, *b = (const file_entry *)pb;
    if (a->is_dir != b->is_dir)
        return b->is_dir - a->is_dir;
    return compare_names(a->name, b->name);
}

static int is_rom_name(const char *name)
{
    size_t n = strlen(name);
    return n > 4 && compare_names(name + n - 4, ".nes") == 0;
}

static int add_entry(file_list *list, int *capacity, const char *name, int is_dir)
{
    if (list->count == *capacity) {
        int grow = *capacity ? *capacity * 2 : 64;
        file_entry *e = (file_entry *)realloc(list->entries, (size_t)grow * sizeof *e);
        if (!e)
            return 0;
        list->entries = e;
        *capacity = grow;
    }
    strncpy(list->entries[list->count].name, name, sizeof list->entries[0].name - 1);
    list->entries[list->count].name[sizeof list->entries[0].name - 1] = '\0';
    list->entries[list->count].is_dir = is_dir;
    list->count++;
    return 1;
}

void files_free(file_list *list)
{
    free(list->entries);
    list->entries = NULL;
    list->count = 0;
}

#ifdef _WIN32

int files_list(const char *dir, file_list *out)
{
    int capacity = 0;
    wchar_t pattern[MAX_PATH + 4];
    char utf8[MAX_PATH * 4];
    WIN32_FIND_DATAW fd;
    HANDLE h;

    out->entries = NULL;
    out->count = 0;

    if (!dir[0]) { /* the drives */
        DWORD drives = GetLogicalDrives();
        int i;
        for (i = 0; i < 26; i++) {
            char name[4] = { 0, ':', '\\', 0 };
            name[0] = (char)('A' + i);
            if (drives & (1u << i))
                add_entry(out, &capacity, name, 1);
        }
        return 1;
    }

    if (!MultiByteToWideChar(CP_UTF8, 0, dir, -1, pattern, MAX_PATH))
        return 0;
    wcscat(pattern, L"\\*");
    h = FindFirstFileW(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE)
        return 0;
    do {
        int is_dir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN)
            continue;
        if (!WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, utf8, (int)sizeof utf8, NULL, NULL))
            continue;
        if (utf8[0] == '.')
            continue;
        if (is_dir || is_rom_name(utf8))
            add_entry(out, &capacity, utf8, is_dir);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    qsort(out->entries, (size_t)out->count, sizeof *out->entries, compare_entries);
    return 1;
}

int files_make_dir(const char *path)
{
    wchar_t w[MAX_PATH];
    DWORD attr;
    if (!MultiByteToWideChar(CP_UTF8, 0, path, -1, w, MAX_PATH))
        return 0;
    CreateDirectoryW(w, NULL);
    attr = GetFileAttributesW(w);
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY);
}

void files_current_dir(char *out, size_t size)
{
    wchar_t buf[MAX_PATH];
    out[0] = '\0';
    if (GetCurrentDirectoryW(MAX_PATH, buf))
        WideCharToMultiByte(CP_UTF8, 0, buf, -1, out, (int)size, NULL, NULL);
}

#else

int files_list(const char *dir, file_list *out)
{
    int capacity = 0;
    DIR *d;
    struct dirent *e;

    out->entries = NULL;
    out->count = 0;
    d = opendir(dir[0] ? dir : "/");
    if (!d)
        return 0;
    while ((e = readdir(d)) != NULL) {
        char path[4096];
        struct stat st;
        int is_dir;
        if (e->d_name[0] == '.')
            continue; /* hidden files, "." and ".." */
        files_join(path, sizeof path, dir[0] ? dir : "/", e->d_name);
        if (stat(path, &st) != 0)
            continue;
        is_dir = S_ISDIR(st.st_mode);
        if (is_dir || (S_ISREG(st.st_mode) && is_rom_name(e->d_name)))
            add_entry(out, &capacity, e->d_name, is_dir);
    }
    closedir(d);
    if (out->count)
        qsort(out->entries, (size_t)out->count, sizeof *out->entries, compare_entries);
    return 1;
}

int files_make_dir(const char *path)
{
    struct stat st;
    mkdir(path, 0777);
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

void files_current_dir(char *out, size_t size)
{
    if (!getcwd(out, size))
        out[0] = '\0';
}

#endif

void files_join(char *out, size_t size, const char *dir, const char *name)
{
    size_t n = strlen(dir);
    if (n > 0 && (dir[n - 1] == '/' || dir[n - 1] == '\\'))
        snprintf(out, size, "%s%s", dir, name);
    else
        snprintf(out, size, "%s%c%s", dir, SEP, name);
}

void files_parent(char *dir)
{
    size_t n = strlen(dir);
    /* Drop trailing separators, but keep a lone root "/". */
    while (n > 1 && (dir[n - 1] == '/' || dir[n - 1] == '\\'))
        dir[--n] = '\0';
#ifdef _WIN32
    if (n <= 3 && n >= 2 && dir[1] == ':') { /* "C:" or "C:\": go to the drive list */
        dir[0] = '\0';
        return;
    }
#else
    if (strcmp(dir, "/") == 0)
        return;
#endif
    while (n > 0 && dir[n - 1] != '/' && dir[n - 1] != '\\')
        dir[--n] = '\0';
    while (n > 1 && (dir[n - 1] == '/' || dir[n - 1] == '\\'))
        dir[--n] = '\0';
#ifdef _WIN32
    if (n == 2 && dir[1] == ':') { /* keep "C:\" */
        dir[2] = '\\';
        dir[3] = '\0';
    }
#endif
}
