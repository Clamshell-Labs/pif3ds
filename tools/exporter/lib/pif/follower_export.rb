# frozen_string_literal: true

module PIF
  # FLWR: the events that can walk behind the player (pbAddDependency2) and
  # their sheets. Twin of src/convert/follower_export.cpp; layout in
  # docs/FORMATS.md.
  module FollowerExport
    BLUE = "gary_oak_overworld_bw_completed_by_malice936-d5ruwuc"
    # Every pbAddDependency2 in the Kanto game's story maps: map, event, sheet.
    FOLLOWERS = [
      [235, 14, "493_0"],
      [411, 11, "BW2_rocket(male)"], [411, 13, "BW2_rocket(male)"],
      [431, 38, "BW_Erika"], [431, 54, "BW_Erika"], [446, 33, "BW_Erika"], [447, 5, "BW_Erika"],
      [498, 9, "239_0"], [509, 4, "133"],
      [757, 29, BLUE]
    ].freeze
    # The common events with what they say.
    COMMON_EVENTS = [2, 3, 5, 31, 76].freeze

    module_function

    # u16 count, u16 0, then per event {u16 map, u16 event, u32 picture (PICT
    # name hash), u8 frame width, u8 height, u16 0}.
    def record(game)
      rows = FOLLOWERS.filter_map do |map, event, name|
        w, h = QuestExport.sheet(game, name)
        [map, event, Bytecode.symbol_hash("walk/#{name}"), w, h, 0].pack("vvVCCv") if w
      end
      [rows.size, 0].pack("vv") + rows.join
    end

    # Name in PICT and path under Graphics/.
    def pictures(game)
      FOLLOWERS.map(&:last).uniq.select { |s| QuestExport.sheet(game, s) }.map { |s| ["walk/#{s}", "Characters/#{s}.png"] }
    end
  end
end
