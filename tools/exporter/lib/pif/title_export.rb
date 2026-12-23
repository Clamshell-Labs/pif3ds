# frozen_string_literal: true

require_relative "png"

module PIF
  # The launch screen's logo and the credits text (D-061), written into
  # data.pak. Both come from files the user supplies at export time; nothing
  # here is in the repository.
  #
  # LOGO: u16 width, u16 height, then width*height RGBA8 texels (0xRRGGBBAA
  #       byte order R,G,B,A), rows top to bottom.
  # CRED: the game's own credits (Scene_Credits::CREDIT) as UTF-8 lines
  #       separated by "\n". "<s>" splits a line into two centred halves.
  module TitleExport
    # The logo sits on the 400x240 top screen above a 96 px fusion pair.
    LOGO_MAX_W = 240
    LOGO_MAX_H = 160
    # The game's own logo, used when --logo is not given.
    DEFAULT_LOGOS = %w[Graphics/Titles/pokelogo.png Graphics/Titles/PokemonInfiniteFusionLogo_Main_25.png].freeze
    TOP_SPRITERS = 100 # get_top_artists(100) in SpriteCreditsUtils.rb

    module_function

    # [record bytes, report hash], or [nil, report] when no logo was found.
    def logo_record(game, logo_path)
      path = logo_path || DEFAULT_LOGOS.map { |rel| game.path(rel) }.find { |p| File.file?(p) }
      return [nil, { "logo" => nil }] unless path && File.file?(path)
      src = trim(Image.load(path))
      scale = [LOGO_MAX_W.to_f / src.width, LOGO_MAX_H.to_f / src.height, 1.0].min
      w = [(src.width * scale).round, 1].max
      h = [(src.height * scale).round, 1].max
      img = scale < 1.0 ? area_downscale(src, w, h) : src
      [[img.width, img.height].pack("vv") + img.rgba,
       { "logo" => File.basename(path), "logo_size" => [img.width, img.height], "logo_source_size" => [src.width, src.height] }]
    end

    # The opaque bounding box of img (the whole image if it is all clear).
    def trim(img)
      x0 = img.width
      y0 = img.height
      x1 = y1 = -1
      img.height.times do |y|
        row = img.rgba.byteslice(y * img.width * 4, img.width * 4)
        img.width.times do |x|
          next if row.getbyte(x * 4 + 3).zero?
          x0 = x if x < x0
          x1 = x if x > x1
          y0 = y if y < y0
          y1 = y
        end
      end
      return img if x1 < 0
      img.crop(x0, y0, x1 - x0 + 1, y1 - y0 + 1)
    end

    # Area-average resample with premultiplied alpha, so a smooth logo shrinks
    # once on the PC and is then drawn at 1x on the console (no rescaling at
    # runtime, no uneven pixels).
    def area_downscale(src, w, h)
      sx = src.width.to_f / w
      sy = src.height.to_f / h
      bytes = src.rgba.bytes
      sw = src.width
      out = String.new(capacity: w * h * 4, encoding: Encoding::BINARY)
      # Per-axis coverage weights, computed once.
      spans = lambda do |n, step, limit|
        Array.new(n) do |i|
          a = i * step
          b = a + step
          (a.floor...[b.ceil, limit].min).map { |k| [k, [b, k + 1].min - [a, k].max] }
        end
      end
      xs = spans.call(w, sx, src.width)
      ys = spans.call(h, sy, src.height)
      h.times do |oy|
        w.times do |ox|
          r = g = b = a = wsum = 0.0
          ys[oy].each do |yy, wy|
            base = yy * sw
            xs[ox].each do |xx, wx|
              wt = wx * wy
              i = (base + xx) * 4
              al = bytes[i + 3] * wt
              r += bytes[i] * al
              g += bytes[i + 1] * al
              b += bytes[i + 2] * al
              a += al
              wsum += wt
            end
          end
          if a <= 0.0
            out << "\0\0\0\0".b
          else
            out << [(r / a).round.clamp(0, 255), (g / a).round.clamp(0, 255), (b / a).round.clamp(0, 255),
                    (a / wsum).round.clamp(0, 255)].pack("C4")
          end
        end
      end
      Image.new(w, h, out)
    end

    # The CREDIT heredoc of the game's Scene_Credits, with its placeholders
    # filled as Scene_Credits#main does: the top sprite artists from Sprite
    # Credits.csv, and no plugin credits (the port runs none of the plugins).
    def credits_record(game)
      # Up to 6.4 the text is Scene_Credits::CREDIT; 6.9 moved it to CREDIT_KANTO (CREDITS_KANTO.rb).
      text = nil
      src = game.scripts.select { |f| File.basename(f) =~ /(?:UI_Credits|CREDITS_KANTO)\.rb\z/ }.find do |f|
        text = File.read(f, encoding: "UTF-8").scrub[/CREDIT(?:_KANTO)?\s*=\s*<<_END_\n(.*?)\n_END_/m, 1]
      end
      return [nil, { "credits_lines" => 0 }] unless text
      text = text.gsub("{SPRITER_CREDITS}", spriter_credits(game))
      text = text.gsub(/^\{INSERTS_PLUGIN_CREDITS_DO_NOT_REMOVE\}\n?/, "")
      text = text.gsub(/^\{CC_CREDITS\}\n?/, "") # outfit artists (6.9): the port has no outfit system
      text = text.gsub(/[ \t]+$/, "")
      [text.b, { "credits_lines" => text.count("\n") + 1, "credits_source" => File.basename(src) }]
    end

    # format_names_for_game_credits: the 100 artists with the most sprites,
    # two per line.
    def spriter_credits(game)
      path = game.sprite_credits_path
      return "" unless File.file?(path)
      counts = Hash.new(0)
      File.foreach(path, encoding: "UTF-8") do |line|
        name = line.scrub.strip.split(",")[1]
        counts[name] += 1 unless name.nil? || name.empty?
      end
      # Ties keep file order (a stable sort, so every machine writes the same pack).
      names = counts.each_with_index.sort_by { |(_n, c), i| [-c, i] }.first(TOP_SPRITERS).map { |(n, _c), _i| n }
      out = +""
      names.each_with_index { |n, i| out << n.to_s << (i.odd? ? "\n" : "<s>") }
      out
    end
  end
end
