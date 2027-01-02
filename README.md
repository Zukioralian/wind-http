[English](README.en.md)

# wind-http

HTTP/HTTPS-клиент для языка Wind через C-FFI и libcurl.

## Зависимости

Сборка для Linux x86_64 с glibc:

- Wind 4.1.0 (`wind`, `wndpkg`), `bubblewrap`, `binutils`
- `gcc`, `make`, заголовки libcurl (в Debian и Ubuntu пакет `libcurl4-openssl-dev`)

Проверка: `make test` (нужен `python3` для локального сервера). Только C-тесты, без Wind: `make test-c`.

## Сборка

```sh
make check
```

`make` собирает пакет в `.build/package`. Чтобы подключить его к другому проекту, выполни из каталога того проекта:

```sh
wndpkg install --offline --local ../wind-http/.build/package
```

## Функции

- `whttp_get`, `whttp_post`, `whttp_put`, `whttp_patch`, `whttp_delete`, `whttp_head`
- `whttp_header`, `whttp_clear_headers`, `whttp_timeout`
- `whttp_download`, `whttp_download_resume`, `whttp_status`
- `whttp_post_file`, `whttp_put_file`, `whttp_body_len`, `whttp_body_byte`
- `whttp_get_async`, `whttp_async_done`, `whttp_async_wait`
- Прокси с авторизацией и типом, свои CA и клиентские сертификаты, пределы скорости, прогресс передачи

Работают только схемы `http://` и `https://`, в том числе после редиректов. Куки хранятся в памяти процесса и уходят со следующими запросами.

Подробное описание функций: [DOCS.md](DOCS.md).

> [!NOTE]
> Экспериментальный проект, может работать не стабильно.
