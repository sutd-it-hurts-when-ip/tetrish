CC = gcc

SRC_ROOT = ./source/shell
SRC_DIR = $(SRC_ROOT)/system_programs
LIB_DIR = $(SRC_ROOT)/libs
INC_DIR = ./includes/shell
BIN_DIR = ./bin

LIB_SOURCES = $(wildcard $(LIB_DIR)/*.c)
SYSTEM_PROGRAM_SOURCES = $(wildcard $(SRC_DIR)/*.c)
SYSTEM_PROGRAM_BINS = $(SYSTEM_PROGRAM_SOURCES:$(SRC_DIR)/%.c=$(BIN_DIR)/%)
BUILTIN_DIR = $(SRC_ROOT)/builtins
BUILTIN_SOURCES = $(wildcard $(BUILTIN_DIR)/*.c)

# Compile every .c file directly under source/
# plus every .c file under source/libs/ and source/builtins/
# into tetrish.
MAIN_SOURCES = \
	$(wildcard $(SRC_ROOT)/*.c) \
	$(LIB_SOURCES) \
	$(BUILTIN_SOURCES)

MAIN_EXEC = tetrish

CFLAGS = -I$(INC_DIR) -Wall -Wextra

# Game / Tetrisu
GAME_SRC_ROOT = ./source/game
GAME_LIBTETRISBRAIN_DIR = $(GAME_SRC_ROOT)/libtetrisbrain
GAME_TETRISU_DIR = $(GAME_SRC_ROOT)/tetrisu
TETRISU_INC_DIR = ./includes/game/tetrisu
LIBTETRISBRAIN_INC_DIR = ./includes/game/libtetrisbrain

LIBTETRISBRAIN_SOURCES = $(wildcard $(GAME_LIBTETRISBRAIN_DIR)/*.c)
TETRISU_SOURCES = $(wildcard $(GAME_TETRISU_DIR)/*.c)
TETRISU_EXEC = $(BIN_DIR)/tetrisu

GAME_CFLAGS = -I$(TETRISU_INC_DIR) -I$(LIBTETRISBRAIN_INC_DIR) -Wall -Wextra

# ncurses is required for tetrisu input/render.
TETRISU_LIBS = -lncurses

# Game / Daemons
GAME_COMMON_DIR = $(GAME_SRC_ROOT)/common
GAME_DAEMON_INC_DIR = ./includes/game

GAME_COMMON_SOURCES = $(wildcard $(GAME_COMMON_DIR)/*.c)
TETRISD_SOURCES = $(GAME_SRC_ROOT)/tetrisd.c $(GAME_SRC_ROOT)/room_worker.c $(GAME_COMMON_SOURCES) $(LIBTETRISBRAIN_SOURCES)
TETRISLOGD_SOURCES = $(GAME_SRC_ROOT)/tetrislogd.c $(GAME_COMMON_SOURCES)
TETRISD_EXEC = $(BIN_DIR)/tetrisd
TETRISLOGD_EXEC = $(BIN_DIR)/tetrislogd

GAME_DAEMON_CFLAGS = -I$(GAME_DAEMON_INC_DIR) -I$(LIBTETRISBRAIN_INC_DIR) -Wall -Wextra

# ----------------------------------------------------------------------
# Test infrastructure
# ----------------------------------------------------------------------

TESTS_DIR = ./tests
UNIT_DIR = $(TESTS_DIR)/unit
INTEGRATION_DIR = $(TESTS_DIR)/integration
UNITY_DIR = $(TESTS_DIR)/unity
UNIT_BIN_DIR = $(UNIT_DIR)/bin

UNIT_SOURCES = $(wildcard $(UNIT_DIR)/test_*.c)
UNIT_BINS = $(UNIT_SOURCES:$(UNIT_DIR)/%.c=$(UNIT_BIN_DIR)/%)
GAME_UNIT_BIN = $(UNIT_BIN_DIR)/test_tetrisbrain

TEST_CFLAGS = -I$(INC_DIR) -I$(UNITY_DIR) -Wall -Wextra
GAME_TEST_CFLAGS = -I$(TETRISU_INC_DIR) -I$(LIBTETRISBRAIN_INC_DIR) -I$(UNITY_DIR) -Wall -Wextra

# ----------------------------------------------------------------------
# Build targets
# ----------------------------------------------------------------------

all: $(SYSTEM_PROGRAM_BINS) $(MAIN_EXEC) $(TETRISU_EXEC) $(TETRISD_EXEC) $(TETRISLOGD_EXEC)

$(BIN_DIR)/%: $(SRC_DIR)/%.c $(LIB_SOURCES)
	@mkdir -p $(BIN_DIR)
	$(CC) $(CFLAGS) $^ -o $@

$(MAIN_EXEC): $(MAIN_SOURCES)
	$(CC) $(CFLAGS) $^ -o $@

$(TETRISU_EXEC): $(LIBTETRISBRAIN_SOURCES) $(TETRISU_SOURCES)
	@mkdir -p $(BIN_DIR)
	$(CC) $(GAME_CFLAGS) $^ -o $@ $(TETRISU_LIBS)

$(TETRISD_EXEC): $(TETRISD_SOURCES)
	@mkdir -p $(BIN_DIR)
	$(CC) $(GAME_DAEMON_CFLAGS) $^ -o $@

$(TETRISLOGD_EXEC): $(TETRISLOGD_SOURCES)
	@mkdir -p $(BIN_DIR)
	$(CC) $(GAME_DAEMON_CFLAGS) $^ -o $@

# ----------------------------------------------------------------------
# Test targets
# ----------------------------------------------------------------------

$(UNIT_BIN_DIR)/test_%: $(UNIT_DIR)/test_%.c $(UNITY_DIR)/unity.c $(LIB_SOURCES)
	@mkdir -p $(UNIT_BIN_DIR)
	$(CC) $(TEST_CFLAGS) $^ $(EXTRA_SRC) -o $@

$(GAME_UNIT_BIN): $(UNIT_DIR)/test_tetrisbrain.c $(UNITY_DIR)/unity.c $(LIBTETRISBRAIN_SOURCES)
	@mkdir -p $(UNIT_BIN_DIR)
	$(CC) $(GAME_TEST_CFLAGS) $^ -o $@

unit: $(UNIT_BINS) $(GAME_UNIT_BIN)
	@echo "==> Running unit tests"
	@pass=0; fail=0; \
	for t in $(UNIT_BINS) $(GAME_UNIT_BIN); do \
	  echo "--- $$t ---"; \
	  if $$t; then pass=$$((pass+1)); else fail=$$((fail+1)); fi; \
	done; \
	echo ""; \
	echo "Unit tests: $$pass passed, $$fail failed"; \
	test $$fail -eq 0

integration: $(MAIN_EXEC) $(SYSTEM_PROGRAM_BINS)
	@echo "==> Running integration tests"
	@pass=0; fail=0; \
	for s in $(INTEGRATION_DIR)/*.sh; do \
	  [ -f "$$s" ] || continue; \
	  echo "--- $$s ---"; \
	  if bash $$s; then pass=$$((pass+1)); else fail=$$((fail+1)); fi; \
	done; \
	echo ""; \
	echo "Integration tests: $$pass passed, $$fail failed"; \
	test $$fail -eq 0

test: unit integration

ai-unit-tests:
	@if [ -z "$(MODULE)" ]; then \
	  echo "Usage: make ai-unit-tests MODULE=name"; \
	  echo "  Looks for includes/libs/name.h and source/libs/name.c"; \
	  echo "  Generates tests/unit/test_name.c"; \
	  exit 1; \
	fi
	@bash ./scripts/gen_unit_tests.sh $(MODULE)

clean:
	rm -f $(SYSTEM_PROGRAM_BINS) $(MAIN_EXEC) $(TETRISU_EXEC) $(TETRISD_EXEC) $(TETRISLOGD_EXEC)
	rm -rf $(UNIT_BIN_DIR)

.PHONY: all clean unit integration test ai-unit-tests