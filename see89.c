/* see89 - search wiby.me and DuckDuckGo (html) from the terminal. C89.
 * Needs curl or wget in PATH.
 * build: cc -std=c89 -pedantic -O2 -o see89 see89.c
 */
#define _POSIX_C_SOURCE 2
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#define UA "Mozilla/5.0 (X11; Linux x86_64; rv:120.0) Gecko/20100101 Firefox/120.0"
#define MAXRES 400

static const char *tool;
static char *g_url[MAXRES];
static char *g_title[MAXRES];
static int nres = 0;

static void die(const char *m)
{
    fprintf(stderr, "see89: %s\n", m);
    exit(2);
}

static void usage(void)
{
    fputs("usage: see89 [--wiby] [--duck] [-n N] [--urls] query...\n"
          "  --wiby   wiby.me only\n"
          "  --duck   DuckDuckGo html only\n"
          "           (default: both)\n"
          "  -n N     results per engine (default 10)\n"
          "  --urls   print bare URLs, one per line\n", stderr);
    exit(1);
}

static void *xmalloc(size_t n)
{
    void *p = malloc(n);
    if (!p) die("out of memory");
    return p;
}

static void *xrealloc(void *q, size_t n)
{
    void *p = realloc(q, n);
    if (!p) die("out of memory");
    return p;
}

static char *xdup(const char *s)
{
    char *p = (char *)xmalloc(strlen(s) + 1);
    strcpy(p, s);
    return p;
}

static int hexval(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static char *urlenc(const char *s)
{
    char *out = (char *)xmalloc(strlen(s) * 3 + 1);
    char *w = out;
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (isalnum(c) || c == '.' || c == '~' || c == '_' || c == '-')
            *w++ = (char)c;
        else if (c == ' ')
            *w++ = '+';
        else {
            sprintf(w, "%%%02X", c);
            w += 3;
        }
    }
    *w = 0;
    return out;
}

static void urldec(char *s)
{
    char *r = s, *w = s;
    int h, l;
    while (*r) {
        if (*r == '+') {
            *w++ = ' ';
            r++;
        } else if (*r == '%' && (h = hexval((unsigned char)r[1])) >= 0
                   && (l = hexval((unsigned char)r[2])) >= 0) {
            *w++ = (char)(h * 16 + l);
            r += 3;
        } else
            *w++ = *r++;
    }
    *w = 0;
}

static void unent(char *s)
{
    static const char *from[] = {"&amp;", "&quot;", "&#x27;", "&#39;", "&lt;", "&gt;"};
    static const char to[] = {'&', '"', '\'', '\'', '<', '>'};
    char *r = s, *w = s;
    int i, hit;
    while (*r) {
        hit = 0;
        if (*r == '&') {
            for (i = 0; i < 6 && !hit; i++) {
                size_t l = strlen(from[i]);
                if (strncmp(r, from[i], l) == 0) {
                    *w++ = to[i];
                    r += l;
                    hit = 1;
                }
            }
        }
        if (!hit) *w++ = *r++;
    }
    *w = 0;
}

static void striptags(char *s)
{
    char *r = s, *w = s;
    int in = 0;
    for (; *r; r++) {
        if (*r == '<') in = 1;
        else if (*r == '>' && in) in = 0;
        else if (!in) *w++ = *r;
    }
    *w = 0;
}

static void trim(char *s)
{
    size_t n;
    char *r = s;
    while (*r == ' ') r++;
    if (r != s) memmove(s, r, strlen(r) + 1);
    n = strlen(s);
    while (n > 0 && s[n - 1] == ' ') s[--n] = 0;
}

/* GET url, or POST post data if post != NULL. Returns malloc'd text. */
static char *fetch(const char *url, const char *post)
{
    char *cmd, *buf, *p;
    FILE *fp;
    size_t n = 0, cap = 65536, got;

    cmd = (char *)xmalloc(strlen(url) + (post ? strlen(post) : 0) + 256);
    if (strcmp(tool, "curl") == 0) {
        if (post) sprintf(cmd, "curl -sL -A '%s' -d '%s' '%s'", UA, post, url);
        else      sprintf(cmd, "curl -sL -A '%s' '%s'", UA, url);
    } else {
        if (post) sprintf(cmd, "wget -qO- -U '%s' --post-data='%s' '%s'", UA, post, url);
        else      sprintf(cmd, "wget -qO- -U '%s' '%s'", UA, url);
    }
    fp = popen(cmd, "r");
    if (!fp) die("popen failed");
    buf = (char *)xmalloc(cap);
    while ((got = fread(buf + n, 1, cap - n - 1, fp)) > 0) {
        n += got;
        if (cap - n < 4096) {
            cap *= 2;
            buf = (char *)xrealloc(buf, cap);
        }
    }
    pclose(fp);
    free(cmd);
    buf[n] = 0;
    for (p = buf; *p; p++)
        if (*p == '\n' || *p == '\r' || *p == '\t') *p = ' ';
    return buf;
}

static void add(char *url, char *title)
{
    int i;
    for (i = 0; i < nres; i++)
        if (strcmp(g_url[i], url) == 0) {
            free(url);
            free(title);
            return;
        }
    if (nres >= MAXRES) {
        free(url);
        free(title);
        return;
    }
    g_url[nres] = url;
    g_title[nres] = title;
    nres++;
}

/* Find every <a ... marker ...>title</a>, extract href and title. */
static void parse(const char *html, const char *marker, int duck, int limit)
{
    const char *p = html, *ts, *te, *cl;
    char *tag, *href, *e, *url, *title;
    size_t len;
    int count = 0;

    while (count < limit && (p = strstr(p, marker)) != NULL) {
        ts = p;
        while (ts > html && *ts != '<') ts--;
        te = strchr(p, '>');
        if (!te) break;
        cl = strstr(te, "</a>");
        if (!cl) break;
        p = cl;

        len = (size_t)(te - ts);
        tag = (char *)xmalloc(len + 1);
        memcpy(tag, ts, len);
        tag[len] = 0;
        href = strstr(tag, "href=\"");
        if (!href) { free(tag); continue; }
        href += 6;
        e = strchr(href, '"');
        if (!e) { free(tag); continue; }
        *e = 0;
        url = xdup(href);
        free(tag);
        unent(url);

        if (duck) {
            char *q = strstr(url, "uddg=");
            if (strstr(url, "/y.js")) { free(url); continue; } /* ad */
            if (q) {
                char *t;
                q += 5;
                e = strchr(q, '&');
                if (e) *e = 0;
                urldec(q);
                t = xdup(q);
                free(url);
                url = t;
            } else if (strncmp(url, "//", 2) == 0) {
                char *t = (char *)xmalloc(strlen(url) + 7);
                sprintf(t, "https:%s", url);
                free(url);
                url = t;
            }
        }

        len = (size_t)(cl - (te + 1));
        title = (char *)xmalloc(len + 1);
        memcpy(title, te + 1, len);
        title[len] = 0;
        striptags(title);
        unent(title);
        trim(title);
        if (!*title) {
            free(title);
            title = xdup(url);
        }
        count++;
        add(url, title);
    }
}

int main(int argc, char **argv)
{
    int i, wiby = 0, duck = 0, limit = 10, urlsonly = 0;
    size_t total = 1;
    char *query, *enc, *url, *post, *page;

    for (i = 1; i < argc; i++) total += strlen(argv[i]) + 1;
    query = (char *)xmalloc(total);
    query[0] = 0;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--wiby") == 0) wiby = 1;
        else if (strcmp(argv[i], "--duck") == 0) duck = 1;
        else if (strcmp(argv[i], "--urls") == 0) urlsonly = 1;
        else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) usage();
        else if (strcmp(argv[i], "-n") == 0) {
            if (i + 1 >= argc) usage();
            limit = atoi(argv[++i]);
            if (limit < 1) limit = 10;
        } else {
            if (query[0]) strcat(query, " ");
            strcat(query, argv[i]);
        }
    }
    if (!query[0]) usage();
    if (!wiby && !duck) wiby = duck = 1;

    if (system("command -v curl >/dev/null 2>&1") == 0) tool = "curl";
    else if (system("command -v wget >/dev/null 2>&1") == 0) tool = "wget";
    else die("need curl or wget");

    enc = urlenc(query);

    if (wiby) {
        url = (char *)xmalloc(strlen(enc) + 32);
        sprintf(url, "https://wiby.me/?q=%s", enc);
        page = fetch(url, NULL);
        parse(page, "class=\"tlink\"", 0, limit);
        free(page);
        free(url);
    }
    if (duck) {
        post = (char *)xmalloc(strlen(enc) + 4);
        sprintf(post, "q=%s", enc);
        page = fetch("https://html.duckduckgo.com/html/", post);
        parse(page, "class=\"result__a\"", 1, limit);
        free(page);
        free(post);
    }

    for (i = 0; i < nres; i++) {
        if (urlsonly) puts(g_url[i]);
        else printf("%s\n  %s\n\n", g_title[i], g_url[i]);
    }
    return nres ? 0 : 1;
}
