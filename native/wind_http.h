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
/* Cap the response body in bytes; 0 keeps the internal buffer size. */
void        whttp_set_max_body(int bytes);

const char *whttp_get(const char *url);
const char *whttp_post(const char *url, const char *body, const char *content_type);
const char *whttp_put(const char *url, const char *body, const char *content_type);
const char *whttp_patch(const char *url, const char *body, const char *content_type);
const char *whttp_delete(const char *url);
int         whttp_head(const char *url);
int         whttp_download(const char *url, const char *save_path);

/* multipart/form-data: collect fields and files, then submit. */
void        whttp_clear_form(void);
void        whttp_form_field(const char *name, const char *value);
void        whttp_form_file(const char *name, const char *path);
const char *whttp_post_form(const char *url);
const char *whttp_put_form(const char *url);

int         whttp_status(void);
int         whttp_exit_code(void);
int         whttp_truncated(void);
const char *whttp_resp_header(const char *name);

#endif
