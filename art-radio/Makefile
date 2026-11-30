CFLAGS ?= -std=c99 -O2 -Wall -Wextra -Werror -Wno-unused-parameter -Wno-unused-function
.PHONY: test
test_radio: cover_radio.c cover_codec.c test_radio.c cover_radio.h cover_codec.h
	$(CC) $(CFLAGS) cover_radio.c cover_codec.c test_radio.c -o $@ -lm
test: test_radio
	./test_radio synthetic-cover.jpg

UPSTREAM := $(firstword $(wildcard harmony-ng-*/payload/source))
test_session: cover_radio.c cover_codec.c cover_rf_bridge.c cover_session.c cover_provider.c cover_display.c test_session.c cover_session.h cover_provider.h cover_rf_bridge.h
	$(CC) $(CFLAGS) -I$(UPSTREAM) cover_radio.c cover_codec.c cover_rf_bridge.c cover_session.c cover_provider.c cover_display.c test_session.c -o $@ -lm
.PHONY: integration
integration: test test_session
	./test_session synthetic-cover.jpg
