# wind-http

HTTP/HTTPS-клиент для языка Wind через C-FFI и `curl`.

## Зависимости

- `wind`, `gcc`, `make`, `curl`

## Сборка

```sh
make
```

## Функции

- `whttp_get`, `whttp_post`, `whttp_put`, `whttp_patch`, `whttp_delete`, `whttp_head`
- `whttp_header`, `whttp_clear_headers`, `whttp_timeout`
- `whttp_download`, `whttp_status`

Подробное описание функций: [DOCS.md](DOCS.md).

> [!NOTE]
> Экспериментальный проект, может работать не стабильно.
> created by gemini
