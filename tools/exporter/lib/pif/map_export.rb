# frozen_string_literal: true

require_relative "pack_writer"
require_relative "tiles"
require_relative "chars"
require_relative "event_export"

module PIF
  # Builds map_NNN.pak: tile layers, per-tile properties, a 16 px texture
  # atlas and animation tables. Layout: docs/FORMATS.md "Map pack".
  class MapExport
    ATLAS_W = 512
    ATLAS_MAX_H = 1024
    TILE = 16
    NONE = 0xFFFF
    FLAG_ANIM = 1
    FLAG_EMPTY = 2
    FLAG_MAP_SNAP_EDGES = 1
    FLAG_MAP_DARK = 2
    # GameData::Weather, by id_number (as far as maps, events and roaming Pokémon use them).
    WEATHERS = %i[None Rain Storm Snow Blizzard Sandstorm HeavyRain Sunny Fog Wind StrongWinds].freeze
    FLAG_MAP_CAN_BIKE = 4 # can_bicycle or outdoor_map (pbCanUseBike?)
    FLAG_MAP_ALWAYS_BIKE = 8
    FLAG_MAP_OUTDOOR = 16 # outdoor_map: Fly and Teleport work here
    # Terrain tags that decide whether the player can dive or surface.
    TAG_DEEP_WATER = 5 # the only can_dive tag
    TAGS_SEEN_THROUGH = [0, 4, 13, 39, 40].freeze # none, bridges, neutral

    attr_reader :report, :common_events

    def initialize(game, map_id, coverage: EventCompiler::Coverage.new)
      @game = game
      @map_id = map_id
      @map = game.map(map_id)
      @tileset_id = RMXP.iv(@map, :tileset_id)
      @tileset = game.tilesets[@tileset_id]
      raise "map #{map_id}: tileset #{@tileset_id} missing" unless @tileset
      @tiles = TileSource.new(game, @tileset)
      @report = {}
      @coverage = coverage
      @common_events = []
    end

    # The map below (dive_map_id), the map above, and one bit per tile of the
    # map above: deep water, where the player can surface.
    def dive_record
      below = @game.dive_map(@map_id)
      above = @game.dived_from(@map_id)
      return nil unless below || above
      rec = [below || 0, above || 0, 0, 0].pack("v4")
      return rec unless above
      map = @game.map(above)
      data = RMXP.iv(map, :data)
      tags = RMXP.iv(@game.tilesets[RMXP.iv(map, :tileset_id)], :terrain_tags)
      w = data.xsize
      h = data.ysize
      bits = [0] * ((w * h + 7) / 8)
      (w * h).times do |i|
        tag = [2, 1, 0].map { |l| tags[data.data[l * w * h + i]] || 0 }.find { |t| !TAGS_SEEN_THROUGH.include?(t) }
        bits[i / 8] |= 1 << (i % 8) if tag == TAG_DEEP_WATER
      end
      [below || 0, above, w, h].pack("v4") + bits.pack("C*")
    end

    def build
      data = RMXP.iv(@map, :data)
      w = data.xsize
      h = data.ysize
      layers = 3
      raw_ids = data.data
      events = EventExport.new(@map, coverage: @coverage, constant: game_constant(@game))
      @common_events = events.common_events
      uniq = (raw_ids + events.tile_ids).uniq.sort
      local = {}
      uniq.each_with_index { |id, i| local[id] = i }

      passages = RMXP.iv(@tileset, :passages)
      priorities = RMXP.iv(@tileset, :priorities)
      terrain = RMXP.iv(@tileset, :terrain_tags)

      atlas_imgs = []
      atlas_index = {}
      add_img = lambda do |img|
        key = img.rgba
        atlas_index[key] ||= begin
          atlas_imgs << img
          atlas_imgs.size - 1
        end
      end

      anims = []        # [first_frame_slot, count, ms]
      anim_frames = []  # atlas indices
      ttab = +"".b
      uniq.each do |id|
        t = @tiles.tile(id)
        flags = 0
        ref = NONE
        if t.nil?
          flags |= FLAG_EMPTY
        elsif t.frames.size == 1
          ref = add_img.call(t.frames[0])
        else
          flags |= FLAG_ANIM
          ref = anims.size
          anims << [anim_frames.size, t.frames.size, t.frame_ms]
          t.frames.each { |f| anim_frames << add_img.call(f) }
        end
        ttab << [id, passages[id] || 0, priorities[id] || 0, terrain[id] || 0, flags, ref].pack("vCCCCv")
      end

      per_row = ATLAS_W / TILE
      rows = (atlas_imgs.size + per_row - 1) / per_row
      atlas_h = [rows, 1].max * TILE # the runtime rounds the texture up to a power of two
      if atlas_h > ATLAS_MAX_H
        raise "map #{@map_id}: #{atlas_imgs.size} atlas tiles exceed #{ATLAS_W}x#{ATLAS_MAX_H}"
      end
      atlas = Image.new(ATLAS_W, atlas_h)
      atlas_imgs.each_with_index { |img, i| atlas.blit!(img, (i % per_row) * TILE, (i / per_row) * TILE) }

      chars = CharacterAtlas.new
      sheet_index = {}
      missing_sheets = []
      events.sheet_names.each do |n|
        img = @game.image("Characters", n)
        if img.nil?
          missing_sheets << n
          next
        end
        sheet_index[n] = chars.add(img, n)
      end
      evnt = events.build(sheet_index, local)
      escr = events.build_scripts(sheet_index)
      conns = @game.connections_for(@map_id)
      conn = [conns.size, 0].pack("vv")
      conns.each { |c| conn << [c[0], c[1], c[2], 0].pack("vs<s<v") }

      layer_bytes = raw_ids.map { |id| local[id] }.pack("v*")
      raise "unexpected layer count" unless raw_ids.size == w * h * layers

      name = @game.map_name(@map_id).dup.force_encoding("UTF-8")
      meta = @game.map_metadata(@map_id)
      map_flags = 0
      map_flags |= FLAG_MAP_SNAP_EDGES if meta && RMXP.iv(meta, :snap_edges)
      map_flags |= FLAG_MAP_DARK if meta && RMXP.iv(meta, :dark_map)
      map_flags |= FLAG_MAP_CAN_BIKE if meta && (RMXP.iv(meta, :can_bicycle) || RMXP.iv(meta, :outdoor_map))
      map_flags |= FLAG_MAP_ALWAYS_BIKE if meta && RMXP.iv(meta, :always_bicycle)
      map_flags |= FLAG_MAP_OUTDOOR if meta && RMXP.iv(meta, :outdoor_map)
      hdr = [@map_id, w, h, @tileset_id, uniq.size, atlas_imgs.size, ATLAS_W, atlas_h,
             anims.size, anim_frames.size, layers, map_flags].pack("v12")

      pack = PackWriter.new(PackWriter::KIND_MAP)
      pack.add("MHDR", hdr)
      pack.add("NAME", name.b)
      pack.add("LAYR", layer_bytes)
      pack.add("TTAB", ttab)
      pack.add("ANIM", anims.map { |a| a.pack("vvv") + "\0\0" }.join)
      pack.add("ANFR", anim_frames.pack("v*"))
      pack.add("ATLS", atlas.rgba)
      pack.add("EVNT", evnt)
      pack.add("ESCR", escr)
      pack.add("CONN", conn)
      dive = dive_record
      pack.add("DIVE", dive) if dive
      weather = meta && RMXP.iv(meta, :outdoor_map) && RMXP.iv(meta, :weather)
      pack.add("MWTH", [WEATHERS.index(weather[0]), weather[1]].pack("vv")) if weather && WEATHERS.include?(weather[0])
      unless chars.empty?
        chdr, chtx = chars.build
        pack.add("CHDR", chdr)
        pack.add("CHTX", chtx)
      end

      @atlas = atlas
      @report = {
        "map" => @map_id, "name" => name, "size" => [w, h], "tileset" => @tileset_id,
        "distinct_tile_ids" => uniq.size, "atlas_tiles" => atlas_imgs.size,
        "atlas" => [ATLAS_W, atlas_h], "animated" => anims.size,
        "lossy_tile_ids" => @tiles.lossy_tiles.sort,
        "connections" => conns.map { |c| { "map" => c[0], "dx" => c[1], "dy" => c[2] } },
        "character_sheets" => chars.sheets.size,
        "character_atlas" => chars.atlas && [chars.atlas.width, chars.atlas.height],
        "missing_character_sheets" => missing_sheets,
        "lossy_character_sheets" => chars.lossy
      }.merge(events.report)
      @chars = chars
      pack
    end

    attr_reader :atlas, :chars

    private

    # Script constant lookup (VAR_FOSSIL and friends) for the script compiler.
    def game_constant(game) = game.method(:script_constant)
  end
end
