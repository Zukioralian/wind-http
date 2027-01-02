#include "wind_http.h"

#include <curl/curl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <pthread.h>
#include <sys/stat.h>
#include <unistd.h>
#include <stdatomic.h>

/* The client used to build a shell command line for curl. That made the
   URL, the body and every header part of a shell program: a body starting
   with @ uploaded a local file, a URL starting with - became a curl
   option, and file:// read local files. libcurl takes all of it as data,
   so none of those readings exist anymore. */

#define DEFAULT_MAX_BODY (64u * 1024u * 1024u)

typedef struct {
    char *data;
    size_t len;
    size_t cap;
} Buf;

typedef struct {
    char *name;
    char *value; /* field value, or file path when is_file */
    int is_file;
} FormPart;

static int g_timeout = 30;
static int g_status = 0;
static int g_exit = 0;
static int g_verify = 1;
static int g_redirs = 5;
static size_t g_max_body = 0; /* 0: DEFAULT_MAX_BODY */
static int g_truncated = 0;
static char *g_proxy = NULL;
static long g_max_recv = 0, g_max_send = 0;
static char *g_proxy_auth = NULL;
static long g_proxy_type = -1; /* -1: libcurl default */
static char *g_ca_bundle = NULL, *g_client_cert = NULL, *g_client_key = NULL;
static char *g_pinned = NULL;
static _Atomic long long g_prog_down = 0, g_prog_total = 0;

static char **g_headers = NULL;
static size_t g_nheaders = 0, g_headers_cap = 0;

static FormPart *g_form = NULL;
static size_t g_nform = 0, g_form_cap = 0;

static Buf g_resp = {0};
static Buf g_resp_headers = {0};
static char *g_hdr_val = NULL;

/* One handle for the process: with the cookie engine on, cookies set by a
   response are sent with later requests. */
static CURL *g_curl = NULL;
/* Serialized threading: one request at a time, shared state under one lock. */
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
#define LOCK() pthread_mutex_lock(&g_lock)
#define UNLOCK() pthread_mutex_unlock(&g_lock)

static char *xstrdup(const char *s) {
    size_t n = strlen(s) + 1;
    char *p = malloc(n);
    if (p) memcpy(p, s, n);
    return p;
}

static int buf_append(Buf *b, const char *data, size_t n) {
    if (b->len + n + 1 > b->cap) {
        size_t cap = b->cap ? b->cap : 4096;
        while (cap < b->len + n + 1) cap *= 2;
        char *nd = realloc(b->data, cap);
        if (!nd) return 0;
        b->data = nd;
        b->cap = cap;
    }
    memcpy(b->data + b->len, data, n);
    b->len += n;
    b->data[b->len] = '\0';
    return 1;
}

static void buf_reset(Buf *b) {
    b->len = 0;
    if (b->data) b->data[0] = '\0';
}

static const char *buf_str(Buf *b) {
    return b->data ? b->data : "";
}

void whttp_timeout(int seconds) { LOCK(); g_timeout = seconds > 0 ? seconds : 30; UNLOCK(); }

void whttp_set_verify(int on) { LOCK(); g_verify = on ? 1 : 0; UNLOCK(); }

/* max_redirs < 0 disables redirects, 0 leaves the default, > 0 sets the limit. */
void whttp_set_redirect(int max_redirs) { LOCK(); g_redirs = max_redirs < 0 ? -1 : (max_redirs == 0 ? 5 : max_redirs); UNLOCK(); }

void whttp_set_proxy(const char *url) {
    LOCK();
    free(g_proxy);
    g_proxy = (url && url[0]) ? xstrdup(url) : NULL;
    UNLOCK();
}

static void set_str(char **slot, const char *v) {
    LOCK();
    free(*slot);
    *slot = (v && v[0]) ? xstrdup(v) : NULL;
    UNLOCK();
}
void whttp_set_ca_bundle(const char *path) { set_str(&g_ca_bundle, path); }
void whttp_set_pinned_pubkey(const char *v) { set_str(&g_pinned, v); }
void whttp_set_client_cert(const char *cert, const char *key) {
    set_str(&g_client_cert, cert);
    set_str(&g_client_key, key);
}
void whttp_set_proxy_auth(const char *user, const char *pass) {
    LOCK();
    free(g_proxy_auth);
    g_proxy_auth = NULL;
    if (user && pass) {
        size_t n = strlen(user) + strlen(pass) + 2;
        g_proxy_auth = malloc(n);
        if (g_proxy_auth) snprintf(g_proxy_auth, n, "%s:%s", user, pass);
    }
    UNLOCK();
}
void whttp_set_proxy_type(const char *type) {
    LOCK();
    g_proxy_type = -1;
    if (type) {
        if (!strcmp(type, "http")) g_proxy_type = CURLPROXY_HTTP;
        else if (!strcmp(type, "https")) g_proxy_type = CURLPROXY_HTTPS;
        else if (!strcmp(type, "socks5")) g_proxy_type = CURLPROXY_SOCKS5;
        else if (!strcmp(type, "socks5h")) g_proxy_type = CURLPROXY_SOCKS5_HOSTNAME;
    }
    UNLOCK();
}
void whttp_set_max_body(int bytes) { LOCK(); g_max_body = bytes > 0 ? (size_t)bytes : 0; UNLOCK(); }
void whttp_set_max_recv_speed(int bps) { LOCK(); g_max_recv = bps > 0 ? bps : 0; UNLOCK(); }
void whttp_set_max_send_speed(int bps) { LOCK(); g_max_send = bps > 0 ? bps : 0; UNLOCK(); }
int whttp_progress_downloaded(void) { return (int)atomic_load(&g_prog_down); }
int whttp_progress_total(void) { return (int)atomic_load(&g_prog_total); }
int whttp_progress_percent(void) {
    long long total = atomic_load(&g_prog_total);
    if (total <= 0) return -1;
    long long pct = atomic_load(&g_prog_down) * 100 / total;
    return pct > 100 ? 100 : (int)pct;
}
static int xferinfo(void *ud, curl_off_t dltotal, curl_off_t dlnow,
                    curl_off_t ultotal, curl_off_t ulnow) {
    (void)ud; (void)ultotal; (void)ulnow;
    atomic_store(&g_prog_total, (long long)dltotal);
    atomic_store(&g_prog_down, (long long)dlnow);
    return 0;
}

int whttp_truncated(void) { LOCK(); int v = g_truncated; UNLOCK(); return v; }

int whttp_exit_code(void) { LOCK(); int v = g_exit; UNLOCK(); return v; }

int whttp_status(void) { LOCK(); int v = g_status; UNLOCK(); return v; }

/* A CR or LF in a header would let one header become two. */
static int has_crlf(const char *s) {
    return strchr(s, '\r') != NULL || strchr(s, '\n') != NULL;
}

static void header_locked(const char *key, const char *value) {
    if (!key || !value || !key[0] || has_crlf(key) || has_crlf(value)) return;
    if (strchr(key, ':') || strchr(key, ' ')) return;
    size_t n = strlen(key) + strlen(value) + 3;
    char *line = malloc(n);
    if (!line) return;
    snprintf(line, n, "%s: %s", key, value);
    if (g_nheaders == g_headers_cap) {
        size_t cap = g_headers_cap ? g_headers_cap * 2 : 8;
        char **nh = realloc(g_headers, cap * sizeof *nh);
        if (!nh) { free(line); return; }
        g_headers = nh;
        g_headers_cap = cap;
    }
    g_headers[g_nheaders++] = line;
}

void whttp_header(const char *key, const char *value) { LOCK(); header_locked(key, value); UNLOCK(); }

void whttp_clear_headers(void) { LOCK();
    for (size_t i = 0; i < g_nheaders; i++) free(g_headers[i]);
    g_nheaders = 0;
    UNLOCK();
}

void whttp_clear_form(void) { LOCK();
    for (size_t i = 0; i < g_nform; i++) {
        free(g_form[i].name);
        free(g_form[i].value);
    }
    g_nform = 0;
    UNLOCK();
}

static void form_add(const char *name, const char *value, int is_file) {
    if (!name || !value || has_crlf(name)) return;
    if (g_nform == g_form_cap) {
        size_t cap = g_form_cap ? g_form_cap * 2 : 8;
        FormPart *nf = realloc(g_form, cap * sizeof *nf);
        if (!nf) return;
        g_form = nf;
        g_form_cap = cap;
    }
    g_form[g_nform].name = xstrdup(name);
    g_form[g_nform].value = xstrdup(value);
    g_form[g_nform].is_file = is_file;
    if (g_form[g_nform].name && g_form[g_nform].value) g_nform++;
}

void whttp_form_field(const char *name, const char *value) { LOCK(); form_add(name, value, 0); UNLOCK(); }

void whttp_form_file(const char *name, const char *path) { LOCK(); form_add(name, path, 1); UNLOCK(); }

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
    LOCK();
    size_t clen = strlen(user) + strlen(pass) + 2;
    char *creds = malloc(clen);
    if (!creds) { UNLOCK(); return; }
    snprintf(creds, clen, "%s:%s", user, pass);
    size_t blen = ((clen + 2) / 3) * 4 + 8;
    char *b64 = malloc(blen);
    if (b64) {
        b64_encode((const unsigned char *)creds, strlen(creds), b64, blen);
        size_t alen = strlen(b64) + 7;
        char *auth = malloc(alen);
        if (auth) {
            snprintf(auth, alen, "Basic %s", b64);
            header_locked("Authorization", auth);
            free(auth);
        }
        free(b64);
    }
    free(creds);
    UNLOCK();
}

void whttp_bearer(const char *token) {
    if (!token) return;
    LOCK();
    size_t n = strlen(token) + 8;
    char *auth = malloc(n);
    if (!auth) { UNLOCK(); return; }
    snprintf(auth, n, "Bearer %s", token);
    header_locked("Authorization", auth);
    free(auth);
    UNLOCK();
}

/* Only http and https. Anything else (file:, dict:, gopher:) is refused
   before libcurl sees it, and redirects stay inside the same pair. */
static int url_allowed(const char *url) {
    if (!url) return 0;
    if (has_crlf(url) || strchr(url, ' ')) return 0;
    return strncasecmp(url, "http://", 7) == 0 ||
           strncasecmp(url, "https://", 8) == 0;
}

static size_t write_body(char *ptr, size_t size, size_t nmemb, void *userdata) {
    size_t n = size * nmemb;
    Buf *b = userdata;
    size_t cap = g_max_body ? g_max_body : DEFAULT_MAX_BODY;
    if (b->len < cap) {
        size_t keep = cap - b->len;
        if (keep > n) keep = n;
        if (!buf_append(b, ptr, keep)) return 0;
        if (keep < n) g_truncated = 1;
    } else if (n > 0) {
        g_truncated = 1;
    }
    /* Report the full chunk as consumed so the transfer runs to the end
       and the status code is the real one, not a guess from the tail of
       a truncated body. */
    return n;
}

static size_t write_file(char *ptr, size_t size, size_t nmemb, void *userdata) {
    return fwrite(ptr, size, nmemb, (FILE *)userdata);
}

static size_t write_header(char *ptr, size_t size, size_t nmemb, void *userdata) {
    size_t n = size * nmemb;
    if (!buf_append((Buf *)userdata, ptr, n)) return 0;
    return n;
}

static CURL *handle(void) {
    if (!g_curl) {
        curl_global_init(CURL_GLOBAL_DEFAULT);
        g_curl = curl_easy_init();
    }
    if (g_curl) curl_easy_reset(g_curl);
    return g_curl;
}

/* Runs one request. When out_file is set the body streams to it instead
   of the response buffer. Returns the libcurl result code. */
static CURLcode perform(const char *method, const char *url, const char *body,
                        const char *ctype, int form, FILE *out_file,
                        curl_off_t resume_from, FILE *upload) {
    LOCK();
    buf_reset(&g_resp);
    buf_reset(&g_resp_headers);
    g_status = 0;
    g_exit = 0;
    g_truncated = 0;
    atomic_store(&g_prog_down, 0);
    atomic_store(&g_prog_total, 0);
    if (!url_allowed(url)) {
        g_exit = CURLE_URL_MALFORMAT;
        UNLOCK();
        return CURLE_URL_MALFORMAT;
    }
    CURL *curl = handle();
    if (!curl) {
        g_exit = CURLE_FAILED_INIT;
        UNLOCK();
        return CURLE_FAILED_INIT;
    }

    curl_easy_setopt(curl, CURLOPT_URL, url);
#if LIBCURL_VERSION_NUM >= 0x075500
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "http,https");
    curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, "http,https");
#else
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS, (long)(CURLPROTO_HTTP | CURLPROTO_HTTPS));
    curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS, (long)(CURLPROTO_HTTP | CURLPROTO_HTTPS));
#endif
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, (long)g_timeout);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_HTTP_VERSION, (long)CURL_HTTP_VERSION_2TLS);
    curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, "");
    /* In-memory cookie jar for the life of the process. */
    curl_easy_setopt(curl, CURLOPT_COOKIEFILE, "");
    if (g_redirs >= 0) {
        curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
        curl_easy_setopt(curl, CURLOPT_MAXREDIRS, (long)g_redirs);
    }
    if (!g_verify) {
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
    }
    if (g_proxy) curl_easy_setopt(curl, CURLOPT_PROXY, g_proxy);
    if (g_proxy_auth) curl_easy_setopt(curl, CURLOPT_PROXYUSERPWD, g_proxy_auth);
    if (g_proxy_type >= 0) curl_easy_setopt(curl, CURLOPT_PROXYTYPE, g_proxy_type);
    if (g_ca_bundle) curl_easy_setopt(curl, CURLOPT_CAINFO, g_ca_bundle);
    if (g_client_cert) curl_easy_setopt(curl, CURLOPT_SSLCERT, g_client_cert);
    if (g_client_key) curl_easy_setopt(curl, CURLOPT_SSLKEY, g_client_key);
    if (g_pinned) curl_easy_setopt(curl, CURLOPT_PINNEDPUBLICKEY, g_pinned);
    if (g_max_recv) curl_easy_setopt(curl, CURLOPT_MAX_RECV_SPEED_LARGE, (curl_off_t)g_max_recv);
    if (g_max_send) curl_easy_setopt(curl, CURLOPT_MAX_SEND_SPEED_LARGE, (curl_off_t)g_max_send);
    if (resume_from > 0) curl_easy_setopt(curl, CURLOPT_RESUME_FROM_LARGE, resume_from);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, xferinfo);

    struct curl_slist *headers = NULL;
    for (size_t i = 0; i < g_nheaders; i++)
        headers = curl_slist_append(headers, g_headers[i]);
    char *ct_line = NULL;
    if (!form && ctype && ctype[0] && !has_crlf(ctype)) {
        size_t n = strlen(ctype) + 16;
        ct_line = malloc(n);
        if (ct_line) {
            snprintf(ct_line, n, "Content-Type: %s", ctype);
            headers = curl_slist_append(headers, ct_line);
        }
    }
    if (headers) curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);

    curl_mime *mime = NULL;
    if (form) {
        mime = curl_mime_init(curl);
        for (size_t i = 0; mime && i < g_nform; i++) {
            curl_mimepart *part = curl_mime_addpart(mime);
            curl_mime_name(part, g_form[i].name);
            if (g_form[i].is_file)
                curl_mime_filedata(part, g_form[i].value);
            else
                curl_mime_data(part, g_form[i].value, CURL_ZERO_TERMINATED);
        }
        if (mime) curl_easy_setopt(curl, CURLOPT_MIMEPOST, mime);
    } else if (upload) {
        struct stat ust;
        curl_easy_setopt(curl, CURLOPT_UPLOAD, 1L);
        curl_easy_setopt(curl, CURLOPT_READFUNCTION, NULL);
        curl_easy_setopt(curl, CURLOPT_READDATA, upload);
        if (fstat(fileno(upload), &ust) == 0)
            curl_easy_setopt(curl, CURLOPT_INFILESIZE_LARGE, (curl_off_t)ust.st_size);
    } else if (body) {
        /* POSTFIELDS with an explicit size sends the bytes as they are.
           A leading @ is just a byte here. */
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body);
        curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE_LARGE,
                         (curl_off_t)strlen(body));
    }
    if (!strcmp(method, "HEAD")) {
        curl_easy_setopt(curl, CURLOPT_NOBODY, 1L);
    } else if (strcmp(method, "GET") != 0 || body || form) {
        curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, method);
    }

    if (out_file) {
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_file);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, out_file);
    } else {
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_body);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &g_resp);
    }
    curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, write_header);
    curl_easy_setopt(curl, CURLOPT_HEADERDATA, &g_resp_headers);

    CURLcode rc = curl_easy_perform(curl);
    long code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
    g_status = (int)code;
    g_exit = (int)rc;

    curl_slist_free_all(headers);
    free(ct_line);
    if (mime) curl_mime_free(mime);
    UNLOCK();
    return rc;
}

static const char *do_req(const char *method, const char *url,
                          const char *body, const char *ctype, int form) {
    perform(method, url, body, ctype, form, NULL, 0, NULL);
    return buf_str(&g_resp);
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
    perform("HEAD", url, NULL, NULL, 0, NULL, 0, NULL);
    return whttp_status();
}

int whttp_download(const char *url, const char *save_path) {
    if (!url || !save_path) return 0;
    FILE *f = fopen(save_path, "wb");
    if (!f) {
        LOCK(); g_status = 0; g_exit = CURLE_WRITE_ERROR; UNLOCK();
        return 0;
    }
    CURLcode rc = perform("GET", url, NULL, NULL, 0, f, 0, NULL);
    if (fclose(f) != 0 && rc == CURLE_OK) rc = CURLE_WRITE_ERROR;
    LOCK(); g_exit = (int)rc; UNLOCK();
    return rc == CURLE_OK ? 1 : 0;
}

int whttp_download_resume(const char *url, const char *save_path) {
    if (!url || !save_path) return 0;
    struct stat st;
    curl_off_t have = (stat(save_path, &st) == 0 && st.st_size > 0)
                          ? (curl_off_t)st.st_size : 0;
    FILE *f = fopen(save_path, have > 0 ? "ab" : "wb");
    if (!f) {
        LOCK(); g_status = 0; g_exit = CURLE_WRITE_ERROR; UNLOCK();
        return 0;
    }
    CURLcode rc = perform("GET", url, NULL, NULL, 0, f, have, NULL);
    if (fclose(f) != 0 && rc == CURLE_OK) rc = CURLE_WRITE_ERROR;
    /* A server that ignores Range answers 200 with the whole body
       appended after the partial file. The correct content is the
       appended part, so shift it to the start. */
    if (rc == CURLE_OK && have > 0 && whttp_status() == 200) {
        FILE *in = fopen(save_path, "rb");
        if (in && fseek(in, (long)have, SEEK_SET) == 0) {
            char tmp[8192];
            size_t n;
            FILE *out = fopen(save_path, "r+b");
            if (out) {
                while ((n = fread(tmp, 1, sizeof tmp, in)) > 0)
                    if (fwrite(tmp, 1, n, out) != n) break;
                long end = ftell(out);
                fclose(out);
                if (end > 0 && truncate(save_path, end) != 0) rc = CURLE_WRITE_ERROR;
            }
        }
        if (in) fclose(in);
    }
    LOCK(); g_exit = (int)rc; UNLOCK();
    return rc == CURLE_OK ? 1 : 0;
}

static const char *send_file(const char *method, const char *url,
                             const char *path, const char *ctype) {
    FILE *f = path ? fopen(path, "rb") : NULL;
    if (!f) {
        LOCK(); g_status = 0; g_exit = CURLE_READ_ERROR; buf_reset(&g_resp); UNLOCK();
        return "";
    }
    perform(method, url, NULL, ctype, 0, NULL, 0, f);
    fclose(f);
    return buf_str(&g_resp);
}
const char *whttp_post_file(const char *url, const char *path, const char *ct) {
    return send_file("POST", url, path, ct);
}
const char *whttp_put_file(const char *url, const char *path, const char *ct) {
    return send_file("PUT", url, path, ct);
}
int whttp_body_len(void) { LOCK(); int v = (int)g_resp.len; UNLOCK(); return v; }
int whttp_body_byte(int index) {
    LOCK();
    int v = (index >= 0 && (size_t)index < g_resp.len)
                ? (unsigned char)g_resp.data[index] : -1;
    UNLOCK();
    return v;
}
int whttp_save_body(const char *path) {
    if (!path) return 0;
    LOCK();
    FILE *f = fopen(path, "wb");
    int ok = 0;
    if (f) {
        ok = fwrite(g_resp.data ? g_resp.data : "", 1, g_resp.len, f) == g_resp.len;
        if (fclose(f) != 0) ok = 0;
    }
    UNLOCK();
    return ok;
}

/* Async: one worker thread, results land in the shared response. */
static pthread_t g_async_thread;
static _Atomic int g_async_running = 0, g_async_done = 1;
static char *g_async_url = NULL;
static void *async_main(void *ud) {
    (void)ud;
    perform("GET", g_async_url, NULL, NULL, 0, NULL, 0, NULL);
    atomic_store(&g_async_done, 1);
    atomic_store(&g_async_running, 0);
    return NULL;
}
int whttp_get_async(const char *url) {
    if (!url || atomic_load(&g_async_running)) return 0;
    free(g_async_url);
    g_async_url = xstrdup(url);
    if (!g_async_url) return 0;
    atomic_store(&g_async_done, 0);
    atomic_store(&g_async_running, 1);
    if (pthread_create(&g_async_thread, NULL, async_main, NULL) != 0) {
        atomic_store(&g_async_running, 0);
        atomic_store(&g_async_done, 1);
        return 0;
    }
    return 1;
}
int whttp_async_done(void) { return atomic_load(&g_async_done); }
int whttp_async_wait(void) {
    if (atomic_load(&g_async_running) || !atomic_load(&g_async_done))
        pthread_join(g_async_thread, NULL);
    return whttp_status();
}

const char *whttp_resp_header(const char *name) {
    LOCK();
    free(g_hdr_val);
    g_hdr_val = NULL;
    if (!name || !name[0]) { UNLOCK(); return ""; }
    size_t nlen = strlen(name);
    const char *p = buf_str(&g_resp_headers);
    while (*p) {
        const char *eol = strchr(p, '\n');
        size_t llen = eol ? (size_t)(eol - p) : strlen(p);
        if (llen > nlen && strncasecmp(p, name, nlen) == 0 && p[nlen] == ':') {
            const char *v = p + nlen + 1;
            const char *end = p + llen;
            while (v < end && (*v == ' ' || *v == '\t')) v++;
            while (end > v && (end[-1] == '\r' || end[-1] == ' ' || end[-1] == '\t')) end--;
            free(g_hdr_val);
            g_hdr_val = malloc((size_t)(end - v) + 1);
            if (!g_hdr_val) { UNLOCK(); return ""; }
            memcpy(g_hdr_val, v, (size_t)(end - v));
            g_hdr_val[end - v] = '\0';
        }
        if (!eol) break;
        p = eol + 1;
    }
    const char *r = g_hdr_val ? g_hdr_val : "";
    UNLOCK();
    return r;
}
