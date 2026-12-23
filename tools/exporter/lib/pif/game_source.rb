# frozen_string_literal: true

require "digest"
require "fileutils"
require_relative "rmxp"
require_relative "png"
require_relative "ruby_literal"

module PIF
  # Read-only view of a user-supplied Infinite Fusion install (or the upstream
  # repository checkout, which has the same layout).
  class GameSource
    attr_reader :root

    def initialize(root, cache_dir: nil)
      @root = File.expand_path(root)
      raise "#{@root}: no Data/MapInfos.rxdata — not a game folder?" unless File.file?(path("Data/MapInfos.rxdata"))
      @cache_dir = cache_dir
      @images = {}
      @scripts = nil
    end

    def path(rel) = File.join(@root, rel)

    # Sprite credits: "Sprite Credits.csv" up to 6.4, "Sprite_Credits.csv" since (6.9).
    def sprite_credits_path
      %w[Sprite_Credits.csv Sprite\ Credits.csv].map { |n| path("Data/sprites/#{n}") }
                                                .find { |f| File.exist?(f) } || path("Data/sprites/Sprite_Credits.csv")
    end

    def version
      settings = scripts.find { |f| File.basename(f) == "001_Settings.rb" }
      game = settings && File.read(settings, encoding: "UTF-8").scrub[/GAME_VERSION(?:_NUMBER)?\s*=\s*['"]([^'"]+)['"]/, 1]
      file = File.file?(path("Data/VERSION")) ? File.read(path("Data/VERSION")).strip : nil
      { "game_version" => game, "data_version_file" => file }
    end

    def map_infos = (@map_infos ||= RMXP.load(path("Data/MapInfos.rxdata")))
    def tilesets = (@tilesets ||= RMXP.load(path("Data/Tilesets.rxdata")))
    def system = (@system ||= RMXP.load(path("Data/System.rxdata")))
    def common_events
      @common_events ||= File.exist?(path("Data/CommonEvents.rxdata")) ? RMXP.load(path("Data/CommonEvents.rxdata")) : []
    end

    def items = (@items ||= File.exist?(path("Data/items.dat")) ? RMXP.load(path("Data/items.dat")) : {})

    def map(id) = RMXP.load(path(format("Data/Map%03d.rxdata", id)))

    # GameData::MapMetadata for +id+ (nil if none).
    def map_metadata(id)
      f = path("Data/map_metadata.dat")
      return nil unless File.file?(f)
      @map_metadata ||= RMXP.load(f)
      @map_metadata[id]
    end

    # MapMetadata#dive_map_id; the game names three maps it doesn't have.
    def dive_map(id)
      meta = map_metadata(id)
      below = meta && RMXP.iv(meta, :dive_map_id)
      below if below && File.file?(path(format("Data/Map%03d.rxdata", below)))
    end

    # The first map that dives into +id+ (pbSurfacing), or nil.
    def dived_from(id)
      map_metadata(id)
      (@map_metadata || {}).find { |k, m| RMXP.iv(m, :dive_map_id) == id && File.file?(path(format("Data/Map%03d.rxdata", k))) }&.first
    end

    def map_dims(id)
      @map_dims ||= {}
      @map_dims[id] ||= begin
        f = path(format("Data/Map%03d.rxdata", id))
        if File.file?(f)
          m = RMXP.load(f)
          [RMXP.iv(m, :width).to_i, RMXP.iv(m, :height).to_i]
        else
          [0, 0]
        end
      end
    end

    # Seamless connections of map +id+ as [[other_map, dx, dy], ...], where
    # (dx, dy) is the other map's origin in this map's tile coordinates.
    # Mirrors MapFactoryHelper.getMapConnections (006_Game_MapFactory.rb).
    def connections_for(id)
      f = path("Data/map_connections.dat")
      return [] unless File.file?(f)
      @connections ||= RMXP.load(f)
      out = []
      @connections.each do |c|
        a = edge_point(c[0], c[1], c[2])
        b = edge_point(c[3], c[4], c[5])
        next unless a && b
        if c[0] == id
          out << [c[3], a[0] - b[0], a[1] - b[1]]
        elsif c[3] == id
          out << [c[0], b[0] - a[0], b[1] - a[1]]
        end
      end
      out
    end

    def map_name(id)
      info = map_infos[id]
      info ? RMXP.iv(info, :name).to_s : ""
    end

    def scripts
      @scripts ||= Dir.glob(path("Data/Scripts/**/*.rb")).sort
    end

    # Literal constant from whichever script defines it.
    def script_constant(name)
      @constants ||= {}
      unless @constants.key?(name)
        found = nil
        script_sources.each do |src|
          next unless src.include?(name) && src.match?(/\b#{name}[ \t]*=/)
          begin
            found = [RubyLiteral.constant(src, name)]
            break
          rescue RubyLiteral::NotLiteral
            next # mentioned here, defined elsewhere (or not a literal)
          end
        end
        @constants[name] = found || RuntimeError.new("script constant #{name} not found")
      end
      v = @constants[name]
      raise v if v.is_a?(Exception)
      v[0]
    end

    def script_sources
      @script_sources ||= scripts.map { |f| File.read(f, encoding: "UTF-8").scrub }
    end

    def script_calls(receiver_path, method)
      needle = "#{receiver_path.last}.#{method}"
      scripts.flat_map do |f|
        src = File.read(f, encoding: "UTF-8").scrub
        src.include?(needle) ? RubyLiteral.call_args(src, receiver_path, method) : []
      end
    end

    # Finds Graphics/<dir>/<name>.<ext>, case-insensitively, like RGSS does on Windows.
    def graphic_path(dir, name)
      base = path(File.join("Graphics", dir))
      return nil unless File.directory?(base)
      @dir_listing ||= {}
      listing = (@dir_listing[base] ||= Dir.children(base).each_with_object({}) { |f, h| h[f.downcase] = f })
      %w[.png .PNG].each do |ext|
        hit = listing[(name + ext).downcase]
        return File.join(base, hit) if hit
      end
      nil
    end

    def image(dir, name)
      p = graphic_path(dir, name)
      return nil unless p
      @images[p] ||= load_image_cached(p)
    end

    private

    # [x, y] of a connection anchor: an edge letter plus a coordinate along it.
    def edge_point(map_id, edge, coord)
      w, h = map_dims(map_id)
      return nil if w.zero? || h.zero?
      case edge
      when "N", "n" then [coord, 0]
      when "S", "s" then [coord, h]
      when "W", "w" then [0, coord]
      when "E", "e" then [w, coord]
      end
    end

    def load_image_cached(p)
      return Image.load(p) unless @cache_dir
      digest = Digest::SHA1.file(p).hexdigest
      cache = File.join(@cache_dir, "#{digest}.rgba")
      if File.file?(cache)
        data = File.binread(cache)
        w, h = data.unpack("VV")
        return Image.new(w, h, data.byteslice(8, w * h * 4))
      end
      img = Image.load(p)
      FileUtils.mkdir_p(@cache_dir)
      File.binwrite(cache, [img.width, img.height].pack("VV") + img.rgba)
      img
    end
  end
end
