PROJECT := Algex
TMPDIR := $(firstword $(wildcard $(TMPDIR)) /tmp)
export TMPDIR

ifeq ($(TARGET_OS),)

all: linux windows python web

linux windows macos:
	@$(MAKE) TARGET_OS=$@

ifeq ($(SANITIZE)$(VARIANT),)
test:
	@$(MAKE) TARGET_OS=linux test
	@$(MAKE) TARGET_OS=windows test
	@$(MAKE) TARGET_OS=linux python-test
	@$(MAKE) TARGET_OS=linux web-test
	@$(MAKE) TARGET_OS=linux docs-test
else
test:
	@$(MAKE) TARGET_OS=linux test
endif

bench python web python-test web-test compile-commands docs docs-test:
	@$(MAKE) TARGET_OS=linux $@

clean:
	@$(MAKE) TARGET_OS=linux clean
	@$(MAKE) TARGET_OS=windows clean

.PHONY: all linux windows macos test bench python web python-test web-test compile-commands docs docs-test clean

else

VERSION      := $(shell cat VERSION 2>/dev/null || echo dev)
BUILD_FLAVOR := $(TARGET_OS)$(if $(SANITIZE),-sanitize,)$(if $(VARIANT),-$(VARIANT),)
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
    ifneq ($(OS),Windows_NT)
        WINE ?= $(firstword $(shell command -v wine wine64 2>/dev/null))
    endif
else ifeq ($(TARGET_OS), linux)
    CC := g++
    WINDRES :=
    AR := ar
    EXE_EXT :=
    CFLAGS := -std=gnu++26 -O3 -Wall -Wextra -Wpedantic -Werror -I$(INC_DIR)
    STATIC_SEARCH_PATH := $(if $(ALGEX_STATIC_LIBC_DIR),-L$(ALGEX_STATIC_LIBC_DIR),)
    STATIC_LINKING := $(shell printf 'int main() {}\n' | $(CC) -x c++ -static $(STATIC_SEARCH_PATH) -o /dev/null - > /dev/null 2>&1 && echo yes)
    LDFLAGS := $(if $(STATIC_LINKING),-static $(STATIC_SEARCH_PATH),-static-libgcc -static-libstdc++) -lpthread
    LINKAGE := $(if $(STATIC_LINKING),fully static,static C++ runtime: install the static C library for a fully static build)
else ifeq ($(TARGET_OS), macos)
    CC := clang++
    WINDRES :=
    AR := ar
    EXE_EXT :=
    MACOS_MINIMUM_VERSION ?= 14.0
    CFLAGS := -std=gnu++2c -O3 -Wall -Wextra -Wpedantic -Werror -I$(INC_DIR) -mmacosx-version-min=$(MACOS_MINIMUM_VERSION)
    LDFLAGS := -mmacosx-version-min=$(MACOS_MINIMUM_VERSION)
    LINKAGE := only system libraries, macOS $(MACOS_MINIMUM_VERSION) or later
else
    $(error Unknown TARGET_OS. Use "linux", "windows" or "macos")
endif

ifneq ($(SANITIZE),)
    CFLAGS := $(filter-out -O3,$(CFLAGS)) -O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined
    LDFLAGS := $(filter-out -static -static-libgcc -static-libstdc++ $(STATIC_SEARCH_PATH),$(LDFLAGS)) -fsanitize=address,undefined
endif

ifeq ($(VARIANT), always-dfa)
    CFLAGS += -DALGEX_ALWAYS_USE_DFA=1
else ifeq ($(VARIANT), eager-memo)
    CFLAGS += -DALGEX_MEMO_ACTIVATION_BASE=1 -DALGEX_MEMO_ACTIVATION_PER_BYTE=0
else ifneq ($(VARIANT),)
    $(error Unknown VARIANT. Use "always-dfa" or "eager-memo")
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

PYTHON ?= python3
EMXX   ?= em++
EMXX_MINIMUM_VERSION := 4.0.0
PYTHON_EXPORT_DIR := export/PYTHON
WEB_EXPORT_DIR    := export/WEB
BUILDS_EXPORTS    := $(if $(filter linux,$(TARGET_OS)),$(if $(SANITIZE)$(VARIANT),,yes),)

ifeq ($(TARGET_OS), linux)
    PYTHON_CONFIGURATION := $(shell $(PYTHON) -c "import nanobind, os, sys, sysconfig; free = bool(sysconfig.get_config_var('Py_GIL_DISABLED')); print(os.path.dirname(nanobind.__file__), sysconfig.get_paths()['include'], sysconfig.get_config_var('EXT_SUFFIX'), int(sys.version_info >= (3, 12) and not free), int(free))" 2>/dev/null)
    EMXX_VERSION := $(shell $(EMXX) -dumpversion 2>/dev/null)
    NODE := $(or $(NODE),$(shell command -v node 2>/dev/null))
endif
NANOBIND_DIR      := $(word 1,$(PYTHON_CONFIGURATION))
PYTHON_INCLUDE    := $(word 2,$(PYTHON_CONFIGURATION))
PYTHON_STABLE_ABI := $(filter 1,$(word 4,$(PYTHON_CONFIGURATION)))
PYTHON_EXT_SUFFIX := $(if $(PYTHON_STABLE_ABI),.abi3.so,$(word 3,$(PYTHON_CONFIGURATION)))
PYTHON_ABI_FLAGS  := $(if $(PYTHON_STABLE_ABI),-DPy_LIMITED_API=0x030C0000,) $(if $(filter 1,$(word 5,$(PYTHON_CONFIGURATION))),-DNB_FREE_THREADED,)
EMXX_USABLE       := $(if $(EMXX_VERSION),$(shell printf '%s\n%s\n' $(EMXX_MINIMUM_VERSION) $(EMXX_VERSION) | sort -V -C && echo yes),)

PYTHON_BUILD_DIR   := $(BUILD_DIR)/python
PYTHON_PACKAGE_DIR := $(PYTHON_BUILD_DIR)/algex
PYTHON_MODULE      := $(PYTHON_PACKAGE_DIR)/_algex$(PYTHON_EXT_SUFFIX)
PYTHON_STUB        := $(PYTHON_PACKAGE_DIR)/_algex.pyi
PYTHON_PACKAGE_FILES := $(patsubst $(PYTHON_EXPORT_DIR)/algex/%,$(PYTHON_PACKAGE_DIR)/%,$(wildcard $(PYTHON_EXPORT_DIR)/algex/*.py $(PYTHON_EXPORT_DIR)/algex/py.typed))
PYTHON_PIC_OBJS    := $(patsubst $(INC_DIR)/%.cpp,$(OBJ_DIR)/pic/%.o,$(LIB_SRCS))
PYTHON_ABI_KEY     := $(if $(PYTHON_CONFIGURATION),$(shell printf '%s' '$(PYTHON_CONFIGURATION)' | cksum | cut -d' ' -f1),none)
PYTHON_BINDING_OBJ := $(OBJ_DIR)/python-$(PYTHON_ABI_KEY)/AlgexPython.o
NANOBIND_OBJ       := $(OBJ_DIR)/python-$(PYTHON_ABI_KEY)/nanobind.o
PIC_FLAGS          := -fPIC -fvisibility=hidden -fvisibility-inlines-hidden
NANOBIND_FLAGS     := -std=c++17 -O3 -fPIC -fvisibility=hidden -fno-strict-aliasing -ffunction-sections -fdata-sections -DNB_BUILD -DNB_COMPACT_ASSERTIONS -DNDEBUG \
                      $(PYTHON_ABI_FLAGS) -I$(NANOBIND_DIR)/include -I$(NANOBIND_DIR)/ext/robin_map/include -isystem $(PYTHON_INCLUDE)
PYTHON_MODULE_LDFLAGS := -shared -Wl,--gc-sections -static-libgcc -static-libstdc++ -Wl,--exclude-libs,ALL -Wl,--version-script=$(PYTHON_EXPORT_DIR)/AlgexPython.symbols

WEB_BUILD_DIR := .build/web
WEB_OBJ_DIR   := $(WEB_BUILD_DIR)/obj
WEB_BIN_DIR   := $(WEB_BUILD_DIR)/bin
WEB_OBJS      := $(patsubst $(INC_DIR)/%.cpp,$(WEB_OBJ_DIR)/inc/%.o,$(LIB_SRCS)) $(WEB_OBJ_DIR)/AlgexWeb.o
WEB_CORE      := $(WEB_BIN_DIR)/algex-core.mjs
WEB_FILES     := $(patsubst $(WEB_EXPORT_DIR)/%,$(WEB_BIN_DIR)/%,$(wildcard $(WEB_EXPORT_DIR)/*.mjs $(WEB_EXPORT_DIR)/*.d.mts)) \
                 $(patsubst $(WEB_EXPORT_DIR)/playground/%,$(WEB_BIN_DIR)/%,$(wildcard $(WEB_EXPORT_DIR)/playground/*))
WEB_PLAYGROUND   := $(WEB_BIN_DIR)/algex-playground.html
WEB_PACKAGE_JSON := $(WEB_BIN_DIR)/package.json
COMPILE_COMMANDS   := .build/compile_commands.json
DOCS_SITE_DIR      := .build/site/docs
EDITOR_CFLAGS      := $(filter-out -Werror,$(CFLAGS)) -DALGEX_VERSION=\\\"$(VERSION)\\\"

WEB_CFLAGS    := -std=gnu++2c -O3 -fwasm-exceptions -Wall -Wextra -Wpedantic -Werror -I$(INC_DIR)
WEB_LDFLAGS   := -O3 -fwasm-exceptions -sMODULARIZE=1 -sEXPORT_ES6=1 -sEXPORT_NAME=createAlgexCore -sENVIRONMENT=web,worker,node -sSINGLE_FILE=1 \
                 -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=1048576 -sFILESYSTEM=0 -sEXPORTED_RUNTIME_METHODS=HEAPU8 -sEXPORTED_FUNCTIONS=_malloc,_free

.DEFAULT_GOAL := all
all: $(STEMS:%=$(BIN_DIR)/%$(EXE_EXT)) $(LIB_ARCHIVE) $(if $(BUILDS_EXPORTS),$(COMPILE_COMMANDS))

library: $(LIB_ARCHIVE)

tests: $(TEST_BIN)

test: $(TEST_BIN)
ifeq ($(TARGET_OS)$(OS), windows)
ifeq ($(WINE),)
	@echo "⏭️  Windows tests skipped: running $(TEST_BIN) on Linux takes Wine (\"nix develop\" provides it on x86-64)"
else
	@echo "🧪 Tests [$(BUILD_FLAVOR), through Wine]"
	@WINEDEBUG=-all WINEDLLOVERRIDES="mscoree,mshtml=" WINEPREFIX="$(abspath $(BUILD_DIR))/wine" $(WINE) $(TEST_BIN)
endif
else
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
	@echo "🔗 Linking [$(BUILD_FLAVOR)$(if $(SANITIZE),,, $(LINKAGE))] -> $$(@)"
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

ifeq ($(BUILDS_EXPORTS),)
python web python-test web-test:
	@echo "❌ export/PYTHON and export/WEB are built natively on Linux, without SANITIZE or VARIANT"; exit 1
else

ifeq ($(NANOBIND_DIR),)
python python-test:
	@echo "❌ export/PYTHON needs nanobind for $(PYTHON): run inside \"nix develop\" or \"pip install nanobind\""; exit 1
else
python: $(PYTHON_MODULE) $(PYTHON_PACKAGE_FILES) $(PYTHON_STUB)

python-test: python
	@echo "🐍 Python tests [$(PYTHON_MODULE)]"
	@PYTHONPATH=$(PYTHON_BUILD_DIR) $(PYTHON) -m pytest -q $(PYTHON_EXPORT_DIR)/tests
endif

ifeq ($(EMXX_USABLE),)
web web-test:
	@echo "❌ export/WEB needs Emscripten >= $(EMXX_MINIMUM_VERSION) ($(if $(EMXX_VERSION),found $(EMXX_VERSION),$(EMXX) not found)): run inside \"nix develop\""; exit 1
else ifeq ($(NODE),)
web web-test:
	@echo "❌ export/WEB needs Node.js to inline the playground and run the tests: run inside \"nix develop\""; exit 1
else
web: $(WEB_CORE) $(WEB_FILES) $(WEB_PLAYGROUND) $(WEB_PACKAGE_JSON) $(WEB_BIN_DIR)/README.md $(WEB_BIN_DIR)/LICENSE

web-test: web
	@echo "🌐 WebAssembly tests [$(WEB_BIN_DIR)]"
	@ALGEX_WEB_MODULE=$(abspath $(WEB_BIN_DIR)/algex.mjs) $(NODE) --test $(wildcard $(WEB_EXPORT_DIR)/tests/*.test.mjs)
endif

endif

$(PYTHON_MODULE): $(PYTHON_BINDING_OBJ) $(NANOBIND_OBJ) $(PYTHON_PIC_OBJS) $(PYTHON_EXPORT_DIR)/AlgexPython.symbols
	@mkdir -p $(@D)
	@echo "🐍 Linking Python module -> $@"
	@rm -f $(filter-out $@,$(wildcard $(PYTHON_PACKAGE_DIR)/_algex*.so))
	$(CC) $(filter %.o,$^) -o $@ $(PYTHON_MODULE_LDFLAGS)

$(PYTHON_PACKAGE_DIR)/%: $(PYTHON_EXPORT_DIR)/algex/%
	@mkdir -p $(@D)
	cp $< $@

$(PYTHON_STUB): $(PYTHON_MODULE) $(PYTHON_PACKAGE_FILES) $(PYTHON_EXPORT_DIR)/AlgexPython.stub-patterns
	@echo "🐍 Generating stubs -> $@"
	@PYTHONPATH=$(PYTHON_BUILD_DIR) $(PYTHON) -m nanobind.stubgen -q -m algex._algex -p $(PYTHON_EXPORT_DIR)/AlgexPython.stub-patterns -o $@

$(OBJ_DIR)/pic/%.o: $(INC_DIR)/%.cpp $(VERSION_FILE)
	@mkdir -p $(@D)
	@echo "🔨 Compiling Lib (PIC) -> $<"
	$(CC) $(CFLAGS) $(PIC_FLAGS) $(VERSION_FLAGS) $(DEPFLAGS) -c $< -o $@

$(PYTHON_BINDING_OBJ): $(PYTHON_EXPORT_DIR)/AlgexPython.cpp $(VERSION_FILE)
	@mkdir -p $(@D)
	@echo "🔨 Compiling Python binding -> $<"
	$(CC) $(CFLAGS) $(PIC_FLAGS) $(PYTHON_ABI_FLAGS) -isystem $(NANOBIND_DIR)/include -isystem $(PYTHON_INCLUDE) $(DEPFLAGS) -c $< -o $@

$(NANOBIND_OBJ): $(NANOBIND_DIR)/src/nb_combined.cpp
	@mkdir -p $(@D)
	@echo "🔨 Compiling nanobind -> $<"
	$(CC) $(NANOBIND_FLAGS) -c $< -o $@

$(WEB_CORE): $(WEB_OBJS)
	@mkdir -p $(@D)
	@echo "🌐 Linking WebAssembly -> $@"
	$(EMXX) $^ -o $@ $(WEB_LDFLAGS)

$(WEB_OBJ_DIR)/inc/%.o: $(INC_DIR)/%.cpp $(VERSION_FILE)
	@mkdir -p $(@D)
	@echo "🔨 Compiling Lib (wasm) -> $<"
	$(EMXX) $(WEB_CFLAGS) $(VERSION_FLAGS) $(DEPFLAGS) -c $< -o $@

$(WEB_OBJ_DIR)/AlgexWeb.o: $(WEB_EXPORT_DIR)/AlgexWeb.cpp
	@mkdir -p $(@D)
	@echo "🔨 Compiling WebAssembly binding -> $<"
	$(EMXX) $(WEB_CFLAGS) $(DEPFLAGS) -c $< -o $@

$(WEB_BIN_DIR)/%: $(WEB_EXPORT_DIR)/%
	@mkdir -p $(@D)
	cp $< $@

$(WEB_BIN_DIR)/%: $(WEB_EXPORT_DIR)/playground/%
	@mkdir -p $(@D)
	cp $< $@

$(WEB_PLAYGROUND): $(WEB_EXPORT_DIR)/tools/SingleFilePlayground.mjs $(WEB_CORE) $(WEB_FILES)
	@echo "🌐 Inlining the playground -> $@"
	$(NODE) $< $(WEB_BIN_DIR) $@

$(WEB_BIN_DIR)/LICENSE: LICENSE
	@mkdir -p $(@D)
	cp $< $@

$(WEB_PACKAGE_JSON): $(WEB_EXPORT_DIR)/package.json $(VERSION_FILE)
	sed 's/"version": "[^"]*"/"version": "$(VERSION)"/' $< > $@

compile-commands: $(COMPILE_COMMANDS)

ifeq ($(NODE),)
docs docs-test:
	@echo "❌ the documentation site is built with Node.js: run inside \"nix develop\""; exit 1
else
docs:
	@echo "📖 Documentation site -> $(DOCS_SITE_DIR)"
	@$(NODE) docs/tools/BuildSite.mjs docs $(DOCS_SITE_DIR) $(VERSION)

docs-test:
	@echo "📖 Documentation tests"
	@$(NODE) --test docs/tools/BuildSite.test.mjs
endif

$(COMPILE_COMMANDS): Makefile $(VERSION_FILE) $(LIB_SRCS) $(APP_SRCS) $(TEST_SRCS) $(BENCH_SRCS)
	@mkdir -p $(@D)
	@{ \
	    separator='['; \
	    entry() { printf '%s\n  {"directory": "%s", "file": "%s", "command": "%s -c %s"}' "$$separator" '$(CURDIR)' "$$2" "$$1" "$$2"; separator=','; }; \
	    for source in $(LIB_SRCS) $(APP_SRCS); do entry '$(CC) $(EDITOR_CFLAGS)' "$$source"; done; \
	    for source in $(TEST_SRCS) $(BENCH_SRCS); do entry '$(CC) $(EDITOR_CFLAGS) -I$(TEST_DIR)' "$$source"; done; \
	    $(if $(NANOBIND_DIR),entry '$(CC) $(EDITOR_CFLAGS) $(PIC_FLAGS) $(PYTHON_ABI_FLAGS) -isystem $(NANOBIND_DIR)/include -isystem $(PYTHON_INCLUDE)' $(PYTHON_EXPORT_DIR)/AlgexPython.cpp;) \
	    $(if $(EMXX_USABLE),entry '$(EMXX) $(filter-out -Werror,$(WEB_CFLAGS))' $(WEB_EXPORT_DIR)/AlgexWeb.cpp;) \
	    printf '\n]\n'; \
	} > $@
	@echo "🧭 Compilation database for the editor -> $@"

$(foreach stem,$(STEMS),$(eval $(call BUILD_TARGET,$(stem))))
$(foreach stem,$(BENCH_STEMS),$(eval $(call BENCH_TARGET,$(stem))))

-include $(LIB_OBJS:.o=.d) $(TEST_OBJS:.o=.d) $(STEMS:%=$(OBJ_DIR)/%.d) $(BENCH_STEMS:%=$(OBJ_DIR)/bench/%.d)
-include $(PYTHON_PIC_OBJS:.o=.d) $(PYTHON_BINDING_OBJ:.o=.d) $(WEB_OBJS:.o=.d)

clean:
	rm -rf .build

.PHONY: all library tests test bench clean python web python-test web-test compile-commands docs docs-test

endif
