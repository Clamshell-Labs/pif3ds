# frozen_string_literal: true

require "json"
require_relative "bytecode"
require_relative "mon_export"
require_relative "pack_writer"

module PIF
  # What the player can wear: the WEAR record (names, prices and tags of every
  # hat, hairstyle and piece of clothing) and wear.pak (their pictures, the
  # game's own PNG files). Twin of src/convert/wear_export.cpp; layouts in
  # docs/FORMATS.md, read by src/world/wear.h.
  module WearExport
    PLAYER = "Graphics/Characters/player/"
    ACTIONS = %w[walk run bike surf dive trainer].freeze
    SKINS = %w[default 1 2 3 4 5 6].freeze
    KINDS = %w[hats hairstyles clothes].freeze
    WALLPAPERS = 84 # PokemonStorage#allWallpapers

    module_function

    # The PNG files under the player's folder, by their path there: folders as
    # they are, since the game lists those, file names in lower case.
    def pictures(game)
      root = game.path(PLAYER)
      %w[base hat hair clothes].flat_map { |d| Dir.glob("#{root}#{d}/**/*") }.sort_by(&:b).each_with_object({}) do |f, h|
        name = File.basename(f).downcase
        h[f[root.size..].delete_suffix(File.basename(f)) + name] = f if name.end_with?(".png") && File.file?(f)
      end
    end

    def split(list, prefix = "") = list.to_s.split(",").map(&:strip).reject(&:empty?).map { |t| (prefix + t).upcase }

    # [items by kind, in the game's order; [name in wear.pak, path] of the files]
    def wear(game)
      have = pictures(game)
      files = []
      add = lambda do |name, path|
        next false unless have[path]
        files << [name, have[path]]
        true
      end
      SKINS.product(ACTIONS) do |skin, action|
        dir = action == "trainer" ? "base/trainer" : "base/overworld/#{skin}"
        add["base_#{action}_#{skin}", "#{dir}/#{action}_#{skin}.png"]
      end
      clothes = ->(id) { ACTIONS.map { |a| add["clothes_#{a}_#{id}", "clothes/#{id}/clothes_#{a}_#{id}.png".then { |p| lower(p) }] }.first }
      clothes["temp"] # what the game shows when a picture is missing
      items = KINDS.each_with_index.map do |file, kind|
        path = game.path("Data/outfits/#{file}_data.json")
        rows = File.file?(path) ? JSON.parse(File.read(path, encoding: "UTF-8")) : []
        rows.each_with_object({}) do |r, all|
          id = r["id"].to_s
          next if id.empty?
          tags = split(r["tags"]) + split(r["storelocation"]) + split(r["regiontags"])
          tags += split(r["pokemontags"], "pokemon-") unless kind == 1
          looks = all[id] ? all[id][:looks] : looks(kind, id, add, clothes)
          all[id] = { id: id, name: r["name"], description: r["description"], price: r["price"].to_i, tags: tags, looks: looks }
        end.values
      end
      [items, files]
    end

    # Hair: its colours; others: 1 if there is a picture.
    def looks(kind, id, add, clothes)
      case kind
      when 0
        found = add["hat_#{id}", lower("hat/#{id}/hat_#{id}.png")]
        add["hat_trainer_#{id}", lower("hat/#{id}/hat_trainer_#{id}.png")]
        found ? 1 : 0
      when 1
        (1..9).take_while do |v|
          add["hair_#{v}_#{id}", lower("hair/#{id}/hair_#{v}_#{id}.png")] &&
            (add["hair_trainer_#{v}_#{id}", lower("hair/#{id}/hair_trainer_#{v}_#{id}.png")] || true)
        end.size
      else
        clothes[id] ? 1 : 0
      end
    end

    def lower(path) = path.sub(%r{[^/]+\z}, &:downcase)

    def record(game)
      items, = wear(game)
      all = items.flatten(1)
      pool = all.sum { |i| i[:tags].size }
      strings = StringTable.new(8 + (24 * all.size) + (4 * pool))
      tags = []
      rows = all.map do |i|
        row = [Bytecode.symbol_hash(i[:id]), strings.add(i[:id]), strings.add(i[:name]), strings.add(i[:description]),
               i[:price].clamp(0, 9_999_999), tags.size, i[:tags].size, i[:looks]].pack("V5vCC")
        tags += i[:tags].map { |t| Bytecode.symbol_hash(t) }
        row
      end
      (items.map(&:size) << pool).pack("v4") + rows.join + tags.pack("V*") + strings.bytes
    end

    def pack(game)
      _, files = wear(game)
      # The PC boxes' wallpapers are read the same way.
      WALLPAPERS.times do |i|
        path = game.path("Graphics/Pictures/Storage/Wallpapers/box_#{i}.png")
        files << ["wallpaper_#{i}", path] if File.file?(path)
      end
      index = [files.size].pack("V")
      data = +"".b
      files.each_with_index.sort_by { |(name, _), i| [Bytecode.symbol_hash(name), i] }.each do |(name, path), _|
        bytes = File.binread(path)
        index << [Bytecode.symbol_hash(name), data.bytesize, bytes.bytesize].pack("V3")
        data << bytes << ("\0" * (-bytes.bytesize % 4))
      end
      PackWriter.new(PackWriter::KIND_WEAR).add("WIDX", index).add("WDAT", data)
    end
  end
end
