[Русский](README.md)

# wind-http

An HTTP/HTTPS client for Wind, through C FFI and libcurl.

## Dependencies

Builds for Linux x86_64 with glibc:

- Wind 4.1.0 (`wind`, `wndpkg`), `bubblewrap`, `binutils`
- `gcc`, `make`, libcurl headers (the `libcurl4-openssl-dev` package on Debian and Ubuntu)

Check it with `make test`. The tests need `python3` for a local server. For the C tests alone, without Wind, run `make test-c`.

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
- `whttp_download`, `whttp_download_resume`, `whttp_status`
- `whttp_post_file`, `whttp_put_file`, `whttp_body_len`, `whttp_body_byte`
- `whttp_get_async`, `whttp_async_done`, `whttp_async_wait`
- Proxy auth and type, custom CA and client certificates, speed caps, transfer progress

Only the `http://` and `https://` schemes work, redirects included. Cookies live in process memory and go out with later requests.

Function reference: [DOCS.md](DOCS.md).

> [!NOTE]
> Experimental project. It may not work reliably.
