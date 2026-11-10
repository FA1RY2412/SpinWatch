CC ?= cc
BUILD ?= build/$(shell uname -s)-$(shell uname -m)
CFLAGS ?= -std=c11 -O0 -g -Wall -Wextra -Werror
CPPFLAGS = -I../firmware/App -I../firmware/Devices -I../firmware/Platform -Ifakes
HEADERS = $(wildcard ../firmware/App/*.h ../firmware/Devices/*.h ../firmware/Platform/*.h fakes/*.h fixtures/*.inc)
SOURCES = ../firmware/App/watch.c ../firmware/Devices/gyro_z.c
SUITES = test_limit_input test_watch test_gyro test_runtime test_capture test_episode_log test_sd_spi test_perf test_clock16 test_text_output test_tx_queue test_i2c_session test_priority_tx
.PHONY: test sanitize clean
test: $(SUITES:%=$(BUILD)/%)
	@set -e; for suite in $(SUITES); do "$(abspath $(BUILD))/$$suite"; done
$(BUILD):
	mkdir -p "$@"
$(BUILD)/test_runtime: test_runtime.c $(SOURCES) ../firmware/Platform/runtime.c ../firmware/Platform/perf.c ../firmware/Platform/text_output.c ../firmware/App/episode_log.c fakes/lab3_board.c $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(filter %.c,$^) -o "$@"
$(BUILD)/test_limit_input: test_limit_input.c ../firmware/Platform/limit_input.c $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(filter %.c,$^) -o "$@"
$(BUILD)/test_priority_tx: test_priority_tx.c ../firmware/Platform/priority_tx.c $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(filter %.c,$^) -o "$@"
$(BUILD)/test_i2c_session: test_i2c_session.c ../firmware/Devices/i2c_session.c $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(filter %.c,$^) -o "$@"
$(BUILD)/test_tx_queue: test_tx_queue.c ../firmware/Platform/tx_queue.c $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(filter %.c,$^) -o "$@"
$(BUILD)/test_text_output: test_text_output.c ../firmware/Platform/text_output.c $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(filter %.c,$^) -o "$@"
$(BUILD)/test_episode_log: test_episode_log.c ../firmware/App/episode_log.c $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(filter %.c,$^) -o "$@"
$(BUILD)/test_sd_spi: test_sd_spi.c ../firmware/Devices/sd_spi.c $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(filter %.c,$^) -o "$@"
$(BUILD)/test_perf: test_perf.c ../firmware/Platform/perf.c $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(filter %.c,$^) -o "$@"
$(BUILD)/%: %.c $(SOURCES) $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(filter %.c,$^) -o "$@"
sanitize:
	$(MAKE) test BUILD=$(BUILD)/sanitize CFLAGS='-std=c11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-omit-frame-pointer'
clean:
	rm -rf build
