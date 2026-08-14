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

# Game / Shared
GAME_SRC_ROOT = ./source/game
GAME_INC_ROOT = ./includes/game

GAME_LIBHTTTP_DIR = $(GAME_SRC_ROOT)/libhtttp
GAME_LIBTETRISBRAIN_DIR = $(GAME_SRC_ROOT)/libtetrisbrain
GAME_LIBTETRISSH_DIR = $(GAME_SRC_ROOT)/libtetrissh
GAME_TETRISU_DIR = $(GAME_SRC_ROOT)/tetrisu

LIBHTTTP_INC_DIR = $(GAME_INC_ROOT)/libhtttp
LIBTETRISBRAIN_INC_DIR = $(GAME_INC_ROOT)/libtetrisbrain
LIBTETRISSH_INC_DIR = $(GAME_INC_ROOT)/libtetrissh
TETRISU_INC_DIR = $(GAME_INC_ROOT)/tetrisu

LIBHTTTP_SOURCES = $(wildcard $(GAME_LIBHTTTP_DIR)/*.c)
LIBTETRISBRAIN_SOURCES = $(wildcard $(GAME_LIBTETRISBRAIN_DIR)/*.c)
LIBTETRISSH_SOURCES = $(wildcard $(GAME_LIBTETRISSH_DIR)/*.c)

# Every game binary resolves headers the same way. The bare game include root also lets the
# vendored PA2 common.c resolve its own '#include "libs/common.h"' without being modified.
GAME_INC_FLAGS = \
	-I$(GAME_INC_ROOT) \
	-I$(LIBHTTTP_INC_DIR) \
	-I$(LIBTETRISBRAIN_INC_DIR) \
	-I$(LIBTETRISSH_INC_DIR)

# accept4 and other GNU extensions the daemons rely on. compile_flags.txt already assumes this,
# so defining it here keeps the real build and the editor tooling in agreement.
GAME_DEFINES = -D_GNU_SOURCE

# libtetrissh performs the certificate handshake and session cipher through OpenSSL.
CRYPTO_LIBS = -lcrypto

# Game / Tetrisu
# project_dir resolves the CA certificate path, so the client can be started from any directory.
TETRISU_SOURCES = $(wildcard $(GAME_TETRISU_DIR)/*.c) $(GAME_SRC_ROOT)/common/project_dir.c
TETRISU_EXEC = $(BIN_DIR)/tetrisu

GAME_CFLAGS = $(GAME_INC_FLAGS) $(GAME_DEFINES) -I$(TETRISU_INC_DIR) -Wall -Wextra

# ncurses is required for tetrisu input/render.
TETRISU_LIBS = -lncurses

# Game / Daemons
GAME_COMMON_DIR = $(GAME_SRC_ROOT)/common

GAME_COMMON_SOURCES = $(wildcard $(GAME_COMMON_DIR)/*.c)
TETRISD_SOURCES = $(GAME_SRC_ROOT)/tetrisd.c $(GAME_SRC_ROOT)/room_worker.c $(GAME_SRC_ROOT)/dispatch.c $(GAME_COMMON_SOURCES) $(LIBTETRISBRAIN_SOURCES) $(LIBTETRISSH_SOURCES) $(LIBHTTTP_SOURCES)
TETRISLOGD_SOURCES = $(GAME_SRC_ROOT)/tetrislogd.c $(GAME_COMMON_SOURCES)
TETRISD_EXEC = $(BIN_DIR)/tetrisd
TETRISLOGD_EXEC = $(BIN_DIR)/tetrislogd

GAME_DAEMON_CFLAGS = $(GAME_INC_FLAGS) $(GAME_DEFINES) -Wall -Wextra

# ----------------------------------------------------------------------
# Test infrastructure
# ----------------------------------------------------------------------

TESTS_DIR = ./tests
UNIT_DIR = $(TESTS_DIR)/unit
INTEGRATION_DIR = $(TESTS_DIR)/integration
UNITY_DIR = $(TESTS_DIR)/unity
UNIT_BIN_DIR = $(UNIT_DIR)/bin

UNIT_SOURCES = $(wildcard $(UNIT_DIR)/test_*.c)

# Game tests need the game include paths and their own sources, so they get explicit rules below.
TETRISBRAIN_UNIT_BIN = $(UNIT_BIN_DIR)/test_tetrisbrain
HTTTP_UNIT_BIN = $(UNIT_BIN_DIR)/test_htttp
GAME_UNIT_BINS = $(TETRISBRAIN_UNIT_BIN) $(HTTTP_UNIT_BIN)

# Everything else is a shell test and builds from the generic pattern rule. Filtering keeps game
# tests from being built and run twice.
UNIT_BINS = $(filter-out $(GAME_UNIT_BINS),$(UNIT_SOURCES:$(UNIT_DIR)/%.c=$(UNIT_BIN_DIR)/%))

TEST_CFLAGS = -I$(INC_DIR) -I$(UNITY_DIR) -Wall -Wextra
GAME_TEST_CFLAGS = $(GAME_INC_FLAGS) $(GAME_DEFINES) -I$(TETRISU_INC_DIR) -I$(UNITY_DIR) -Wall -Wextra

# ----------------------------------------------------------------------
# Build targets
# ----------------------------------------------------------------------

all: $(SYSTEM_PROGRAM_BINS) $(MAIN_EXEC) $(TETRISU_EXEC) $(TETRISD_EXEC) $(TETRISLOGD_EXEC)

$(BIN_DIR)/%: $(SRC_DIR)/%.c $(LIB_SOURCES)
	@mkdir -p $(BIN_DIR)
	$(CC) $(CFLAGS) $^ -o $@

$(MAIN_EXEC): $(MAIN_SOURCES)
	$(CC) $(CFLAGS) $^ -o $@

$(TETRISU_EXEC): $(LIBTETRISBRAIN_SOURCES) $(LIBTETRISSH_SOURCES) $(LIBHTTTP_SOURCES) $(TETRISU_SOURCES)
	@mkdir -p $(BIN_DIR)
	$(CC) $(GAME_CFLAGS) $^ -o $@ $(TETRISU_LIBS) $(CRYPTO_LIBS)

$(TETRISD_EXEC): $(TETRISD_SOURCES)
	@mkdir -p $(BIN_DIR)
	$(CC) $(GAME_DAEMON_CFLAGS) $^ -o $@ $(CRYPTO_LIBS)

$(TETRISLOGD_EXEC): $(TETRISLOGD_SOURCES)
	@mkdir -p $(BIN_DIR)
	$(CC) $(GAME_DAEMON_CFLAGS) $^ -o $@

# ----------------------------------------------------------------------
# Test targets
# ----------------------------------------------------------------------

$(UNIT_BIN_DIR)/test_%: $(UNIT_DIR)/test_%.c $(UNITY_DIR)/unity.c $(LIB_SOURCES)
	@mkdir -p $(UNIT_BIN_DIR)
	$(CC) $(TEST_CFLAGS) $^ $(EXTRA_SRC) -o $@

$(TETRISBRAIN_UNIT_BIN): $(UNIT_DIR)/test_tetrisbrain.c $(UNITY_DIR)/unity.c $(LIBTETRISBRAIN_SOURCES)
	@mkdir -p $(UNIT_BIN_DIR)
	$(CC) $(GAME_TEST_CFLAGS) $^ -o $@

$(HTTTP_UNIT_BIN): $(UNIT_DIR)/test_htttp.c $(UNITY_DIR)/unity.c $(LIBHTTTP_SOURCES)
	@mkdir -p $(UNIT_BIN_DIR)
	$(CC) $(GAME_TEST_CFLAGS) $^ -o $@

unit: $(UNIT_BINS) $(GAME_UNIT_BINS)
	@echo "==> Running unit tests"
	@pass=0; fail=0; \
	for t in $(UNIT_BINS) $(GAME_UNIT_BINS); do \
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