WIND ?= $(if $(wildcard ../bin/wind),../bin/wind,wind)
WNDPKG ?= $(if $(wildcard ../bin/wndpkg),../bin/wndpkg,wndpkg)
CFLAGS ?= -O2 -Wall -Wextra
CURL_CFLAGS ?= $(shell pkg-config --cflags libcurl 2>/dev/null)
CURL_LIBS ?= $(shell pkg-config --libs libcurl 2>/dev/null || echo -lcurl)

.PHONY: all package check clean test test-c
all: package

package: .build/package/wind.toml

.build/package/wind.toml: bindings/wind.toml.in .build/libwind_http.a native/wind_http.h
	mkdir -p .build/package/include .build/package/lib
	cp native/wind_http.h .build/package/include/
	cp .build/libwind_http.a .build/package/lib/
	sed "s/@SHA256@/$$(sha256sum .build/libwind_http.a | cut -d' ' -f1)/" $< > $@

wind.lock: .build/package/wind.toml
	@mkdir -p .build/env
	# Keep wndpkg from resolving the previous lock in the parent project.
	@touch .build/env/wind.toml
	@rm -f .build/env/wind.lock
	cd .build/env && $(if $(findstring /,$(WNDPKG)),$(abspath $(WNDPKG)),$(WNDPKG)) install --offline --local ../package
	mv .build/env/wind.lock $@

check: wind.lock
	$(WIND) check check.wnd

.build/libwind_http.a: .build/wind_http.o
	$(AR) rcs $@ $^

.build/wind_http.o: native/wind_http.c native/wind_http.h
	@mkdir -p .build
	$(CC) $(CFLAGS) $(CURL_CFLAGS) -c $< -o $@

.build/test_http: tests/test_http.c .build/libwind_http.a
	$(CC) $(CFLAGS) -Inative $< .build/libwind_http.a $(CURL_LIBS) -o $@

# C tests only, no Wind toolchain needed.
test-c: .build/test_http
	./.build/test_http

test: wind.lock .build/test_http
	$(WIND) run check.wnd
	./.build/test_http

clean:
	rm -rf .build wind.lock wind.lock.guard
