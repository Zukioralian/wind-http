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
- `whttp_set_verify(on)` - проверка TLS-сертификата (`1` включена, это значение по умолчанию; `0` отключает).
- `whttp_set_redirect(n)` - редиректы: `-1` выключить, `0` оставить по умолчанию (5), больше нуля - предел переходов.
- `whttp_set_proxy(url)` - прокси для запросов, пустая строка убирает его.
- `whttp_set_max_body(bytes)` - предел размера тела ответа; `0` оставляет встроенный буфер. Если тело не влезло, `whttp_truncated()` вернёт `1`.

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
- `whttp_exit_code() -> int` - код выхода curl (0 при успехе, иначе причина: нет сети, TLS, таймаут).
- `whttp_truncated() -> int` - тело ответа обрезано из-за `whttp_set_max_body` или размера буфера.

## Отправка файлов и форм

`multipart/form-data` собирается из полей и файлов, затем отправляется одним запросом.

```wind
http.whttp_clear_form()
http.whttp_form_field("chat_id", "42")
http.whttp_form_field("caption", "отчёт")
http.whttp_form_file("document", "/tmp/report.pdf")
str.body = http.whttp_post_form("https://example.com/upload")
```

- `whttp_clear_form()` - очистить накопленные поля.
- `whttp_form_field(name, value)` - добавить текстовое поле.
- `whttp_form_file(name, path)` - добавить файл с диска.
- `whttp_post_form(url) -> str`, `whttp_put_form(url) -> str` - отправить форму.

Заголовки, прокси и TLS-настройки действуют на формы так же, как на обычные запросы.

## Ошибки

Тело неудачного запроса пустое, статус `0`, `whttp_exit_code()` возвращает код curl. Проверяйте статус после каждого запроса, если ответ важен.

## Тесты

`make test` поднимает локальный `python3 -m http.server` на `127.0.0.1` и проверяет GET, 404, обрезку тела, HEAD, скачивание и отправку multipart.
