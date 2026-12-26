# The converter as one Windows .exe (docs/PC_CONVERTER_SECURITY.md); part of the Makefile.
#   apt install g++-mingw-w64-x86-64-posix libz-mingw-w64-dev
WIN_DIR   := $(BUILD_DIR)/win
WIN_CXX   ?= x86_64-w64-mingw32-g++-posix
WIN_RC    ?= x86_64-w64-mingw32-windres
WIN_SRC   := $(wildcard tools/winconvert/*.cpp) $(filter-out tools/convert/main.cpp,$(CONVERT_SRC))
WIN_NAME  := PIF-3DS-Converter
# Every index into a vector or string is checked (_GLIBCXX_ASSERTIONS): a bug in
# a parser ends the worker instead of reading or writing past the end.
WIN_FLAGS := -std=c++17 -O2 -Wall -Wextra -Werror -Wno-cast-function-type -fno-exceptions -fno-rtti -Isrc -Itools/winconvert \
             -D_GLIBCXX_ASSERTIONS -D_FORTIFY_SOURCE=2 -fstack-protector-strong -ftrivial-auto-var-init=zero -fwrapv \
             -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -DNTDDI_VERSION=0x0A000006 -D_FILE_OFFSET_BITS=64 \
             -ffile-prefix-map=$(CURDIR)=. -ffunction-sections -fdata-sections
# No timestamp, so the same source and compiler give the same bytes.
WIN_LINK  := -static -mwindows -s -Wl,--gc-sections -Wl,--dynamicbase -Wl,--high-entropy-va -Wl,--nxcompat \
             -Wl,--no-insert-timestamp -Wl,--stack,16777216 -lz -ladvapi32 -luuid -lssp
comma     := ,

# The game's icon with a badge, from `make icon-art`. As for the CIA, the build
# stops without it; PLACEHOLDER_ART=1 builds with app.ico (CI does). Each has its
# own object, so that switching never leaves the other icon in.
WIN_ART   := $(BUILD_DIR)/meta/converter.ico
WIN_ICON  := $(if $(filter 1,$(PLACEHOLDER_ART)),tools/winconvert/app.ico,$(WIN_ART))
WIN_RES   := app$(if $(filter 1,$(PLACEHOLDER_ART)),.placeholder).res.o
$(WIN_ART):
	@echo "$@ is missing: run 'make icon-art' first (or pass PLACEHOLDER_ART=1)." && false

# $(1) = folder for the objects, $(2) = the .exe, $(3) = extra flags
define win_exe
$(1)/%.o: %.cpp
	@mkdir -p $$(dir $$@)
	$$(WIN_CXX) $$(WIN_FLAGS) $(3) -MMD -MP -c $$< -o $$@
$(1)/$(WIN_RES): tools/winconvert/app.rc tools/winconvert/app.manifest $(WIN_ICON)
	@mkdir -p $$(dir $$@)
	$$(WIN_RC) -Itools/winconvert '-DPIF_RC_ICON=\"$(WIN_ICON)\"' -DPIF_RC_VERSION=$$(subst .,$$(comma),$$(APP_VERSION)),0 '-DPIF_RC_VERSION_TEXT=\"$$(APP_VERSION)\"' $$< -o $$@
$(2): $$(patsubst %.cpp,$(1)/%.o,$$(WIN_SRC)) $(1)/$(WIN_RES)
	@mkdir -p $$(dir $$@)
	$$(WIN_CXX) $$^ -o $$@ $$(WIN_LINK)
-include $$(patsubst %.cpp,$(1)/%.d,$$(WIN_SRC))
endef
$(eval $(call win_exe,$(BUILD_DIR)/obj/win,$(WIN_DIR)/$(WIN_NAME).exe,))
# Never shipped: the first attacks its own sandbox, the second has none (Wine can't make one).
$(eval $(call win_exe,$(BUILD_DIR)/obj/win-probe,$(WIN_DIR)/probe/$(WIN_NAME)-probe.exe,-DPIF_SANDBOX_PROBE))
$(eval $(call win_exe,$(BUILD_DIR)/obj/win-wine,$(WIN_DIR)/wine/$(WIN_NAME)-nosandbox.exe,-DPIF_NO_SANDBOX))

.PHONY: win-converter win-converter-probe win-converter-wine
win-converter: $(WIN_DIR)/$(WIN_NAME).exe
win-converter-probe: $(WIN_DIR)/probe/$(WIN_NAME)-probe.exe
win-converter-wine: $(WIN_DIR)/wine/$(WIN_NAME)-nosandbox.exe
