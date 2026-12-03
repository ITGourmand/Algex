PROJECT := Algex

ifeq ($(TARGET_OS),)

all: linux windows

linux:
	@$(MAKE) TARGET_OS=linux

windows:
	@$(MAKE) TARGET_OS=windows

test:
	@$(MAKE) TARGET_OS=linux test

bench:
	@$(MAKE) TARGET_OS=linux bench

clean:
	@$(MAKE) TARGET_OS=linux clean
	@$(MAKE) TARGET_OS=windows clean

.PHONY: all linux windows test bench clean

else

VERSION      := $(shell cat VERSION 2>/dev/null || echo dev)
BUILD_FLAVOR := $(TARGET_OS)$(if $(SANITIZE),-sanitize,)
BUILD_DIR  := .build/$(BUILD_FLAVOR)
OBJ_DIR    := $(BUILD_DIR)/obj
BIN_DIR    := $(BUILD_DIR)/bin
SRC_DIR    := src
INC_DIR    := include
LIB_DIR    := $(INC_DIR)/$(PROJECT)
TEST_DIR   := tests
BENCH_DIR  := $(TEST_DIR)/bench
TOOLS_DIR  := $(TEST_DIR)/tools
ASSETS_DIR := assets

ifeq ($(TARGET_OS), windows)
    CC := x86_64-w64-mingw32-g++
    WINDRES := x86_64-w64-mingw32-windres
    AR := x86_64-w64-mingw32-ar
    EXE_EXT := .exe
    CFLAGS := -std=gnu++26 -O3 -Wall -Wextra -Wpedantic -Werror -I$(INC_DIR) -DWIN32 -D_WINDOWS
    LDFLAGS := -static -static-libgcc -static-libstdc++ -lstdc++exp
else ifeq ($(TARGET_OS), linux)
    CC := g++
    WINDRES :=
    AR := ar
    EXE_EXT :=
    CFLAGS := -std=gnu++26 -O3 -Wall -Wextra -Wpedantic -Werror -I$(INC_DIR)
    LDFLAGS := -static-libgcc -static-libstdc++ -lpthread
else
    $(error Unknown TARGET_OS. Use "linux" or "windows")
endif

ifneq ($(SANITIZE),)
    CFLAGS := $(filter-out -O3,$(CFLAGS)) -O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined
    LDFLAGS := $(filter-out -static-libgcc -static-libstdc++,$(LDFLAGS)) -fsanitize=address,undefined
endif

DEPFLAGS := -MMD -MP
VERSION_FLAGS := -DALGEX_VERSION=\"$(VERSION)\"
VERSION_FILE := $(wildcard VERSION)

LIB_SRCS    := $(wildcard $(LIB_DIR)/*.cpp)
LIB_OBJS    := $(patsubst $(INC_DIR)/%.cpp,$(OBJ_DIR)/inc/%.o,$(LIB_SRCS))
LIB_ARCHIVE := $(BIN_DIR)/lib$(PROJECT).a

APP_SRCS    := $(wildcard $(SRC_DIR)/*.cpp)
STEMS       := $(patsubst $(SRC_DIR)/%.cpp,%,$(APP_SRCS))

TEST_SRCS   := $(wildcard $(TEST_DIR)/*.cpp) $(wildcard $(TOOLS_DIR)/*.cpp)
TEST_OBJS   := $(patsubst $(TEST_DIR)/%.cpp,$(OBJ_DIR)/tests/%.o,$(TEST_SRCS))
TEST_BIN    := $(BIN_DIR)/$(PROJECT)Tests$(EXE_EXT)

BENCH_SRCS  := $(wildcard $(BENCH_DIR)/*.cpp)
BENCH_STEMS := $(patsubst $(BENCH_DIR)/%.cpp,%,$(BENCH_SRCS))
BENCH_BINS  := $(BENCH_STEMS:%=$(BIN_DIR)/%$(EXE_EXT))

.DEFAULT_GOAL := all
all: $(STEMS:%=$(BIN_DIR)/%$(EXE_EXT)) $(LIB_ARCHIVE)

library: $(LIB_ARCHIVE)

tests: $(TEST_BIN)

test: $(TEST_BIN)
ifeq ($(TARGET_OS), linux)
	@echo "🧪 Tests [$(BUILD_FLAVOR)]"
	@$(TEST_BIN)
endif

bench: $(BENCH_BINS)
ifeq ($(TARGET_OS), linux)
	@for benchmark in $(BENCH_BINS); do echo "⏱️  $$benchmark"; $$benchmark || exit 1; done
endif

ifeq ($(TARGET_OS), windows)

GET_RC = $(if $(wildcard $(ASSETS_DIR)/$(1).rc),$(ASSETS_DIR)/$(1).rc,$(wildcard $(ASSETS_DIR)/app.rc))

define BUILD_TARGET
ifneq ($(call GET_RC,$(1)),)
$(OBJ_DIR)/$(1)_resource.o: $(call GET_RC,$(1))
	@mkdir -p $$(@D)
	@echo "🎨 Compiling Resource [$(call GET_RC,$(1))] for $(1) -> $$(@)"
	$$(WINDRES) $$< -O coff -o $$(@)

$(BIN_DIR)/$(1)$(EXE_EXT): $(OBJ_DIR)/$(1).o $(LIB_OBJS) $(OBJ_DIR)/$(1)_resource.o
	@mkdir -p $$(@D)
	@echo "🔗 Linking [$(BUILD_FLAVOR)] -> $$(@)"
	$$(CC) $$^ -o $$(@) $$(LDFLAGS)
else
$(BIN_DIR)/$(1)$(EXE_EXT): $(OBJ_DIR)/$(1).o $(LIB_OBJS)
	@mkdir -p $$(@D)
	@echo "🔗 Linking [$(BUILD_FLAVOR)] -> $$(@)"
	$$(CC) $$^ -o $$(@) $$(LDFLAGS)
endif
endef

else

define BUILD_TARGET
$(BIN_DIR)/$(1)$(EXE_EXT): $(OBJ_DIR)/$(1).o $(LIB_OBJS)
	@mkdir -p $$(@D)
	@echo "🔗 Linking [$(BUILD_FLAVOR)] -> $$(@)"
	$$(CC) $$^ -o $$(@) $$(LDFLAGS)
endef

endif

define BENCH_TARGET
$(BIN_DIR)/$(1)$(EXE_EXT): $(OBJ_DIR)/bench/$(1).o $(LIB_OBJS)
	@mkdir -p $$(@D)
	@echo "🔗 Linking Bench [$(BUILD_FLAVOR)] -> $$(@)"
	$$(CC) $$^ -o $$(@) $$(LDFLAGS)
endef

$(LIB_ARCHIVE): $(LIB_OBJS)
	@mkdir -p $(@D)
	@echo "📦 Archiving Lib [$(BUILD_FLAVOR)] -> $@"
	$(AR) rcs $@ $^

$(TEST_BIN): $(TEST_OBJS) $(LIB_OBJS)
	@mkdir -p $(@D)
	@echo "🔗 Linking Tests [$(BUILD_FLAVOR)] -> $@"
	$(CC) $^ -o $@ $(LDFLAGS)

$(OBJ_DIR)/%.o: $(SRC_DIR)/%.cpp $(VERSION_FILE)
	@mkdir -p $(@D)
	@echo "🔨 Compiling App [$(BUILD_FLAVOR)] -> $<"
	$(CC) $(CFLAGS) $(VERSION_FLAGS) $(DEPFLAGS) -c $< -o $@

$(OBJ_DIR)/inc/%.o: $(INC_DIR)/%.cpp $(VERSION_FILE)
	@mkdir -p $(@D)
	@echo "🔨 Compiling Lib [$(BUILD_FLAVOR)] -> $<"
	$(CC) $(CFLAGS) $(VERSION_FLAGS) $(DEPFLAGS) -c $< -o $@

$(OBJ_DIR)/tests/%.o: $(TEST_DIR)/%.cpp $(VERSION_FILE)
	@mkdir -p $(@D)
	@echo "🔨 Compiling Test [$(BUILD_FLAVOR)] -> $<"
	$(CC) $(CFLAGS) $(VERSION_FLAGS) $(DEPFLAGS) -I$(TEST_DIR) -c $< -o $@

$(OBJ_DIR)/bench/%.o: $(BENCH_DIR)/%.cpp $(VERSION_FILE)
	@mkdir -p $(@D)
	@echo "🔨 Compiling Bench [$(BUILD_FLAVOR)] -> $<"
	$(CC) $(CFLAGS) $(VERSION_FLAGS) $(DEPFLAGS) -I$(TEST_DIR) -c $< -o $@

$(foreach stem,$(STEMS),$(eval $(call BUILD_TARGET,$(stem))))
$(foreach stem,$(BENCH_STEMS),$(eval $(call BENCH_TARGET,$(stem))))

-include $(LIB_OBJS:.o=.d) $(TEST_OBJS:.o=.d) $(STEMS:%=$(OBJ_DIR)/%.d) $(BENCH_STEMS:%=$(OBJ_DIR)/bench/%.d)

clean:
	rm -rf .build

.PHONY: all library tests test bench clean

endif
