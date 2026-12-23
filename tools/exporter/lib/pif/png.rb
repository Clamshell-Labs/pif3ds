# frozen_string_literal: true

require "zlib"

module PIF
  # Minimal, dependency-free PNG reader/writer.
  #
  # Reads non-interlaced PNGs of every colour type and bit depth used by the
  # game (palette 1/2/4/8-bit, grey, grey+alpha, RGB, RGBA, 8/16-bit) and
  # returns 8-bit RGBA. Writes 8-bit RGBA (for debug previews and tests).
  class Image
    attr_reader :width, :height, :rgba # rgba: binary String, width*height*4 bytes

    def initialize(width, height, rgba = nil)
      @width = width
      @height = height
      @rgba = rgba || ("\0".b * (width * height * 4))
      raise ArgumentError, "rgba size mismatch" unless @rgba.bytesize == width * height * 4
    end

    def crop(x, y, w, h)
      out = String.new(capacity: w * h * 4, encoding: Encoding::BINARY)
      stride = @width * 4
      h.times { |r| out << @rgba.byteslice((y + r) * stride + x * 4, w * 4) }
      Image.new(w, h, out)
    end

    # Nearest-neighbour 2x downscale (top-left pixel of each 2x2 block).
    # Returns [image, exact] where exact is false if any block was not uniform.
    def half
      w = @width / 2
      h = @height / 2
      out = String.new(capacity: w * h * 4, encoding: Encoding::BINARY)
      stride = @width * 4
      exact = true
      h.times do |r|
        row0 = @rgba.byteslice(r * 2 * stride, stride)
        row1 = @rgba.byteslice((r * 2 + 1) * stride, stride)
        w.times do |c|
          a = row0.byteslice(c * 8, 4)
          out << a
          next unless exact
          exact = false if row0.byteslice(c * 8 + 4, 4) != a || row1.byteslice(c * 8, 4) != a ||
                           row1.byteslice(c * 8 + 4, 4) != a
        end
      end
      [Image.new(w, h, out), exact]
    end

    # Copy +src+ (Image) to (x, y). Plain copy, no blending.
    def blit!(src, x, y)
      stride = @width * 4
      src.height.times do |r|
        @rgba[(y + r) * stride + x * 4, src.width * 4] = src.rgba.byteslice(r * src.width * 4, src.width * 4)
      end
      self
    end

    # Alpha-composite +src+ over this image at (x, y) (source-over, like
    # RGSS Bitmap#blt). Parts of src outside this image are clipped.
    def over!(src, x, y)
      stride = @width * 4
      src.height.times do |r|
        dy = y + r
        next if dy.negative? || dy >= @height
        src.width.times do |c|
          dx = x + c
          next if dx.negative? || dx >= @width
          so = (r * src.width + c) * 4
          sa = src.rgba.getbyte(so + 3)
          next if sa.zero?
          d = dy * stride + dx * 4
          if sa == 255
            @rgba.setbyte(d, src.rgba.getbyte(so))
            @rgba.setbyte(d + 1, src.rgba.getbyte(so + 1))
            @rgba.setbyte(d + 2, src.rgba.getbyte(so + 2))
            @rgba.setbyte(d + 3, 255)
            next
          end
          da = @rgba.getbyte(d + 3)
          oa = sa + (da * (255 - sa) + 127) / 255
          3.times do |k|
            sc = src.rgba.getbyte(so + k)
            dc = @rgba.getbyte(d + k)
            @rgba.setbyte(d + k, oa.zero? ? 0 : ((sc * sa) + (dc * da * (255 - sa) + 127) / 255 + oa / 2) / oa)
          end
          @rgba.setbyte(d + 3, oa)
        end
      end
      self
    end

    def to_png
      raw = String.new(capacity: (width * 4 + 1) * height, encoding: Encoding::BINARY)
      stride = width * 4
      height.times { |r| raw << "\0" << @rgba.byteslice(r * stride, stride) }
      ihdr = [width, height, 8, 6, 0, 0, 0].pack("NNCCCCC")
      PNG_SIG + chunk("IHDR", ihdr) + chunk("IDAT", Zlib::Deflate.deflate(raw, 6)) + chunk("IEND", "")
    end

    def save(path)
      File.binwrite(path, to_png)
    end

    PNG_SIG = "\x89PNG\r\n\x1a\n".b

    def self.load(path)
      decode(File.binread(path), path)
    end

    def self.decode(data, name = "png")
      raise "#{name}: not a PNG" unless data.byteslice(0, 8) == PNG_SIG
      pos = 8
      ihdr = nil
      palette = nil
      trns = nil
      idat = String.new(encoding: Encoding::BINARY)
      while pos < data.bytesize
        len, type = data.byteslice(pos, 8).unpack("Na4")
        body = data.byteslice(pos + 8, len)
        pos += 12 + len
        case type
        when "IHDR" then ihdr = body.unpack("NNCCCCC")
        when "PLTE" then palette = body
        when "tRNS" then trns = body
        when "IDAT" then idat << body
        when "IEND" then break
        end
      end
      w, h, depth, ctype, _comp, _filt, interlace = ihdr
      raise "#{name}: interlaced PNG not supported" if interlace != 0
      channels = { 0 => 1, 2 => 3, 3 => 1, 4 => 2, 6 => 4 }.fetch(ctype) { raise "#{name}: colour type #{ctype}" }
      bpp_bits = channels * depth
      stride = (w * bpp_bits + 7) / 8
      bpp = [(bpp_bits + 7) / 8, 1].max
      raw = Zlib::Inflate.inflate(idat)
      pixels = unfilter(raw, stride, h, bpp, name)
      Image.new(w, h, to_rgba(pixels, w, h, stride, depth, ctype, palette, trns))
    end

    def self.unfilter(raw, stride, h, bpp, name)
      out = String.new(capacity: stride * h, encoding: Encoding::BINARY)
      prev = ("\0".b * stride).bytes
      h.times do |r|
        off = r * (stride + 1)
        ftype = raw.getbyte(off)
        line = raw.byteslice(off + 1, stride).bytes
        case ftype
        when 0 then nil
        when 1 then (bpp...stride).each { |i| line[i] = (line[i] + line[i - bpp]) & 0xFF }
        when 2 then stride.times { |i| line[i] = (line[i] + prev[i]) & 0xFF }
        when 3
          stride.times do |i|
            left = i >= bpp ? line[i - bpp] : 0
            line[i] = (line[i] + ((left + prev[i]) >> 1)) & 0xFF
          end
        when 4
          stride.times do |i|
            a = i >= bpp ? line[i - bpp] : 0
            b = prev[i]
            c = i >= bpp ? prev[i - bpp] : 0
            p = a + b - c
            pa = (p - a).abs
            pb = (p - b).abs
            pc = (p - c).abs
            pred = pa <= pb && pa <= pc ? a : (pb <= pc ? b : c)
            line[i] = (line[i] + pred) & 0xFF
          end
        else raise "#{name}: bad filter #{ftype} on row #{r}"
        end
        out << line.pack("C*")
        prev = line
      end
      out
    end

    def self.to_rgba(px, w, h, stride, depth, ctype, palette, trns)
      if ctype == 6 && depth == 8
        return px
      end
      out = String.new(capacity: w * h * 4, encoding: Encoding::BINARY)
      if ctype == 3
        pal = palette.bytes
        alpha = trns ? trns.bytes : []
        lut = Array.new(256) do |i|
          [pal[i * 3] || 0, pal[i * 3 + 1] || 0, pal[i * 3 + 2] || 0, alpha[i] || 255].pack("C4")
        end
        h.times do |r|
          row = px.byteslice(r * stride, stride).bytes
          if depth == 8
            row.each { |v| out << lut[v] }
          else
            per = 8 / depth
            mask = (1 << depth) - 1
            w.times do |x|
              v = (row[x / per] >> (8 - depth * (x % per + 1))) & mask
              out << lut[v]
            end
          end
        end
        return out
      end
      samples = []
      h.times do |r|
        row = px.byteslice(r * stride, stride)
        vals =
          case depth
          when 16 then row.unpack("n*").map { |v| v >> 8 }
          when 8 then row.bytes
          else
            mask = (1 << depth) - 1
            per = 8 / depth
            scale = 255 / mask
            n = w * { 0 => 1, 4 => 2 }.fetch(ctype, 1)
            Array.new(n) { |i| ((row.getbyte(i / per) >> (8 - depth * (i % per + 1))) & mask) * scale }
          end
        samples = vals
        case ctype
        when 0 then w.times { |x| g = samples[x]; out << [g, g, g, 255].pack("C4") }
        when 4 then w.times { |x| g = samples[x * 2]; out << [g, g, g, samples[x * 2 + 1]].pack("C4") }
        when 2 then w.times { |x| out << [samples[x * 3], samples[x * 3 + 1], samples[x * 3 + 2], 255].pack("C4") }
        when 6 then w.times { |x| out << samples[x * 4, 4].pack("C4") }
        end
      end
      out
    end

    private

    def chunk(type, body)
      [body.bytesize].pack("N") + type + body + [Zlib.crc32(type + body)].pack("N")
    end
  end
end
