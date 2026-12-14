CFLAGS ?= -O2 -Wall -Wextra

.PHONY: all clean
all: .build/libwind_http.a

.build/libwind_http.a: .build/wind_http.o
	$(AR) rcs $@ $^

.build/wind_http.o: native/wind_http.c native/wind_http.h
	@mkdir -p .build
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -rf .build
