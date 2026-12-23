# frozen_string_literal: true

require_relative "rmxp"

module PIF
  # TMAP: the places of the town map, where Fly lands and where each map lies
  # on it, and the pictures it is drawn from. Twin of
  # src/convert/town_map_export.cpp, which explains the rules; layout in
  # docs/FORMATS.md, read by src/world/town_map.h.
  module TownMapExport
    SIDE = 64
    MAPS = 1024
    PICTURES = %w[map/map map/map_postgame map/location_icon map/mapFly mapCursor].freeze

    module_function

    def on_map?(x, y) = x.between?(0, SIDE - 1) && y.between?(0, SIDE - 1)

    # [x, y, name, point of interest, map or 0, x, y]
    def places(game)
      path = game.path("Data/town_map.dat")
      return [] unless File.file?(path)
      rows = RMXP.load(path).dig(0, 2) || []
      rows.filter_map do |x, y, name, detail, map, fx, fy|
        next unless on_map?(x.to_i, y.to_i)
        lands = map && fx && fy && map.between?(1, MAPS - 1) && fx.between?(0, 999) && fy.between?(0, 999)
        [x.to_i, y.to_i, name.to_s.b, detail.to_s.b, *(lands ? [map, fx, fy] : [0, 0, 0])]
      end
    end

    # map id => [x, y]
    def squares(game, all)
      names = game.map_infos.keys.sort.select { |id| id.between?(1, MAPS - 1) }.to_h { |id| [id, game.map_name(id).b] }
      path = game.path("Data/map_metadata.dat")
      metadata = File.file?(path) ? RMXP.load(path) : {}
      at = names.keys.to_h do |id|
        pos = metadata[id] && RMXP.iv(metadata[id], :town_map_position)
        [id, pos && pos.size >= 3 && on_map?(pos[1], pos[2]) ? pos[1, 2] : nil]
      end
      named = ->(p, name) { !name.empty? && (p[2] == name || p[3] == name) }
      out = names.select { |id, name| at[id] && all.any? { |p| p[0, 2] == at[id] && named.(p, name) } }.to_h { |id, _| [id, at[id]] }
      by_name = {}
      out.each { |id, square| by_name[names[id]] ||= square }
      names.each do |id, name|
        next if out[id]
        found = by_name[name] || all.find { |p| named.(p, name) } || all.find { |p| p[4] == id } ||
                all.find { |p| at[id] && p[0, 2] == at[id] }
        out[id] = found[0, 2] if found
      end
      out.sort.to_h
    end

    def record(game)
      all = places(game)
      maps = squares(game, all)
      strings = +"".b
      seen = {}
      base = 4 + (16 * all.size) + (4 * maps.size)
      add = ->(s) { seen[s] ||= (base + strings.bytesize).tap { strings << s << "\0" } }
      rows = all.map { |x, y, name, detail, map, fx, fy| [x, y, map, fx, fy, add.(name), add.(detail)].pack("CCvvvVV") }
      [all.size, maps.size].pack("vv") + rows.join + maps.map { |id, (x, y)| [id, x, y].pack("vCC") }.join + strings
    end

    # [name in PICT, path under Graphics/] of the pictures the game has.
    def pictures(game)
      PICTURES.map { |n| [n, "Pictures/#{n}.png"] }.select { |_, f| File.file?(game.path("Graphics/#{f}")) }
    end
  end
end
