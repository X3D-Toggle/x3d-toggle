## `Makefile`
## Distribution Model: FHS-compliant, Lean and Stateless Build.
## Standardizes compilation and strict headless file deployment.

.SHELLFLAGS = -ec

CC             		 = clang
CXX                      = clang++
CFLAGS        		?= -Wall -O2 -Wextra -Werror=implicit-function-declaration -D_GNU_SOURCE -fno-builtin -nostdlib -fno-stack-protector
USER_CFLAGS          = -DBPF_NO_PRESERVE_ACCESS_INDEX
LDFLAGS              = # intentionally empty; linker flags may be provided externally
HARDEN_LDFLAGS       = $(LDFLAGS) -Wl,-z,relro,-z,now -pie
INCLUDES             = -I$(DIR_BUILD) -Iinclude -Isrc/frontend/common -Isrc/frontend/common/cards -Iextras/stubs -Isrc/runtime -Isrc/cli -Isrc/runtime/engine -Isrc/runtime/engine/polling -Isrc/runtime/engine/bpf -DPACKAGE_VERSION_STR=\"$(PACKAGE_VERSION)\" -DDEV_BUILD_ENABLED=$(WITH_DEV) -DYCRUNCHER_BUILD_VERIFIED=$(YCRUNCHER_BUILD_VERIFIED) -DUSR_LIBS=\"$(USR_LIBS)\" -DVAR_LOGS=\"$(VAR_LOGS)\" -DVAR_AUDITS=\"$(VAR_AUDITS)\" -DVAR_DUMPS=\"$(VAR_DUMPS)\" -DDIR_BIN=\"$(DIR_BIN)\" -DDIR_RUN=\"$(DIR_RUN)\"
LIBS          		 = -lbpf -lsystemd -lpthread -lrt -pthread -lc
CLI           		 = -DCLI_BUILD
BACKEND         	 = -DBACKEND

export USR       	?= /usr
export ETC			?= /etc
export VAR			?= /var
export LIB			?= /lib
export BIN_DIR		?= bin
export BIN			?= $(BIN_DIR)
export SRC			?= src
export RUN			?= /run

export USR_MAN1     ?= $(USR_MAN)/man1
export DIR_BIN		?= $(ETC)/x3d-toggle.d
export DIR_RUN		?= $(RUN)/x3d-toggle

export USR_BIN      ?= $(USR)/bin
export USR_SHARE    ?= $(USR)/share
export USR_LIB      ?= $(USR)/lib

export VAR_LIB      ?= $(VAR)/lib
export VAR_LOG      ?= $(VAR)/log/x3d-toggle

export LIB_UDEV     ?= $(USR_LIB)/udev
export LIB_SYSTEMD  ?= $(USR_LIB)/systemd
export SYS_POLKIT_ACTIONS ?= $(USR_SHARE)/polkit-1/actions
export SYS_SYSUSERS ?= $(USR_LIB)/sysusers.d
export SYS_TMPFILES ?= $(USR_LIB)/tmpfiles.d
export USR_LIBS     ?= $(USR_LIB)/x3d-toggle

export USR_PIXMAPS  ?= $(USR_SHARE)/pixmaps
export USR_APPS     ?= $(USR_SHARE)/applications
export USR_MAN		?= $(USR_SHARE)/man
export USR_ASSETS   ?= $(USR_SHARE)/x3d-toggle
export USR_FONTS    ?= $(USR_SHARE)/fonts/x3d-toggle

export VAR_LIBS     ?= $(VAR_LIB)/x3d-toggle
export VAR_LOGS     ?= $(VAR_LOG)/logs
export VAR_AUDITS   ?= $(VAR_LOG)/audits
export VAR_DUMPS    ?= $(VAR_LOG)/coredumps

export SYS_UDEV     ?= $(LIB_UDEV)/rules.d
export SYS_SYSTEMD  ?= $(LIB_SYSTEMD)/system
export SYS_POLKIT   ?= $(USR_SHARE)/polkit-1/rules.d

export SRC_RUNTIME  ?= $(SRC)/runtime
export SRC_CLI      ?= $(SRC)/cli
export SRC_IPC      ?= $(SRC)/ipc
export SRC_POLLING  ?= $(SRC_RUNTIME)/engine/polling
export SRC_BPF      ?= $(SRC_RUNTIME)/engine/bpf
export SRC_QT6      ?= $(SRC)/frontend/qt6
export QT6_BUILD    ?= $(DIR_BUILD)/frontends/qt6
export SRC_GTK4     ?= $(SRC)/frontend/gtk4

pkg_base         ?= x3d-toggle
NAME_CLI         = $(pkg_base)
NAME_RUNTIME     = x3d-toggle-runtime
NAME_WRAPPER     = x3d-toggle-run
NAME_GTK         = x3d-toggle-gtk4
NAME_QT6         = x3d-toggle-qt6
NAME_ZENITY      = x3d-toggle-zenity

export BUILD_DIR ?= build
export DIR_BUILD ?= $(BUILD_DIR)
FRAMEWORK_ENV    = X3D_BUILD="$(abspath $(DIR_BUILD))" X3D_BIN="$(abspath $(BIN))" WITH_DEV="$(WITH_DEV)" YCRUNCHER_BUILD_VERIFIED="$(YCRUNCHER_BUILD_VERIFIED)"
PACKAGE_VERSION  ?= 2.2.0
PACKAGE_RELEASE  ?= 1
PACKAGE_SRC      ?= $(DIR_BUILD)/src
PACKAGE_DEST     ?= $(DIR_BUILD)/pkg
PACKAGE_LOG      ?= extras/dev/logging/logs
PACKAGE_BASE     = $(PACKAGE_DEST)/$(pkg_base)-$(PACKAGE_VERSION)-$(PACKAGE_RELEASE)-x86_64.pkg.tar.zst
PACKAGE_DEV      = $(PACKAGE_DEST)/$(pkg_base)-dev-$(PACKAGE_VERSION)-$(PACKAGE_RELEASE)-any.pkg.tar.zst
PACKAGE_WEB      = $(PACKAGE_DEST)/$(pkg_base)-web-$(PACKAGE_VERSION)-$(PACKAGE_RELEASE)-x86_64.pkg.tar.zst
PACKAGE_GTK4     = $(PACKAGE_DEST)/$(pkg_base)-gtk4-$(PACKAGE_VERSION)-$(PACKAGE_RELEASE)-x86_64.pkg.tar.zst
PACKAGE_QT6      = $(PACKAGE_DEST)/$(pkg_base)-qt6-$(PACKAGE_VERSION)-$(PACKAGE_RELEASE)-x86_64.pkg.tar.zst
PACKAGE_PLASMOID = $(PACKAGE_DEST)/$(pkg_base)-plasmoid-$(PACKAGE_VERSION)-$(PACKAGE_RELEASE)-x86_64.pkg.tar.zst
AUDIT_TIMEOUT    ?= 900
AUDIT_ENV        = X3D_BUILD="$(abspath $(DIR_BUILD))" X3D_BIN="$(abspath $(BIN))"
TARGET_CLI       = $(BIN)/$(NAME_CLI)
TARGET_RUNTIME   = $(BIN)/$(NAME_RUNTIME)
TARGET_WRAPPER   = $(BIN)/$(NAME_WRAPPER)
TARGET_QT6_BIN   = $(BIN)/$(NAME_QT6)
TARGET_GTK_BIN   = $(BIN)/$(NAME_GTK)
TARGET_ZENITY_BIN = $(BIN)/$(NAME_ZENITY)
TARGET_GTK_BUILD_BIN = $(DIR_BUILD)/frontends/gtk4/$(NAME_GTK)
TARGET_KDIALOG_BIN = $(BIN)/x3d-toggle-kdialog
TARGET_SNI_BIN = $(BIN)/x3d-sni
TARGET_WEB_BIN = $(BIN)/x3d-toggle-web
TARGET_GTK_RES   = $(DIR_BUILD)/gtk-resources.c
TARGET_BPF_OBJECT = $(DIR_BUILD)/bpf.o
TARGET_BPF_SKEL   = $(DIR_BUILD)/bpf.skel.h
TARGET_RUNTIME_CONF = $(DIR_BUILD)/runtime.conf
GTK_RESOURCE_INPUTS = $(SRC_GTK4)/resources/gtk.gresource.xml \
                      $(SRC_GTK4)/resources/theme.css \
                      $(SRC_GTK4)/resources/theme-imperial.css \
                      $(SRC_GTK4)/resources/theme-lact.css \
                      $(SRC_GTK4)/resources/theme-adaptive.css \
                      $(SRC_GTK4)/resources/x3d-toggle.ui \
                      assets/logo.jpg assets/hero.png assets/emergency-warning.svg README.md \
                      docs/ARCHITECTURE.md docs/x3d-toggle.1.md \
                      docs/CUSTOM_CARDS.md docs/DISCLAIMER LICENSE \
                      src/cli/misc.c
TARGET_CCD       = $(DIR_BUILD)/ccd.c $(DIR_BUILD)/ccd.h
TARGET_UI        = $(DIR_BUILD)/xui.c $(DIR_BUILD)/xui.h
TARGET_FRAMEWORK = $(DIR_BUILD)/.framework_synced
TARGET_CONFIG    = $(DIR_BUILD)/config.h $(TARGET_RUNTIME_CONF)

HAS_QT6         := $(shell command -v cmake >/dev/null 2>&1 && pkg-config --exists Qt6Widgets 2>/dev/null && [ -f $(SRC_QT6)/CMakeLists.txt ] && echo 1 || echo 0)
ifeq ($(HAS_QT6),1)
OPT_QT6_TARGET   = $(TARGET_QT6_BIN)
else
OPT_QT6_TARGET   =
endif

HAS_GTK4        := $(shell pkg-config --exists gtk4 libadwaita-1 gio-unix-2.0 2>/dev/null && echo 1 || echo 0)
GTK4_PKG_CFLAGS  = $(shell pkg-config --cflags gtk4 libadwaita-1 gio-unix-2.0 2>/dev/null)
GTK4_PKG_LIBS    = $(shell pkg-config --libs gtk4 libadwaita-1 gio-unix-2.0 2>/dev/null)
GTK4_CFLAGS      = -Wall -O2 -Wextra -Werror=implicit-function-declaration -I$(DIR_BUILD) -Iinclude \
                   -I$(SRC)/frontend/common -I$(SRC)/frontend/common/cards -Iextras/stubs \
                   -I$(SRC_GTK4)/api -I$(SRC_GTK4) -I$(SRC_GTK4)/pages \
                   -I$(SRC_GTK4)/popups -I$(SRC_GTK4)/sni -I$(SRC)/frontend/zenity \
                   -DPACKAGE_VERSION_STR=\"$(PACKAGE_VERSION)\" \
                   -DDIR_BIN=\"$(DIR_BIN)\" \
                   -DDEV_BUILD_ENABLED=$(WITH_DEV) \
                   -DYCRUNCHER_BUILD_VERIFIED=$(YCRUNCHER_BUILD_VERIFIED) \
                   -D_GNU_SOURCE -DGUI_BUILD \
                   -DLIBC_NO_BOOTSTRAP -pthread -fPIE
GTK4_THREAD_LIBS = -pthread
GTK4_X11_PKG_CFLAGS = $(shell pkg-config --cflags gtk4-x11 2>/dev/null)
GTK4_X11_PKG_LIBS   = $(shell pkg-config --libs gtk4-x11 2>/dev/null)
GTK4_API_SRCS       = $(wildcard $(SRC_GTK4)/api/*.c)
GTK4_API_HEADERS    = $(wildcard $(SRC_GTK4)/api/*.h)
GTK4_API_INCLUDES   = -I$(DIR_BUILD) -Iinclude -I$(SRC_GTK4)/api -I$(SRC_GTK4) \
                      -DGUI_BUILD -DLIBC_NO_BOOTSTRAP
GTK4_API_CFLAGS     = $(GTK4_PKG_CFLAGS) $(GTK4_X11_PKG_CFLAGS)
GTK4_API_LIBS       = $(GTK4_PKG_LIBS) $(GTK4_X11_PKG_LIBS)
SRCS_GTK4        = $(wildcard $(SRC_GTK4)/core/*.c) \
                   $(wildcard $(SRC_GTK4)/api/*.c) \
                   $(wildcard $(SRC_GTK4)/pages/*.c) \
                   $(wildcard $(SRC_GTK4)/popups/*.c) \
                   $(wildcard $(SRC_GTK4)/sni/*.c)
SRCS_GTK4_DEPS   = $(SRCS_FRONTEND_COMMON) \
                   $(SRC)/frontend/common/desktop_session.c \
                   $(SRC)/frontend/common/cpu_telemetry.c \
                   $(SRC)/frontend/common/gpu_telemetry.c \
                   $(SRC)/frontend/common/telemetry_visual.c \
                   $(SRC)/ipc/worker.c $(SRC)/ipc/transport.c \
                   $(DIR_BUILD)/xui.c
SRCS_ZENITY      = $(SRC)/frontend/zenity/gtk_zenity.c
MAIN_ZENITY      = $(SRC)/frontend/zenity/x3d-toggle-zenity
ifeq ($(HAS_GTK4),1)
OPT_GTK_TARGET   = gtk
else
OPT_GTK_TARGET   =
endif

# Developer add-on: dev-diagnostics.c dispatch is compiled when WITH_DEV=1,
# while installing the optional developer payload requires `make install-dev`
# (or `make install INSTALL_DEV=1`).
WITH_DEV         ?= 1
ifeq ($(WITH_DEV),1)
YCRUNCHER_BUILD_VERIFIED ?= $(shell if command -v y-cruncher >/dev/null 2>&1 || [ -x /usr/bin/y-cruncher ] || [ -x /usr/local/bin/y-cruncher ] || [ -x /opt/y-cruncher/y-cruncher ] || [ -x /usr/lib/y-cruncher/y-cruncher ]; then echo 1; else echo 0; fi)
else
YCRUNCHER_BUILD_VERIFIED ?= 0
endif
INSTALL_DEV      ?= 0
SRCS_DEV         = $(if $(filter 1,$(WITH_DEV)),extras/dev/dev-diagnostics.c)

SRCS_CORE       = $(DIR_BUILD)/xui.c \
                  $(DIR_BUILD)/ccd.c \
                  $(SRC)/core/libc.c \
                  $(SRC)/core/sysfs.c \
                  $(SRC)/core/error.c \
                  $(SRC)/core/games.c \
                  $(SRC)/ipc/worker.c \
                  $(SRC)/ipc/transport.c \
                  $(SRC)/core/systemd.c \
                  $(SRC_RUNTIME)/config.c \
                  $(SRC_RUNTIME)/engine/modes.c \
                  $(SRC_RUNTIME)/engine/cppc.c \
                  extras/toolsets/diagnostics.c \
                  $(SRC)/core/affinity.c \
                  $(SRC)/core/aod.c \
                  $(SRC)/core/irq.c \
                  $(SRC)/core/stress.c \
                  $(SRC)/core/scheduler.c \
                  $(SRC)/core/network.c \
                  $(SRC)/core/policy.c \
                  $(SRC)/core/profiles.c \
                  $(SRC)/core/desktop.c

SRCS_CLI        = $(SRC)/cli/toggle.c \
                  $(SRC_CLI)/cli.c \
                  $(SRC_CLI)/misc.c \
                  $(SRC)/frontend/common/xui_adapter.c \
                  $(SRCS_DEV) \
                  $(SRCS_CORE)

SRCS_BACKEND_WEB = $(SRC)/frontend/common/model.c \
                   $(SRC)/frontend/common/buttons.c \
                   $(wildcard $(SRC)/frontend/common/cards/*.c)

SRCS_GUI        = $(SRC_CLI)/dialog.c \
                  $(SRC)/core/status.c

SRCS_RUNTIME    = $(SRC_RUNTIME)/service.c \
                  $(SRC_RUNTIME)/server.c \
                  $(SRC_RUNTIME)/session.c \
                  $(SRC)/ipc/socket.c \
                  $(SRC_POLLING)/polling.c \
                  $(SRC_RUNTIME)/engine/detection.c \
                  $(SRC_BPF)/bpf-user.c \
                  $(SRC)/core/status.c \
                  $(SRCS_BACKEND_WEB) \
                  $(SRCS_CORE)

DEST_POLLING    = $(DESTDIR)$(USR_LIBS)/polling
DEST_IPC        = $(DESTDIR)$(USR_LIBS)/ipc
DEST_BIN        = $(DESTDIR)$(USR_BIN)
DEST_LIBS       = $(DESTDIR)$(USR_LIBS)
DEST_MAN        = $(DESTDIR)$(USR_MAN)
DEST_ETC        = $(DESTDIR)$(DIR_BIN)
DEST_VAR        = $(DESTDIR)$(VAR)
DEST_SYS        = $(DESTDIR)$(SYS)
DEST_TOOLS      = $(DESTDIR)$(USR_LIBS)/extras/toolsets
DEST_FRAMEWORK  = $(DESTDIR)$(USR_LIBS)/framework
DEST_LOGS       = $(DESTDIR)$(VAR_LOGS)
DEST_AUDITS     = $(DESTDIR)$(VAR_AUDITS)
DEST_DUMPS      = $(DESTDIR)$(VAR_DUMPS)
DEST_RUN        = $(DESTDIR)$(RUN)

DEST_SYSTEMD    = $(DESTDIR)$(SYS_SYSTEMD)
DEST_UDEV       = $(DESTDIR)$(SYS_UDEV)
DEST_POLKIT     = $(DESTDIR)$(SYS_POLKIT)
DEST_POLKIT_ACTIONS = $(DESTDIR)$(SYS_POLKIT_ACTIONS)
DEST_SYSUSERS   = $(DESTDIR)$(SYS_SYSUSERS)
DEST_TMPFILES   = $(DESTDIR)$(SYS_TMPFILES)
DEST_APPS       = $(DESTDIR)$(USR_APPS)
DEST_PIXMAPS    = $(DESTDIR)$(USR_PIXMAPS)
DEST_FONTS      = $(DESTDIR)$(USR_FONTS)
DEST_DOC        = $(DESTDIR)$(USR_SHARE)/doc/$(pkg_base)

SRCS_WRAPPER    = $(SRC)/cli/run.c $(SRC)/core/status.c $(SRCS_CORE)

SRCS_FRONTEND_COMMON = $(SRC)/frontend/common/model.c \
                       $(SRC)/frontend/common/buttons.c \
                       $(SRC)/frontend/common/sni_core.c \
                       $(SRC)/frontend/common/ycruncher.c \
                       $(SRC)/frontend/common/ycruncher_facade.c \
                       $(wildcard $(SRC)/frontend/common/cards/*.c)
SRCS_FRONTEND_TEST_STUBS = extras/stubs/stubs_core.c
TARGET_COMMON_CHECK = $(DIR_BUILD)/frontends/common/.phase4-check
TARGET_COMMON_TEST = $(DIR_BUILD)/tests/phase4-common-test
TARGET_COMMON_HEADERS_TEST = $(DIR_BUILD)/tests/phase4-common-headers
TARGET_GTK_API_SMOKE = $(DIR_BUILD)/tests/phase5-api-smoke
TARGET_GTK_PHASE6_SMOKE = $(DIR_BUILD)/tests/phase6-frontend-smoke
TARGET_PHASE8_TEST = $(DIR_BUILD)/tests/phase8-backend-test
TARGET_PHASE9_TEST = $(DIR_BUILD)/tests/phase9-frontend-test
TARGET_PHASE10_CARD_TEST = $(DIR_BUILD)/tests/phase10-custom-cards-test
TARGET_PHASE11_TEST = $(DIR_BUILD)/tests/phase11-detection-test
TARGET_YCRUNCHER_TEST = $(DIR_BUILD)/tests/ycruncher-bridge-test

.PHONY: all clean uninstall uninstall-base uninstall-dev uninstall-gtk4 uninstall-qt6 uninstall-plasmoid uninstall-web purge prep build install install-base install-dev install-gtk4 install-qt6 install-plasmoid install-web package package-source audit audit-preflight audit-clang audit-cppcheck audit-shellcheck audit-valgrind framework setup deploy ux gui gtk qt6 kdialog sni plasmoid web webserver test-qt6 test-kdialog test-plasmoid test-backend-https test-web test-phase7 test-phase8 test-phase9 test-phase10 test-phase11 test-ycruncher probe-phase11 probe-phase11-restarts phase9a-check common-check test-common variant-check gtk-api-check test-gtk-api test-gtk-phase6 test-gtk gtk-core-check

all: build

FRAMEWORK_DEPS = framework/framework.sh framework/xui.sh framework/ccd.sh \
                 framework/ebpftool.sh framework/config.sh \
                 config/settings.conf config/games.conf config/irq.conf \
                 src/runtime/engine/bpf/bpf.c
DEV_VARIANT_FILE = $(DIR_BUILD)/.dev-variant

ifeq ($(filter clean uninstall uninstall-base uninstall-dev uninstall-gtk4 uninstall-qt6 uninstall-plasmoid uninstall-web purge,$(MAKECMDGOALS)),)
_CURRENT_DEV_VARIANT := $(if $(wildcard $(DEV_VARIANT_FILE)),$(shell cat $(DEV_VARIANT_FILE) 2>/dev/null),none)
ifneq ($(_CURRENT_DEV_VARIANT),$(WITH_DEV))
_DEV_VARIANT_SYNC := $(shell mkdir -p $(DIR_BUILD) && printf '%s\n' "$(WITH_DEV)" > $(DEV_VARIANT_FILE) && rm -f $(TARGET_CLI) $(TARGET_COMMON_CHECK) $(TARGET_COMMON_TEST) $(TARGET_COMMON_HEADERS_TEST))
endif
endif

$(TARGET_FRAMEWORK): $(FRAMEWORK_DEPS) | prep
ifndef SKIP_FRAMEWORK
	$(FRAMEWORK_ENV) X3D_FRAMEWORK=1 X3D_EXEC=1 sh ./framework/framework.sh --sync
endif
	touch $(TARGET_FRAMEWORK)

framework: $(TARGET_FRAMEWORK)

$(DEV_VARIANT_FILE): | prep
	@printf '%s\n' "$(WITH_DEV)" > $@

variant-check: | prep
	@current=none; \
	if [ -f $(DEV_VARIANT_FILE) ]; then current=$$(cat $(DEV_VARIANT_FILE)); fi; \
	if [ "$$current" != "$(WITH_DEV)" ]; then \
		printf '%s\n' "$(WITH_DEV)" > $(DEV_VARIANT_FILE); \
		rm -f $(TARGET_CLI) $(TARGET_COMMON_CHECK) $(TARGET_COMMON_TEST) $(TARGET_COMMON_HEADERS_TEST); \
	fi

$(TARGET_BPF_SKEL): $(TARGET_FRAMEWORK)
	@test -s $@ || { echo "Error: eBPF skeleton was not generated at $@" >&2; exit 1; }
	@touch $@

$(TARGET_BPF_OBJECT): $(TARGET_BPF_SKEL)
	@test -s $@ || { echo "Error: eBPF object was not generated at $@" >&2; exit 1; }
	@touch $@

$(TARGET_UI) $(TARGET_CCD) $(TARGET_CONFIG): $(TARGET_FRAMEWORK)
$(TARGET_COMMON_CHECK): $(SRCS_FRONTEND_COMMON) $(TARGET_FRAMEWORK) $(DEV_VARIANT_FILE) | prep
	mkdir -p $(DIR_BUILD)/frontends/common
	@for source in $(SRCS_FRONTEND_COMMON); do \
		object="$(DIR_BUILD)/frontends/common/$$(basename "$$source" .c).o"; \
		$(CC) $(CFLAGS) $(USER_CFLAGS) $(INCLUDES) -c "$$source" -o "$$object"; \
	done
	touch $@

common-check: $(TARGET_COMMON_CHECK)

$(TARGET_COMMON_TEST): tests/phase4_common_test.c $(SRCS_FRONTEND_COMMON) $(SRCS_FRONTEND_TEST_STUBS) $(SRC_IPC)/worker.c $(SRC_IPC)/transport.c $(TARGET_UI) $(TARGET_CCD) $(DEV_VARIANT_FILE)
	mkdir -p $(DIR_BUILD)/tests
	$(CC) -std=c11 -Wall -Wextra -Werror=implicit-function-declaration -D_GNU_SOURCE -DGUI_BUILD -DLIBC_NO_BOOTSTRAP $(INCLUDES) \
		tests/phase4_common_test.c $(SRCS_FRONTEND_COMMON) $(SRCS_FRONTEND_TEST_STUBS) $(SRC_IPC)/worker.c $(SRC_IPC)/transport.c $(DIR_BUILD)/xui.c -o $@ -lm

$(TARGET_COMMON_HEADERS_TEST): tests/phase4_common_headers.cpp $(SRC_IPC)/worker.c $(SRC_IPC)/transport.c $(SRC)/frontend/common/xui_adapter.c $(TARGET_UI) $(DEV_VARIANT_FILE)
	mkdir -p $(DIR_BUILD)/tests/headers
	$(CC) -std=c11 -D_GNU_SOURCE -DGUI_BUILD -DLIBC_NO_BOOTSTRAP $(INCLUDES) -c $(SRC_IPC)/worker.c -o $(DIR_BUILD)/tests/headers/worker.o
	$(CC) -std=c11 -D_GNU_SOURCE -DGUI_BUILD -DLIBC_NO_BOOTSTRAP $(INCLUDES) -c $(SRC_IPC)/transport.c -o $(DIR_BUILD)/tests/headers/transport.o
	$(CC) -std=c11 -D_GNU_SOURCE -DGUI_BUILD -DLIBC_NO_BOOTSTRAP $(INCLUDES) -c $(SRC)/frontend/common/xui_adapter.c -o $(DIR_BUILD)/tests/headers/xui_adapter.o
	$(CC) -std=c11 -D_GNU_SOURCE -DGUI_BUILD -DLIBC_NO_BOOTSTRAP $(INCLUDES) -c $(DIR_BUILD)/xui.c -o $(DIR_BUILD)/tests/headers/xui.o
	$(CXX) -std=c++17 -D_GNU_SOURCE -DGUI_BUILD -DLIBC_NO_BOOTSTRAP $(INCLUDES) tests/phase4_common_headers.cpp $(DIR_BUILD)/tests/headers/worker.o $(DIR_BUILD)/tests/headers/transport.o $(DIR_BUILD)/tests/headers/xui_adapter.o $(DIR_BUILD)/tests/headers/xui.o -o $@ -lm

test-common: $(TARGET_COMMON_TEST) $(TARGET_COMMON_HEADERS_TEST)
	$(TARGET_COMMON_TEST)
	$(TARGET_COMMON_HEADERS_TEST)

$(TARGET_PHASE9_TEST): tests/phase9_frontend_test.c $(SRCS_FRONTEND_COMMON) $(SRC_IPC)/worker.c $(SRC_IPC)/transport.c $(TARGET_UI) $(TARGET_CCD) | prep
	mkdir -p $(DIR_BUILD)/tests
	$(CC) -std=c11 -Wall -Wextra -Werror=implicit-function-declaration -D_GNU_SOURCE -DGUI_BUILD -DLIBC_NO_BOOTSTRAP $(INCLUDES) \
		$< $(filter-out $(SRC)/frontend/common/desktop_session.c,$(SRCS_FRONTEND_COMMON)) $(SRC_IPC)/worker.c $(SRC_IPC)/transport.c $(DIR_BUILD)/xui.c -o $@ -lm

test-phase9: $(TARGET_PHASE9_TEST)
	$(TARGET_PHASE9_TEST)

$(TARGET_PHASE10_CARD_TEST): tests/phase10_custom_cards_test.c $(SRCS_FRONTEND_COMMON) $(SRC_IPC)/worker.c $(SRC_IPC)/transport.c $(TARGET_UI) $(TARGET_CCD) | prep
	mkdir -p $(DIR_BUILD)/tests
	$(CC) -std=c11 -Wall -Wextra -Werror=implicit-function-declaration -D_GNU_SOURCE -DGUI_BUILD -DLIBC_NO_BOOTSTRAP $(INCLUDES) \
		$< $(SRCS_FRONTEND_COMMON) $(SRC_IPC)/worker.c $(SRC_IPC)/transport.c $(DIR_BUILD)/xui.c -o $@ -lm

test-phase10: $(TARGET_PHASE10_CARD_TEST)
	$(TARGET_PHASE10_CARD_TEST)
	sh tests/phase10_package_layout_test.sh

$(TARGET_YCRUNCHER_TEST): tests/ycruncher_bridge_test.c $(SRC)/frontend/common/ycruncher.c $(SRC)/frontend/common/ycruncher.h $(SRC)/frontend/common/ycruncher_facade.c $(SRC)/frontend/common/ycruncher_facade.h $(TARGET_UI) | prep
	mkdir -p $(DIR_BUILD)/tests
	$(CC) -std=c11 -Wall -Wextra -Wpedantic -Werror=implicit-function-declaration \
		-D_GNU_SOURCE -DGUI_BUILD -DLIBC_NO_BOOTSTRAP -DDIR_BIN=\"$(DIR_BIN)\" \
		-I$(DIR_BUILD) -Iinclude -I$(SRC)/frontend/common \
		tests/ycruncher_bridge_test.c $(SRC)/frontend/common/ycruncher.c \
		$(SRC)/frontend/common/ycruncher_facade.c $(DIR_BUILD)/xui.c -o $@

test-ycruncher: $(TARGET_YCRUNCHER_TEST)
	$(TARGET_YCRUNCHER_TEST)

audit: audit-clang audit-cppcheck audit-shellcheck audit-valgrind

audit-preflight:
	@for tool in timeout bear clang-tidy cppcheck shellcheck valgrind; do \
		command -v "$$tool" >/dev/null 2>&1 || { \
			echo "Required Phase 10 audit tool is missing: $$tool" >&2; \
			exit 1; \
		}; \
	done

audit-clang: audit-preflight framework
	$(AUDIT_ENV) timeout $(AUDIT_TIMEOUT) \
		sh extras/dev/dev-toolsets/clang.sh --report

audit-cppcheck: audit-preflight framework
	$(AUDIT_ENV) timeout $(AUDIT_TIMEOUT) \
		sh extras/dev/dev-toolsets/cppcheck.sh --report

audit-shellcheck: audit-preflight
	$(AUDIT_ENV) timeout $(AUDIT_TIMEOUT) \
		sh extras/dev/dev-toolsets/shellcheck.sh --report

audit-valgrind: audit-preflight build
	$(AUDIT_ENV) timeout $(AUDIT_TIMEOUT) \
		sh extras/dev/dev-toolsets/valgrind.sh --report

phase9a-check:
	@test -z "$$(rg -n '\bui_[A-Za-z0-9_]+' src/frontend/gtk4 --glob '*.{c,h}' || true)"
	@test -z "$$(rg -n '\bStubState\b|stubs_core_' src/frontend --glob '*.{c,h,cpp,hpp}' || true)"
	@test -z "$$(rg -n '\bipc_[A-Za-z0-9_]+' src/frontend/gtk4 --glob '*.{c,h}' | grep -v 'ipc_proto.h' | grep -v 'ipc_wait_process' || true)"
	@test -z "$$(rg -n '\b(x3d_|gui_|dameon_)[A-Za-z0-9_]*[[:space:]]*\(' src/frontend --glob '*.{c,h,cpp,hpp}' || true)"
	@test -z "$$(rg -n '\bX3d[A-Za-z0-9_]+' src/frontend --glob '*.{c,h,cpp,hpp}' || true)"
	@test -f tests/phase9a_rename_manifest.txt
	@echo "phase9a-naming-ok"

gtk-api-check: $(TARGET_GTK_RES)
ifeq ($(HAS_GTK4),1)
	$(CC) -std=c11 -fsyntax-only -Isrc/frontend/gtk4/api tests/phase5_api_headers.c
	$(CXX) -std=c++17 -fsyntax-only -Isrc/frontend/gtk4/api tests/phase5_api_headers.cpp
	mkdir -p $(DIR_BUILD)/frontends/gtk-api
	@for source in $(GTK4_API_SRCS); do \
		object="$(DIR_BUILD)/frontends/gtk-api/$$(basename "$$source" .c).o"; \
		$(CC) -std=c11 -Wall -Wextra -Werror=implicit-function-declaration $(GTK4_API_CFLAGS) $(GTK4_API_INCLUDES) -c "$$source" -o "$$object"; \
	done
	$(MAKE) gtk-core-check
	@if command -v xmllint >/dev/null 2>&1; then \
		xmllint --noout $(SRC_GTK4)/resources/x3d-toggle.ui; \
	fi
else
	@echo "GTK4 API check skipped: gtk4/libadwaita development files unavailable."
endif

gtk-core-check:
	@for source in $(wildcard $(SRC_GTK4)/core/*.c) $(wildcard $(SRC_GTK4)/pages/*.c) $(wildcard $(SRC_GTK4)/popups/*.c); do \
		$(CC) -std=c11 -w -fsyntax-only -Werror=implicit-function-declaration \
			-DGUI_BUILD -DLIBC_NO_BOOTSTRAP -I$(DIR_BUILD) -Iinclude \
			-I$(SRC)/frontend/common -I$(SRC)/frontend/common/cards -Iextras/stubs \
			-I$(SRC_GTK4)/api -I$(SRC_GTK4) -I$(SRC_GTK4)/pages \
			-I$(SRC_GTK4)/popups -I$(SRC_GTK4)/sni -I$(SRC)/frontend/zenity "$$source" || exit 1; \
	done
	$(CXX) -std=c++17 -fsyntax-only -D_GNU_SOURCE -DGUI_BUILD -DLIBC_NO_BOOTSTRAP \
		-I$(DIR_BUILD) -Iinclude -I$(SRC)/frontend/common -I$(SRC)/frontend/common/cards \
		-Iextras/stubs -I$(SRC_GTK4)/api -I$(SRC_GTK4) \
		-I$(SRC_GTK4)/pages -I$(SRC_GTK4)/popups tests/phase6_headers.cpp

$(TARGET_GTK_API_SMOKE): tests/phase5_api_smoke.c $(GTK4_API_SRCS) $(GTK4_API_HEADERS) $(TARGET_GTK_RES)
ifeq ($(HAS_GTK4),1)
	mkdir -p $(DIR_BUILD)/tests
	$(CC) -std=c11 -Wall -Wextra -Werror=implicit-function-declaration $(GTK4_API_CFLAGS) $(GTK4_API_INCLUDES) \
		tests/phase5_api_smoke.c $(GTK4_API_SRCS) $(TARGET_GTK_RES) -o $@ $(GTK4_API_LIBS) -lm
endif

test-gtk-api: gtk-api-check $(TARGET_GTK_API_SMOKE)
ifeq ($(HAS_GTK4),1)
	$(if $(XVFB_RUN),$(XVFB_RUN),$(shell command -v xvfb-run 2>/dev/null || true)) $(TARGET_GTK_API_SMOKE)
endif

$(TARGET_GTK_PHASE6_SMOKE): tests/phase6_frontend_smoke.c $(filter-out $(SRC_GTK4)/core/gtk.c,$(SRCS_GTK4)) $(SRCS_GTK4_DEPS) $(SRCS_ZENITY) $(GTK4_API_HEADERS) $(TARGET_GTK_RES)
ifeq ($(HAS_GTK4),1)
	mkdir -p $(DIR_BUILD)/tests
	$(CC) -std=c11 -Wall -Wextra -Werror=implicit-function-declaration -DX3D_ZENITY_NATIVE_GTK4 $(GTK4_PKG_CFLAGS) $(GTK4_X11_PKG_CFLAGS) $(GTK4_CFLAGS) \
		$< $(filter-out $(SRC_GTK4)/core/gtk.c,$(SRCS_GTK4)) $(SRCS_ZENITY) $(TARGET_GTK_RES) $(SRCS_GTK4_DEPS) \
		-o $@ $(GTK4_PKG_LIBS) $(GTK4_X11_PKG_LIBS) $(GTK4_THREAD_LIBS) -lm -ldl
endif

test-gtk-phase6: gtk-core-check $(TARGET_GTK_PHASE6_SMOKE)
ifeq ($(HAS_GTK4),1)
	$(if $(XVFB_RUN),$(XVFB_RUN),$(shell command -v xvfb-run 2>/dev/null || true)) $(TARGET_GTK_PHASE6_SMOKE)
endif

test-gtk: test-gtk-api test-gtk-phase6

build: common-check $(TARGET_CLI) $(TARGET_RUNTIME) $(TARGET_WRAPPER) $(TARGET_BPF_OBJECT) $(TARGET_BPF_SKEL)
	@if [ -n "$$SUDO_USER" ] && [ "$$SUDO_USER" != "root" ]; then \
		chown -R "$$SUDO_USER:$$(id -gn "$$SUDO_USER")" $(BIN) $(DIR_BUILD) $(QT6_BUILD) 2>/dev/null || true; \
	fi

$(TARGET_GTK_RES): $(GTK_RESOURCE_INPUTS) | prep
	glib-compile-resources --sourcedir=$(SRC_GTK4)/resources --generate-source --target=$(TARGET_GTK_RES) $(SRC_GTK4)/resources/gtk.gresource.xml

$(TARGET_GTK_BUILD_BIN): $(SRCS_GTK4) $(SRCS_GTK4_DEPS) $(GTK4_API_HEADERS) $(TARGET_GTK_RES) $(TARGET_UI) $(TARGET_CONFIG) $(TARGET_FRAMEWORK) | prep
	mkdir -p $(DIR_BUILD)/frontends/gtk4
	$(CC) $(GTK4_PKG_CFLAGS) $(GTK4_X11_PKG_CFLAGS) $(GTK4_CFLAGS) $(SRCS_GTK4) $(TARGET_GTK_RES) $(SRCS_GTK4_DEPS) -o $(TARGET_GTK_BUILD_BIN) $(GTK4_PKG_LIBS) $(GTK4_X11_PKG_LIBS) $(GTK4_THREAD_LIBS) -lm -ldl $(HARDEN_LDFLAGS)

$(TARGET_ZENITY_BIN): $(SRCS_ZENITY) $(MAIN_ZENITY) | prep
ifeq ($(HAS_GTK4),1)
	$(CC) $(GTK4_PKG_CFLAGS) -std=c11 -O2 -fPIE -Wall -Wextra -Werror -D_POSIX_C_SOURCE=200809L \
		-DX3D_ZENITY_NATIVE_GTK4 \
		-Isrc/frontend/zenity -x c $(SRCS_ZENITY) $(MAIN_ZENITY) \
		-o $(TARGET_ZENITY_BIN) $(GTK4_PKG_LIBS) $(HARDEN_LDFLAGS)
else
	$(CC) -std=c11 -O2 -fPIE -Wall -Wextra -Werror -D_POSIX_C_SOURCE=200809L \
		-Isrc/frontend/zenity -x c $(SRCS_ZENITY) $(MAIN_ZENITY) \
		-o $(TARGET_ZENITY_BIN) $(HARDEN_LDFLAGS)
endif

$(TARGET_CLI): $(SRCS_CLI) $(SRCS_GUI) $(TARGET_UI) $(TARGET_CCD) $(TARGET_FRAMEWORK) $(DEV_VARIANT_FILE)
	$(CC) $(CFLAGS) -fPIE $(USER_CFLAGS) $(CLI) $(INCLUDES) $(SRCS_CLI) $(SRCS_GUI) -o $(TARGET_CLI) $(LIBS) $(HARDEN_LDFLAGS)

$(TARGET_RUNTIME): $(SRCS_RUNTIME) $(TARGET_UI) $(TARGET_CCD) $(TARGET_BPF_SKEL) $(TARGET_FRAMEWORK)
	$(CC) $(CFLAGS) -fPIE $(USER_CFLAGS) $(BACKEND) -DIPC_SERVER_BUILD $(INCLUDES) $(SRCS_RUNTIME) -o $(TARGET_RUNTIME) $(LIBS) -lssl -lcrypto $(HARDEN_LDFLAGS)

$(TARGET_WRAPPER): $(SRCS_WRAPPER) $(TARGET_UI) $(TARGET_CCD) $(TARGET_FRAMEWORK)
	$(CC) $(CFLAGS) -fPIE $(USER_CFLAGS) $(BACKEND) $(CLI) $(INCLUDES) $(SRCS_WRAPPER) -o $(TARGET_WRAPPER) $(LIBS) $(HARDEN_LDFLAGS)

prep:
	mkdir -p $(BIN) $(DIR_BUILD)

package-source: | prep
	mkdir -p $(PACKAGE_SRC) $(PACKAGE_DEST) $(PACKAGE_LOG)
	@set -eu; \
		raw_file_list="$(PACKAGE_SRC)/source-files.raw"; \
		file_list="$(PACKAGE_SRC)/source-files.list"; \
		trap 'rm -f "$$raw_file_list" "$$file_list"' EXIT; \
		git ls-files -z --cached --others --exclude-standard > "$$raw_file_list"; \
		xargs -0r sh -c 'for path do \
			if [ -e "$$path" ] || [ -L "$$path" ]; then \
				printf "%s\0" "$$path"; \
			fi; \
		done' sh < "$$raw_file_list" > "$$file_list"; \
		tar \
			--null \
			-C $(CURDIR) \
			--transform='s,^,$(pkg_base)-$(PACKAGE_VERSION)/,' \
			--files-from="$$file_list" \
			-czf $(PACKAGE_SRC)/$(pkg_base)-$(PACKAGE_VERSION).tar.gz

package: package-source
	rm -f $(PACKAGE_BASE) $(PACKAGE_DEV) $(PACKAGE_WEB) \
		$(PACKAGE_GTK4) $(PACKAGE_QT6) $(PACKAGE_PLASMOID) $(PACKAGE_DEST)/.SRCINFO \
		$(PACKAGE_DEST)/$(pkg_base)-dev-$(PACKAGE_VERSION)-$(PACKAGE_RELEASE)-x86_64.pkg.tar.zst
	cd packaging && \
		BUILDDIR="$(abspath $(PACKAGE_SRC))" \
		PKGDEST="$(abspath $(PACKAGE_DEST))" \
		SRCDEST="$(abspath $(PACKAGE_SRC))" \
		SRCPKGDEST="$(abspath $(PACKAGE_SRC))" \
		LOGDEST="$(abspath $(PACKAGE_LOG))" \
		makepkg -Cc --skipchecksums
	cd packaging && \
		BUILDDIR="$(abspath $(PACKAGE_SRC))" \
		PKGDEST="$(abspath $(PACKAGE_DEST))" \
		SRCDEST="$(abspath $(PACKAGE_SRC))" \
		SRCPKGDEST="$(abspath $(PACKAGE_SRC))" \
		LOGDEST="$(abspath $(PACKAGE_LOG))" \
		makepkg --printsrcinfo > "$(abspath $(PACKAGE_DEST))/.SRCINFO"
	@if command -v namcap >/dev/null 2>&1; then \
		output="$$(namcap packaging/PKGBUILD $(PACKAGE_BASE) $(PACKAGE_DEV) \
			$(PACKAGE_WEB) $(PACKAGE_GTK4) $(PACKAGE_QT6) $(PACKAGE_PLASMOID) 2>&1)"; \
		status=$$?; \
		printf '%s\n' "$$output"; \
		if [ "$$status" -ne 0 ] || \
		   printf '%s\n' "$$output" | grep -q ' E: '; then \
			echo "ERROR: namcap reported a package error." >&2; \
			[ "$$status" -ne 0 ] || status=1; \
			exit "$$status"; \
		fi; \
	else \
		echo "namcap unavailable; package metadata audit skipped"; \
	fi

qt6: $(TARGET_FRAMEWORK) | prep
	$(FRAMEWORK_ENV) X3D_EXEC=1 X3D_BUILD_ONLY=1 sh ./framework/qt6.sh

gtk: $(TARGET_GTK_BUILD_BIN) $(TARGET_ZENITY_BIN)
	install -m755 $(TARGET_GTK_BUILD_BIN) $(TARGET_GTK_BIN)

ux gui: build
	$(FRAMEWORK_ENV) X3D_EXEC=1 sh ./framework/qt6.sh

kdialog: $(TARGET_FRAMEWORK) | prep
	$(FRAMEWORK_ENV) X3D_EXEC=1 X3D_BUILD_ONLY=1 sh ./framework/kdialog.sh

sni: kdialog

plasmoid: $(TARGET_FRAMEWORK) | prep
	$(FRAMEWORK_ENV) X3D_EXEC=1 X3D_BUILD_ONLY=1 sh ./framework/plasmoid.sh

web webserver: $(TARGET_FRAMEWORK) | prep
	$(FRAMEWORK_ENV) X3D_EXEC=1 X3D_BUILD_ONLY=1 sh ./framework/webserver.sh

test-qt6: $(TARGET_FRAMEWORK) | prep
	cmake -S $(SRC_QT6) -B $(DIR_BUILD)/tests/qt6 \
		-DX3D_BUILD_DIR="$(abspath $(DIR_BUILD))" -Wno-author
	cmake --build $(DIR_BUILD)/tests/qt6 --parallel
	ctest --test-dir $(DIR_BUILD)/tests/qt6 --output-on-failure

test-kdialog: kdialog
	$(TARGET_KDIALOG_BIN) --help >/dev/null
	cmake -S src/frontend/kdialog -B $(DIR_BUILD)/tests/kdialog \
		-DX3D_BUILD_DIR="$(abspath $(DIR_BUILD))" \
		-DBUILD_TESTING=ON -DCMAKE_BUILD_TYPE=Debug -Wno-author
	cmake --build $(DIR_BUILD)/tests/kdialog --parallel
	ctest --test-dir $(DIR_BUILD)/tests/kdialog --output-on-failure

test-plasmoid: $(TARGET_FRAMEWORK) | prep
	cmake -S src/frontend/plasmoid -B $(DIR_BUILD)/tests/plasmoid \
		-DX3D_BUILD_DIR="$(abspath $(DIR_BUILD))" \
		-DBUILD_TESTING=ON -DCMAKE_BUILD_TYPE=Debug -Wno-author
	cmake --build $(DIR_BUILD)/tests/plasmoid --parallel
	ctest --test-dir $(DIR_BUILD)/tests/plasmoid --output-on-failure

test-backend-https: | prep
	@tls_dir="$(DIR_BUILD)/tests/phase7-backend-tls"; \
	mkdir -p "$$tls_dir"; \
	openssl req -x509 -newkey rsa:2048 -nodes -days 1 \
		-subj "/CN=127.0.0.1" -addext "subjectAltName=IP:127.0.0.1" \
		-keyout "$$tls_dir/server.key" -out "$$tls_dir/server.crt" \
		>/dev/null 2>&1; \
	$(CC) -std=c11 -D_GNU_SOURCE -DSYSTEM_LIBC_BUILD -DLIBC_NO_BOOTSTRAP \
		-DIPC_SERVER_BUILD \
		-I$(DIR_BUILD) -Iinclude -Isrc/frontend/common -Isrc/frontend/common/cards \
		-Isrc/runtime -Iextras/stubs \
		tests/phase7_backend_https_test.c src/runtime/server.c \
		src/runtime/session.c \
		src/frontend/common/model.c src/frontend/common/buttons.c \
		$(wildcard src/frontend/common/cards/*.c) src/ipc/worker.c \
		src/ipc/transport.c $(DIR_BUILD)/xui.c -lssl -lcrypto -lpthread -lm \
		-o $(DIR_BUILD)/tests/phase7-backend-https; \
	$(DIR_BUILD)/tests/phase7-backend-https "$$tls_dir/server.crt" \
		"$$tls_dir/server.key"

test-web: webserver | prep
	cd src/frontend/webserver && CGO_ENABLED=0 go test ./... && CGO_ENABLED=0 go vet ./...

test-phase7: test-qt6 test-kdialog test-backend-https test-web

$(TARGET_PHASE8_TEST): tests/phase8_backend_test.c include/network.h include/policy.h include/profiles.h include/desktop.h include/scheduler.h include/cppc.h include/modes.h include/ipc_proto.h src/core/network.c src/core/policy.c src/core/profiles.c src/core/desktop.c src/core/scheduler.c src/core/affinity.c src/core/irq.c src/core/status.c src/runtime/engine/cppc.c src/runtime/engine/modes.c src/runtime/engine/polling/polling.c src/ipc/transport.c src/core/sysfs.c extras/toolsets/diagnostics.c src/core/libc.c $(TARGET_CCD) $(TARGET_UI) | prep
	mkdir -p $(DIR_BUILD)/tests
	$(CC) -std=c11 -Wall -Wextra -Werror=implicit-function-declaration \
		-ffunction-sections -fdata-sections -D_GNU_SOURCE -DBACKEND \
		-DIPC_SERVER_BUILD -DLIBC_NO_BOOTSTRAP -I$(DIR_BUILD) -Iinclude \
		-Isrc/runtime -Isrc/cli -Isrc/runtime/engine \
		-Isrc/runtime/engine/polling -Isrc/runtime/engine/bpf \
		$< src/core/network.c src/core/policy.c src/core/profiles.c src/core/desktop.c src/core/scheduler.c \
		src/core/affinity.c src/core/irq.c src/core/status.c \
		src/runtime/engine/cppc.c src/runtime/engine/modes.c \
		src/runtime/engine/polling/polling.c src/ipc/transport.c \
		extras/toolsets/diagnostics.c src/core/sysfs.c src/core/libc.c \
		$(DIR_BUILD)/ccd.c $(DIR_BUILD)/xui.c -Wl,--gc-sections -o $@ -lm

test-phase8: $(TARGET_PHASE8_TEST)
	$(TARGET_PHASE8_TEST)

$(TARGET_PHASE11_TEST): tests/phase11_detection_test.c $(SRC_BPF)/bpf-user.c $(SRC_RUNTIME)/engine/detection.c $(TARGET_BPF_SKEL) $(TARGET_UI) | prep
	mkdir -p $(DIR_BUILD)/tests
	$(CC) -std=c11 -Wall -Wextra -Werror=implicit-function-declaration \
		-D_GNU_SOURCE -DBACKEND -DBPF_USER_TESTING -DSYSTEM_LIBC_BUILD \
		-DLIBC_NO_BOOTSTRAP -I$(DIR_BUILD) -Iinclude \
		-Isrc/runtime -Isrc/runtime/engine -Isrc/runtime/engine/polling \
		-Isrc/runtime/engine/bpf \
		tests/phase11_detection_test.c $(SRC_BPF)/bpf-user.c \
		$(SRC_RUNTIME)/engine/detection.c $(DIR_BUILD)/xui.c -o $@ -lbpf

test-phase11: $(TARGET_PHASE11_TEST) $(TARGET_RUNTIME)
	$(TARGET_PHASE11_TEST)
	PHASE11_BUILD_DIR="$(abspath $(DIR_BUILD))" \
		PHASE11_RUNTIME="$(abspath $(TARGET_RUNTIME))" \
		sh tests/phase11_static_test.sh

probe-phase11: $(TARGET_PHASE11_TEST)
	$(TARGET_PHASE11_TEST) --probe-real

probe-phase11-restarts: $(TARGET_PHASE11_TEST)
	$(TARGET_PHASE11_TEST) --probe-restarts

install: install-base $(if $(filter 1,$(INSTALL_DEV)),install-dev)
	@echo ""
	@echo "============================================================================"
	@echo ""
	@echo "    Install complete. Run 'sudo make setup' to configure."
	@echo ""
	@echo "============================================================================"

install-base: build
	install -dm755 $(DEST_BIN)
	install -m755 $(BIN)/x3d-toggle $(DEST_BIN)/x3d-toggle
	install -m755 $(BIN)/x3d-toggle-runtime $(DEST_BIN)/x3d-toggle-runtime
	install -m755 $(BIN)/x3d-toggle-run $(DEST_BIN)/x3d-toggle-run
	ln -sf $(NAME_CLI) $(DEST_BIN)/x3d
	ln -sf x3d-toggle-run $(DEST_BIN)/x3d-run

	install -dm755 $(DEST_LIBS)
	install -m644 $(DIR_BUILD)/xui.h $(DEST_LIBS)/xui.h
	install -m644 $(DIR_BUILD)/ccd.h $(DEST_LIBS)/ccd.h

	install -dm755 $(DEST_POLLING)
	install -m644 $(SRC_POLLING)/polling.c $(DEST_POLLING)/polling.c
	install -m644 $(SRC_POLLING)/polling.h $(DEST_POLLING)/polling.h

	install -dm755 $(DEST_IPC)
	install -m644 $(SRC_IPC)/socket.c $(DEST_IPC)/socket.c
	install -m644 $(SRC_IPC)/worker.c $(DEST_IPC)/worker.c
	install -m644 include/ipc.h $(DEST_IPC)/ipc.h

	install -dm755 $(DEST_ETC)
	install -m644 config/settings.conf $(DEST_ETC)/settings.conf
	install -m644 config/irq.conf $(DEST_ETC)/irq.conf
	install -m644 config/games.conf $(DEST_ETC)/games.conf
	install -m644 config/networking.conf $(DEST_ETC)/networking.conf
	install -m644 config/advanced.conf $(DEST_ETC)/advanced.conf
	@if [ -n "$(DESTDIR)" ]; then \
		install -m644 $(TARGET_RUNTIME_CONF) $(DEST_ETC)/runtime.conf; \
	elif [ -f $(DEST_ETC)/daemon.conf ]; then \
		[ -f $(DEST_ETC)/runtime.conf ] || \
			install -m600 $(DEST_ETC)/daemon.conf $(DEST_ETC)/runtime.conf; \
		rm -f $(DEST_ETC)/daemon.conf; \
	elif [ ! -f $(DEST_ETC)/runtime.conf ]; then \
		install -m600 $(TARGET_RUNTIME_CONF) $(DEST_ETC)/runtime.conf; \
	fi
	install -dm750 $(DEST_ETC)/profiles
	install -dm755 $(DEST_ETC)/cards.d
	install -m644 config/cards.d/example.card.conf.disabled $(DEST_ETC)/cards.d/example.card.conf.disabled
	install -dm755 $(DESTDIR)$(ETC)/security/limits.d
	install -m644 packaging/99-x3d-toggle-limits.conf $(DESTDIR)$(ETC)/security/limits.d/99-x3d-toggle.conf
	@if [ -z "$(DESTDIR)" ]; then \
		printf "%s\n" "$(CURDIR)" > $(DEST_ETC)/source_root; \
		chmod 644 $(DEST_ETC)/source_root; \
	fi

	install -dm755 $(DEST_TOOLS)
	install -dm755 $(DEST_FRAMEWORK)
	rm -rf $(DEST_LIBS)/scripts
	$(FRAMEWORK_ENV) X3D_FRAMEWORK=1 X3D_EXEC=1 DESTDIR="$(DESTDIR)" sh ./framework/framework.sh --install base
	install -dm755 $(DEST_PIXMAPS) $(DEST_APPS)
	install -m644 assets/logo.png $(DEST_PIXMAPS)/logo.png
	install -m644 packaging/x3d-toggle.desktop $(DEST_APPS)/x3d-toggle.desktop
	install -dm755 $(DESTDIR)$(USR_SHARE)/icons/hicolor/scalable/apps
	install -m644 assets/logo.svg $(DESTDIR)$(USR_SHARE)/icons/hicolor/scalable/apps/logo.svg
	install -dm755 $(DESTDIR)$(USR_SHARE)/icons/hicolor/scalable/status
	install -m644 assets/icons/x3d-toggle-symbolic.svg $(DESTDIR)$(USR_SHARE)/icons/hicolor/scalable/status/x3d-toggle-symbolic.svg
	install -m644 assets/icons/x3d-toggle-cache-symbolic.svg $(DESTDIR)$(USR_SHARE)/icons/hicolor/scalable/status/x3d-toggle-cache-symbolic.svg
	install -m644 assets/icons/x3d-toggle-freq-symbolic.svg $(DESTDIR)$(USR_SHARE)/icons/hicolor/scalable/status/x3d-toggle-freq-symbolic.svg
	install -m644 assets/icons/x3d-toggle-attention-symbolic.svg $(DESTDIR)$(USR_SHARE)/icons/hicolor/scalable/status/x3d-toggle-attention-symbolic.svg

	install -dm755 $(DEST_FONTS)
	install -m644 "assets/fonts/Cinzel-VariableFont_wght.ttf" "assets/fonts/Inter-Italic-VariableFont_opsz,wght.ttf" "assets/fonts/Inter-VariableFont_opsz,wght.ttf" "assets/fonts/ShareTechMono-Regular.ttf" $(DEST_FONTS)/

	install -dm755 $(DESTDIR)$(USR_MAN1)
	install -m644 docs/x3d-toggle.1 $(DESTDIR)$(USR_MAN1)/x3d-toggle.1
	install -dm755 $(DEST_DOC)
	install -m644 docs/CUSTOM_CARDS.md $(DEST_DOC)/CUSTOM_CARDS.md
	install -m644 README.md $(DEST_DOC)/README.md

	@if [ -z "$(DESTDIR)" ]; then \
		command -v udevadm >/dev/null 2>&1 || { echo "Error: 'udevadm' not found; cannot reload udev rules." >&2; exit 1; }; \
		udevadm control --reload-rules && udevadm trigger || { echo "Error: failed to reload/trigger udev rules." >&2; exit 1; }; \
		command -v systemd-sysusers >/dev/null 2>&1 || { echo "Error: 'systemd-sysusers' not found; cannot create system users/groups." >&2; exit 1; }; \
		systemd-sysusers || { echo "Error: systemd-sysusers failed." >&2; exit 1; }; \
		command -v systemd-tmpfiles >/dev/null 2>&1 || { echo "Error: 'systemd-tmpfiles' not found; cannot create tmpfiles entries." >&2; exit 1; }; \
		systemd-tmpfiles --create $(DEST_TMPFILES)/x3d-toggle-tmpfiles.conf || { echo "Error: systemd-tmpfiles --create failed for $(DEST_TMPFILES)/x3d-toggle-tmpfiles.conf." >&2; exit 1; }; \
		chown x3d-toggle:x3d-toggle $(DESTDIR)$(VAR_LOG) $(DEST_LOGS) \
			$(DEST_AUDITS) $(DEST_DUMPS); \
		chmod 2775 $(DESTDIR)$(VAR_LOG) $(DEST_LOGS) $(DEST_AUDITS) $(DEST_DUMPS); \
		find $(DESTDIR)$(VAR_LOG) -mindepth 1 -type d ! -type l -exec chmod 2775 {} + 2>/dev/null || true; \
		find $(DESTDIR)$(VAR_LOG) -mindepth 1 \( ! -user x3d-toggle -o ! -group x3d-toggle \) \
			-exec chown -h x3d-toggle:x3d-toggle {} + 2>/dev/null || true; \
		systemctl daemon-reload; \
		command -v fc-cache >/dev/null 2>&1 && fc-cache -f $(DEST_FONTS) || true; \
		command -v gtk-update-icon-cache >/dev/null 2>&1 && gtk-update-icon-cache -f -t $(DESTDIR)$(USR_SHARE)/icons/hicolor || true; \
		DIR_ETC="$(DIR_BIN)" sh ./framework/ycruncher.sh --probe-install || true; \
	fi

install-dev: | prep
	install -dm755 $(DEST_LIBS)/extras/dev/dev-toolsets
	install -dm755 $(DEST_LIBS)/extras/dev/dev-toolsets/codeql
	install -m755 extras/dev/dev-toolsets/debug.sh $(DEST_LIBS)/extras/dev/dev-toolsets/debug.sh
	install -m755 extras/dev/dev-toolsets/clang.sh $(DEST_LIBS)/extras/dev/dev-toolsets/clang.sh
	install -m755 extras/dev/dev-toolsets/cppcheck.sh $(DEST_LIBS)/extras/dev/dev-toolsets/cppcheck.sh
	install -m755 extras/dev/dev-toolsets/shellcheck.sh $(DEST_LIBS)/extras/dev/dev-toolsets/shellcheck.sh
	install -m755 extras/dev/dev-toolsets/valgrind.sh $(DEST_LIBS)/extras/dev/dev-toolsets/valgrind.sh
	install -m755 extras/dev/dev-toolsets/lint-common.sh $(DEST_LIBS)/extras/dev/dev-toolsets/lint-common.sh
	install -m644 extras/dev/dev-toolsets/codeql/codeql-config.yml $(DEST_LIBS)/extras/dev/dev-toolsets/codeql/codeql-config.yml
	install -m755 extras/dev/dev-toolsets/codeql/install-deps.sh $(DEST_LIBS)/extras/dev/dev-toolsets/codeql/install-deps.sh
	install -m644 extras/dev/dev-README.md $(DEST_LIBS)/extras/dev/dev-README.md
	install -dm755 $(DEST_SYSTEMD) $(DEST_POLKIT)
	install -m644 packaging/x3d-toggle-debug.service $(DEST_SYSTEMD)/x3d-toggle-debug.service
	install -m644 packaging/50-x3d-toggle-dev.rules $(DEST_POLKIT)/50-x3d-toggle-dev.rules

install-gtk4: gtk
	install -dm755 $(DEST_BIN) $(DEST_APPS)
	install -m755 $(TARGET_GTK_BIN) $(DEST_BIN)/$(NAME_GTK)
	install -m755 $(TARGET_ZENITY_BIN) $(DEST_BIN)/$(NAME_ZENITY)
	install -m644 src/frontend/zenity/x3d-toggle-zenity.desktop $(DEST_APPS)/x3d-toggle-zenity.desktop

install-qt6: qt6 kdialog
	install -dm755 $(DEST_BIN) $(DEST_APPS)
	install -m755 $(TARGET_QT6_BIN) $(DEST_BIN)/$(NAME_QT6)
	install -m755 $(TARGET_KDIALOG_BIN) $(DEST_BIN)/x3d-toggle-kdialog
	install -m755 $(TARGET_SNI_BIN) $(DEST_BIN)/x3d-sni
	install -m644 src/frontend/kdialog/x3d-toggle-kdialog.desktop $(DEST_APPS)/x3d-toggle-kdialog.desktop

install-plasmoid: plasmoid
	DESTDIR="$(DESTDIR)" cmake --install $(DIR_BUILD)/frontends/plasmoid

install-web: web
	install -dm755 $(DEST_BIN) $(DEST_SYSTEMD)
	install -m755 $(TARGET_WEB_BIN) $(DEST_BIN)/x3d-toggle-web
	install -m644 packaging/x3d-toggle-web.service $(DEST_SYSTEMD)/x3d-toggle-web.service
	@if [ -z "$(DESTDIR)" ]; then \
		systemctl daemon-reload; \
	fi

setup:
	./setup.sh

clean:
	rm -rf $(BIN) $(DIR_BUILD) $(QT6_BUILD)
	mkdir -p $(BIN) $(DIR_BUILD)
	@if [ -n "$$SUDO_USER" ] && [ "$$SUDO_USER" != "root" ]; then \
		chown -R "$$SUDO_USER:$$(id -gn "$$SUDO_USER")" $(BIN) $(DIR_BUILD) 2>/dev/null || true; \
	fi

uninstall-dev:
	rm -f $(DEST_SYSTEMD)/x3d-toggle-debug.service
	rm -f $(DEST_POLKIT)/50-x3d-toggle-dev.rules
	rm -rf $(DEST_LIBS)/extras/dev

uninstall-gtk4:
	rm -f $(DEST_BIN)/$(NAME_GTK)
	rm -f $(DEST_BIN)/x3d-toggle-gtk4
	rm -f $(DEST_BIN)/x3d-toggle-gui
	rm -f $(DEST_BIN)/$(NAME_ZENITY)
	rm -f $(DEST_APPS)/x3d-toggle-zenity.desktop

uninstall-qt6:
	rm -f $(DEST_BIN)/$(NAME_QT6)
	rm -f $(DEST_BIN)/x3d-toggle-kdialog
	rm -f $(DEST_BIN)/x3d-sni
	rm -f $(DEST_APPS)/x3d-toggle-kdialog.desktop
	rm -rf $(DESTDIR)$(USR_SHARE)/x3d-toggle/plasma/plasmoids/org.x3d_toggle.plasmoid

uninstall-plasmoid:
	rm -rf $(DESTDIR)$(USR_SHARE)/plasma/plasmoids/org.x3dtoggle.plasmoid
	rm -rf $(DESTDIR)$(USR_SHARE)/plasma/plasmoids/org.x3d_toggle.plasmoid
	rm -rf $(DESTDIR)$(USR)/lib/qt6/qml/org/x3dtoggle

uninstall-web:
	rm -f $(DEST_BIN)/x3d-toggle-web
	rm -f $(DEST_SYSTEMD)/x3d-toggle-web.service

uninstall-base:
	rm -f $(DEST_BIN)/x3d-toggle
	rm -f $(DEST_BIN)/x3d-toggle-runtime
	rm -f $(DEST_BIN)/x3d-toggle-run
	rm -f $(DEST_BIN)/x3d
	rm -f $(DEST_BIN)/x3d-run
	rm -f $(DEST_LIBS)/xui.h
	rm -f $(DEST_LIBS)/ccd.h
	rm -rf $(DEST_LIBS)/polling
	rm -rf $(DEST_LIBS)/ipc
	rm -rf $(DEST_LIBS)/framework
	rm -rf $(DEST_LIBS)/extras/toolsets
	rm -rf $(DEST_ETC)
	rm -f $(DESTDIR)$(ETC)/security/limits.d/99-x3d-toggle.conf
	rm -f $(DEST_SYSTEMD)/x3d-toggle.service
	rm -f $(DEST_UDEV)/99-x3d-toggle-sysfs.rules
	rm -f $(DEST_POLKIT)/50-x3d-toggle-service.rules
	rm -f $(DEST_POLKIT_ACTIONS)/org.x3d_toggle.commands.policy
	rm -f $(DEST_SYSUSERS)/x3d-toggle-sysusers.conf
	rm -f $(DEST_TMPFILES)/x3d-toggle-tmpfiles.conf
	rm -rf $(DEST_DOC)
	rm -rf $(DESTDIR)$(USR_ASSETS)
	rm -rf $(DEST_FONTS)
	rm -f $(DEST_PIXMAPS)/logo.png
	rm -f $(DEST_APPS)/x3d-toggle.desktop
	rm -f $(DESTDIR)$(USR_SHARE)/icons/hicolor/256x256/apps/x3d-toggle-hero.png
	rm -f $(DESTDIR)$(USR_SHARE)/icons/hicolor/scalable/apps/logo.svg
	rm -f $(DESTDIR)$(USR_SHARE)/icons/hicolor/scalable/status/x3d-toggle-symbolic.svg
	rm -f $(DESTDIR)$(USR_SHARE)/icons/hicolor/scalable/status/x3d-toggle-cache-symbolic.svg
	rm -f $(DESTDIR)$(USR_SHARE)/icons/hicolor/scalable/status/x3d-toggle-freq-symbolic.svg
	rm -f $(DESTDIR)$(USR_SHARE)/icons/hicolor/scalable/status/x3d-toggle-attention-symbolic.svg
	rm -f $(DESTDIR)$(USR_MAN1)/x3d-toggle.1
	rmdir $(DEST_LIBS)/extras 2>/dev/null || true
	rmdir $(DEST_LIBS) 2>/dev/null || true

uninstall:
	@if [ -z "$(DESTDIR)" ]; then \
		systemctl stop x3d-toggle-debug.service 2>/dev/null || true; \
		systemctl disable --now x3d-toggle-web.service 2>/dev/null || true; \
		systemctl stop x3d-toggle-web.service 2>/dev/null || true; \
		systemctl reset-failed x3d-toggle-web.service 2>/dev/null || true; \
		systemctl disable --now x3d-toggle.service 2>/dev/null || true; \
		systemctl stop x3d-toggle.service 2>/dev/null || true; \
		systemctl reset-failed x3d-toggle.service 2>/dev/null || true; \
		killall -q -9 x3d-toggle-runtime 2>/dev/null || true; \
		killall -q -9 x3d-toggle-gtk4 2>/dev/null || true; \
		killall -q -9 x3d-toggle-qt6 2>/dev/null || true; \
		killall -q -9 x3d-toggle-gui 2>/dev/null || true; \
		killall -q -9 x3d-toggle-kdialog 2>/dev/null || true; \
		killall -q -9 x3d-toggle-zenity 2>/dev/null || true; \
		killall -q -9 x3d-sni 2>/dev/null || true; \
		killall -q -9 x3d-toggle-web 2>/dev/null || true; \
		killall -q -9 x3d-gui 2>/dev/null || true; \
		killall -q -9 x3d-gtk 2>/dev/null || true; \
		killall -q -9 bin/x3d-toggle-gui 2>/dev/null || true; \
		killall -q -9 bin/x3d-gui 2>/dev/null || true; \
		killall -q -9 bin/x3d-gtk 2>/dev/null || true; \
		killall -q -9 /usr/bin/x3d-toggle-gui 2>/dev/null || true; \
		killall -q -9 /usr/bin/x3d-gui 2>/dev/null || true; \
		killall -q -9 /usr/bin/x3d-gtk 2>/dev/null || true; \
	fi

	rm -f $(DEST_RUN)/x3d-toggle.ipc
	rm -f $(DEST_RUN)/x3d-toggle.pid
	rm -f $(DEST_RUN)/x3d-toggle.sock
	rm -f $(DEST_RUN)/x3d-toggle.lock
	rm -f $(DEST_RUN)/x3d-toggle.worker
	rm -f $(DEST_RUN)/x3d-toggle.log
	rm -rf $(DESTDIR)$(DIR_RUN)

	rm -f $(DEST_BIN)/x3d-toggle
	rm -f $(DEST_BIN)/x3d-toggle-runtime
	rm -f $(DEST_BIN)/x3d-toggle-run
	rm -f $(DEST_BIN)/x3d
	rm -f $(DEST_BIN)/x3d-run
	rm -f $(DEST_BIN)/x3d-toggle-gtk4
	rm -f $(DEST_BIN)/x3d-toggle-qt6
	rm -f $(DEST_BIN)/x3d-toggle-gui
	rm -f $(DEST_BIN)/x3d-toggle-zenity
	rm -f $(DEST_BIN)/x3d-sni
	rm -f $(DEST_BIN)/x3d-toggle-web
	rm -f $(DEST_BIN)/x3d-gui
	rm -f $(DEST_BIN)/x3d-gtk
	rm -f $(DEST_BIN)/x3d-toggle-kdialog
	rm -f $(DEST_SYSUSERS)/x3d-toggle-sysusers.conf
	rm -f $(DEST_TMPFILES)/x3d-toggle-tmpfiles.conf
	rm -f $(DEST_TMPFILES)/x3d-toggle.conf
	rm -f $(DEST_SYSTEMD)/x3d-toggle.service
	rm -f $(DEST_SYSTEMD)/x3d-toggle-web.service
	rm -f $(DEST_UDEV)/99-x3d-toggle-sysfs.rules
	rm -f $(DEST_POLKIT)/50-x3d-toggle-service.rules
	rm -f $(DEST_POLKIT)/50-x3d-toggle-dev.rules
	rm -f $(DEST_POLKIT_ACTIONS)/org.x3d_toggle.debug.policy
	rm -f $(DEST_POLKIT_ACTIONS)/org.x3d_toggle.commands.policy
	rm -f $(DEST_SYSTEMD)/x3d-toggle-debug.service
	rm -f $(DEST_ETC)/cards.d/example.card.conf.disabled
	rm -f $(DEST_UDEV)/99-x3d-toggle.rules
	rm -f $(DESTDIR)$(ETC)/udev/rules.d/99-x3d-irq.rules
	rm -f $(DESTDIR)$(ETC)/sysctl.d/99-x3d-networking.conf
	rm -f $(DESTDIR)$(ETC)/security/limits.d/99-x3d-toggle.conf
	rm -f $(DEST_POLKIT)/x3d-toggle.rules
	rm -f $(DEST_PIXMAPS)/logo.jpg
	rm -f $(DEST_PIXMAPS)/logo.png
	rm -f $(DEST_APPS)/x3d-toggle.desktop
	rm -f $(DESTDIR)$(USR_SHARE)/icons/hicolor/256x256/apps/x3d-toggle-hero.png
	rm -f $(DESTDIR)$(USR_SHARE)/icons/hicolor/scalable/apps/logo.svg
	rm -f $(DESTDIR)$(USR_SHARE)/icons/hicolor/scalable/status/x3d-toggle-symbolic.svg
	rm -f $(DESTDIR)$(USR_SHARE)/icons/hicolor/scalable/status/x3d-toggle-cache-symbolic.svg
	rm -f $(DESTDIR)$(USR_SHARE)/icons/hicolor/scalable/status/x3d-toggle-freq-symbolic.svg
	rm -f $(DESTDIR)$(USR_SHARE)/icons/hicolor/scalable/status/x3d-toggle-attention-symbolic.svg
	rm -f $(DESTDIR)$(USR_MAN1)/x3d-toggle.1
	rm -rf $(DESTDIR)$(USR_ASSETS)
	rm -rf $(DEST_FONTS)
	rm -f $(DEST_APPS)/x3d-toggle.desktop
	rm -f $(DEST_APPS)/x3d-toggle-zenity.desktop
	rm -f $(DEST_APPS)/x3d-toggle-kdialog.desktop
	rm -rf $(DESTDIR)$(USR_SHARE)/plasma/plasmoids/org.x3d_toggle.plasmoid
	rm -rf $(DESTDIR)$(USR_SHARE)/plasma/plasmoids/org.x3dtoggle.plasmoid
	rm -rf $(DESTDIR)$(USR)/lib/qt6/qml/org/x3dtoggle
	rm -f $(DESTDIR)$(USR_SHARE)/x3d-toggle/plasma/plasmoids/org.x3d_toggle.plasmoid/contents/ui/main.qml
	rm -f $(DESTDIR)$(USR_SHARE)/x3d-toggle/plasma/plasmoids/org.x3d_toggle.plasmoid/metadata.json
	rmdir $(DESTDIR)$(USR_SHARE)/x3d-toggle/plasma/plasmoids/org.x3d_toggle.plasmoid/contents/ui 2>/dev/null || true
	rmdir $(DESTDIR)$(USR_SHARE)/x3d-toggle/plasma/plasmoids/org.x3d_toggle.plasmoid/contents 2>/dev/null || true
	rmdir $(DESTDIR)$(USR_SHARE)/x3d-toggle/plasma/plasmoids/org.x3d_toggle.plasmoid 2>/dev/null || true

	# Local User Cleanup
	@if [ -z "$(DESTDIR)" ]; then \
		ACTUAL_USER="$${SUDO_USER:-$$USER}"; \
		USER_HOME=$$(getent passwd "$$ACTUAL_USER" | cut -d: -f6); \
		rm -f "$$USER_HOME/.local/bin/x3d-toggle-gtk4"; \
		rm -f "$$USER_HOME/.local/bin/x3d-toggle-qt6"; \
		rm -f "$$USER_HOME/.local/bin/x3d-toggle-gui"; \
		rm -f "$$USER_HOME/.local/bin/x3d-toggle-zenity"; \
		rm -f "$$USER_HOME/.local/bin/x3d-sni"; \
		rm -f "$$USER_HOME/.local/bin/x3d-toggle-web"; \
		rm -f "$$USER_HOME/.local/bin/x3d-gui"; \
		rm -f "$$USER_HOME/.local/bin/x3d-gtk"; \
		rm -f "$$USER_HOME/.local/bin/x3d-toggle-kdialog"; \
		rm -f "$$USER_HOME/.local/share/applications/x3d-toggle.desktop"; \
		rm -f "$$USER_HOME/.local/share/applications/x3d-toggle-zenity.desktop"; \
		rm -f "$$USER_HOME/.local/share/applications/x3d-toggle-kdialog.desktop"; \
		rm -f "$$USER_HOME/.config/autostart/x3d-toggle-sni.desktop"; \
		rm -f "$$USER_HOME/.config/autostart/x3d-toggle-pinned.desktop"; \
		rm -rf "$$USER_HOME/.local/share/plasma/plasmoids/org.x3d_toggle.plasmoid"; \
		rm -rf "$$USER_HOME/.local/share/plasma/plasmoids/org.x3dtoggle.plasmoid"; \
		rm -f "$$USER_HOME/.local/share/pixmaps/logo.jpg"; \
		rm -f "$$USER_HOME/Desktop/x3d-toggle.desktop"; \
		rm -f "$$USER_HOME/Desktop/x3d-toggle-kdialog.desktop"; \
	fi

	rm -rf $(DEST_LOGS)
	rm -rf $(DEST_AUDITS)
	rm -rf $(DEST_DUMPS)
	rm -rf $(DEST_LIBS)
	rm -rf $(DEST_ETC)
	rm -f $(DESTDIR)$(ETC)/security/limits.d/99-x3d-toggle.conf
	rm -rf $(DEST_VAR)/lib/x3d-toggle

	@if [ -z "$(DESTDIR)" ]; then \
		if [ "$(SKIP_CLEAN)" != "1" ]; then $(MAKE) clean; fi; \
		rm -rf etc/x3d-toggle.d; \
		fc-cache -f 2>/dev/null || true; \
		command -v update-desktop-database >/dev/null 2>&1 && update-desktop-database -q /usr/share/applications 2>/dev/null || true; \
		command -v gtk-update-icon-cache >/dev/null 2>&1 && [ -d /usr/share/icons/hicolor ] && gtk-update-icon-cache -q -t -f /usr/share/icons/hicolor 2>/dev/null || true; \
		udevadm control --reload-rules && udevadm trigger 2>/dev/null || true; \
		systemctl daemon-reload 2>/dev/null || true; \
		userdel -f x3d-toggle 2>/dev/null || true; \
		groupdel x3d-toggle 2>/dev/null || true; \
	fi

purge: clean
	$(MAKE) uninstall SKIP_CLEAN=1

deploy:
	./deploy.sh

## end of MAKEFILE