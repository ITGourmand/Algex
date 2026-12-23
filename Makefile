# Builds the project of include/<Project>/ for Linux, Windows and macOS, its Python package and its WebAssembly module.
#
#   make                     everything this machine can build
#   make linux               the programs for one system only; also: make windows, make macos
#   make test                builds, then runs every test suite
#   make benchmark           builds, then runs the programs of tests/bench
#   make rename NAME=New     gives the project another name, in the files and in their names
#
# Options, with any of these commands:
#   DEBUG=1                  -O0 -g3 with sanitizers, in .build/Native/<system>-debug
#   ONLY="linux python"      the parts that "make" and "make test" cover, among: linux windows macos python web.
#                            Without it, a part this machine cannot build is skipped; named here, it is an error.
#   FILTER=text              "make test" runs only the C++ tests whose name holds this text
#   STATIC=1                 Linux programs that hold the C library too and run on any Linux, in .build/Native/linux-static;
#                            what the releases use. Not for a program that loads libraries itself (OpenGL, Vulkan, plugins).
#   V=1                      shows the commands
#   LINUX_CXX MACOS_CXX WINDOWS_CXX PYTHON EMXX NODE WINE     the tools
#
# Prebuilt dependencies: include/<Dependency>/<os>/{bin,include,lib}, <os> being linux, windows, macos or web.

INC_DIR           := include
SRC_DIR           := src
TEST_DIR          := tests
BENCH_DIR         := $(TEST_DIR)/bench
ASSETS_DIR        := assets
PYTHON_EXPORT_DIR := export/PYTHON
WEB_EXPORT_DIR    := export/WEB
OPERATING_SYSTEMS := linux windows macos
Q                 := $(if $(V),,@)

ifeq ($(OS),Windows_NT)
    HOST_OS := windows
else
    HOST_KERNEL := $(shell uname -s)
    HOST_OS := $(if $(filter Linux,$(HOST_KERNEL)),linux,$(if $(filter Darwin,$(HOST_KERNEL)),macos,unknown))
endif
# The system the native rules build for. Only this Makefile sets it, when it builds for another system than this one.
TARGET_OS ?= $(HOST_OS)
ifeq ($(filter $(TARGET_OS),$(OPERATING_SYSTEMS)),)
    $(error TARGET_OS must be linux, windows or macos, not "$(TARGET_OS)")
endif

INCLUDE_FOLDERS := $(patsubst $(INC_DIR)/%/,%,$(wildcard $(INC_DIR)/*/))
DEPENDENCIES    := $(foreach folder,$(INCLUDE_FOLDERS),$(if $(wildcard $(addprefix $(INC_DIR)/$(folder)/,$(OPERATING_SYSTEMS) web)),$(folder)))
PROJECT         := $(filter-out $(DEPENDENCIES),$(INCLUDE_FOLDERS))
ifneq ($(words $(PROJECT)),1)
    $(error include/ must hold exactly one project folder, found "$(PROJECT)"; dependencies go in include/<Dependency>/<os>/)
endif
MODULE       := $(shell printf '%s' '$(PROJECT)' | tr '[:upper:]' '[:lower:]')
VERSION_FILE := $(wildcard VERSION)
VERSION      := $(if $(VERSION_FILE),$(shell cat VERSION),0.0.0)
DEFINES      := -DPROJECT_VERSION=\"$(VERSION)\"
WARNINGS     := -Wall -Wextra -Wpedantic -Werror

LIBRARY_SOURCES := $(shell find $(INC_DIR)/$(PROJECT) -name '*.cpp')
APP_SOURCES     := $(shell find $(SRC_DIR) -name '*.cpp')
TEST_SOURCES    := $(shell find $(TEST_DIR) -path $(BENCH_DIR) -prune -o -name '*.cpp' -print)
BENCH_SOURCES   := $(wildcard $(BENCH_DIR)/*.cpp)

dependency_roots     = $(wildcard $(addsuffix /$(1),$(addprefix $(INC_DIR)/,$(DEPENDENCIES))))
dependency_includes  = $(foreach root,$(1),$(if $(wildcard $(root)/include),-isystem $(root)/include))
dependency_libraries = $(foreach root,$(1),$(wildcard $(addprefix $(root)/lib/,$(2))))
dependency_runtime   = $(sort $(foreach root,$(1),$(wildcard $(root)/bin/*) $(wildcard $(addprefix $(root)/lib/,$(2)))))
dependency_flags     = $(foreach root,$(1),$(subst @root@,$(root),$(shell cat $(root)/$(2) 2>/dev/null)))

# ─── Native ──────────────────────────────────────────────────────────────────

WINDOWS_CROSS_PREFIX := x86_64-w64-mingw32-

LINUX_CXX   ?= g++
MACOS_CXX   ?= clang++
WINDOWS_CXX ?= $(if $(filter windows,$(HOST_OS)),,$(WINDOWS_CROSS_PREFIX))g++

ifeq ($(TARGET_OS),linux)
    NATIVE_CXX       := $(LINUX_CXX)
    NATIVE_AR        := ar
    CXX_STANDARD     ?= gnu++26
    EXE              :=
    OS_CXXFLAGS      :=
    OS_LDFLAGS       := $(if $(STATIC),-static $(addprefix -L,$(STATIC_LIBC_DIR)),-Wl,-rpath,'$$ORIGIN' $(if $(DEBUG),,-static-libgcc -static-libstdc++))
    LINK_GROUP_START := -Wl,--start-group
    LINK_GROUP_END   := -Wl,--end-group
    LIBRARY_PATTERNS := *.a *.so
    RUNTIME_PATTERNS := *.so *.so.*
else ifeq ($(TARGET_OS),macos)
    NATIVE_CXX       := $(MACOS_CXX)
    NATIVE_AR        := ar
    CXX_STANDARD     ?= gnu++2c
    MACOS_MINIMUM    ?= 14.0
    EXE              :=
    OS_CXXFLAGS      := -mmacosx-version-min=$(MACOS_MINIMUM)
    OS_LDFLAGS       := -mmacosx-version-min=$(MACOS_MINIMUM) -Wl,-rpath,@executable_path
    LIBRARY_PATTERNS := *.a *.dylib
    RUNTIME_PATTERNS := *.dylib
else
    TOOL_PREFIX      := $(if $(filter windows,$(HOST_OS)),,$(WINDOWS_CROSS_PREFIX))
    NATIVE_CXX       := $(WINDOWS_CXX)
    NATIVE_AR        := $(TOOL_PREFIX)ar
    WINDRES          := $(TOOL_PREFIX)windres
    CXX_STANDARD     ?= gnu++26
    EXE              := .exe
    OS_CXXFLAGS      :=
    STDCXXEXP        := $(shell $(NATIVE_CXX) -print-file-name=libstdc++exp.a 2>/dev/null)
    OS_LDFLAGS       := -static -static-libgcc -static-libstdc++ $(if $(filter-out libstdc++exp.a,$(STDCXXEXP)),-lstdc++exp)
    LINK_GROUP_START := -Wl,--start-group
    LINK_GROUP_END   := -Wl,--end-group
    LIBRARY_PATTERNS := *.a *.lib
    RUNTIME_PATTERNS :=
endif

ifeq ($(DEBUG),)
    OPTIMIZATION := -O3
else
    OPTIMIZATION := -O0 -g3 $(if $(filter windows,$(TARGET_OS)),,-fno-omit-frame-pointer -fsanitize=address,undefined)
endif

native_dir           = .build/Native/$(1)$(if $(and $(STATIC),$(filter linux,$(1))),-static)$(if $(DEBUG),-debug)
test_runner_of       = $(call native_dir,$(1))/bin/$(PROJECT)Tests$(if $(filter windows,$(1)),.exe)
NATIVE_DIR          := $(call native_dir,$(TARGET_OS))
NATIVE_OBJ_DIR      := $(NATIVE_DIR)/obj
NATIVE_BIN_DIR      := $(NATIVE_DIR)/bin
NATIVE_DEPENDENCIES := $(call dependency_roots,$(TARGET_OS))
NATIVE_DEPENDENCY_CXXFLAGS := $(call dependency_flags,$(NATIVE_DEPENDENCIES),compile-flags)
NATIVE_CXXFLAGS     := -std=$(CXX_STANDARD) $(OPTIMIZATION) $(WARNINGS) $(OS_CXXFLAGS) -I$(INC_DIR) $(call dependency_includes,$(NATIVE_DEPENDENCIES)) $(NATIVE_DEPENDENCY_CXXFLAGS) $(DEFINES)
NATIVE_LIBRARIES    := $(call dependency_libraries,$(NATIVE_DEPENDENCIES),$(LIBRARY_PATTERNS))
NATIVE_LDLIBS       := $(if $(NATIVE_LIBRARIES),$(LINK_GROUP_START) $(NATIVE_LIBRARIES) $(LINK_GROUP_END)) $(call dependency_flags,$(NATIVE_DEPENDENCIES),link-flags)
NATIVE_LDFLAGS      := $(if $(DEBUG),$(filter -fsanitize=%,$(OPTIMIZATION))) $(OS_LDFLAGS)
NATIVE_RUNTIME      := $(call dependency_runtime,$(NATIVE_DEPENDENCIES),$(RUNTIME_PATTERNS))

native_objects  = $(patsubst %.cpp,$(NATIVE_OBJ_DIR)/%.o,$(1))
LIBRARY_OBJECTS := $(call native_objects,$(LIBRARY_SOURCES))
APP_OBJECTS     := $(call native_objects,$(APP_SOURCES))
TEST_OBJECTS    := $(call native_objects,$(TEST_SOURCES))
BENCH_OBJECTS   := $(call native_objects,$(BENCH_SOURCES))
RESOURCE_OBJECT := $(if $(filter windows,$(TARGET_OS)),$(patsubst $(ASSETS_DIR)/%.rc,$(NATIVE_OBJ_DIR)/$(ASSETS_DIR)/%.o,$(wildcard $(ASSETS_DIR)/app.rc)))

LIBRARY       := $(NATIVE_BIN_DIR)/lib$(PROJECT).a
APP           := $(NATIVE_BIN_DIR)/$(PROJECT)$(EXE)
TEST_RUNNER   := $(call test_runner_of,$(TARGET_OS))
BENCHMARKS    := $(patsubst $(BENCH_DIR)/%.cpp,$(NATIVE_BIN_DIR)/%$(EXE),$(BENCH_SOURCES))
RUNTIME_FILES := $(addprefix $(NATIVE_BIN_DIR)/,$(notdir $(NATIVE_RUNTIME)))

# Windows programs built on another system run through Wine.
WINE     ?= $(firstword $(shell command -v wine wine64 2>/dev/null))
WINE_RUN := WINEDEBUG=-all WINEDLLOVERRIDES="mscoree,mshtml=" WINEPREFIX="$(abspath $(call native_dir,windows))/wine" $(WINE)

NATIVE_TOOLCHAIN_ERROR := $(if $(filter $(TARGET_OS),$(HOST_OS) windows),,building for $(TARGET_OS) takes a $(TARGET_OS) machine)
ifeq ($(NATIVE_TOOLCHAIN_ERROR),)
    NATIVE_TOOLCHAIN_ERROR := $(if $(shell command -v $(firstword $(NATIVE_CXX)) 2>/dev/null),,$(firstword $(NATIVE_CXX)) not found: run inside "nix develop")
endif

# ─── Python (host only) ──────────────────────────────────────────────────────

PYTHON       ?= python3
PYTHON_QUERY := import nanobind, os, sys, sysconfig; \
    setting = sysconfig.get_config_var; \
    libs = os.path.join(sys.base_prefix, 'libs'); \
    library = (setting('LDLIBRARY') or '').removeprefix('lib').split('.dll')[0] or f'python{sys.version_info[0]}{sys.version_info[1]}'; \
    link = f'-L{libs if os.path.isdir(libs) else setting(\"LIBDIR\")} -l{library}' if os.name == 'nt' else ''; \
    print(os.path.dirname(nanobind.__file__), sysconfig.get_paths()['include'], setting('EXT_SUFFIX'), int(bool(setting('Py_GIL_DISABLED'))), link)
PYTHON_CONFIGURATION := $(if $(filter $(TARGET_OS),$(HOST_OS)),$(shell $(PYTHON) -c "$(PYTHON_QUERY)" 2>/dev/null))

NANOBIND_DIR       := $(word 1,$(PYTHON_CONFIGURATION))
PYTHON_INCLUDE     := $(word 2,$(PYTHON_CONFIGURATION))
PYTHON_EXT_SUFFIX  := $(word 3,$(PYTHON_CONFIGURATION))
PYTHON_ABI_FLAGS   := $(if $(filter 1,$(word 4,$(PYTHON_CONFIGURATION))),-DNB_FREE_THREADED)
PYTHON_LINK        := $(wordlist 5,6,$(PYTHON_CONFIGURATION))
PYTHON_DIR         := .build/Python/$(TARGET_OS)
PYTHON_OBJ_DIR     := $(PYTHON_DIR)/obj
PYTHON_BIN_DIR     := $(PYTHON_DIR)/bin
PYTHON_PACKAGE_DIR := $(PYTHON_BIN_DIR)/$(MODULE)
PYTHON_EXTENSION   := $(PYTHON_PACKAGE_DIR)/_$(MODULE)$(PYTHON_EXT_SUFFIX)
PYTHON_STUBS       := $(PYTHON_PACKAGE_DIR)/_$(MODULE).pyi
PYTHON_OBJECTS     := $(patsubst %.cpp,$(PYTHON_OBJ_DIR)/%.o,$(LIBRARY_SOURCES) $(wildcard $(PYTHON_EXPORT_DIR)/*.cpp))
NANOBIND_OBJECT    := $(PYTHON_OBJ_DIR)/nanobind/nb_combined.o
PYTHON_FILES       := $(patsubst $(PYTHON_EXPORT_DIR)/$(MODULE)/%,$(PYTHON_PACKAGE_DIR)/%,$(wildcard $(PYTHON_EXPORT_DIR)/$(MODULE)/*)) $(PYTHON_PACKAGE_DIR)/py.typed
PYTHON_RUNTIME     := $(addprefix $(PYTHON_PACKAGE_DIR)/,$(notdir $(NATIVE_RUNTIME)))
PYTHON_CXXFLAGS    := -std=$(CXX_STANDARD) -O3 $(WARNINGS) $(OS_CXXFLAGS) -fPIC -fvisibility=hidden $(PYTHON_ABI_FLAGS) -I$(INC_DIR) \
                      $(call dependency_includes,$(NATIVE_DEPENDENCIES)) $(NATIVE_DEPENDENCY_CXXFLAGS) -isystem $(NANOBIND_DIR)/include -isystem $(PYTHON_INCLUDE) $(DEFINES)
NANOBIND_CXXFLAGS  := -std=c++17 -O3 $(OS_CXXFLAGS) -fPIC -fvisibility=hidden -fno-strict-aliasing -DNB_BUILD -DNB_COMPACT_ASSERTIONS -DNDEBUG $(PYTHON_ABI_FLAGS) \
                      -I$(NANOBIND_DIR)/include -I$(NANOBIND_DIR)/ext/robin_map/include -isystem $(PYTHON_INCLUDE)
PYTHON_LDFLAGS.linux   := -shared -static-libgcc -static-libstdc++ -Wl,--exclude-libs,ALL -Wl,-rpath,'$$ORIGIN'
PYTHON_LDFLAGS.macos   := -shared -undefined dynamic_lookup $(OS_LDFLAGS:@executable_path=@loader_path)
PYTHON_LDFLAGS.windows := -shared -static -static-libgcc -static-libstdc++ $(PYTHON_LINK)
PYTHON_OUTPUTS         := $(PYTHON_EXTENSION) $(PYTHON_FILES) $(PYTHON_STUBS) $(PYTHON_RUNTIME)

# ─── WebAssembly (built on the host, into the host folder) ───────────────────

EMXX             ?= em++
NODE             ?= node
WEB_CXX_STANDARD ?= gnu++2c
WEB_DIR          := .build/Web/$(TARGET_OS)
WEB_OBJ_DIR      := $(WEB_DIR)/obj
WEB_BIN_DIR      := $(WEB_DIR)/bin
WEB_DEPENDENCIES := $(call dependency_roots,web)
WEB_OBJECTS      := $(patsubst %.cpp,$(WEB_OBJ_DIR)/%.o,$(LIBRARY_SOURCES) $(wildcard $(WEB_EXPORT_DIR)/*.cpp))
WEB_LIBRARY      := $(WEB_BIN_DIR)/_$(MODULE).mjs
WEB_FILES        := $(patsubst $(WEB_EXPORT_DIR)/%,$(WEB_BIN_DIR)/%,$(wildcard $(WEB_EXPORT_DIR)/*.mjs $(WEB_EXPORT_DIR)/*.mts $(WEB_EXPORT_DIR)/*.html))
WEB_MODULE       := $(WEB_BIN_DIR)/$(MODULE).mjs
WEB_PACKAGE      := $(WEB_BIN_DIR)/package.json
WEB_CXXFLAGS     := -std=$(WEB_CXX_STANDARD) -O3 -fwasm-exceptions $(WARNINGS) -I$(INC_DIR) $(call dependency_includes,$(WEB_DEPENDENCIES)) $(call dependency_flags,$(WEB_DEPENDENCIES),compile-flags) $(DEFINES)
WEB_LDFLAGS      := -O3 -fwasm-exceptions -lembind -sMODULARIZE=1 -sEXPORT_ES6=1 -sSINGLE_FILE=1 -sENVIRONMENT=web,worker,node -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=1MB
WEB_LDLIBS       := $(call dependency_libraries,$(WEB_DEPENDENCIES),*.a) $(call dependency_flags,$(WEB_DEPENDENCIES),link-flags)
WEB_OUTPUTS      := $(WEB_LIBRARY) $(WEB_FILES) $(WEB_PACKAGE)

# ─── The parts: linux, windows, macos, python, web ───────────────────────────

# Why this machine cannot build a part, and why it cannot test it; empty when it can.
BUILD_OBSTACLE.linux   := $(if $(filter linux,$(HOST_OS)),,it takes a Linux machine)
BUILD_OBSTACLE.macos   := $(if $(filter macos,$(HOST_OS)),,it takes a macOS machine)
BUILD_OBSTACLE.windows := $(if $(filter windows,$(HOST_OS)),,$(if $(shell command -v $(firstword $(WINDOWS_CXX)) 2>/dev/null),,$(firstword $(WINDOWS_CXX)) not found$(if $(filter linux,$(HOST_OS)),; "nix develop" provides it)))
BUILD_OBSTACLE.python  := $(if $(NANOBIND_DIR),,$(PYTHON) cannot import nanobind; "nix develop" or "pip install nanobind" provides it)
BUILD_OBSTACLE.web     := $(if $(shell command -v $(EMXX) 2>/dev/null),,$(EMXX) not found; "nix develop" provides it)
TEST_OBSTACLE.windows  := $(if $(filter windows,$(HOST_OS)),,$(if $(WINE),,Wine not found; "nix develop" provides it on x86-64 Linux))
TEST_OBSTACLE.web      := $(if $(shell command -v $(NODE) 2>/dev/null),,$(NODE) not found; "nix develop" provides it)

EVERY_PART := $(OPERATING_SYSTEMS) python web
ifneq ($(filter-out $(EVERY_PART),$(ONLY)),)
    $(error ONLY takes parts among "$(EVERY_PART)", not "$(filter-out $(EVERY_PART),$(ONLY))")
endif
ifneq ($(ONLY),)
    ifneq ($(filter all test,$(or $(MAKECMDGOALS),all)),)
        $(foreach part,$(ONLY),$(if $(BUILD_OBSTACLE.$(part)),$(error ONLY names $(part), which this machine cannot build: $(BUILD_OBSTACLE.$(part)))))
    endif
    ifneq ($(filter test,$(MAKECMDGOALS)),)
        $(foreach part,$(ONLY),$(if $(TEST_OBSTACLE.$(part)),$(error ONLY names $(part), which this machine cannot test: $(TEST_OBSTACLE.$(part)))))
    endif
endif

PARTS          := $(or $(ONLY),$(foreach part,$(EVERY_PART),$(if $(BUILD_OBSTACLE.$(part)),,$(part))))
SKIPPED_PARTS  := $(if $(ONLY),,$(foreach part,windows python web,$(if $(BUILD_OBSTACLE.$(part)),$(part))))
UNTESTED_PARTS := $(foreach part,$(PARTS),$(if $(TEST_OBSTACLE.$(part)),$(part)))
TESTED_PARTS   := $(filter-out $(UNTESTED_PARTS),$(PARTS))

COMPILE_COMMANDS := .build/compile_commands.json
editor_flags      = $(filter-out -Werror -DPROJECT_VERSION=%,$(1)) -DPROJECT_VERSION=\\\"$(VERSION)\\\"

# ─── The commands ────────────────────────────────────────────────────────────

.DEFAULT_GOAL := all

all: $(filter $(OPERATING_SYSTEMS),$(PARTS)) $(if $(filter python,$(PARTS)),$(PYTHON_OUTPUTS)) $(if $(filter web,$(PARTS)),$(WEB_OUTPUTS))
	@$(foreach part,$(SKIPPED_PARTS),echo '⏭️  $(part) skipped: $(BUILD_OBSTACLE.$(part))';) true

# The programs for this system: the application, the library, the test runner and the benchmarks.
$(TARGET_OS): $(APP) $(LIBRARY) $(TEST_RUNNER) $(BENCHMARKS) $(if $(filter $(TARGET_OS),$(HOST_OS)),$(COMPILE_COMMANDS))
	@:

# The same for another system: this Makefile again, with that system as its target.
$(filter-out $(TARGET_OS),$(OPERATING_SYSTEMS)):
	+$(Q)$(MAKE) --no-print-directory TARGET_OS=$@ $@

test: all
ifneq ($(filter $(HOST_OS),$(TESTED_PARTS)),)
	@echo "🧪 Tests [$(HOST_OS)$(if $(DEBUG),-debug)]"
	$(Q)$(call test_runner_of,$(HOST_OS)) $(FILTER)
endif
ifneq ($(filter windows,$(filter-out $(HOST_OS),$(TESTED_PARTS))),)
	@echo "🧪 Tests [windows$(if $(DEBUG),-debug), through Wine]"
	$(Q)$(WINE_RUN) $(call test_runner_of,windows) $(FILTER)
endif
ifneq ($(filter python,$(TESTED_PARTS)),)
	@echo "🐍 Python tests [$(PYTHON_PACKAGE_DIR)]"
	$(Q)PYTHONPATH=$(PYTHON_BIN_DIR) PYTHONPYCACHEPREFIX=$(abspath $(PYTHON_OBJ_DIR))/pycache $(PYTHON) -m unittest discover -s $(PYTHON_EXPORT_DIR)/tests
endif
ifneq ($(filter web,$(TESTED_PARTS)),)
	@echo "🌐 WebAssembly tests [$(WEB_MODULE)]"
	$(Q)WEB_MODULE="$(abspath $(WEB_MODULE))" $(NODE) --test $(wildcard $(WEB_EXPORT_DIR)/tests/*.test.mjs)
endif
	@$(foreach part,$(UNTESTED_PARTS),echo '⏭️  $(part) tests skipped: $(TEST_OBSTACLE.$(part))';) true

benchmark: $(HOST_OS)
	$(Q)for benchmark in $(BENCHMARKS); do echo "⏱️  $$benchmark"; $$benchmark || exit 1; done

# ─── How each file is built ──────────────────────────────────────────────────

$(LIBRARY): $(LIBRARY_OBJECTS)
	@mkdir -p $(@D)
	@echo "📦 [$(TARGET_OS)] $@"
	$(Q)rm -f $@ && $(NATIVE_AR) rcs $@ $^

$(APP): $(APP_OBJECTS) $(RESOURCE_OBJECT) $(LIBRARY) | $(RUNTIME_FILES)
	@echo "🔗 [$(TARGET_OS)] $@"
	$(Q)$(NATIVE_CXX) $^ $(NATIVE_LDLIBS) -o $@ $(NATIVE_LDFLAGS)

$(TEST_RUNNER): $(TEST_OBJECTS) $(LIBRARY) | $(RUNTIME_FILES)
	@echo "🔗 [$(TARGET_OS)] $@"
	$(Q)$(NATIVE_CXX) $^ $(NATIVE_LDLIBS) -o $@ $(NATIVE_LDFLAGS)

$(BENCHMARKS): $(NATIVE_BIN_DIR)/%$(EXE): $(NATIVE_OBJ_DIR)/$(BENCH_DIR)/%.o $(LIBRARY) | $(RUNTIME_FILES)
	@echo "🔗 [$(TARGET_OS)] $@"
	$(Q)$(NATIVE_CXX) $^ $(NATIVE_LDLIBS) -o $@ $(NATIVE_LDFLAGS)

$(NATIVE_OBJ_DIR)/%.o: %.cpp $(VERSION_FILE)
	$(if $(NATIVE_TOOLCHAIN_ERROR),$(error $(NATIVE_TOOLCHAIN_ERROR)))
	@mkdir -p $(@D)
	@echo "🔨 [$(TARGET_OS)] $<"
	$(Q)$(NATIVE_CXX) $(NATIVE_CXXFLAGS) -MMD -MP -c $< -o $@

$(NATIVE_OBJ_DIR)/$(ASSETS_DIR)/%.o: $(ASSETS_DIR)/%.rc $(VERSION_FILE)
	@mkdir -p $(@D)
	@echo "🎨 [$(TARGET_OS)] $<"
	$(Q)$(WINDRES) $< -O coff -o $@

define copy_runtime_file
$(2)/$(notdir $(1)): $(1)
	@mkdir -p $$(@D)
	$(Q)rm -rf $$@ && cp -RP $$< $$@
endef
$(foreach file,$(NATIVE_RUNTIME),$(eval $(call copy_runtime_file,$(file),$(NATIVE_BIN_DIR))))
$(foreach file,$(NATIVE_RUNTIME),$(eval $(call copy_runtime_file,$(file),$(PYTHON_PACKAGE_DIR))))

$(PYTHON_EXTENSION): $(PYTHON_OBJECTS) $(NANOBIND_OBJECT)
	@mkdir -p $(@D)
	@echo "🐍 $@"
	$(Q)$(NATIVE_CXX) $^ $(NATIVE_LDLIBS) -o $@ $(PYTHON_LDFLAGS.$(TARGET_OS))

$(PYTHON_OBJ_DIR)/%.o: %.cpp $(VERSION_FILE)
	@mkdir -p $(@D)
	@echo "🔨 [python] $<"
	$(Q)$(NATIVE_CXX) $(PYTHON_CXXFLAGS) -MMD -MP -c $< -o $@

$(NANOBIND_OBJECT): $(NANOBIND_DIR)/src/nb_combined.cpp
	@mkdir -p $(@D)
	@echo "🔨 [python] nanobind"
	$(Q)$(NATIVE_CXX) $(NANOBIND_CXXFLAGS) -c $< -o $@

$(PYTHON_PACKAGE_DIR)/%: $(PYTHON_EXPORT_DIR)/$(MODULE)/%
	@mkdir -p $(@D)
	$(Q)cp $< $@

$(PYTHON_PACKAGE_DIR)/py.typed:
	@mkdir -p $(@D)
	$(Q)touch $@

$(PYTHON_STUBS): $(PYTHON_EXTENSION) $(filter %.py,$(PYTHON_FILES))
	@echo "🐍 $@"
	$(Q)PYTHONPATH=$(PYTHON_BIN_DIR) PYTHONPYCACHEPREFIX=$(abspath $(PYTHON_OBJ_DIR))/pycache $(PYTHON) -m nanobind.stubgen -q -P -m $(MODULE)._$(MODULE) -o $@

$(WEB_LIBRARY): $(WEB_OBJECTS)
	@mkdir -p $(@D)
	@echo "🌐 $@"
	$(Q)$(EMXX) $^ $(WEB_LDLIBS) -o $@ $(WEB_LDFLAGS)

$(WEB_BIN_DIR)/%: $(WEB_EXPORT_DIR)/%
	@mkdir -p $(@D)
	$(Q)cp $< $@

$(WEB_OBJ_DIR)/%.o: %.cpp $(VERSION_FILE)
	@mkdir -p $(@D)
	@echo "🔨 [web] $<"
	$(Q)$(EMXX) $(WEB_CXXFLAGS) -MMD -MP -c $< -o $@

$(WEB_PACKAGE): $(WEB_EXPORT_DIR)/package.json $(VERSION_FILE)
	@mkdir -p $(@D)
	$(Q)sed 's/"version": "[^"]*"/"version": "$(VERSION)"/' $< > $@

EDITOR_CXX  := $(or $(shell command -v $(firstword $(NATIVE_CXX)) 2>/dev/null),$(NATIVE_CXX)) $(wordlist 2,99,$(NATIVE_CXX))
EDITOR_EMXX := $(or $(shell command -v $(EMXX) 2>/dev/null),$(EMXX))

# The compilation database of the editor: written again at every build of the programs for this system, and when
# direnv enters the folder (.envrc); the file only changes when its content does.
$(COMPILE_COMMANDS):
	@mkdir -p $(dir $(COMPILE_COMMANDS))
	@{ \
	    separator='['; \
	    entry() { printf '%s\n  {"directory": "%s", "file": "%s", "command": "%s -c %s"}' "$$separator" '$(CURDIR)' "$$2" "$$1" "$$2"; separator=','; }; \
	    for source in $(LIBRARY_SOURCES) $(APP_SOURCES) $(TEST_SOURCES) $(BENCH_SOURCES); do entry '$(strip $(EDITOR_CXX)) $(call editor_flags,$(NATIVE_CXXFLAGS))' "$$source"; done; \
	    $(if $(BUILD_OBSTACLE.python),,for source in $(wildcard $(PYTHON_EXPORT_DIR)/*.cpp); do entry '$(strip $(EDITOR_CXX)) $(call editor_flags,$(PYTHON_CXXFLAGS))' "$$source"; done;) \
	    $(if $(BUILD_OBSTACLE.web),,for source in $(wildcard $(WEB_EXPORT_DIR)/*.cpp); do entry '$(EDITOR_EMXX) $(call editor_flags,$(WEB_CXXFLAGS))' "$$source"; done;) \
	    printf '\n]\n'; \
	} > $(COMPILE_COMMANDS).new
	@if cmp -s $(COMPILE_COMMANDS).new $(COMPILE_COMMANDS); then rm $(COMPILE_COMMANDS).new; else mv $(COMPILE_COMMANDS).new $(COMPILE_COMMANDS); echo "🧭 $(COMPILE_COMMANDS)"; fi

rename:
	$(if $(shell printf '%s' '$(NAME)' | grep -E '^[A-Za-z_][A-Za-z0-9_]*$$'),,$(error usage: make rename NAME=NewName, a C++ identifier))
	$(Q)old='$(PROJECT)'; new='$(NAME)'; \
	oldLower=$$(printf '%s' "$$old" | tr '[:upper:]' '[:lower:]'); newLower=$$(printf '%s' "$$new" | tr '[:upper:]' '[:lower:]'); \
	oldUpper=$$(printf '%s' "$$old" | tr '[:lower:]' '[:upper:]'); newUpper=$$(printf '%s' "$$new" | tr '[:lower:]' '[:upper:]'); \
	substitute() { sed -e "s/$$old/$$new/g" -e "s/$$oldLower/$$newLower/g" -e "s/$$oldUpper/$$newUpper/g"; }; \
	grep -rlI --exclude-dir=.git --exclude-dir=.build --exclude-dir=.direnv -e "$$old" -e "$$oldLower" -e "$$oldUpper" . | while IFS= read -r file; do \
	    substitute < "$$file" > "$$file.renaming" && cat "$$file.renaming" > "$$file" && rm "$$file.renaming"; \
	done; \
	find . \( -name .git -o -name .build -o -name .direnv \) -prune -o \( -name "*$$old*" -o -name "*$$oldLower*" -o -name "*$$oldUpper*" \) -print | sort -r | while IFS= read -r path; do \
	    mv "$$path" "$$(dirname "$$path")/$$(basename "$$path" | substitute)"; \
	done; \
	echo "✅ $$old is now $$new"

-include $(LIBRARY_OBJECTS:.o=.d) $(APP_OBJECTS:.o=.d) $(TEST_OBJECTS:.o=.d) $(BENCH_OBJECTS:.o=.d) $(PYTHON_OBJECTS:.o=.d) $(WEB_OBJECTS:.o=.d)

.PHONY: all $(OPERATING_SYSTEMS) test benchmark rename $(COMPILE_COMMANDS)
