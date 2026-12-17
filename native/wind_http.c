#include "wind_http.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

extern int wind_main(void);

static int  g_timeout = 30;
static int  g_status  = 0;
static char g_headers[2048] = {0};
static char g_resp[65536]   = {0};
static char g_resp_headers[16384] = {0};
static char g_hdr_val[1024] = {0};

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

static void b64_encode(const unsigned char *in, size_t len, char *out, size_t out_sz) {
    static const char tbl[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t i = 0, j = 0;
    while (i < len && j + 4 < out_sz) {
        unsigned int a = in[i++];
        unsigned int b = (i < len) ? in[i++] : 0;
        unsigned int c = (i < len) ? in[i++] : 0;
        unsigned int triple = (a << 16) | (b << 8) | c;
        size_t rem = len - (i - (i > len ? 0 : 0));
        (void)rem;
        out[j++] = tbl[(triple >> 18) & 0x3F];
        out[j++] = tbl[(triple >> 12) & 0x3F];
        out[j++] = tbl[(triple >> 6) & 0x3F];
        out[j++] = tbl[triple & 0x3F];
    }
    if (len % 3 == 1 && j >= 2) {
        out[j - 1] = '=';
        out[j - 2] = '=';
    } else if (len % 3 == 2 && j >= 1) {
        out[j - 1] = '=';
    }
    out[j] = '\0';
}

void whttp_basic_auth(const char *user, const char *pass) {
    if (!user || !pass) return;
    char creds[512], b64[768], auth[800];
    snprintf(creds, sizeof creds, "%s:%s", user, pass);
    b64_encode((const unsigned char *)creds, strlen(creds), b64, sizeof b64);
    snprintf(auth, sizeof auth, "Basic %s", b64);
    whttp_header("Authorization", auth);
}

void whttp_bearer(const char *token) {
    if (!token) return;
    char auth[1024];
    snprintf(auth, sizeof auth, "Bearer %s", token);
    whttp_header("Authorization", auth);
}

static const char *do_req(const char *method, const char *url,
                          const char *body, const char *ctype) {
    g_resp[0] = '\0';
    g_resp_headers[0] = '\0';
    g_status = 0;
    if (!url) return g_resp;

    char hdr_path[] = "/tmp/whttp_hdr_XXXXXX";
    int hdr_fd = mkstemp(hdr_path);
    if (hdr_fd >= 0) close(hdr_fd);

    char cmd[12288], eu[2048], eb[4096], ec[256];
    char ct_arg[300] = {0};
    char hdr_arg[64] = {0};
    if (hdr_fd >= 0) {
        snprintf(hdr_arg, sizeof hdr_arg, " -D '%s'", hdr_path);
    }
    sh_escape(url, eu, sizeof eu);
    if (ctype && ctype[0]) {
        sh_escape(ctype, ec, sizeof ec);
        snprintf(ct_arg, sizeof ct_arg, " -H 'Content-Type: %s'", ec);
    }

    if (body && body[0]) {
        sh_escape(body, eb, sizeof eb);
        snprintf(cmd, sizeof cmd,
                 "curl -sSL --max-time %d -X %s%s%s%s -d '%s' -w '\\n%%{http_code}' '%s'",
                 g_timeout, method, ct_arg, g_headers, hdr_arg, eb, eu);
    } else {
        snprintf(cmd, sizeof cmd,
                 "curl -sSL --max-time %d -X %s%s%s%s -w '\\n%%{http_code}' '%s'",
                 g_timeout, method, ct_arg, g_headers, hdr_arg, eu);
    }

    FILE *fp = popen(cmd, "r");
    if (!fp) {
        if (hdr_fd >= 0) unlink(hdr_path);
        return g_resp;
    }
    size_t n = 0;
    while (n + 1 < sizeof g_resp) {
        size_t r = fread(g_resp + n, 1, sizeof g_resp - 1 - n, fp);
        if (r == 0) break;
        n += r;
    }
    g_resp[n] = '\0';
    pclose(fp);

    if (hdr_fd >= 0) {
        FILE *hf = fopen(hdr_path, "r");
        if (hf) {
            size_t hn = fread(g_resp_headers, 1, sizeof g_resp_headers - 1, hf);
            g_resp_headers[hn] = '\0';
            fclose(hf);
        }
        unlink(hdr_path);
    }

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

const char *whttp_resp_header(const char *name) {
    g_hdr_val[0] = '\0';
    if (!name || !name[0]) return g_hdr_val;
    size_t nlen = strlen(name);
    const char *p = g_resp_headers;
    while (*p) {
        const char *eol = strchr(p, '\n');
        size_t llen = eol ? (size_t)(eol - p) : strlen(p);
        if (llen > nlen && strncasecmp(p, name, nlen) == 0 && p[nlen] == ':') {
            const char *v = p + nlen + 1;
            const char *end = p + llen;
            while (v < end && (*v == ' ' || *v == '\t')) v++;
            while (end > v && (end[-1] == '\r' || end[-1] == ' ' || end[-1] == '\t')) end--;
            size_t vlen = (size_t)(end - v);
            if (vlen >= sizeof g_hdr_val) vlen = sizeof g_hdr_val - 1;
            memcpy(g_hdr_val, v, vlen);
            g_hdr_val[vlen] = '\0';
        }
        if (!eol) break;
        p = eol + 1;
    }
    return g_hdr_val;
}

int main(void) {
    return wind_main();
}
