#include "litehtml/url.h"
#include <iostream>
#include <string>

namespace
{
    bool check(const std::string& base, const std::string& reference, const std::string& expected)
    {
        const auto actual = litehtml::resolve(litehtml::url(base), litehtml::url(reference)).str();
        if(actual != expected)
        {
            std::cerr << "resolve(" << base << ", " << reference << "): expected " << expected << ", got " << actual
                      << '\n';
        }
        return actual == expected;
    }
} // namespace

int main()
{
    bool ok = true;

    // A base URL with a host and an empty path: the host must not absorb the dot of "./".
    ok &= check("http://example.com", "a.png", "http://example.com/a.png");
    ok &= check("https://example.com:8080", "img/a.png", "https://example.com:8080/img/a.png");
    ok &= check("http://example.com?page=1", "a.png?v=2#top", "http://example.com/a.png?v=2#top");

    // Bases that already have a path keep resolving as before.
    ok &= check("http://example.com/", "a.png", "http://example.com/a.png");
    ok &= check("http://example.com/dir/page.html", "a.png", "http://example.com/dir/a.png");

    // An empty reference path does not add a slash.
    ok &= check("http://example.com", "#top", "http://example.com#top");

    return ok ? 0 : 1;
}
