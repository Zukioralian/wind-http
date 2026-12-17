# Документация wind-http

Подключение в `.wnd`:

```wind
c.import <wind_http>
```

## Настройки и заголовки

- `whttp_timeout(seconds)` - таймаут запроса в секундах (по умолчанию `30`).
- `whttp_header(key, value)` - добавить HTTP-заголовок к последующим запросам.
- `whttp_clear_headers()` - очистить все добавленные заголовки.
- `whttp_basic_auth(user, pass)` - добавить заголовок Basic-авторизации.
- `whttp_bearer(token)` - добавить заголовок Bearer-авторизации.

## Запросы

- `whttp_get(url) -> str` - GET-запрос, возвращает тело ответа.
- `whttp_post(url, body, content_type) -> str` - POST-запрос.
- `whttp_put(url, body, content_type) -> str` - PUT-запрос.
- `whttp_patch(url, body, content_type) -> str` - PATCH-запрос.
- `whttp_delete(url) -> str` - DELETE-запрос.
- `whttp_head(url) -> int` - HEAD-запрос, возвращает HTTP-статус.
- `whttp_download(url, save_path) -> int` - скачать файл на диск (`1` при успехе, `0` при ошибке).
- `whttp_status() -> int` - HTTP-статус последнего запроса.
- `whttp_resp_header(name) -> str` - получить значение заголовка ответа по имени (без учёта регистра).
