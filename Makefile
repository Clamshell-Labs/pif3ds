# PIF-3DS — one Makefile for the 3DS build, the CIA, and host tests.
#
#   make            build build/3ds/pif3ds.3dsx   (needs devkitARM; see README)
#   make cia        build build/3ds/pif3ds.cia    (needs makerom + bannertool)
#   make cia-bundled  build/3ds/pif3ds-bundled.cia with build/packs in its RomFS (personal use only)
#   make run        push the .3dsx to a console with 3dslink (3DS_IP=... optional)
#   make win-converter  build/win/PIF-3DS-Converter.exe (needs mingw-w64; tools/winconvert/build.mk)
#   make test       build and run host unit tests (any C++17 compiler)
#   make home-menu-art  fetch the icon and logo, build the 3D banner (needed once before make / make cia)
#   make docker     run `make all cia test` inside the pinned toolchain image
#   make clean
#
# Non-recursive on purpose: object files go to build/obj/3ds, packs (later) to
# build/packs, so nothing under build/ is ever committed.

APP_NAME        := pif3ds
APP_TITLE       := PIF-3DS
APP_DESCRIPTION := Pokémon Infinite Fusion (3DS port)
APP_AUTHOR      := Clamshell Labs

BUILD_DIR   := build
# HOME Menu art, fetched by `make home-menu-art` and never committed (the logo
# belongs to the Infinite Fusion team, the splicer icon art to ItzBadBones).
LOGO_BANNER := $(BUILD_DIR)/meta/banner_logo.png
LOGO_URL ?= https://cdn2.steamgriddb.com/logo/286128ebe26db08577503bea21351778.png
ART_ICON := $(BUILD_DIR)/meta/icon_art.png
LAUNCH_LOGO := $(BUILD_DIR)/meta/launch_logo.bin
ICON_ART_URL ?= https://cdn2.steamgriddb.com/icon/faaebcdfe2773845e540b7981ee4a09b.png
OBJ_DIR     := $(BUILD_DIR)/obj/3ds
OUT_DIR     := $(BUILD_DIR)/3ds
OUTPUT      := $(OUT_DIR)/$(APP_NAME)

# Runtime modules. Host-testable modules (core, later battle/mon/events) must not
# include <3ds.h>; only src/platform, src/gfx, src/audio and src/app may.
SOURCE_DIRS := src/app src/update src/audio src/convert src/core src/platform src/world src/gfx src/mon src/battle src/ui src/screens

GIT_VERSION := $(shell git describe --tags --always --dirty 2>/dev/null || echo 0.0.0-dev)
BUILD_DATE  := $(shell date -u +%Y-%m-%dT%H:%MZ)
# Release version (MAJOR.MINOR.MICRO): release.yml passes the tag's, e.g. APP_VERSION=1.4.0.
# The self-updater compares it with update.json (docs/SELF_UPDATE.md). makerom v0.19
# ignores -ver/-major when building a CIA straight from an ELF, so the CIA's own
# title version stays 0.0.0; nothing relies on it.
APP_VERSION ?= 0.0.0
VERSION_DEFS := -DPIF_VERSION=\"$(GIT_VERSION)\" -DPIF_BUILD_DATE=\"$(BUILD_DATE)\" -DPIF_APP_VERSION=\"$(APP_VERSION)\"

.PHONY: launch-logo logo-src banner-3d home-menu-art logo-banner icon-art all cia cia-bundled run test docker docker-image clean export export-ruby golden battle-golden encounter-golden trainer-golden convert-info literal-golden script-golden pack-golden map-check

#---------------------------------------------------------------------------------
# Host tests (no devkitPro needed)
#---------------------------------------------------------------------------------
HOST_CXX      ?= c++
HOST_CXXFLAGS := -std=c++17 -O1 -g -Wall -Wextra -Werror -fno-exceptions -fno-rtti -pthread -Isrc -Itests -D_GLIBCXX_ASSERTIONS
TEST_SOURCES  := $(wildcard tests/*.cpp) tools/winconvert/policy.cpp $(wildcard src/update/*.cpp) $(wildcard src/convert/*.cpp) $(wildcard src/audio/*.cpp) $(wildcard src/core/*.cpp) $(wildcard src/world/*.cpp) $(wildcard src/mon/*.cpp) $(wildcard src/battle/*.cpp) $(wildcard src/ui/*.cpp) $(wildcard src/screens/*.cpp) $(wildcard src/platform/host/*.cpp) src/platform/file.cpp
TEST_BIN      := $(BUILD_DIR)/host/run_tests

FIXTURE_DIR   := $(BUILD_DIR)/test-fixture
RUBY          ?= ruby

# Exporter tests (Ruby) write fixture packs that the C++ tests then load.
test: $(TEST_BIN)
	@if command -v $(RUBY) >/dev/null 2>&1; then \
	  PIF_FIXTURE_OUT=$(FIXTURE_DIR) $(RUBY) tools/exporter/test/test_exporter.rb && \
	  PIF_FIXTURE_DIR=$(FIXTURE_DIR) ./$(TEST_BIN); \
	else \
	  echo "ruby not found: skipping exporter tests"; ./$(TEST_BIN); \
	fi

$(TEST_BIN): $(TEST_SOURCES) $(wildcard src/audio/*.h src/convert/*.h src/core/*.h src/world/*.h src/world/*.inc src/mon/*.h src/battle/*.h src/ui/*.h src/screens/*.h src/platform/*.h tests/*.h tools/winconvert/policy.h)
	@mkdir -p $(dir $@)
	$(HOST_CXX) $(HOST_CXXFLAGS) $(TEST_SOURCES) -o $@ -lz

#---------------------------------------------------------------------------------
# Docker wrapper: the one-command build
#---------------------------------------------------------------------------------
DOCKER_IMAGE := pif3ds-toolchain:1

docker-image:
	scripts/docker-build-image.sh $(DOCKER_IMAGE)

docker: docker-image home-menu-art
	scripts/dkp.sh $(DOCKER_IMAGE) make all cia test

#---------------------------------------------------------------------------------
# Exporter: make export GAME=/path/to/game [MAPS=42,78] [LOGO=title-logo.png]
# The launch screen logo defaults to the SteamGridDB logo that `make logo-src`
# (or `make logo-banner`) downloads; without it the game's own logo is used.
LOGO_SRC := $(BUILD_DIR)/meta/logo_src.png
LOGO ?= $(wildcard $(LOGO_SRC))
#---------------------------------------------------------------------------------
# `make export` writes every map of the game unless MAPS picks some. The checks
# against the game's Ruby run on STORY_MAPS (kStoryMaps in src/convert/job.cpp).
MAPS ?=
STORY_MAPS := 295,160,157,139,186,48,67,68,69,70,71,73,43,42,77,78,79,81,371,83,84,171,86,90,92,222,88,89,491,380,91,93,392,381,385,386,357,459,460,379,490,96,102,103,104,105,106,494,496,515,767,801,802,1,4,5,7,80,383,387,388,389,461,462,8,9,10,11,384,12,13,214,14,15,16,396,397,410,411,425,19,20,22,23,24,25,26,37,61,394,395,463,27,17,28,29,30,31,34,35,36,201,399,140,398,155,158,256,464,495,351,154,349,350,512,800,391,50,419,420,416,417,421,418,400,401,109,409,412,6,413,95,393,447,448,510,431,453,454,768,406,407,408,451,771,62,63,64,446,498,500,501,502,503,504,405,432,433,434,435,436,514,542,465,466,505,506,507,508,509,372,72,449,45,455,456,457,402,403,467,468,469,556,142,159,471,437,440,444,713,712,714,483,213,438,439,474,475,146,518,517,204,193,472,477,478,479,87,481,482,476,492,473,804,445,484,485,486,487,488,74,75,82,107,717,655,\
108,121,212,660,661,662,663,758,665,666,667,668,757,807,122,133,\
151,153,156,179,180,182,183,184,191,112,113,114,115,195,825,829,192,\
152,196,199,200,415,66,18,232,110,111,701,772,141,194,803,\
57,58,59,808,53,54,55,98,125,130,135,136,189,190,206,207,208,209,221,703,721,616,761,173,174,181,187,56,144,197,198,762,559,561,752,753,754,755,756,774,\
85,148,143,40,669,145,259,260,303,304,306,307,314,315,316,317,318,328,341,751,\
722,723,724,526,527,532,533,765,773,731,732,562,568,598,612,624,766,707,563,565,567,599,626,627,628,629,654,564,610,806,566,630,594,600,619,620,528,826,603,604,605,617,618,625,643,621,622,623,569,570,608,607,361,362,720,596,597,633,634,639,640,641,642,227,228,480,560,588,606,609,679,680,681,682,683,684,685,686,687,688,689,690,691,810,811,812,813,814,815,\
237,41,265,249,250,239,524,251,241,299,255,242,292,243,309,246,248,716,308,276,129,240,298,254,297,293,244,247,266,302,294,296,51,46,428,531,277,278,338,284,283,279,281,337,282,340,339,285,286,288,342,287,230,289,343,344,347,352,348,354,353,345,519,267,268,272,269,263,273,270,360,264,363,677,235,346,586,301,522,261,274,590,300,536,262,364,589,537,310,320,540,319,591,538,311,370,366,545,367,368,539,137,313,147,520,521,325,326,312,321,258,327,587,359,331,670,334,335,330,377,329,797,676,673,671,582,675,674,672,585,832,584,583,611,575,579,581,648,577,332,692,693,336,426,649,697,696,576,580,631,698,694,653,704,47,49,632,644,636,647,376,652,635,650,638,637,651,645,646,529,530,776,777,778,779,780,781,782,783,784,322,323,324,544,798,827,828,830,819,821,822,823,824,167,65,168,169,170,176,177,523,805,178,423,458,511,513,744,734,735,736,737,786,787,789,788,358,185
# A line break above reads as a space, which would split the list into arguments.
empty :=
STORY_MAPS := $(subst $(empty) $(empty),,$(STORY_MAPS))
# Defined before its first use: make expands prerequisites as it reads them.
CONVERT_BIN := $(BUILD_DIR)/host/pif_convert
CONVERT_SRC := tools/convert/main.cpp $(wildcard src/convert/*.cpp) src/audio/decoder.cpp src/core/inflate.cpp src/core/crc32.cpp
# Packs for the runtime, by the C++ converter (the same code the 3DS runs at
# setup). export-ruby is the frozen Ruby exporter, kept as the parity reference.
export: $(CONVERT_BIN)
	@test -n "$(GAME)" || (echo "usage: make export GAME=/path/to/InfiniteFusion [MAPS=42,78]" && false)
	@mkdir -p $(BUILD_DIR)/packs
	./$(CONVERT_BIN) data --game "$(GAME)" $(if $(MAPS),--maps $(MAPS)) --all --out $(BUILD_DIR)/packs $(if $(LOGO),--logo "$(LOGO)") $(EXPORT_ARGS)

export-ruby:
	@test -n "$(GAME)" || (echo "usage: make export-ruby GAME=/path/to/InfiniteFusion [MAPS=42,78]" && false)
	$(RUBY) tools/exporter/export.rb --game "$(GAME)" --out $(BUILD_DIR)/packs --maps $(or $(MAPS),$(STORY_MAPS)) --preview $(if $(LOGO),--logo "$(LOGO)") $(EXPORT_ARGS)
	@python3 -c "import PIL" 2>/dev/null && python3 tools/skin/ui_pack.py --game "$(GAME)" --out $(BUILD_DIR)/packs/ui.pak || echo "ui.pak skipped (needs Python Pillow); Fusion Lab falls back to the system font"

# Fusion golden vectors: the game's own Ruby fusion code vs the C++ runtime,
# for every species and ordered pair in the exported scope (run `make export` first).
GOLDEN_BIN := $(BUILD_DIR)/host/pif_golden
GOLDEN_DIR := $(BUILD_DIR)/golden
$(GOLDEN_BIN): tools/golden/golden_main.cpp $(wildcard src/core/*.cpp src/mon/*.cpp src/core/*.h src/mon/*.h)
	@mkdir -p $(dir $@)
	$(HOST_CXX) $(HOST_CXXFLAGS) -O2 tools/golden/golden_main.cpp $(wildcard src/core/*.cpp) $(wildcard src/mon/*.cpp) -o $@
golden: $(GOLDEN_BIN)
	@test -n "$(GAME)" || (echo "usage: make golden GAME=/path/to/InfiniteFusion" && false)
	$(RUBY) tools/golden/fusion_golden.rb --game "$(GAME)" --data $(BUILD_DIR)/packs/data.pak --out $(GOLDEN_DIR)/fusion_ruby.txt
	./$(GOLDEN_BIN) $(BUILD_DIR)/packs/data.pak > $(GOLDEN_DIR)/fusion_cpp.txt
	@if cmp -s $(GOLDEN_DIR)/fusion_ruby.txt $(GOLDEN_DIR)/fusion_cpp.txt; then \
	  echo "golden: all $$(wc -l < $(GOLDEN_DIR)/fusion_cpp.txt) lines match"; \
	else diff $(GOLDEN_DIR)/fusion_ruby.txt $(GOLDEN_DIR)/fusion_cpp.txt | head -20; false; fi

$(CONVERT_BIN): $(CONVERT_SRC) $(wildcard src/convert/*.h src/core/*.h src/audio/*.h)
	@mkdir -p $(dir $@)
	$(HOST_CXX) $(HOST_CXXFLAGS) -O2 $(CONVERT_SRC) -o $@ -lz
include tools/winconvert/build.mk
include tools/fuzz/fuzz.mk
# Host converter (C1: reports what it finds in GAME=folder and/or ZIP=file).
convert-info: $(CONVERT_BIN)
	./$(CONVERT_BIN) info $(if $(GAME),--game "$(GAME)") $(if $(ZIP),--zip "$(ZIP)")

# Every map pack as the console reads it: do the doors, stairs, warps and edges
# lead somewhere, and does each map fit in memory? (after `make export`)
MAP_CHECK_BIN := $(BUILD_DIR)/host/pif_map_check
MAP_CHECK_SRC := tools/audit/map_check.cpp $(wildcard src/core/*.cpp src/world/*.cpp src/mon/*.cpp) src/audio/pack.cpp src/platform/file.cpp
$(MAP_CHECK_BIN): $(MAP_CHECK_SRC) $(wildcard src/core/*.h src/world/*.h src/world/*.inc src/mon/*.h src/platform/*.h)
	@mkdir -p $(dir $@)
	$(HOST_CXX) $(HOST_CXXFLAGS) -O2 $(MAP_CHECK_SRC) -o $@
map-check: $(MAP_CHECK_BIN)
	./$(MAP_CHECK_BIN) $(BUILD_DIR)/packs --walk

# Script literals: what Ruby's Ripper reads from the game's scripts vs the C++ lexer.
literal-golden: $(CONVERT_BIN)
	@test -n "$(GAME)" || (echo "usage: make literal-golden GAME=/path/to/InfiniteFusion" && false)
	@mkdir -p $(GOLDEN_DIR)
	$(RUBY) tools/golden/literal_golden.rb --game "$(GAME)" > $(GOLDEN_DIR)/literals_ruby.txt
	./$(CONVERT_BIN) literals --game "$(GAME)" > $(GOLDEN_DIR)/literals_cpp.txt
	@cmp $(GOLDEN_DIR)/literals_ruby.txt $(GOLDEN_DIR)/literals_cpp.txt && echo "literal-golden: all lines match"

# Event scripts: the Ruby ScriptCompiler (Ripper) vs the C++ parser + compiler, over every script in the game.
script-golden: $(CONVERT_BIN)
	@test -n "$(GAME)" || (echo "usage: make script-golden GAME=/path/to/InfiniteFusion" && false)
	@mkdir -p $(GOLDEN_DIR)
	$(RUBY) tools/golden/script_golden.rb --game "$(GAME)" --list $(GOLDEN_DIR)/scripts_list.txt > $(GOLDEN_DIR)/scripts_ruby.txt
	./$(CONVERT_BIN) scripts --game "$(GAME)" --out $(GOLDEN_DIR)/scripts_list.txt > $(GOLDEN_DIR)/scripts_cpp.txt
	@cmp $(GOLDEN_DIR)/scripts_ruby.txt $(GOLDEN_DIR)/scripts_cpp.txt && echo "script-golden: all scripts compile the same"

# Packs: the Ruby exporter vs pif_convert (maps + data.pak, no sprites or audio), record by record.
pack-golden: $(CONVERT_BIN)
	@test -n "$(GAME)" || (echo "usage: make pack-golden GAME=/path/to/InfiniteFusion [SPRITES=1]" && false)
	@mkdir -p $(BUILD_DIR)/golden/packs_ruby $(BUILD_DIR)/golden/packs_cpp
	$(RUBY) tools/exporter/export.rb --game "$(GAME)" --out $(BUILD_DIR)/golden/packs_ruby --maps $(or $(MAPS),$(STORY_MAPS)) --audio-raw $(if $(SPRITES),,--no-sprites) $(if $(LOGO),--logo "$(LOGO)")
	./$(CONVERT_BIN) data --game "$(GAME)" --maps $(or $(MAPS),$(STORY_MAPS)) --audio $(if $(SPRITES),--sprites) --out $(BUILD_DIR)/golden/packs_cpp $(if $(LOGO),--logo "$(LOGO)")
	@for f in $(BUILD_DIR)/golden/packs_ruby/*.pak; do \
	  ./$(CONVERT_BIN) compare $$f $(BUILD_DIR)/golden/packs_cpp/$$(basename $$f) > /dev/null || { echo "$$f differs"; exit 1; }; \
	done; echo "pack-golden: every pack matches"

BATTLE_GOLDEN_BIN := $(BUILD_DIR)/host/pif_battle_golden
BATTLE_SRC := $(wildcard src/core/*.cpp src/mon/*.cpp src/battle/*.cpp src/platform/host/*.cpp)
$(BATTLE_GOLDEN_BIN): tools/golden/battle_main.cpp $(BATTLE_SRC) $(wildcard src/core/*.h src/mon/*.h src/battle/*.h)
	@mkdir -p $(dir $@)
	$(HOST_CXX) $(HOST_CXXFLAGS) -O2 tools/golden/battle_main.cpp $(BATTLE_SRC) -o $@
# Battles: the game's engine (Ruby, headless) against ours. BATTLES=n scenarios.
BATTLES ?= 300
battle-golden: $(BATTLE_GOLDEN_BIN)
	@test -n "$(GAME)" || (echo "usage: make battle-golden GAME=/path/to/InfiniteFusion" && false)
	@test -f $(GOLDEN_DIR)/battle_ruby.txt -a $(GOLDEN_DIR)/battle_ruby.txt -nt tools/golden/battle_golden.rb || \
	  $(RUBY) tools/golden/battle_golden.rb --game "$(GAME)" --data $(BUILD_DIR)/packs/data.pak --count $(BATTLES) --exp --catch --out $(GOLDEN_DIR)/battle_ruby.txt
	./$(BATTLE_GOLDEN_BIN) $(BUILD_DIR)/packs/data.pak $(GOLDEN_DIR)/battle_ruby.txt
	@test -f $(GOLDEN_DIR)/battle_ai_ruby.txt -a $(GOLDEN_DIR)/battle_ai_ruby.txt -nt tools/golden/battle_golden.rb || \
	  $(RUBY) tools/golden/battle_golden.rb --game "$(GAME)" --data $(BUILD_DIR)/packs/data.pak --count $(BATTLES) --exp --catch --ai --out $(GOLDEN_DIR)/battle_ai_ruby.txt
	./$(BATTLE_GOLDEN_BIN) $(BUILD_DIR)/packs/data.pak $(GOLDEN_DIR)/battle_ai_ruby.txt
	@test -f $(GOLDEN_DIR)/battle_items_ruby.txt -a $(GOLDEN_DIR)/battle_items_ruby.txt -nt tools/golden/battle_golden.rb || \
	  $(RUBY) tools/golden/battle_golden.rb --game "$(GAME)" --data $(BUILD_DIR)/packs/data.pak --count $(BATTLES) --exp --catch --items --seed 2 --out $(GOLDEN_DIR)/battle_items_ruby.txt
	./$(BATTLE_GOLDEN_BIN) $(BUILD_DIR)/packs/data.pak $(GOLDEN_DIR)/battle_items_ruby.txt
	@test -f $(GOLDEN_DIR)/battle_items_ai_ruby.txt -a $(GOLDEN_DIR)/battle_items_ai_ruby.txt -nt tools/golden/battle_golden.rb || \
	  $(RUBY) tools/golden/battle_golden.rb --game "$(GAME)" --data $(BUILD_DIR)/packs/data.pak --count $(BATTLES) --exp --catch --items --ai --seed 3 --out $(GOLDEN_DIR)/battle_items_ai_ruby.txt
	./$(BATTLE_GOLDEN_BIN) $(BUILD_DIR)/packs/data.pak $(GOLDEN_DIR)/battle_items_ai_ruby.txt

# Trainer parties: the game's pbLoadTrainer against ours for every exported
# trainer, then the Brock fight with plausible teams (BROCK_ROUNDS each).
BROCK_ROUNDS ?= 300
trainer-golden: $(BATTLE_GOLDEN_BIN)
	@test -n "$(GAME)" || (echo "usage: make trainer-golden GAME=/path/to/InfiniteFusion" && false)
	$(RUBY) tools/golden/battle_golden.rb --game "$(GAME)" --data $(BUILD_DIR)/packs/data.pak --trainers --out $(GOLDEN_DIR)/trainers_ruby.txt
	./$(BATTLE_GOLDEN_BIN) $(BUILD_DIR)/packs/data.pak --trainers $(GOLDEN_DIR)/trainers_ruby.txt
	$(RUBY) tools/golden/battle_golden.rb --game "$(GAME)" --data $(BUILD_DIR)/packs/data.pak --trainers --hard --out $(GOLDEN_DIR)/trainers_hard_ruby.txt
	./$(BATTLE_GOLDEN_BIN) $(BUILD_DIR)/packs/data.pak --trainers $(GOLDEN_DIR)/trainers_hard_ruby.txt hard
	for mode in remix expert; do \
	  $(RUBY) tools/golden/battle_golden.rb --game "$(GAME)" --data $(BUILD_DIR)/packs/data.pak --trainers --mode $$mode --out $(GOLDEN_DIR)/trainers_$${mode}_ruby.txt && \
	  ./$(BATTLE_GOLDEN_BIN) $(BUILD_DIR)/packs/data.pak --trainers $(GOLDEN_DIR)/trainers_$${mode}_ruby.txt $$mode || exit 1; \
	done
	./$(BATTLE_GOLDEN_BIN) $(BUILD_DIR)/packs/data.pak --brock $(BROCK_ROUNDS)

ENCOUNTER_GOLDEN_BIN := $(BUILD_DIR)/host/pif_encounter_golden
ENCOUNTER_SRC := $(wildcard src/core/*.cpp src/mon/*.cpp) src/world/encounters.cpp
$(ENCOUNTER_GOLDEN_BIN): tools/golden/encounter_main.cpp $(ENCOUNTER_SRC) $(wildcard src/core/*.h src/mon/*.h src/world/encounters.h)
	@mkdir -p $(dir $@)
	$(HOST_CXX) $(HOST_CXXFLAGS) -O2 tools/golden/encounter_main.cpp $(ENCOUNTER_SRC) -o $@
# Wild encounters: the game's PokemonEncounters against ours, on every exported map.
encounter-golden: $(ENCOUNTER_GOLDEN_BIN)
	@test -n "$(GAME)" || (echo "usage: make encounter-golden GAME=/path/to/InfiniteFusion" && false)
	$(RUBY) tools/golden/battle_golden.rb --game "$(GAME)" --data $(BUILD_DIR)/packs/data.pak --encounters --out $(GOLDEN_DIR)/encounters_ruby.txt
	./$(ENCOUNTER_GOLDEN_BIN) $(BUILD_DIR)/packs/data.pak $(GOLDEN_DIR)/encounters_ruby.txt
	$(RUBY) tools/golden/battle_golden.rb --game "$(GAME)" --data $(BUILD_DIR)/packs/data.pak --encounters --mode remix --out $(GOLDEN_DIR)/encounters_remix_ruby.txt
	./$(ENCOUNTER_GOLDEN_BIN) $(BUILD_DIR)/packs/data.pak $(GOLDEN_DIR)/encounters_remix_ruby.txt remix

#---------------------------------------------------------------------------------
clean:
	rm -rf $(BUILD_DIR)/obj $(BUILD_DIR)/3ds $(BUILD_DIR)/host $(FIXTURE_DIR)

#---------------------------------------------------------------------------------
# 3DS build
#---------------------------------------------------------------------------------
ifneq ($(strip $(DEVKITPRO)),)

include $(DEVKITPRO)/devkitARM/base_tools
CTRULIB  ?= $(DEVKITPRO)/libctru
PORTLIBS := $(DEVKITPRO)/portlibs/3ds

ARCH     := -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft
CFLAGS   := -g -Wall -Wextra -O2 -mword-relocations -ffunction-sections -fdata-sections \
            $(ARCH) -D__3DS__ -Isrc -I$(CTRULIB)/include -I$(PORTLIBS)/include $(VERSION_DEFS)
CXXFLAGS := $(CFLAGS) -std=gnu++17 -fno-rtti -fno-exceptions
LDFLAGS  := -specs=3dsx.specs -g $(ARCH) -Wl,--gc-sections -Wl,-Map,$(OUTPUT).map
LIBS     := -L$(CTRULIB)/lib -L$(PORTLIBS)/lib -lcitro2d -lcitro3d -lvorbisidec -logg -lcurl -lmbedtls -lmbedx509 \
            -lmbedcrypto -lz -lctru -lm

CPP_SOURCES := $(foreach d,$(SOURCE_DIRS),$(wildcard $(d)/*.cpp))
OBJECTS     := $(patsubst %.cpp,$(OBJ_DIR)/%.o,$(CPP_SOURCES))
DEPS        := $(OBJECTS:.o=.d)
# The updater's TLS roots (src/app/net.cpp): the toolchain image's Mozilla CA
# bundle, linked in as pif_cacert..pif_cacert_end (NUL-terminated).
CACERT      ?= /etc/ssl/certs/ca-certificates.crt
CACERT_OBJ  := $(OBJ_DIR)/cacert.o
OBJECTS     += $(CACERT_OBJ)
# The launch screen logo (src/app/overworld.cpp), pif_logo..pif_logo_end; empty
# in a placeholder build, which shows the logo from data.pak.
LOGO_OBJ    := $(OBJ_DIR)/launch_logo.o
OBJECTS     += $(LOGO_OBJ)

# The app's real art comes from `make home-menu-art`. Without it the build stops,
# so that a CIA with the old placeholder art can't be handed out by accident;
# PLACEHOLDER_ART=1 builds with the placeholders in meta/ (CI does).
ifeq ($(PLACEHOLDER_ART),1)
ICON        := meta/icon.png
BANNER_PNG  := meta/banner.png
LOGO_BIN    :=
else
ICON        := $(ART_ICON)
BANNER_PNG  := $(LOGO_BANNER)
LOGO_BIN    := $(LAUNCH_LOGO)
$(ART_ICON) $(LOGO_BANNER) $(LAUNCH_LOGO):
	@echo "$@ is missing: run 'make home-menu-art' first (or pass PLACEHOLDER_ART=1)." && false
endif
BANNER_WAV  := meta/banner.wav
RSF         := meta/app.rsf

all: $(OUTPUT).3dsx

$(OBJ_DIR)/%.o: %.cpp
	@mkdir -p $(dir $@)
	@echo "  CXX  $<"
	@$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

$(CACERT_OBJ): $(CACERT)
	@mkdir -p $(dir $@)
	@echo "  CA   $<"
	@printf '.section .rodata\n.global pif_cacert\n.global pif_cacert_end\n.balign 4\npif_cacert:\n.incbin "%s"\npif_cacert_end:\n.byte 0\n' "$(CACERT)" | $(CC) $(ARCH) -x assembler -c - -o $@

# Remade every time, so switching PLACEHOLDER_ART never leaves the other logo in.
$(LOGO_OBJ): $(LOGO_BIN) .FORCE
	@mkdir -p $(dir $@)
	@echo "  LOGO $(or $(LOGO_BIN),none)"
	@printf '.section .rodata\n.global pif_logo\n.global pif_logo_end\n.balign 4\npif_logo:\n%s\npif_logo_end:\n.byte 0\n' '$(if $(LOGO_BIN),.incbin "$(LOGO_BIN)")' | $(CC) $(ARCH) -x assembler -c - -o $@

# Re-stamp the version string on every build (cheap: one translation unit).
$(OBJ_DIR)/src/app/main.o: .FORCE
.PHONY: .FORCE
.FORCE:

$(OUTPUT).elf: $(OBJECTS)
	@mkdir -p $(OUT_DIR)
	@echo "  LD   $@"
	@$(CXX) $(LDFLAGS) $(OBJECTS) $(LIBS) -o $@

$(OUTPUT).smdh: $(ICON) Makefile .FORCE
	@mkdir -p $(OUT_DIR)
	smdhtool --create "$(APP_TITLE)" "$(APP_DESCRIPTION)" "$(APP_AUTHOR)" $(ICON) $@

$(OUTPUT).3dsx: $(OUTPUT).elf $(OUTPUT).smdh
	3dsxtool $< $@ --smdh=$(OUTPUT).smdh
	@echo "built $@ ($(GIT_VERSION))"

# Banner: the 3D banner (the IF logo over the DNA Splicer model, from
# `make home-menu-art`), which passed on a real New 3DS on 2026-12-23. Its rules
# are in tools/meta/gen_banner.py: a bad 3D banner crashes or freezes the HOME
# Menu, so test any change on a console first, under its own title ID, e.g.
#   make cia APP_UNIQUE_ID=0xF1F3E APP_TITLE="PIF banner test"
# so the real app is untouched and FBI can delete the test on its own.
# BANNER_3D=0 (and PLACEHOLDER_ART=1) build the flat banner (BANNER_PNG) instead.
APP_UNIQUE_ID ?= 0xF1F3D
BANNER_3D ?= 1
ifeq ($(PLACEHOLDER_ART),1)
BANNER_3D := 0
endif
BANNER_CGFX :=
ifeq ($(BANNER_3D),1)
BANNER_CGFX := $(BUILD_DIR)/meta/banner.cgfx
BANNER_SOUND_3D := $(BUILD_DIR)/meta/banner_sound.wav
$(BANNER_CGFX) $(BANNER_SOUND_3D):
	@echo "$@ is missing: run 'make home-menu-art' first (or pass BANNER_3D=0)." && false
endif
ifneq ($(BANNER_CGFX),)
$(OUT_DIR)/banner.bnr: $(BANNER_CGFX) $(BANNER_SOUND_3D) .FORCE
	@mkdir -p $(OUT_DIR)
	bannertool makebanner -ci $(BANNER_CGFX) -a $(BANNER_SOUND_3D) -o $@
else
$(OUT_DIR)/banner.bnr: $(BANNER_PNG) $(BANNER_WAV) .FORCE
	@mkdir -p $(OUT_DIR)
	bannertool makebanner -i $(BANNER_PNG) -a $(BANNER_WAV) -o $@
endif

$(OUT_DIR)/icon.icn: $(ICON) Makefile .FORCE
	@mkdir -p $(OUT_DIR)
	bannertool makesmdh -s "$(APP_TITLE)" -l "$(APP_DESCRIPTION)" -p "$(APP_AUTHOR)" -i $(ICON) -o $@

cia: $(OUTPUT).cia

$(OUTPUT).cia: $(OUTPUT).elf $(OUT_DIR)/banner.bnr $(OUT_DIR)/icon.icn $(RSF)
	makerom -f cia -o $@ -elf $(OUTPUT).elf -rsf $(RSF) -target t -exefslogo \
	        -icon $(OUT_DIR)/icon.icn -banner $(OUT_DIR)/banner.bnr \
	        -DAPP_TITLE="$(APP_TITLE)" -DAPP_PRODUCT_CODE="CTR-H-PIF3" -DAPP_UNIQUE_ID="$(APP_UNIQUE_ID)"
	@echo "built $@ ($(GIT_VERSION))"

# Plug-and-play CIA: the exported packs embedded in the RomFS (D-050).
# It contains game data: for personal installs only, never commit or publish it.
PACKS       ?= $(BUILD_DIR)/packs
ROMFS_DIR   := $(BUILD_DIR)/romfs
BUNDLED_CIA := $(OUT_DIR)/$(APP_NAME)-bundled.cia

cia-bundled: $(BUNDLED_CIA)

$(BUNDLED_CIA): $(OUTPUT).elf $(OUT_DIR)/banner.bnr $(OUT_DIR)/icon.icn $(RSF) $(wildcard $(PACKS)/*.pak)
	@ls $(PACKS)/map_*.pak >/dev/null 2>&1 || { echo "No packs in $(PACKS): run make export first"; false; }
	mkdir -p $(ROMFS_DIR)/packs
	find $(ROMFS_DIR)/packs -name '*.pak' -delete
	cp $(PACKS)/*.pak $(ROMFS_DIR)/packs/
	makerom -f cia -o $@ -elf $(OUTPUT).elf -rsf $(RSF) -target t -exefslogo \
	        -icon $(OUT_DIR)/icon.icn -banner $(OUT_DIR)/banner.bnr \
	        -DAPP_TITLE="$(APP_TITLE)" -DAPP_PRODUCT_CODE="CTR-H-PIF3" -DAPP_UNIQUE_ID="$(APP_UNIQUE_ID)" \
	        -DAPP_ROMFS="$(ROMFS_DIR)"
	@echo "built $@ ($(GIT_VERSION), packs from $(PACKS))"

run: $(OUTPUT).3dsx
	3dslink -s $(if $(3DS_IP),-a $(3DS_IP)) $<

-include $(DEPS)

else

all cia run:
	@echo "DEVKITPRO is not set. Use 'make docker' or install devkitPro (see README.md)." && false

endif

# HOME Menu art (see ICON and the banner rule). Host tools only: curl, Pillow, gltflib.

home-menu-art: logo-banner launch-logo icon-art banner-3d

icon-art:
	@mkdir -p $(BUILD_DIR)/meta
	curl -fsSL -o $(BUILD_DIR)/meta/icon_src.png "$(ICON_ART_URL)"
	python3 tools/meta/art_icon.py $(BUILD_DIR)/meta/icon_src.png $(ART_ICON)
	python3 tools/meta/converter_icon.py $(BUILD_DIR)/meta/icon_src.png $(BUILD_DIR)/meta/converter.ico

logo-src:
	@mkdir -p $(BUILD_DIR)/meta
	curl -fsSL -o $(LOGO_SRC) "$(LOGO_URL)"

logo-banner: logo-src
	python3 tools/meta/logo_banner.py $(BUILD_DIR)/meta/logo_src.png $(LOGO_BANNER)

launch-logo: logo-src
	python3 tools/meta/launch_logo.py $(BUILD_DIR)/meta/logo_src.png $(LAUNCH_LOGO)

# 3D banner: IF logo + the DNA Splicer model (meta/splicer_model.gltf),
# converted with the vendored pycgfx. Needs gltflib (pip install gltflib).
banner-3d: logo-banner
	python3 tools/meta/gen_banner.py $(BUILD_DIR)/meta/logo_src.png $(BUILD_DIR)/meta/banner.cgfx
	python3 tools/meta/gen_banner.py --sound meta/banner.wav $(BUILD_DIR)/meta/banner_sound.wav
