#pragma once

#include <stddef.h>
#include <string.h>

// Which of the page's paths a request is for. A path takes its own URL and its
// "/"-extensions, as the web server's own handlers match one; where one path
// extends another, the longer takes what is its own.

// The length of `path` when it takes `url`, 0 when it does not.
inline size_t pagePathTakes(const char *path, const char *url)
{
    const size_t n = strlen(path);
    return strncmp(url, path, n) == 0 && (url[n] == '\0' || url[n] == '/') ? n : 0;
}

// The entry of `entries` (each with a `path`) that takes `url`, the longest
// path when several do; `count` when none does.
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
