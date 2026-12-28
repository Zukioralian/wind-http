[English](README.en.md)

# wind-http

HTTP/HTTPS-клиент для языка Wind через C-FFI и `curl`.

## Зависимости

Сборка для Linux x86_64 с glibc:

- Wind 4.0.0 (`wind`, `wndpkg`), `bubblewrap`, `binutils`
- `gcc`, `make`, `curl`

Проверка: `make test` (нужен `python3` для локального сервера).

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
- `whttp_download`, `whttp_status`

Подробное описание функций: [DOCS.md](DOCS.md).

> [!NOTE]
> Экспериментальный проект, может работать не стабильно.
