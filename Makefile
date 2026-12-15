## `Makefile`
## Distribution Model: FHS-compliant, Lean and Stateless Build.
## Standardizes compilation and strict headless file deployment.

.SHELLFLAGS = -ec

CC             		 = clang
CXX                      = clang++
CFLAGS        		?= -Wall -O2 -Wextra -Werror=implicit-function-declaration -D_GNU_SOURCE -fno-builtin -nostdlib -fno-stack-protector
USER_CFLAGS          = -DBPF_NO_PRESERVE_ACCESS_INDEX
LDFLAGS              = # intentionally empty; linker flags may be provided externally
INCLUDES             = -Ibuild -Iinclude -Isrc/frontend/common -Isrc/frontend/common/cards -Iextras/stubs -Isrc/runtime -Isrc/cli -Isrc/runtime/engine -Isrc/runtime/engine/polling -Isrc/runtime/engine/bpf -DDEV_BUILD_ENABLED=$(WITH_DEV) -DUSR_LIBS=\"$(USR_LIBS)\" -DVAR_LOGS=\"$(VAR_LOGS)\" -DVAR_AUDITS=\"$(VAR_AUDITS)\" -DVAR_DUMPS=\"$(VAR_DUMPS)\" -DDIR_BIN=\"$(DIR_BIN)\" -DDIR_RUN=\"$(DIR_RUN)\"
LIBS          		 = -lbpf -lsystemd -lpthread -lrt -pthread -lc
CLI           		 = -DCLI_BUILD
BACKEND         	 = -DBACKEND

export USR       	?= /usr
export ETC			?= /etc
export VAR			?= /var
export LIB			?= /lib
export BIN			?= bin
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
NAME_GUI         = x3d-toggle-gui
NAME_ZENITY      = x3d-toggle-zenity

DIR_BUILD        = build
TARGET_CLI       = $(BIN)/$(NAME_CLI)
TARGET_RUNTIME   = $(BIN)/$(NAME_RUNTIME)
TARGET_WRAPPER   = $(BIN)/$(NAME_WRAPPER)
TARGET_QT6_BIN   = $(BIN)/$(NAME_GUI)
TARGET_GTK_BIN   = $(BIN)/$(NAME_GUI)
TARGET_ZENITY_BIN = $(BIN)/$(NAME_ZENITY)
TARGET_GTK_BUILD_BIN = $(DIR_BUILD)/frontends/gtk4/$(NAME_GUI)
TARGET_GTK_RES   = $(DIR_BUILD)/gtk-resources.c
GTK_RESOURCE_INPUTS = $(SRC_GTK4)/resources/gtk.gresource.xml \
                      $(SRC_GTK4)/resources/theme.css \
                      $(SRC_GTK4)/resources/theme-imperial.css \
                      $(SRC_GTK4)/resources/theme-lact.css \
                      $(SRC_GTK4)/resources/theme-adaptive.css \
                      $(SRC_GTK4)/resources/x3d-toggle.ui \
                      assets/logo.jpg assets/hero.png README.md \
                      docs/ARCHITECTURE.md docs/x3d-toggle.1.md \
                      docs/LAYOUT.md docs/DISCLAIMER LICENSE \
                      src/cli/misc.c
TARGET_CCD       = $(DIR_BUILD)/ccd.c $(DIR_BUILD)/ccd.h
TARGET_UI        = $(DIR_BUILD)/xui.c $(DIR_BUILD)/xui.h
TARGET_FRAMEWORK = $(DIR_BUILD)/.framework_synced
TARGET_CONFIG    = $(DIR_BUILD)/config.h

HAS_QT6         := $(shell command -v cmake >/dev/null 2>&1 && pkg-config --exists Qt6Widgets 2>/dev/null && [ -f $(SRC_QT6)/CMakeLists.txt ] && echo 1 || echo 0)
ifeq ($(HAS_QT6),1)
OPT_QT6_TARGET   = $(TARGET_QT6_BIN)
else
OPT_QT6_TARGET   =
endif

HAS_GTK4        := $(shell pkg-config --exists gtk4 libadwaita-1 gio-unix-2.0 2>/dev/null && echo 1 || echo 0)
GTK4_PKG_CFLAGS  = $(shell pkg-config --cflags gtk4 libadwaita-1 gio-unix-2.0 2>/dev/null)
GTK4_PKG_LIBS    = $(shell pkg-config --libs gtk4 libadwaita-1 gio-unix-2.0 2>/dev/null)
GTK4_CFLAGS      = -Wall -O2 -Wextra -Werror=implicit-function-declaration -Ibuild -Iinclude \
                   -I$(SRC)/frontend/common -I$(SRC)/frontend/common/cards -Iextras/stubs \
                   -I$(SRC_GTK4)/api -I$(SRC_GTK4) -I$(SRC_GTK4)/pages \
                   -I$(SRC_GTK4)/popups -I$(SRC)/frontend/zenity \
                   -D_GNU_SOURCE -DGUI_BUILD \
                   -DLIBC_NO_BOOTSTRAP
GTK4_X11_PKG_CFLAGS = $(shell pkg-config --cflags gtk4-x11 2>/dev/null)
GTK4_X11_PKG_LIBS   = $(shell pkg-config --libs gtk4-x11 2>/dev/null)
GTK4_API_SRCS       = $(wildcard $(SRC_GTK4)/api/*.c)
GTK4_API_HEADERS    = $(wildcard $(SRC_GTK4)/api/*.h)
GTK4_API_INCLUDES   = -Ibuild -Iinclude -I$(SRC_GTK4)/api -I$(SRC_GTK4) \
                      -DGUI_BUILD -DLIBC_NO_BOOTSTRAP
GTK4_API_CFLAGS     = $(GTK4_PKG_CFLAGS) $(GTK4_X11_PKG_CFLAGS)
GTK4_API_LIBS       = $(GTK4_PKG_LIBS) $(GTK4_X11_PKG_LIBS)
SRCS_GTK4        = $(wildcard $(SRC_GTK4)/core/*.c) \
                   $(wildcard $(SRC_GTK4)/api/*.c) \
                   $(wildcard $(SRC_GTK4)/pages/*.c) \
                   $(wildcard $(SRC_GTK4)/popups/*.c)
SRCS_GTK4_DEPS   = $(SRCS_FRONTEND_COMMON) \
                   $(SRC)/ipc/worker.c $(SRC)/ipc/transport.c \
                   $(DIR_BUILD)/xui.c
SRCS_ZENITY      = $(SRC)/frontend/zenity/gtk_zenity.c
MAIN_ZENITY      = $(SRC)/frontend/zenity/x3d-toggle-zenity
ifeq ($(HAS_GTK4),1)
OPT_GTK_TARGET   = gtk
else
OPT_GTK_TARGET   =
endif

# Developer add-on: dev-diagnostics.c is built only when WITH_DEV=1 (default).
# Base-only builds pass WITH_DEV=0 and use the weak fallbacks in diagnostics.c.
WITH_DEV         ?= 1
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
                  $(SRC)/core/scheduler.c

SRCS_CLI        = $(SRC)/cli/toggle.c \
                  $(SRC_CLI)/cli.c \
                  $(SRC_CLI)/misc.c \
                  $(SRC)/frontend/common/xui_adapter.c \
                  $(SRCS_DEV) \
                  $(SRCS_CORE)

SRCS_GUI        = $(SRC_CLI)/dialog.c \
                  $(SRC)/core/status.c

SRCS_RUNTIME    = $(SRC_RUNTIME)/service.c \
                  $(SRC_RUNTIME)/server.c \
                  $(SRC)/ipc/socket.c \
                  $(SRC_POLLING)/polling.c \
                  $(SRC_BPF)/bpf-user.c \
                  $(SRC)/core/status.c \
                  $(SRCS_CORE)

DEST_POLLING    = $(DESTDIR)$(USR_LIBS)/polling
DEST_EBPF       = $(DESTDIR)$(USR_LIBS)/ebpf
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

SRCS_WRAPPER    = $(SRC)/cli/run.c $(SRC)/core/status.c $(SRCS_CORE)

SRCS_FRONTEND_COMMON = $(SRC)/frontend/common/model.c \
                       $(SRC)/frontend/common/buttons.c \
                       $(wildcard $(SRC)/frontend/common/cards/*.c) \
                       extras/stubs/stubs_core.c
TARGET_COMMON_CHECK = $(DIR_BUILD)/frontends/common/.phase4-check
TARGET_COMMON_TEST = $(DIR_BUILD)/tests/phase4-common-test
TARGET_COMMON_HEADERS_TEST = $(DIR_BUILD)/tests/phase4-common-headers
TARGET_GTK_API_SMOKE = $(DIR_BUILD)/tests/phase5-api-smoke
TARGET_GTK_PHASE6_SMOKE = $(DIR_BUILD)/tests/phase6-frontend-smoke

.PHONY: all clean uninstall purge prep build install framework setup deploy gui gtk qt6 kdialog common-check test-common variant-check gtk-api-check test-gtk-api test-gtk-phase6 test-gtk gtk-core-check

all: build

$(TARGET_FRAMEWORK): framework
framework: | prep
ifndef SKIP_FRAMEWORK
	X3D_FRAMEWORK=1 X3D_EXEC=1 sh ./framework/framework.sh --sync
endif
	touch $(TARGET_FRAMEWORK)

variant-check: | prep
	@current=none; \
	if [ -f $(DIR_BUILD)/.dev-variant ]; then current=$$(cat $(DIR_BUILD)/.dev-variant); fi; \
	if [ "$$current" != "$(WITH_DEV)" ]; then \
		printf '%s\n' "$(WITH_DEV)" > $(DIR_BUILD)/.dev-variant; \
		rm -f $(TARGET_CLI) $(TARGET_COMMON_CHECK) $(TARGET_COMMON_TEST) $(TARGET_COMMON_HEADERS_TEST); \
	fi

$(DIR_BUILD)/bpf.o: $(SRC_BPF)/bpf.c $(TARGET_FRAMEWORK) | prep
	$(CC) $(CFLAGS) $(USER_CFLAGS) -g -target bpf -c $< -o $@

$(TARGET_UI) $(TARGET_CCD) $(TARGET_CONFIG): $(TARGET_FRAMEWORK)
$(TARGET_COMMON_CHECK): $(SRCS_FRONTEND_COMMON) $(TARGET_FRAMEWORK) variant-check | prep
	mkdir -p $(DIR_BUILD)/frontends/common
	@for source in $(SRCS_FRONTEND_COMMON); do \
		object="$(DIR_BUILD)/frontends/common/$$(basename "$$source" .c).o"; \
		$(CC) $(CFLAGS) $(USER_CFLAGS) $(INCLUDES) -c "$$source" -o "$$object"; \
	done
	touch $@

common-check: $(TARGET_COMMON_CHECK)

$(TARGET_COMMON_TEST): tests/phase4_common_test.c $(SRCS_FRONTEND_COMMON) $(SRC_IPC)/worker.c $(SRC_IPC)/transport.c $(TARGET_UI) $(TARGET_CCD) variant-check
	mkdir -p $(DIR_BUILD)/tests
	$(CC) -std=c11 -Wall -Wextra -Werror=implicit-function-declaration -D_GNU_SOURCE -DGUI_BUILD -DLIBC_NO_BOOTSTRAP $(INCLUDES) \
		tests/phase4_common_test.c $(SRCS_FRONTEND_COMMON) $(SRC_IPC)/worker.c $(SRC_IPC)/transport.c $(DIR_BUILD)/xui.c -o $@ -lm

$(TARGET_COMMON_HEADERS_TEST): tests/phase4_common_headers.cpp $(SRC_IPC)/worker.c $(SRC_IPC)/transport.c $(SRC)/frontend/common/xui_adapter.c $(TARGET_UI) variant-check
	mkdir -p $(DIR_BUILD)/tests/headers
	$(CC) -std=c11 -D_GNU_SOURCE -DGUI_BUILD -DLIBC_NO_BOOTSTRAP $(INCLUDES) -c $(SRC_IPC)/worker.c -o $(DIR_BUILD)/tests/headers/worker.o
	$(CC) -std=c11 -D_GNU_SOURCE -DGUI_BUILD -DLIBC_NO_BOOTSTRAP $(INCLUDES) -c $(SRC_IPC)/transport.c -o $(DIR_BUILD)/tests/headers/transport.o
	$(CC) -std=c11 -D_GNU_SOURCE -DGUI_BUILD -DLIBC_NO_BOOTSTRAP $(INCLUDES) -c $(SRC)/frontend/common/xui_adapter.c -o $(DIR_BUILD)/tests/headers/xui_adapter.o
	$(CC) -std=c11 -D_GNU_SOURCE -DGUI_BUILD -DLIBC_NO_BOOTSTRAP $(INCLUDES) -c $(DIR_BUILD)/xui.c -o $(DIR_BUILD)/tests/headers/xui.o
	$(CXX) -std=c++17 -D_GNU_SOURCE -DGUI_BUILD -DLIBC_NO_BOOTSTRAP $(INCLUDES) tests/phase4_common_headers.cpp $(DIR_BUILD)/tests/headers/worker.o $(DIR_BUILD)/tests/headers/transport.o $(DIR_BUILD)/tests/headers/xui_adapter.o $(DIR_BUILD)/tests/headers/xui.o -o $@ -lm

test-common: $(TARGET_COMMON_TEST) $(TARGET_COMMON_HEADERS_TEST)
	$(TARGET_COMMON_TEST)
	$(TARGET_COMMON_HEADERS_TEST)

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
			-DGUI_BUILD -DLIBC_NO_BOOTSTRAP -Ibuild -Iinclude \
			-I$(SRC)/frontend/common -I$(SRC)/frontend/common/cards -Iextras/stubs \
			-I$(SRC_GTK4)/api -I$(SRC_GTK4) -I$(SRC_GTK4)/pages \
			-I$(SRC_GTK4)/popups -I$(SRC)/frontend/zenity "$$source" || exit 1; \
	done
	$(CXX) -std=c++17 -fsyntax-only -D_GNU_SOURCE -DGUI_BUILD -DLIBC_NO_BOOTSTRAP \
		-Ibuild -Iinclude -I$(SRC)/frontend/common -I$(SRC)/frontend/common/cards \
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

$(TARGET_GTK_PHASE6_SMOKE): tests/phase6_frontend_smoke.c $(filter-out $(SRC_GTK4)/core/gtk.c,$(SRCS_GTK4)) $(SRCS_GTK4_DEPS) $(GTK4_API_HEADERS) $(TARGET_GTK_RES)
ifeq ($(HAS_GTK4),1)
	mkdir -p $(DIR_BUILD)/tests
	$(CC) -std=c11 -Wall -Wextra -Werror=implicit-function-declaration $(GTK4_PKG_CFLAGS) $(GTK4_X11_PKG_CFLAGS) $(GTK4_CFLAGS) \
		$< $(filter-out $(SRC_GTK4)/core/gtk.c,$(SRCS_GTK4)) $(TARGET_GTK_RES) $(SRCS_GTK4_DEPS) \
		-o $@ $(GTK4_PKG_LIBS) $(GTK4_X11_PKG_LIBS) -lm
endif

test-gtk-phase6: gtk-core-check $(TARGET_GTK_PHASE6_SMOKE)
ifeq ($(HAS_GTK4),1)
	$(if $(XVFB_RUN),$(XVFB_RUN),$(shell command -v xvfb-run 2>/dev/null || true)) $(TARGET_GTK_PHASE6_SMOKE)
endif

test-gtk: test-gtk-api test-gtk-phase6

build: common-check $(TARGET_CLI) $(TARGET_RUNTIME) $(TARGET_WRAPPER) $(DIR_BUILD)/bpf.o
	@if [ -n "$$SUDO_USER" ] && [ "$$SUDO_USER" != "root" ]; then \
		chown -R "$$SUDO_USER:$$(id -gn "$$SUDO_USER")" $(BIN) $(DIR_BUILD) $(QT6_BUILD) 2>/dev/null || true; \
	fi

$(TARGET_QT6_BIN): $(SRC_QT6)/CMakeLists.txt $(wildcard $(SRC_QT6)/lib/*.cpp) $(wildcard $(SRC_QT6)/lib/*.hpp) | prep
	cmake -B $(QT6_BUILD) -S $(SRC_QT6) \
		-DCMAKE_BUILD_TYPE=None \
		-DCMAKE_INSTALL_PREFIX=$(USR) \
		-Wno-author
	cmake --build $(QT6_BUILD)
	install -m755 $(QT6_BUILD)/$(NAME_GUI) $(TARGET_QT6_BIN)

$(TARGET_GTK_RES): $(GTK_RESOURCE_INPUTS) | prep
	glib-compile-resources --sourcedir=$(SRC_GTK4)/resources --generate-source --target=$(TARGET_GTK_RES) $(SRC_GTK4)/resources/gtk.gresource.xml

$(TARGET_GTK_BUILD_BIN): $(SRCS_GTK4) $(SRCS_GTK4_DEPS) $(GTK4_API_HEADERS) $(TARGET_GTK_RES) $(TARGET_UI) $(TARGET_CONFIG) $(TARGET_FRAMEWORK) | prep
	mkdir -p $(DIR_BUILD)/frontends/gtk4
	$(CC) $(GTK4_PKG_CFLAGS) $(GTK4_X11_PKG_CFLAGS) $(GTK4_CFLAGS) $(SRCS_GTK4) $(TARGET_GTK_RES) $(SRCS_GTK4_DEPS) -o $(TARGET_GTK_BUILD_BIN) $(GTK4_PKG_LIBS) $(GTK4_X11_PKG_LIBS) -lm

$(TARGET_ZENITY_BIN): $(SRCS_ZENITY) $(MAIN_ZENITY) | prep
	$(CC) -std=c11 -O2 -Wall -Wextra -Werror -D_POSIX_C_SOURCE=200809L \
		-Isrc/frontend/zenity -x c $(SRCS_ZENITY) $(MAIN_ZENITY) \
		-o $(TARGET_ZENITY_BIN)

$(TARGET_CLI): $(SRCS_CLI) $(SRCS_GUI) $(TARGET_UI) $(TARGET_CCD) $(TARGET_FRAMEWORK) variant-check
	$(CC) $(CFLAGS) $(USER_CFLAGS) $(CLI) $(INCLUDES) $(SRCS_CLI) $(SRCS_GUI) -o $(TARGET_CLI) $(LIBS)

$(TARGET_RUNTIME): $(SRCS_RUNTIME) $(TARGET_UI) $(TARGET_CCD) $(TARGET_FRAMEWORK)
	$(CC) $(CFLAGS) $(USER_CFLAGS) $(BACKEND) -DIPC_SERVER_BUILD $(INCLUDES) $(SRCS_RUNTIME) -o $(TARGET_RUNTIME) $(LIBS)

$(TARGET_WRAPPER): $(SRCS_WRAPPER) $(TARGET_UI) $(TARGET_CCD) $(TARGET_FRAMEWORK)
	$(CC) $(CFLAGS) $(USER_CFLAGS) $(BACKEND) $(CLI) $(INCLUDES) $(SRCS_WRAPPER) -o $(TARGET_WRAPPER) $(LIBS)

prep:
	mkdir -p bin $(DIR_BUILD)

qt6: $(TARGET_QT6_BIN)

gtk: $(TARGET_GTK_BUILD_BIN) $(TARGET_ZENITY_BIN)
	install -m755 $(TARGET_GTK_BUILD_BIN) $(TARGET_GTK_BIN)

gui: build
	X3D_EXEC=1 sh ./framework/gtk.sh

kdialog: build
	X3D_EXEC=1 sh ./framework/kdialog.sh

install: build
	install -dm755 $(DEST_BIN)
	install -m755 bin/x3d-toggle $(DEST_BIN)/x3d-toggle
	install -m755 bin/x3d-toggle-runtime $(DEST_BIN)/x3d-toggle-runtime
	install -m755 bin/x3d-toggle-run $(DEST_BIN)/x3d-toggle-run
	ln -sf $(NAME_CLI) $(DEST_BIN)/x3d

	install -dm755 $(DEST_LIBS)
	install -m644 $(DIR_BUILD)/bpf.o $(DEST_LIBS)/bpf.o
	install -m644 $(DIR_BUILD)/vmlinux.h $(DEST_LIBS)/vmlinux.h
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
	install -m644 $(DIR_BUILD)/daemon.conf $(DEST_ETC)/daemon.conf
	install -dm755 $(DEST_ETC)/cards.d
	install -m644 config/cards.d/example.card.conf.disabled $(DEST_ETC)/cards.d/example.card.conf.disabled
	printf "%s\n" "$(CURDIR)" > $(DEST_ETC)/source_root
	chmod 644 $(DEST_ETC)/source_root

	install -dm2775 $(DESTDIR)$(VAR_LOG)
	install -dm2775 $(DEST_LOGS)
	install -dm2775 $(DEST_AUDITS)
	install -dm2775 $(DEST_DUMPS)

	install -dm755 $(DEST_SYSTEMD)
	install -m644 packaging/x3d-toggle.service $(DEST_SYSTEMD)/x3d-toggle.service

	install -dm755 $(DEST_SYSUSERS)
	install -m644 packaging/sysusers.conf $(DEST_SYSUSERS)/x3d-toggle-sysusers.conf

	install -dm755 $(DEST_TMPFILES)
	install -m644 packaging/tmpfiles.conf $(DEST_TMPFILES)/x3d-toggle-tmpfiles.conf

	install -dm755 $(DEST_UDEV)
	install -m644 packaging/sysfs.rules $(DEST_UDEV)/99-x3d-toggle-sysfs.rules

	install -dm755 $(DEST_POLKIT)
	install -m644 packaging/50-x3d-toggle-service.rules $(DEST_POLKIT)/50-x3d-toggle-service.rules

	install -dm755 $(DEST_TOOLS)
	install -dm755 $(DEST_FRAMEWORK)
	rm -rf $(DEST_LIBS)/scripts
	X3D_FRAMEWORK=1 X3D_EXEC=1 DESTDIR="$(DESTDIR)" sh ./framework/framework.sh --install $(if $(filter 1,$(WITH_DEV)),all,base)
	install -dm755 $(DEST_LIBS)/kdialog
	install -m755 src/frontend/kdialog/x3d-toggle-kdialog $(DEST_LIBS)/kdialog/x3d-toggle-kdialog
	install -m644 src/frontend/kdialog/x3d-toggle-kdialog.desktop $(DEST_LIBS)/kdialog/x3d-toggle-kdialog.desktop
	install -dm755 $(DEST_PIXMAPS)
	install -m644 assets/logo.png $(DEST_PIXMAPS)/logo.png
	install -dm755 $(DESTDIR)$(USR_SHARE)/icons/hicolor/scalable/apps
	install -m644 assets/logo.svg $(DESTDIR)$(USR_SHARE)/icons/hicolor/scalable/apps/logo.svg

	install -dm755 $(DEST_FONTS)
	install -m644 "assets/fonts/Cinzel-VariableFont_wght.ttf" "assets/fonts/Inter-Italic-VariableFont_opsz,wght.ttf" "assets/fonts/Inter-VariableFont_opsz,wght.ttf" "assets/fonts/ShareTechMono-Regular.ttf" $(DEST_FONTS)/

	install -dm755 $(DESTDIR)$(USR_MAN1)
	install -m644 docs/x3d-toggle.1 $(DESTDIR)$(USR_MAN1)/x3d-toggle.1

	install -dm755 $(DEST_APPS)
	install -m644 packaging/x3d-toggle.desktop $(DEST_APPS)/x3d-toggle.desktop

	@if [ -z "$(DESTDIR)" ]; then \
		command -v udevadm >/dev/null 2>&1 || { echo "Error: 'udevadm' not found; cannot reload udev rules." >&2; exit 1; }; \
		udevadm control --reload-rules && udevadm trigger || { echo "Error: failed to reload/trigger udev rules." >&2; exit 1; }; \
		command -v systemd-sysusers >/dev/null 2>&1 || { echo "Error: 'systemd-sysusers' not found; cannot create system users/groups." >&2; exit 1; }; \
		systemd-sysusers || { echo "Error: systemd-sysusers failed." >&2; exit 1; }; \
		command -v systemd-tmpfiles >/dev/null 2>&1 || { echo "Error: 'systemd-tmpfiles' not found; cannot create tmpfiles entries." >&2; exit 1; }; \
		systemd-tmpfiles --create $(DEST_TMPFILES)/x3d-toggle-tmpfiles.conf || { echo "Error: systemd-tmpfiles --create failed for $(DEST_TMPFILES)/x3d-toggle-tmpfiles.conf." >&2; exit 1; }; \
		chown -R x3d-toggle:x3d-toggle $(DESTDIR)$(VAR_LOG); \
		chmod 2775 $(DESTDIR)$(VAR_LOG) $(DEST_LOGS) $(DEST_AUDITS) $(DEST_DUMPS); \
		systemctl daemon-reload; \
		command -v fc-cache >/dev/null 2>&1 && fc-cache -f $(DEST_FONTS) || true; \
	fi
	@echo ""
	@echo "============================================================================"
	@echo ""
	@echo "    Install complete. Run 'sudo make setup' to configure."
	@echo ""
	@echo "============================================================================"

setup:
	./setup.sh

clean:
	rm -rf $(BIN) $(DIR_BUILD) $(QT6_BUILD)
	mkdir -p $(BIN) $(DIR_BUILD)
	@if [ -n "$$SUDO_USER" ] && [ "$$SUDO_USER" != "root" ]; then \
		chown -R "$$SUDO_USER:$$(id -gn "$$SUDO_USER")" $(BIN) $(DIR_BUILD) 2>/dev/null || true; \
	fi

uninstall:
	@if [ -z "$(DESTDIR)" ]; then \
		systemctl stop x3d-toggle-debug.service 2>/dev/null || true; \
		systemctl disable --now x3d-toggle.service 2>/dev/null || true; \
		systemctl stop x3d-toggle.service 2>/dev/null || true; \
		systemctl reset-failed x3d-toggle.service 2>/dev/null || true; \
		killall -q -9 x3d-toggle-runtime 2>/dev/null || true; \
		killall -q -9 x3d-toggle-gui 2>/dev/null || true; \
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
	rm -f $(DEST_BIN)/x3d-run
	rm -f $(DEST_BIN)/x3d-toggle-gui
	rm -f $(DEST_BIN)/x3d-toggle-zenity
	rm -f $(DEST_BIN)/x3d-gui
	rm -f $(DEST_BIN)/x3d-gtk
	rm -f $(DEST_BIN)/x3d-toggle-kdialog
	rm -f $(DEST_BIN)/x3d
	rm -f $(DEST_SYSUSERS)/x3d-toggle-sysusers.conf
	rm -f $(DEST_TMPFILES)/x3d-toggle-tmpfiles.conf
	rm -f $(DEST_TMPFILES)/x3d-toggle.conf
	rm -f $(DEST_SYSTEMD)/x3d-toggle.service
	rm -f $(DEST_UDEV)/99-x3d-toggle-sysfs.rules
	rm -f $(DEST_POLKIT)/50-x3d-toggle-service.rules
	rm -f $(DEST_POLKIT_ACTIONS)/org.x3d_toggle.debug.policy
	rm -f $(DEST_POLKIT_ACTIONS)/org.x3d_toggle.commands.policy
	rm -f $(DEST_SYSTEMD)/x3d-toggle-debug.service
	rm -f $(DEST_ETC)/cards.d/example.card.conf.disabled
	rm -f $(DEST_UDEV)/99-x3d-toggle.rules
	rm -f $(DESTDIR)$(ETC)/udev/rules.d/99-x3d-irq.rules
	rm -f $(DESTDIR)$(ETC)/sysctl.d/99-x3d-networking.conf
	rm -f $(DEST_POLKIT)/x3d-toggle.rules
	rm -f $(DEST_PIXMAPS)/logo.jpg
	rm -f $(DEST_PIXMAPS)/logo.png
	rm -f $(DESTDIR)$(USR_SHARE)/icons/hicolor/scalable/apps/logo.svg
	rm -f $(DESTDIR)$(USR_MAN1)/x3d-toggle.1
	rm -rf $(DESTDIR)$(USR_ASSETS)
	rm -rf $(DEST_FONTS)
	rm -f $(DEST_APPS)/x3d-toggle.desktop
	rm -f $(DEST_APPS)/x3d-toggle-zenity.desktop
	rm -f $(DEST_APPS)/x3d-toggle-kdialog.desktop

	# Local User Cleanup
	@if [ -z "$(DESTDIR)" ]; then \
		ACTUAL_USER="$${SUDO_USER:-$$USER}"; \
		USER_HOME=$$(getent passwd "$$ACTUAL_USER" | cut -d: -f6); \
		rm -f "$$USER_HOME/.local/bin/x3d-toggle-gui"; \
		rm -f "$$USER_HOME/.local/bin/x3d-toggle-zenity"; \
		rm -f "$$USER_HOME/.local/bin/x3d-gui"; \
		rm -f "$$USER_HOME/.local/bin/x3d-gtk"; \
		rm -f "$$USER_HOME/.local/bin/x3d-toggle-kdialog"; \
		rm -f "$$USER_HOME/.local/share/applications/x3d-toggle.desktop"; \
		rm -f "$$USER_HOME/.local/share/applications/x3d-toggle-zenity.desktop"; \
		rm -f "$$USER_HOME/.local/share/applications/x3d-toggle-kdialog.desktop"; \
		rm -f "$$USER_HOME/.local/share/pixmaps/logo.jpg"; \
		rm -f "$$USER_HOME/Desktop/x3d-toggle.desktop"; \
		rm -f "$$USER_HOME/Desktop/x3d-toggle-kdialog.desktop"; \
	fi

	rm -rf $(DEST_LOGS)
	rm -rf $(DEST_AUDITS)
	rm -rf $(DEST_DUMPS)
	rm -rf $(DEST_LIBS)
	rm -rf $(DEST_ETC)
	rm -rf $(DEST_VAR)/lib/x3d-toggle

	@if [ -z "$(DESTDIR)" ]; then \
		$(MAKE) clean; \
		rm -rf etc/x3d-toggle.d; \
		fc-cache -f 2>/dev/null || true; \
		udevadm control --reload-rules && udevadm trigger 2>/dev/null || true; \
		systemctl daemon-reload 2>/dev/null || true; \
		pkill -u x3d-toggle 2>/dev/null || true; \
		userdel -f x3d-toggle 2>/dev/null || true; \
		groupdel x3d-toggle 2>/dev/null || true; \
	fi

purge: clean uninstall

deploy:
	./deploy.sh

## end of MAKEFILE