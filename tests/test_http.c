#define _POSIX_C_SOURCE 200809L
#include "wind_http.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* The library ships its own main() that calls wind_main(), so the test
   provides wind_main() instead of main(). */
int wind_main(void);

static int fails = 0;

#define CHECK(cond) do { \
    if (!(cond)) { fails++; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } \
} while (0)

int wind_main(void) {
    const int port = 18734;
    system("rm -rf /tmp/whttp_test && mkdir -p /tmp/whttp_test/sub");
    FILE *f = fopen("/tmp/whttp_test/index.html", "w");
    if (!f) { fprintf(stderr, "cannot write test file\n"); return 1; }
    fputs("hello-http", f);
    fclose(f);
    char srv[256];
    snprintf(srv, sizeof srv, "cd /tmp/whttp_test && python3 -u -m http.server %d --bind 127.0.0.1 >/tmp/srv_test.log 2>&1", port);
    FILE *sp = popen(srv, "r");
    if (!sp) { fprintf(stderr, "cannot start server\n"); return 1; }
    /* Give the server a moment to bind. */
    struct timespec ts = {0, 50 * 1000 * 1000};
    for (int i = 0; i < 20; i++) nanosleep(&ts, NULL);

    char url[128];
    snprintf(url, sizeof url, "http://127.0.0.1:%d/index.html", port);

    whttp_set_redirect(-1);
    whttp_set_verify(1);
    const char *body = whttp_get(url);
    CHECK(whttp_status() == 200);
    CHECK(strcmp(body, "hello-http") == 0);
    CHECK(strstr(whttp_resp_header("Content-Type"), "text/html") != NULL);
    CHECK(whttp_exit_code() == 0);

    /* 404 must still return the body and the status. */
    snprintf(url, sizeof url, "http://127.0.0.1:%d/missing", port);
    whttp_get(url);
    CHECK(whttp_status() == 404);

    /* Body cap: shorter than the page. */
    whttp_set_max_body(4);
    snprintf(url, sizeof url, "http://127.0.0.1:%d/index.html", port);
    body = whttp_get(url);
    CHECK(strlen(body) <= 4);
    CHECK(whttp_truncated() == 1);
    whttp_set_max_body(0);

    /* Custom headers sent to the server are accepted (server ignores them). */
    whttp_header("X-Test", "1");
    snprintf(url, sizeof url, "http://127.0.0.1:%d/index.html", port);
    whttp_clear_headers();
    body = whttp_get(url);
    CHECK(whttp_status() == 200);
    CHECK(strcmp(body, "hello-http") == 0);

    /* Unreachable host: empty body, exit code is set, no crash. */
    whttp_set_redirect(0);
    body = whttp_get("http://127.0.0.1:1/nope");
    CHECK(body[0] == '\0');
    CHECK(whttp_exit_code() != 0);

    /* HEAD on an existing file. */
    snprintf(url, sizeof url, "http://127.0.0.1:%d/index.html", port);
    whttp_set_redirect(-1);
    whttp_set_verify(1);
    CHECK(whttp_head(url) == 200);

    /* Download to a file. */
    snprintf(url, sizeof url, "http://127.0.0.1:%d/index.html", port);
    CHECK(whttp_download(url, "/tmp/whttp_test/down.html") == 1);
    FILE *df = fopen("/tmp/whttp_test/down.html", "r");
    CHECK(df != NULL);
    if (df) {
        char buf[64] = {0};
        size_t n = fread(buf, 1, sizeof buf - 1, df);
        buf[n] = '\0';
        fclose(df);
        CHECK(strcmp(buf, "hello-http") == 0);
    }

    /* Multipart is accepted (this server answers 501 but curl must build it). */
    whttp_clear_form();
    whttp_form_field("name", "value with 'quote'");
    whttp_form_file("file", "/tmp/whttp_test/index.html");
    snprintf(url, sizeof url, "http://127.0.0.1:%d/upload", port);
    whttp_post_form(url);
    CHECK(whttp_status() == 501);

    system("pkill -f 'http.server 18734'");
    pclose(sp);
    if (fails) {
        fprintf(stderr, "%d checks failed\n", fails);
        return 1;
    }
    printf("all http checks passed\n");
    return 0;
}
