# A made-up game with nothing of the real one in it, and the converter fed
# thousands of damaged copies of it, or of GAME (docs/PC_CONVERTER_SECURITY.md).
#   make -j4 fuzz [GAME=folder MAPS=42,78] [SEED=1] [ROUNDS=400]
TEST_GAME  := $(BUILD_DIR)/test-game
TEST_FONT  ?= /usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf
FUZZ_BIN   := $(BUILD_DIR)/host/pif_fuzz
FUZZ_SRC   := tools/fuzz/fuzz_convert.cpp $(filter-out tools/convert/main.cpp,$(CONVERT_SRC))
FUZZ_FLAGS := -O2 -fsanitize=address,undefined,float-cast-overflow -fno-sanitize-recover=all -Wno-maybe-uninitialized
SEED       ?= 1
ROUNDS     ?= 400

$(BUILD_DIR)/obj/fuzz/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(HOST_CXX) $(HOST_CXXFLAGS) $(FUZZ_FLAGS) -MMD -MP -c $< -o $@
$(FUZZ_BIN): $(patsubst %.cpp,$(BUILD_DIR)/obj/fuzz/%.o,$(FUZZ_SRC))
	@mkdir -p $(dir $@)
	$(HOST_CXX) $(FUZZ_FLAGS) $^ -o $@ -lz
-include $(patsubst %.cpp,$(BUILD_DIR)/obj/fuzz/%.d,$(FUZZ_SRC))

$(TEST_GAME)/Data/MapInfos.rxdata: tools/winconvert/test/make_game.rb tools/exporter/test/fixture.rb
	ruby $< $(TEST_GAME) $(wildcard $(TEST_FONT))

.PHONY: test-game fuzz fuzz-0 fuzz-1 fuzz-2 fuzz-3 fuzz-files
test-game: $(TEST_GAME)/Data/MapInfos.rxdata
fuzz: fuzz-0 fuzz-1 fuzz-2 fuzz-3 fuzz-files
fuzz-0 fuzz-1 fuzz-2 fuzz-3: fuzz-%: $(FUZZ_BIN) test-game
	$(FUZZ_BIN) $(or $(GAME),$(TEST_GAME)) $(SEED)$* $(ROUNDS) $(MAPS)
fuzz-files: $(FUZZ_BIN) test-game
	$(FUZZ_BIN) --files $(ROUNDS) $(TEST_FONT) $(TEST_GAME)/Data/*.dat $(TEST_GAME)/Data/*.rxdata $(TEST_GAME)/Data/Scripts/*.rb $(TEST_GAME)/Graphics/*/*.png
