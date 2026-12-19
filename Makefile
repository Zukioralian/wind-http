CFLAGS ?= -O2 -Wall -Wextra

.PHONY: all test clean
all: .build/libwind_http.a

.build/libwind_http.a: .build/wind_http.o
	$(AR) rcs $@ $^

.build/wind_http.o: native/wind_http.c native/wind_http.h
	@mkdir -p .build
	$(CC) $(CFLAGS) -c $< -o $@

.build/test_http: tests/test_http.c .build/libwind_http.a
	$(CC) $(CFLAGS) -Inative $< .build/libwind_http.a -o $@

test: .build/test_http
	./.build/test_http

clean:
	rm -rf .build
