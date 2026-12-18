#pragma once

#include <stddef.h>
#include <string.h>

inline size_t pagePathTakes(const char *path, const char *url)
{
    const size_t n = strlen(path);
    return strncmp(url, path, n) == 0 && (url[n] == '\0' || url[n] == '/') ? n : 0;
}

template <typename Entry>
size_t pagePathFind(const Entry *entries, size_t count, const char *url)
{
    size_t found = count;
    size_t longest = 0;
    for (size_t i = 0; i < count; i++)
    {
        const size_t n = pagePathTakes(entries[i].path, url);
        if (n > longest)
        {
            found = i;
            longest = n;
        }
    }
    return found;
}
