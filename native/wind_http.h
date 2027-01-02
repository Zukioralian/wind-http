#ifndef WIND_HTTP_H
#define WIND_HTTP_H

void        whttp_timeout(int seconds);
void        whttp_header(const char *key, const char *value);
void        whttp_clear_headers(void);
void        whttp_basic_auth(const char *user, const char *pass);
void        whttp_bearer(const char *token);

/* TLS certificate check, on by default. */
void        whttp_set_verify(int on);
/* Redirects: -1 disables, 0 keeps the default (5), > 0 sets the limit. */
void        whttp_set_redirect(int max_redirs);
void        whttp_set_proxy(const char *url);
/* Cap the response body in bytes; 0 keeps the 64 MiB default. */
void        whttp_set_max_body(int bytes);

const char *whttp_get(const char *url);
const char *whttp_post(const char *url, const char *body, const char *content_type);
const char *whttp_put(const char *url, const char *body, const char *content_type);
const char *whttp_patch(const char *url, const char *body, const char *content_type);
const char *whttp_delete(const char *url);
int         whttp_head(const char *url);
int         whttp_download(const char *url, const char *save_path);
/* Resume: appends to an existing file with a Range request. */
int         whttp_download_resume(const char *url, const char *save_path);
/* Speed caps in bytes per second, 0 means no cap. */
void        whttp_set_max_recv_speed(int bytes_per_sec);
void        whttp_set_max_send_speed(int bytes_per_sec);
/* Progress of the current or last transfer. Safe to poll while an
   async request runs. Percent is -1 while the total is unknown. */
int         whttp_progress_percent(void);
int         whttp_progress_downloaded(void);
int         whttp_progress_total(void);

/* multipart/form-data: collect fields and files, then submit. */
void        whttp_clear_form(void);
void        whttp_form_field(const char *name, const char *value);
void        whttp_form_file(const char *name, const char *path);
const char *whttp_post_form(const char *url);
const char *whttp_put_form(const char *url);

/* Binary bodies: upload a file as the raw request body, streamed.
   Read a binary response with whttp_body_len and whttp_body_byte,
   or write it to a file with whttp_save_body. */
const char *whttp_post_file(const char *url, const char *path, const char *content_type);
const char *whttp_put_file(const char *url, const char *path, const char *content_type);
int         whttp_body_len(void);
int         whttp_body_byte(int index);
int         whttp_save_body(const char *path);

/* Proxy auth and type (http, https, socks5, socks5h), TLS material. */
void        whttp_set_proxy_auth(const char *user, const char *pass);
void        whttp_set_proxy_type(const char *type);
void        whttp_set_ca_bundle(const char *path);
void        whttp_set_client_cert(const char *cert_path, const char *key_path);
void        whttp_set_pinned_pubkey(const char *sha256_base64);

/* One async GET at a time on a worker thread. Poll done and progress,
   then wait and read the body like a normal request. */
int         whttp_get_async(const char *url);
int         whttp_async_done(void);
int         whttp_async_wait(void);

int         whttp_status(void);
int         whttp_exit_code(void);
int         whttp_truncated(void);
const char *whttp_resp_header(const char *name);

#endif
