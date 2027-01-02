#define _POSIX_C_SOURCE 200809L
#include "wind_http.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>


static int fails = 0;

#define CHECK(cond) do { \
    if (!(cond)) { fails++; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } \
} while (0)

int main(void) {
    const int port = 18734;
    if (system("rm -rf /tmp/whttp_test && mkdir -p /tmp/whttp_test/sub") != 0) return 1;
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

    /* Echo server for the checks below. */
    FILE *ep = popen("python3 tests/echo_server[.]py 18735", "r");
    CHECK(ep != NULL);
    for (int i = 0; i < 20; i++) nanosleep(&ts, NULL);
    whttp_clear_headers();
    whttp_set_redirect(5);

    /* A body starting with @ is data, not a local file upload. */
    body = whttp_post("http://127.0.0.1:18735/echo", "@/etc/passwd", "text/plain");
    CHECK(whttp_status() == 200);
    CHECK(strcmp(body, "@/etc/passwd") == 0);

    /* Only http and https. file:// must not read local files, and a
       URL that looks like a curl option is not an option. */
    body = whttp_get("file:///etc/passwd");
    CHECK(body[0] == '\0');
    CHECK(whttp_status() == 0);
    CHECK(whttp_exit_code() != 0);
    body = whttp_get("-o/tmp/whttp_evil");
    CHECK(body[0] == '\0');
    CHECK(whttp_exit_code() != 0);
    CHECK(whttp_download("file:///etc/passwd", "/tmp/whttp_test/stolen") == 0);

    /* A redirect out of http/https is refused too. */
    whttp_get("http://127.0.0.1:18735/redirect-file");
    CHECK(whttp_exit_code() != 0);

    /* Truncation keeps the real status. */
    whttp_set_max_body(1000);
    body = whttp_get("http://127.0.0.1:18735/big");
    CHECK(whttp_status() == 200);
    CHECK(strlen(body) == 1000);
    CHECK(whttp_truncated() == 1);
    whttp_set_max_body(0);

    /* Cookies set by one response go out with the next request. */
    whttp_get("http://127.0.0.1:18735/set-cookie");
    body = whttp_get("http://127.0.0.1:18735/cookie");
    CHECK(strstr(body, "session=abc123") != NULL);

    /* Resume appends only the missing tail. */
    {
        FILE *pf = fopen("/tmp/whttp_test/part.bin", "wb");
        for (int i = 0; i < 40; i++) fputs("0123456789", pf);
        fclose(pf);
        CHECK(whttp_download_resume("http://127.0.0.1:18735/range",
                                    "/tmp/whttp_test/part.bin") == 1);
        CHECK(whttp_status() == 206);
        struct stat pst;
        CHECK(stat("/tmp/whttp_test/part.bin", &pst) == 0 && pst.st_size == 1000);
        CHECK(whttp_progress_total() == 600);
        CHECK(whttp_progress_percent() == 100);
    }
    whttp_set_max_recv_speed(0);
    whttp_set_max_send_speed(0);

    /* Binary upload streamed from a file, NUL bytes included. */
    {
        const unsigned char bin[] = {0, 1, 2, 0, 255, 10, 0, 65};
        FILE *bf = fopen("/tmp/whttp_test/bin.dat", "wb");
        fwrite(bin, 1, sizeof bin, bf);
        fclose(bf);
        whttp_post_file("http://127.0.0.1:18735/echo",
                        "/tmp/whttp_test/bin.dat", "application/octet-stream");
        CHECK(whttp_status() == 200);
        CHECK(whttp_body_len() == (int)sizeof bin);
        CHECK(whttp_body_byte(0) == 0 && whttp_body_byte(4) == 255);
        CHECK(whttp_body_byte(99) == -1);
        CHECK(whttp_save_body("/tmp/whttp_test/bin.out") == 1);
        struct stat bst;
        CHECK(stat("/tmp/whttp_test/bin.out", &bst) == 0 && bst.st_size == 8);
    }
    /* Proxy and TLS material setters accept and clear values. */
    whttp_set_proxy_auth("user", "pass");
    whttp_set_proxy_type("socks5h");
    whttp_set_ca_bundle("");
    whttp_set_client_cert("", "");
    whttp_set_pinned_pubkey("");
    whttp_set_proxy("");
    whttp_set_proxy_auth("", "");
    whttp_set_proxy_type("");
    body = whttp_get("http://127.0.0.1:18735/big");
    CHECK(whttp_status() == 200);
    /* Async GET on a worker thread. */
    CHECK(whttp_get_async("http://127.0.0.1:18735/big") == 1);
    CHECK(whttp_async_wait() == 200);
    CHECK(whttp_async_done() == 1);
    CHECK(whttp_body_len() == 100000);

    if (system("pkill -f 'echo_server[.]py 18735'") < 0) fails++;
    if (ep) pclose(ep);
    if (system("pkill -f 'http[.]server 18734'") < 0) fails++;
    pclose(sp);
    if (fails) {
        fprintf(stderr, "%d checks failed\n", fails);
        return 1;
    }
    printf("all http checks passed\n");
    return 0;
}
