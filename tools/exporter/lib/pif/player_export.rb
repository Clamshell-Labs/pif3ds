# frozen_string_literal: true

require_relative "chars"

module PIF
  # Bakes the default player outfits into character sheets. Infinite Fusion
  # layers base + clothes + hair + hat at runtime
  # (generateClothedBitmapStatic, 050_Outfits/001_OutfitsMain/LayeredClothes.rb);
  # customisation is out of scope, so we composite the two defaults once.
  class PlayerExport
    FOLDER = "Characters/player"
    # [outfit/hat id, hair id], from OutfitIds.rb (DEFAULT_OUTFIT_MALE/FEMALE)
    # and the "3_" + outfit hair default in GameplayUtils.rb.
    OUTFITS = [%w[red 3_red], %w[leaf 3_leaf]].freeze
    # Sheet order in data.pak's CHDR: boy walk, boy run, girl walk, girl run,
    # boy bike, boy surf, girl bike, girl surf, then what the player surfs on:
    # the board and one per species shape; then boy dive, girl dive and the
    # Pokémon underwater: without one ("Head", as in the game), then per shape.
    ACTIONS = [%w[walk run], %w[bike surf]].freeze
    SHAPES = %w[Bipedal BipedalTail Finned Head HeadArms HeadBase HeadLegs Insectoid MultiBody
                MultiWinged Multiped Quadruped Serpentine Winged].freeze
    # Outfit_Offsets (013_Sprite_Player_Offsets.rb): how far hair and hat move
    # in each frame. Rows down, left, right, up; [x, y] per pattern.
    OFFSETS = {
      "walk" => [[[0, 0]] * 4] * 4,
      "run" => [[[0, 2], [0, 6], [0, 2], [0, 6]], [[-2, -2]] * 4, [[2, -2]] * 4, [[0, -2]] * 4],
      "bike" => [[[0, -2], [2, 0], [0, -2], [-2, 0]], [[-4, -4], [-2, -2], [-4, -4], [-6, -2]],
                 [[4, -4], [2, -2], [4, -4], [6, -2]], [[0, -2], [-2, 0], [0, -2], [2, 0]]],
      "surf" => [[[0, -6], [0, -4], [0, -6], [0, -4]], [[-2, -10], [-2, -8], [-2, -10], [-2, -8]],
                 [[2, -10], [2, -8], [2, -10], [2, -8]], [[0, -10], [0, -8], [0, -10], [0, -8]]],
      "dive" => [[[0, -6], [0, -4], [0, -6], [0, -4]], [[6, -8], [6, -6], [6, -8], [6, -6]],
                 [[-6, -8], [-6, -6], [-6, -8], [-6, -6]], [[0, -2], [0, 0], [0, -2], [0, 0]]]
    }.freeze

    attr_reader :report

    def initialize(game)
      @game = game
      @report = { "player_sheets" => [] }
    end

    def build_atlas
      atlas = CharacterAtlas.new
      ACTIONS.each do |actions|
        OUTFITS.each do |outfit, hair|
          actions.each do |action|
            img = composite(outfit, hair, action)
            atlas.add(img, "player_#{outfit}_#{action}")
            @report["player_sheets"] << "#{outfit}/#{action}"
          end
        end
      end
      ["board", *SHAPES].each do |shape|
        img = layer("surf_base", "surfmon_#{shape}")
        raise "surf sprite for #{shape} not found" unless img
        atlas.add(img, "surfmon_#{shape}")
      end
      OUTFITS.each do |outfit, hair|
        atlas.add(composite(outfit, hair, "dive"), "player_#{outfit}_dive")
        @report["player_sheets"] << "#{outfit}/dive"
      end
      ["Head", *SHAPES].each_with_index do |shape, i|
        img = layer("surf_base", "divemon_#{shape}")
        raise "dive sprite for #{shape} not found" unless img
        atlas.add(img, i.zero? ? "divemon" : "divemon_#{shape}")
      end
      @report["lossy_player_sheets"] = atlas.lossy
      atlas
    end

    private

    def layer(dir, name)
      @game.image("#{FOLDER}/#{dir}", name)
    end

    def composite(outfit, hair, action)
      base = layer("base/overworld/default", "#{action}_default")
      raise "player base sprite for #{action} not found" unless base
      img = Image.new(base.width, base.height, base.rgba.dup)
      clothes = layer("clothes/#{outfit}", "clothes_#{action}_#{outfit}")
      img.over!(clothes, 0, 0) if clothes
      fw = img.width / 4
      fh = img.height / 4
      version, name = hair.split("_", 2)
      # Sprite_Hair: one column per pattern, but always the first while surfing.
      if (h = layer("hair/#{name}", "hair_#{version}_#{name}"))
        each_frame(action) do |row, col, dx, dy|
          c = action == "surf" ? 0 : col
          dx, dy = OFFSETS[action][row][0] if action == "surf"
          img.over!(h.crop(c * fw, row * fh, fw, fh), col * fw + dx, row * fh + dy)
        end
      end
      # Sprite_Wearable: the hat is one column, raised 2 px on odd patterns.
      if (hat = layer("hat/#{outfit}", "hat_#{outfit}"))
        each_frame(action) do |row, col, dx, dy|
          img.over!(hat.crop(0, row * fh, [fw, hat.width].min, fh), col * fw + dx, row * fh + dy - (col.odd? ? 2 : 0))
        end
      end
      img
    end

    def each_frame(action)
      4.times { |row| 4.times { |col| yield row, col, *OFFSETS.fetch(action)[row][col] } }
    end
  end
end
