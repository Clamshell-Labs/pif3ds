# frozen_string_literal: true

require_relative "anim_export"
require_relative "card_export"
require_relative "town_map_export"
require_relative "png"

module PIF
  # The Game Corner's images (D-075) for the slot machine and Voltorb Flip,
  # halved from the game's 2x art. src/ui/painter.h lists them in this order.
  #
  # GART: u16 count, u16 0, then per image {u32 offset from the record start,
  #       u16 width, u16 height}. At the offset: u16 colours, u16 0, the
  #       palette as RGBA8, then width*height palette indices, padded to 4.
  module GameArt
    FILES = %w[bg images ReelOverlay numbers lights line1 line2 line3a line3b insert press stop win lose
               bonus].map { |n| "Graphics/Pictures/Slot Machine/#{n}.png" } +
            %w[boardbg tiles cursor memo numbersScore numbersSmall explosion
               flipAnimation].map { |n| "Graphics/Pictures/Voltorb Flip/#{n}.png" }

    # WTHR, laid out like GART: the weather's particles and the sandstorm's tile,
    # in the order of world::WeatherArt (src/world/weather.h).
    WEATHER = %w[rain_1 rain_2 rain_3 rain_4 storm_1 storm_2 storm_3 storm_4 hail_1 hail_2 hail_3 sandstorm_1
                 sandstorm_2 sandstorm_3 sandstorm_4 sandstorm_tile wind1 wind2 wind3 windleaf1
                 windleaf2].map { |n| "Graphics/Weather/#{n}.png" }

    # The pictures events show that the runtime draws (src/app/picture_layer.cpp).
    PICTURES = (%w[LE.PNG 021-Normal01.png darkness.png darkness_half.png darkness_half2.png telescope1png.png
                   particles.png hexatrc.png arceus_rings.png arceus_rings2.png] +
                (1..9).map { |i| "arceus_#{i}.jpg" } + (1..4).map { |i| "nightmare#{i}.png" } +
                (3..8).map { |i| "nightmare_karma#{i}.png" }).freeze

    # What events put behind the maps and over them, by folder.
    BACKDROPS = (%w[001-Fog01 010-Water04 1461432291450 caustic1 spotlight_band spotlight_dark
                   spotlight_manager spotlight_meloetta].map { |n| "Fogs/#{n}" } +
                 %w[0482d73974b353d0bb5caee12b1eb78f 1461432291450 Nightsky Nightsky_large black
                   blank cyber safari sky_pan violetgym].map { |n| "Panoramas/#{n}" }).freeze

    module_function

    # PICT: the pictures' files as they are, decoded when shown. u16 count,
    # u16 0, then per picture {u32 symbol hash of the name, u32 offset from the
    # record start, u32 size}, then the files, padded to 4.
    def pictures(game)
      found = PICTURES.map { |f| [File.basename(f, ".*"), game.path("Graphics/Pictures/#{f}")] }
      found += BACKDROPS.map { |f| [f, game.path("Graphics/#{f}.png")] }
      found += AnimExport.sheets(game).map { |n| ["Animations/#{n}", game.path("Graphics/Animations/#{n}.png")] }
      found += (CardExport.pictures(game) + TownMapExport.pictures(game) + QuestExport.pictures(game) + FollowerExport.pictures(game)).map { |n, f| [n, game.path("Graphics/#{f}")] }
      found.select! { |_, p| File.size?(p) }
      index = +"".b
      body = +"".b
      found.each do |name, path|
        bytes = File.binread(path)
        index << [Bytecode.symbol_hash(name), 4 + (12 * found.size) + body.bytesize,
                  bytes.bytesize].pack("V3")
        body << bytes
        body << "\0" until (body.bytesize % 4).zero?
      end
      [found.size, 0].pack("vv") + index + body
    end

    # nil when an image is missing or has more than 256 colours.
    def record(game, files = FILES)
      paths = files.map { |rel| game.path(rel) }
      return nil unless paths.all? { |p| File.file?(p) }
      index = +"".b
      body = +"".b
      base = 4 + (8 * paths.size)
      paths.each do |path|
        img, = Image.load(path).half
        palette = {}
        pixels = img.rgba.unpack("V*").map { |c| palette[c] ||= palette.size }
        return nil if palette.size > 256
        index << [base + body.bytesize, img.width, img.height].pack("Vvv")
        body << [palette.size, 0].pack("vv") << palette.keys.pack("V*") << pixels.pack("C*")
        body << "\0" until (body.bytesize % 4).zero?
      end
      [paths.size, 0].pack("vv") + index + body
    end
  end
end
