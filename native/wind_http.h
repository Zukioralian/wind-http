#ifndef WIND_HTTP_H
#define WIND_HTTP_H

void        whttp_timeout(int seconds);
void        whttp_header(const char *key, const char *value);
void        whttp_clear_headers(void);
void        whttp_basic_auth(const char *user, const char *pass);
void        whttp_bearer(const char *token);

const char *whttp_get(const char *url);
const char *whttp_post(const char *url, const char *body, const char *content_type);
const char *whttp_put(const char *url, const char *body, const char *content_type);
const char *whttp_patch(const char *url, const char *body, const char *content_type);
const char *whttp_delete(const char *url);
int         whttp_head(const char *url);
int         whttp_download(const char *url, const char *save_path);
int         whttp_status(void);
const char *whttp_resp_header(const char *name);

#endif
