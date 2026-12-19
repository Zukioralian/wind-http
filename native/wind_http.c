#include "wind_http.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/wait.h>
#include <unistd.h>

extern int wind_main(void);

static int  g_timeout = 30;
static int  g_status  = 0;
static int  g_exit    = 0;
static int  g_verify  = 1;
static int  g_redirs  = 5;
static int  g_max_body = 0;
static int  g_truncated = 0;
static char g_proxy[512] = {0};
static char g_headers[4096] = {0};
static char g_form[4096] = {0};
static char g_resp[262144]   = {0};
static char g_resp_headers[32768] = {0};
static char g_hdr_val[2048] = {0};

void whttp_timeout(int seconds) {
    g_timeout = seconds > 0 ? seconds : 30;
}

void whttp_clear_headers(void) {
    g_headers[0] = '\0';
}

void whttp_set_verify(int on) {
    g_verify = on ? 1 : 0;
}

/* max_redirs < 0 disables redirects, 0 leaves the default, > 0 sets the limit. */
void whttp_set_redirect(int max_redirs) {
    g_redirs = max_redirs < 0 ? -1 : (max_redirs == 0 ? 5 : max_redirs);
}

void whttp_set_proxy(const char *url) {
    snprintf(g_proxy, sizeof g_proxy, "%s", url ? url : "");
}

void whttp_set_max_body(int bytes) {
    g_max_body = bytes > 0 ? bytes : 0;
}

int whttp_truncated(void) {
    return g_truncated;
}

int whttp_exit_code(void) {
    return g_exit;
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

static void add_arg(char *cmd, size_t sz, const char *arg) {
    size_t n = strlen(cmd);
    if (n + strlen(arg) + 1 < sz)
        snprintf(cmd + n, sz - n, "%s", arg);
}

void whttp_header(const char *key, const char *value) {
    if (!key || !value) return;
    char ek[128], ev[512], h[700];
    sh_escape(key, ek, sizeof ek);
    sh_escape(value, ev, sizeof ev);
    snprintf(h, sizeof h, " -H '%s: %s'", ek, ev);
    strncat(g_headers, h, sizeof g_headers - strlen(g_headers) - 1);
}

void whttp_clear_form(void) {
    g_form[0] = '\0';
}

void whttp_form_field(const char *name, const char *value) {
    if (!name || !value) return;
    char en[128], ev[512], a[700];
    sh_escape(name, en, sizeof en);
    sh_escape(value, ev, sizeof ev);
    snprintf(a, sizeof a, " -F '%s=%s'", en, ev);
    strncat(g_form, a, sizeof g_form - strlen(g_form) - 1);
}

void whttp_form_file(const char *name, const char *path) {
    if (!name || !path) return;
    char en[128], ep[1024], a[1200];
    sh_escape(name, en, sizeof en);
    sh_escape(path, ep, sizeof ep);
    snprintf(a, sizeof a, " -F '%s=@%s'", en, ep);
    strncat(g_form, a, sizeof g_form - strlen(g_form) - 1);
}

static void b64_encode(const unsigned char *in, size_t len, char *out, size_t out_sz) {
    static const char tbl[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t i = 0, j = 0;
    while (i < len && j + 4 < out_sz) {
        unsigned int a = in[i++];
        unsigned int b = (i < len) ? in[i++] : 0;
        unsigned int c = (i < len) ? in[i++] : 0;
        unsigned int triple = (a << 16) | (b << 8) | c;
        out[j++] = tbl[(triple >> 18) & 0x3F];
        out[j++] = tbl[(triple >> 12) & 0x3F];
        out[j++] = tbl[(triple >> 6) & 0x3F];
        out[j++] = tbl[triple & 0x3F];
    }
    /* Pad the last group, not the whole string. */
    size_t tail = len % 3;
    if (tail == 1 && j >= 2) {
        out[j - 1] = '=';
        out[j - 2] = '=';
    } else if (tail == 2 && j >= 1) {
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
                          const char *body, const char *ctype, int form) {
    g_resp[0] = '\0';
    g_resp_headers[0] = '\0';
    g_status = 0;
    g_exit = 0;
    g_truncated = 0;
    if (!url) return g_resp;

    char hdr_path[] = "/tmp/whttp_hdr_XXXXXX";
    int hdr_fd = mkstemp(hdr_path);
    if (hdr_fd >= 0) close(hdr_fd);

    char cmd[24576], eu[2048], eb[4096];
    size_t cap = g_max_body > 0 ? (size_t)g_max_body : sizeof g_resp - 1;
    if (cap > sizeof g_resp - 1) cap = sizeof g_resp - 1;

    snprintf(cmd, sizeof cmd, "curl -sS --max-time %d -X %s", g_timeout, method);
    if (g_redirs >= 0) {
        char rd[48];
        snprintf(rd, sizeof rd, " -L --max-redirs %d", g_redirs);
        add_arg(cmd, sizeof cmd, rd);
    }
    if (!g_verify) add_arg(cmd, sizeof cmd, " -k");
    if (hdr_fd >= 0) {
        char hdr_arg[128];
        snprintf(hdr_arg, sizeof hdr_arg, " -D '%s'", hdr_path);
        add_arg(cmd, sizeof cmd, hdr_arg);
    }
    if (g_proxy[0]) {
        char ep[1200], px[1300];
        sh_escape(g_proxy, ep, sizeof ep);
        snprintf(px, sizeof px, " -x '%s'", ep);
        add_arg(cmd, sizeof cmd, px);
    }
    add_arg(cmd, sizeof cmd, g_headers);

    if (form) {
        add_arg(cmd, sizeof cmd, g_form);
    } else if (ctype && ctype[0]) {
        char ec[256];
        sh_escape(ctype, ec, sizeof ec);
        char ct[400];
        snprintf(ct, sizeof ct, " -H 'Content-Type: %s'", ec);
        add_arg(cmd, sizeof cmd, ct);
    }
    if (!form && body && body[0]) {
        sh_escape(body, eb, sizeof eb);
        char bd[4300];
        snprintf(bd, sizeof bd, " -d '%s'", eb);
        add_arg(cmd, sizeof cmd, bd);
    }

    sh_escape(url, eu, sizeof eu);
    char wr[2400];
    snprintf(wr, sizeof wr, " -w '\\n%%{http_code}' '%s'", eu);
    add_arg(cmd, sizeof cmd, wr);

    FILE *fp = popen(cmd, "r");
    if (!fp) {
        if (hdr_fd >= 0) unlink(hdr_path);
        return g_resp;
    }
    size_t n = 0, keep = cap;
    while (n < keep) {
        size_t r = fread(g_resp + n, 1, keep - n, fp);
        if (r == 0) break;
        n += r;
    }
    g_resp[n] = '\0';
    /* Drain the rest so curl can finish and pclose reports its status. */
    char sink[4096];
    while (fread(sink, 1, sizeof sink, fp) > 0) {
        g_truncated = 1;
    }
    int rc = pclose(fp);
    if (rc >= 0 && WIFEXITED(rc)) g_exit = WEXITSTATUS(rc);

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
    return do_req("GET", url, NULL, NULL, 0);
}

const char *whttp_post(const char *url, const char *body, const char *content_type) {
    return do_req("POST", url, body, content_type, 0);
}

const char *whttp_put(const char *url, const char *body, const char *content_type) {
    return do_req("PUT", url, body, content_type, 0);
}

const char *whttp_patch(const char *url, const char *body, const char *content_type) {
    return do_req("PATCH", url, body, content_type, 0);
}

const char *whttp_delete(const char *url) {
    return do_req("DELETE", url, NULL, NULL, 0);
}

const char *whttp_post_form(const char *url) {
    return do_req("POST", url, NULL, NULL, 1);
}

const char *whttp_put_form(const char *url) {
    return do_req("PUT", url, NULL, NULL, 1);
}

int whttp_head(const char *url) {
    do_req("HEAD", url, NULL, NULL, 0);
    return g_status;
}

int whttp_download(const char *url, const char *save_path) {
    if (!url || !save_path) return 0;
    char cmd[16384], eu[2048], ep[2048];
    sh_escape(url, eu, sizeof eu);
    sh_escape(save_path, ep, sizeof ep);
    snprintf(cmd, sizeof cmd, "curl -sS --max-time %d%s%s -o '%s' '%s'",
             g_timeout, g_redirs >= 0 ? " -L" : "", g_headers, ep, eu);
    int rc = system(cmd);
    return (rc >= 0 && WIFEXITED(rc) && WEXITSTATUS(rc) == 0) ? 1 : 0;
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
