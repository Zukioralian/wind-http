[Русский](README.md)

# wind-http

An HTTP/HTTPS client for Wind, through C FFI and `curl`.

## Dependencies

Builds for Linux x86_64 with glibc:

- Wind 4.0.0 (`wind`, `wndpkg`), `bubblewrap`, `binutils`
- `gcc`, `make`, `curl`

Check it with `make test`. The tests need `python3` for a local server.

## Build

```sh
make check
```

`make` builds the package into `.build/package`. To use it in another project, run this from that project's directory:

```sh
wndpkg install --offline --local ../wind-http/.build/package
```

## Functions

- `whttp_get`, `whttp_post`, `whttp_put`, `whttp_patch`, `whttp_delete`, `whttp_head`
- `whttp_header`, `whttp_clear_headers`, `whttp_timeout`
- `whttp_download`, `whttp_status`

Function reference: [DOCS.md](DOCS.md).

> [!NOTE]
> Experimental project. It may not work reliably.
