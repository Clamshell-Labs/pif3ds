# frozen_string_literal: true

require_relative "png"

module PIF
  # Packs RPG Maker character sheets (4 patterns x 4 directions) into one
  # texture atlas, downscaled 2x to the runtime's 16 px tile grid.
  # Encoded as the CHDR + CHTX records (docs/FORMATS.md "Character atlas").
  class CharacterAtlas
    MAX_W = 1024 # PICA200 textures go up to 1024x1024; IF 6.9.5 Mart interior needs > 512
    MAX_H = 1024
    NONE = 0xFFFF

    Sheet = Struct.new(:image, :frame_w, :frame_h, :x, :y)

    attr_reader :sheets, :lossy, :atlas

    def initialize
      @sheets = []
      @lossy = []
    end

    # Adds a full-size (2x) sheet image; returns its index.
    def add(img, name = "?")
      fw = img.width / 4
      fh = img.height / 4
      raise "character sheet #{name}: #{img.width}x#{img.height} is too small" if fw < 2 || fh < 2
      hw = fw / 2
      hh = fh / 2
      out = Image.new(hw * 4, hh * 4)
      exact = true
      4.times do |row|
        4.times do |col|
          frame, ok = img.crop(col * fw, row * fh, fw, fh).half
          exact &&= ok
          out.blit!(frame, col * hw, row * hh)
        end
      end
      @lossy << name unless exact
      # Frames are drawn from the middle of their feet, so the clear border that
      # all 16 share can go: the same amount left and right, and the top (but a
      # frame taller than a tile stays taller: the draw order looks at that).
      side = (hw - 2) / 2
      top = hh - 2
      px = out.rgba
      out.height.times do |y|
        out.width.times do |x|
          next if px.getbyte((((y * out.width) + x) * 4) + 3).zero?
          fx = x % hw
          side = [side, fx, hw - 1 - fx].min
          top = [top, y % hh].min
        end
      end
      side = [side, 0].max
      top = [hh > 16 ? [top, hh - 17].min : top, 0].max
      tw = hw - (2 * side)
      th = hh - top
      cut = Image.new(tw * 4, th * 4)
      4.times do |row|
        4.times { |col| cut.blit!(out.crop((col * hw) + side, (row * hh) + top, tw, th), col * tw, row * th) }
      end
      @sheets << Sheet.new(cut, tw, th, 0, 0)
      @sheets.size - 1
    end

    def empty? = @sheets.empty?

    # Packs the sheets (tallest first) and returns [chdr, chtx] payloads. The
    # atlas is as big as the sheets need; the runtime rounds the texture up to
    # powers of two, so the width with the smallest such texture wins.
    def build
      order = @sheets.each_index.sort_by { |i| [-@sheets[i].image.height, i] }
      best = nil
      max_w = 64
      while max_w <= MAX_W
        pos, w, h = place(order, max_w)
        if pos
          cost = [pow2(w) * pow2(h), w * h]
          best = [cost, pos, w, h] if best.nil? || (cost <=> best[0]).negative?
        end
        max_w *= 2
      end
      raise "character atlas exceeds #{MAX_W}x#{MAX_H}" unless best
      _, pos, aw, ah = best
      @atlas = Image.new(aw, ah)
      @sheets.each_with_index do |s, i|
        s.x, s.y = pos[i]
        @atlas.blit!(s.image, s.x, s.y)
      end
      chdr = [aw, ah, @sheets.size, 0].pack("v4")
      @sheets.each { |s| chdr << [s.x, s.y, s.frame_w, s.frame_h].pack("v4") }
      [chdr, @atlas.rgba]
    end

    private

    # Skyline packing (bottom-left) into max_w columns; nil if it gets taller than MAX_H.
    def place(order, max_w)
      sky = [[0, 0, max_w]]
      pos = Array.new(@sheets.size)
      used_w = used_h = 0
      order.each do |i|
        w = @sheets[i].image.width
        h = @sheets[i].image.height
        bx = by = nil
        sky.each_with_index do |(sx, _, _), k|
          break if sx + w > max_w
          y = 0
          left = w
          j = k
          while left > 0
            y = [y, sky[j][1]].max
            left -= sky[j][2]
            j += 1
          end
          bx, by = sx, y if bx.nil? || y < by
        end
        return nil if bx.nil? || by + h > MAX_H
        pos[i] = [bx, by]
        used_w = [used_w, bx + w].max
        used_h = [used_h, by + h].max
        rest = sky.flat_map do |sx, sy, sw|
          e = sx + sw
          r = []
          r << [sx, sy, [e, bx].min - sx] if sx < bx
          r << [[sx, bx + w].max, sy, e - [sx, bx + w].max] if e > bx + w
          r
        end
        sky = (rest << [bx, by + h, w]).sort_by(&:first)
      end
      [pos, used_w, used_h]
    end

    def pow2(v)
      p = 8
      p <<= 1 while p < v
      p
    end
  end
end
