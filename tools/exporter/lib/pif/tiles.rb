# frozen_string_literal: true

require_relative "png"

module PIF
  # Turns RMXP tile ids into 16 px tile images (one per animation frame).
  #
  # Source art is 32 px; every image is downscaled 2x (see DECISIONS D-005).
  # Autotile composition follows Essentials' AutotileExpander
  # (Data/Scripts/006_Map renderer/003_AutotileExpander.rb) using the game's
  # own AUTOTILE_PATTERNS table, read from the user's scripts.
  class TileSource
    SRC = 32
    AUTOTILE_IDS = 48
    FIRST_STATIC_ID = 384
    DEFAULT_FRAME_MS = 250 # AUTOTILE_FRAME_DURATION = 5 (1/20 s units)

    Tile = Struct.new(:frames, :frame_ms, :exact) # frames: [Image 16x16]

    attr_reader :lossy_tiles

    def initialize(game, tileset)
      @game = game
      @tileset = tileset
      @patterns = game.script_constant("AUTOTILE_PATTERNS")
      @sheet = game.image("Tilesets", RMXP.iv(tileset, :tileset_name).to_s)
      raise "tileset graphic #{RMXP.iv(tileset, :tileset_name)} not found" unless @sheet
      @autotile_names = RMXP.iv(tileset, :autotile_names)
      @cache = {}
      @lossy_tiles = []
    end

    # Returns a Tile, or nil for "draws nothing" (id 0, missing autotile,
    # fully transparent tile).
    def tile(id)
      return @cache[id] if @cache.key?(id)
      @cache[id] = build(id)
    end

    private

    def build(id)
      return nil if id < AUTOTILE_IDS
      frames32, ms = id >= FIRST_STATIC_ID ? [[static32(id)], 0] : autotile32(id)
      return nil if frames32.nil? || frames32.empty?
      exact = true
      frames = frames32.map do |img|
        half, ok = img.half
        exact &&= ok
        half
      end
      return nil if frames.all? { |f| transparent?(f) }
      @lossy_tiles << id unless exact
      Tile.new(frames, ms, exact)
    end

    def static32(id)
      idx = id - FIRST_STATIC_ID
      x = (idx % 8) * SRC
      y = (idx / 8) * SRC
      return Image.new(SRC, SRC) if y + SRC > @sheet.height
      @sheet.crop(x, y, SRC, SRC)
    end

    def autotile32(id)
      slot = id / AUTOTILE_IDS - 1
      name = @autotile_names[slot].to_s
      return nil if name.empty?
      sheet = @game.image("Autotiles", name)
      return nil unless sheet
      ms = name =~ /\[\s*(\d+?)\s*\]\s*$/ ? Regexp.last_match(1).to_i * 50 : DEFAULT_FRAME_MS
      pattern_id = id % AUTOTILE_IDS
      if sheet.height == SRC
        # Single-tile autotile: each 32 px column is one animation frame.
        frames = [sheet.width / SRC, 1].max
        return [Array.new(frames) { |f| sheet.crop(f * SRC, 0, SRC, SRC) }, ms]
      end
      frames = [sheet.width / (3 * SRC), 1].max
      expanded = sheet.height == SRC * 6
      imgs = Array.new(frames) do |f|
        if expanded && [1, 2, 4, 8].include?(pattern_id)
          col = { 1 => 0, 2 => 1, 4 => 1, 8 => 0 }[pattern_id]
          row = { 1 => 4, 2 => 4, 4 => 5, 8 => 5 }[pattern_id]
          sheet.crop(f * SRC * 3 + col * SRC, row * SRC, SRC, SRC)
        else
          compose(sheet, pattern_id, f)
        end
      end
      [imgs, ms]
    end

    def compose(sheet, pattern_id, frame)
      out = Image.new(SRC, SRC)
      half = SRC / 2
      @patterns[pattern_id >> 3][pattern_id & 7].each_with_index do |chunk, i|
        c = chunk - 1
        sx = (c % 6) * half + frame * SRC * 3
        sy = (c / 6) * half
        out.blit!(sheet.crop(sx, sy, half, half), (i % 2) * half, (i / 2) * half)
      end
      out
    end

    def transparent?(img)
      a = img.rgba
      i = 3
      while i < a.bytesize
        return false if a.getbyte(i) != 0
        i += 4
      end
      true
    end
  end
end
