CC ?= gcc
AR ?= ar
CPPFLAGS := -Iinclude
CFLAGS ?= -std=c11 -Wall -Wextra -Werror -pedantic -g -O0
GTK_CFLAGS := $(shell pkg-config --cflags gtk+-3.0)
GTK_LIBS := $(shell pkg-config --libs gtk+-3.0)

BUILD := build
LIB := $(BUILD)/libbia.a
APP := $(BUILD)/d_calc
CORE_SRCS := src/bia_errors.c src/bia_scenario.c src/bia_engine.c \
             src/bia_comparator.c src/bia_io.c
CORE_OBJS := $(CORE_SRCS:src/%.c=$(BUILD)/%.o)
TESTS := test_bia_engine test_bia_io

SAN_FLAGS := -std=c11 -Wall -Wextra -Werror -pedantic \
             -fsanitize=address,undefined -fno-omit-frame-pointer -g -O1
VALGRIND_FLAGS := -std=c11 -Wall -Wextra -Werror -pedantic -g -O0

.PHONY: all app run test test-asan test-valgrind test-mem clean dirs
.DELETE_ON_ERROR:

all: $(APP)

dirs:
	mkdir -p $(BUILD)

$(LIB): $(CORE_OBJS)
	$(AR) rcs $@ $^

# GTK/Cairo entra somente aqui: o core e os testes nao dependem dele.
$(APP): src/main.c src/bia_ui.c src/bia_curve_chart.c $(LIB) | dirs
	$(CC) $(CPPFLAGS) $(CFLAGS) $(GTK_CFLAGS) src/main.c src/bia_ui.c \
		src/bia_curve_chart.c $(LIB) $(GTK_LIBS) -lm -o $@

app: $(APP)

run: $(APP)
	./$(APP)

$(BUILD)/%.o: src/%.c | dirs
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/%: tests/%.c $(LIB) | dirs
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(LIB) -lm -o $@

test: $(TESTS:%=$(BUILD)/%)
	@for t in $(TESTS); do ./$(BUILD)/$$t || exit 1; done

# ASan e Valgrind sao incompativeis no mesmo binario: compilacoes separadas.
$(BUILD)/%_asan: tests/%.c $(CORE_SRCS) | dirs
	$(CC) $(CPPFLAGS) $(SAN_FLAGS) $^ -lm -o $@

$(BUILD)/%_valgrind: tests/%.c $(CORE_SRCS) | dirs
	$(CC) $(CPPFLAGS) $(VALGRIND_FLAGS) $^ -lm -o $@

test-asan: $(TESTS:%=$(BUILD)/%_asan)
	@for t in $(TESTS); do \
		ASAN_OPTIONS=detect_leaks=1 ./$(BUILD)/$${t}_asan || exit 1; \
	done

test-valgrind: $(TESTS:%=$(BUILD)/%_valgrind)
	@for t in $(TESTS); do \
		valgrind --leak-check=full --show-leak-kinds=all \
			--track-origins=yes --error-exitcode=1 \
			./$(BUILD)/$${t}_valgrind || exit 1; \
	done

test-mem: test-asan test-valgrind

clean:
	rm -rf $(BUILD)
