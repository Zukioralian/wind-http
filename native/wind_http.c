#include "wind_http.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern int wind_main(void);

static int  g_timeout = 30;
static int  g_status  = 0;
static char g_headers[2048] = {0};
static char g_resp[65536]   = {0};

void whttp_timeout(int seconds) {
    g_timeout = seconds > 0 ? seconds : 30;
}

void whttp_clear_headers(void) {
    g_headers[0] = '\0';
}

static void sh_escape(const char *src, char *dst, size_t dst_sz) {
    size_t j = 0;
    for (size_t i = 0; src && src[i] && j + 5 < dst_sz; i++) {
        if (src[i] == '\'') {
            memcpy(dst + j, "'\\''", 4);
            j += 4;
        } else {
            dst[j++] = src[i];
        }
    }
    dst[j] = '\0';
}

void whttp_header(const char *key, const char *value) {
    if (!key || !value) return;
    char ek[128], ev[384], h[600];
    sh_escape(key, ek, sizeof ek);
    sh_escape(value, ev, sizeof ev);
    snprintf(h, sizeof h, " -H '%s: %s'", ek, ev);
    strncat(g_headers, h, sizeof g_headers - strlen(g_headers) - 1);
}

static const char *do_req(const char *method, const char *url,
                          const char *body, const char *ctype) {
    g_resp[0] = '\0';
    g_status = 0;
    if (!url) return g_resp;

    char cmd[12288], eu[2048], eb[4096], ec[256];
    char ct_arg[300] = {0};
    sh_escape(url, eu, sizeof eu);
    if (ctype && ctype[0]) {
        sh_escape(ctype, ec, sizeof ec);
        snprintf(ct_arg, sizeof ct_arg, " -H 'Content-Type: %s'", ec);
    }

    if (body && body[0]) {
        sh_escape(body, eb, sizeof eb);
        snprintf(cmd, sizeof cmd,
                 "curl -sSL --max-time %d -X %s%s%s -d '%s' -w '\\n%%{http_code}' '%s'",
                 g_timeout, method, ct_arg, g_headers, eb, eu);
    } else {
        snprintf(cmd, sizeof cmd,
                 "curl -sSL --max-time %d -X %s%s%s -w '\\n%%{http_code}' '%s'",
                 g_timeout, method, ct_arg, g_headers, eu);
    }

    FILE *fp = popen(cmd, "r");
    if (!fp) return g_resp;
    size_t n = 0;
    while (n + 1 < sizeof g_resp) {
        size_t r = fread(g_resp + n, 1, sizeof g_resp - 1 - n, fp);
        if (r == 0) break;
        n += r;
    }
    g_resp[n] = '\0';
    pclose(fp);

    char *nl = strrchr(g_resp, '\n');
    if (nl) {
        g_status = atoi(nl + 1);
        *nl = '\0';
    }
    return g_resp;
}

const char *whttp_get(const char *url) {
    return do_req("GET", url, NULL, NULL);
}

const char *whttp_post(const char *url, const char *body, const char *content_type) {
    return do_req("POST", url, body, content_type);
}

const char *whttp_put(const char *url, const char *body, const char *content_type) {
    return do_req("PUT", url, body, content_type);
}

const char *whttp_patch(const char *url, const char *body, const char *content_type) {
    return do_req("PATCH", url, body, content_type);
}

const char *whttp_delete(const char *url) {
    return do_req("DELETE", url, NULL, NULL);
}

int whttp_head(const char *url) {
    do_req("HEAD", url, NULL, NULL);
    return g_status;
}

int whttp_download(const char *url, const char *save_path) {
    if (!url || !save_path) return 0;
    char cmd[4096];
    snprintf(cmd, sizeof cmd, "curl -sSL --max-time %d%s -o '%s' '%s'",
             g_timeout, g_headers, save_path, url);
    return system(cmd) == 0 ? 1 : 0;
}

int whttp_status(void) {
    return g_status;
}

int main(void) {
    return wind_main();
}
