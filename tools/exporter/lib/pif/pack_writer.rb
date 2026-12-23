# frozen_string_literal: true

require "zlib"

module PIF
  # Writes the common pack container described in docs/FORMATS.md.
  class PackWriter
    MAGIC = "PIFK"
    VERSION = 1
    HEADER_SIZE = 32
    TOC_ENTRY_SIZE = 16
    ALIGN = 16

    KIND_DATA = 1
    KIND_MAP = 2
    KIND_MONS = 3
    KIND_AUDIO = 4
    KIND_WEAR = 6

    def initialize(kind)
      @kind = kind
      @records = []
    end

    # fourcc: 4-char String; payload: binary String.
    def add(fourcc, payload, flags: 0)
      raise ArgumentError, "fourcc must be 4 chars" unless fourcc.bytesize == 4
      raise ArgumentError, "duplicate #{fourcc}" if @records.any? { |r| r[0] == fourcc }
      @records << [fourcc, payload.b, flags]
      self
    end

    def to_s
      toc_off = HEADER_SIZE
      data_off = align(toc_off + @records.size * TOC_ENTRY_SIZE)
      toc = +"".b
      body = +"".b
      @records.each do |fourcc, payload, flags|
        off = data_off + body.bytesize
        toc << [fourcc, off, payload.bytesize, flags].pack("a4VVV")
        body << payload
        body << ("\0" * (align(body.bytesize) - body.bytesize))
      end
      rest = toc + ("\0" * (data_off - toc_off - toc.bytesize)) + body
      size = HEADER_SIZE + rest.bytesize
      header = [MAGIC, VERSION, @kind, @records.size, toc_off, Zlib.crc32(rest), size, 0, 0].pack("a4vvVVVVVV")
      header + rest
    end

    def write(path)
      File.binwrite(path, to_s)
    end

    private

    def align(n) = (n + ALIGN - 1) / ALIGN * ALIGN
  end
end
