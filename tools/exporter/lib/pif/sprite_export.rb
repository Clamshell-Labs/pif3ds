# frozen_string_literal: true

require "digest"
require "fileutils"
require "zlib"
require_relative "png"
require_relative "pack_writer"

module PIF
  # Builds mons.pak: one 96x96 battler per species in scope and per ordered
  # fusion pair, as 8-bit indexed pixels + palette, zlib-compressed
  # (docs/FORMATS.md "mons.pak"). Back sprites are the front mirrored, as in
  # the game, so only fronts are stored.
  #
  # Source per fusion (D-028), mirroring BattleSpriteLoader#select_new_pif_fusion_sprite
  # but deterministic: the custom sprite marked "main" in Sprite Credits.csv
  # (the letterless one if it is main, else the first main letter, else the
  # first "temp"), otherwise the autogen sheet, otherwise the head's base
  # sprite. Unfused species use their letterless base sprite.
  class SpriteExport
    SIZE = 96
    CUSTOM_COLS = 20
    AUTOGEN_COLS = 10
    BASE_COLS = 10
    SOURCES = { custom: 0, autogen: 1, base: 2 }.freeze
    CACHE_VERSION = 1
    # Three-way fusions are species from here on; mons.pak numbers them from 60000.
    TRIPLE_ID = 999_999

    attr_reader :report

    def initialize(game, scope, cache_dir: nil, jobs: 4, heads: nil)
      @game = game
      @triples, @scope = scope.partition { |n| n >= TRIPLE_ID }
      @heads = heads || @scope
      @cache_dir = cache_dir
      @jobs = jobs
      @report = { "sources" => Hash.new(0), "fallbacks" => [] }
    end

    def custom_dir = @game.path("Graphics/CustomBattlers/spritesheets/spritesheets_custom")
    def autogen_dir = @game.path("Graphics/Battlers/spritesheets_autogen")
    def base_dir = @game.path("Graphics/CustomBattlers/spritesheets/spritesheets_base")

    # "h.b" => { "" => "main", "a" => "alt", ... } for pairs in scope.
    def custom_index
      @custom_index ||= begin
        want = {}
        @heads.each { |h| @scope.each { |b| want["#{h}.#{b}"] = true } }
        idx = Hash.new { |hh, k| hh[k] = {} }
        list = @game.path("Data/sprites/CUSTOM_SPRITES")
        if File.exist?(list)
          File.foreach(list) do |line|
            next unless (m = /\A(\d+\.\d+)([a-z]*)\.png/.match(line.strip))
            idx[m[1]][m[2]] ||= nil if want[m[1]]
          end
        end
        credits = @game.sprite_credits_path
        if File.exist?(credits)
          File.foreach(credits, encoding: "UTF-8") do |line|
            row = line.split(",")
            next unless (m = /\A(\d+\.\d+)([a-z]*)\z/.match(row[0].to_s))
            next unless idx.key?(m[1]) && idx[m[1]].key?(m[2])
            idx[m[1]][m[2]] = row[2].to_s.strip
          end
        end
        idx
      end
    end

    # nil = use autogen.
    def custom_letter(head, body)
      letters = custom_index["#{head}.#{body}"]
      return nil if letters.nil? || letters.empty?
      pick = lambda do |status|
        c = letters.select { |_, s| s == status }.keys.sort_by { |l| [l.size, l] }
        c.first
      end
      letter = pick.call("main") || pick.call("temp")
      # A sprite listed without a credits row still exists; use it if it is the only one.
      letter ||= "" if letters.size == 1 && letters.key?("") && letters[""].nil?
      return nil unless letter
      File.exist?(File.join(custom_dir, head.to_s, "#{head}#{letter}.png")) ? letter : nil
    end

    def plan_for(head)
      @scope.map do |body|
        letter = custom_letter(head, body)
        letter ? [body, :custom, letter] : [body, :autogen, nil]
      end
    end

    def stat(path) = File.exist?(path) ? [File.size(path), File.mtime(path).to_i] : nil

    def build
      entries = {}
      todo = []
      plans = {}
      @heads.each do |head|
        plan = plan_for(head)
        plans[head] = plan
        sheets = plan.map { |_, src, l| src == :custom ? File.join(custom_dir, head.to_s, "#{head}#{l}.png") : nil }.compact.uniq
        sheets << File.join(autogen_dir, "#{head}.png") << File.join(base_dir, "#{head}.png")
        key = Digest::SHA1.hexdigest([CACHE_VERSION, plan, @scope, sheets.map { |s| [s, stat(s)] }].inspect)
        cache = @cache_dir && File.join(@cache_dir, "mons", "#{head}-#{key[0, 16]}.bin")
        if cache && File.exist?(cache)
          entries[head] = Marshal.load(File.binread(cache))
        else
          todo << [head, cache]
        end
      end
      run_jobs(todo, plans).each { |head, list| entries[head] = list }
      index = []
      authors = AuthorTable.new
      @heads.each do |head|
        letters = plans[head].to_h { |body, _, letter| [body, letter] }
        entries[head].each do |key, source, ncolors, blob|
          body = key & 0xFFFF
          name = if body.zero? then head.to_s
                 elsif source == SOURCES[:custom] then "#{head}.#{body}#{letters[body]}"
                 end
          index << [key, source, ncolors, blob, authors.id(name && credits[name])]
          @report["sources"][SOURCES.key(source).to_s] += 1
          @report["fallbacks"] << format("%d.%d", key >> 16, key & 0xFFFF) if source == SOURCES[:base] && (key & 0xFFFF).positive?
        end
      end
      @triples.each do |n|
        art = triple_art(n) or next
        index << [(n - TRIPLE_ID + 60_000) << 16, SOURCES[:base], *encode(art), 0]
      end
      index.sort_by!(&:first)
      midx = [index.size, 0].pack("VV")
      mdat = +"".b
      index.each do |key, source, ncolors, blob, author|
        midx << [key, mdat.bytesize, blob.bytesize, source, ncolors, author].pack("VVVCCv")
        mdat << blob
      end
      @report["sprites"] = index.size
      @report["credited"] = index.count { |e| e[4].positive? }
      @report["artists"] = authors.size
      @report["bytes"] = mdat.bytesize
      @report["sources"] = @report["sources"].to_h
      PackWriter.new(PackWriter::KIND_MONS).add("MIDX", midx).add("MDAT", mdat).add("MAUT", authors.encode)
    end

    # Sprite name ("25", "1.4", "1.4a") => artist, from the game's Sprite
    # Credits.csv. The Discord "#1234" tag is dropped, as the game does.
    def credits
      @credits ||= begin
        out = {}
        path = @game.sprite_credits_path
        if File.exist?(path)
          File.foreach(path, encoding: "UTF-8") do |line|
            name, artist = line.scrub.split(",", 3)
            artist = artist.to_s.sub(/#\d*\s*\z/, "").strip
            out[name] = artist unless name.nil? || artist.empty?
          end
        end
        out
      end
    end

    # MAUT: u32 count + NUL-terminated names; MIDX stores 1-based ids (0 = none).
    class AuthorTable
      def initialize = (@ids = {})
      def size = @ids.size

      def id(name)
        return 0 if name.nil?
        @ids[name] ||= @ids.size + 1
        raise "too many sprite artists" if @ids.size > 0xFFFF
        @ids[name]
      end

      def encode
        [@ids.size].pack("V") + @ids.keys.map { |n| n.b.delete("\0".b) + "\0".b }.join.b
      end
    end

    private

    # Decoding sheets is the slow part (pure-Ruby PNG): fork workers.
    def run_jobs(todo, plans)
      return [] if todo.empty?
      warn "mons: decoding sprite sheets for #{todo.size} heads (cached for next time)"
      slices = todo.each_slice((todo.size + @jobs - 1) / @jobs).to_a
      if @jobs <= 1 || !Process.respond_to?(:fork)
        return todo.map { |head, cache| [head, head_entries(head, plans[head], cache)] }
      end
      readers = slices.map do |slice|
        r, w = IO.pipe
        pid = fork do
          r.close
          out = slice.map { |head, cache| [head, head_entries(head, plans[head], cache)] }
          w.binmode.write(Marshal.dump(out))
          w.close
          exit!(0)
        end
        w.close
        [pid, r]
      end
      readers.flat_map do |pid, r|
        data = r.binmode.read
        r.close
        Process.wait(pid)
        raise "sprite worker failed" unless $?.success?
        Marshal.load(data)
      end
    end

    def head_entries(head, plan, cache)
      sheets = {}
      load = lambda do |path|
        sheets.fetch(path) { sheets[path] = File.exist?(path) ? Image.load(path) : nil }
      end
      list = []
      base = load.call(File.join(base_dir, "#{head}.png"))
      base_cell = base && cell(base, 0, BASE_COLS)
      list << [head << 16, SOURCES[:base], *encode(base_cell)] if base_cell
      plan.each do |body, src, letter|
        img = nil
        source = nil
        if src == :custom
          img = cell(load.call(File.join(custom_dir, head.to_s, "#{head}#{letter}.png")), body, CUSTOM_COLS)
          source = :custom if img
        end
        unless img
          img = cell(load.call(File.join(autogen_dir, "#{head}.png")), body, AUTOGEN_COLS)
          source = :autogen if img
        end
        unless img
          img = base_cell
          source = :base
        end
        next unless img
        list << [(head << 16) | body, SOURCES[source], *encode(img)]
      end
      if cache
        FileUtils.mkdir_p(File.dirname(cache))
        File.binwrite(cache, Marshal.dump(list))
      end
      list
    end

    # RGBA bytes of cell n, or nil when the sheet is missing, too small or
    # the cell is fully transparent.
    def cell(sheet, n, cols)
      return nil unless sheet
      x = (n % cols) * SIZE
      y = (n / cols) * SIZE
      return nil if x + SIZE > sheet.width || y + SIZE > sheet.height
      out = +"".b
      SIZE.times { |r| out << sheet.rgba.byteslice((((y + r) * sheet.width) + x) * 4, SIZE * 4) }
      out.each_byte.with_index.any? { |b, i| (i & 3) == 3 && b.positive? } ? out : nil
    end

    # A three-way fusion's own picture (3x pixels), as 96x96 RGBA. Giovanni's
    # three birds and Mt. Silver's three are each drawn as one picture
    # (BattleSpriteLoader puts it on the middle one); every one of them carries it,
    # and the battle screen draws only the middle one's.
    def triple_art(species)
      return nil unless species.between?(TRIPLE_ID + 20, TRIPLE_ID + 25)
      name = species <= TRIPLE_ID + 22 ? "BIRDBOSS" : "343.344.345"
      path = @game.path("Graphics/Battlers/special/#{name}.png")
      return nil unless File.exist?(path)
      img = Image.load(path)
      return nil if img.width < SIZE * 3 || img.height < SIZE * 3
      out = +"".b
      SIZE.times { |y| SIZE.times { |x| out << img.rgba.byteslice(((y * 3 * img.width) + (x * 3)) * 4, 4) } }
      out
    end

    # u8 n + n RGBA colours (palette 1..n; index 0 = transparent) + 96*96 indices, zlib.
    # More than 255 colours: drop low bits until it fits.
    def encode(rgba) = self.class.encode(rgba)

    def self.encode(rgba)
      shift = 0
      loop do
        pal = { 0 => 0 }
        mask = (0xFF >> shift) << shift
        idx = +"".b
        rgba.unpack("N*").each do |px|
          if (px & 0xFF) < 8
            idx << 0
          else
            q = px & ((mask << 24) | (mask << 16) | (mask << 8) | 0xFF)
            i = pal[q] ||= pal.size
            idx << i if i < 256
          end
        end
        if pal.size <= 256
          colours = pal.sort_by { |_, i| i }.map(&:first)
          blob = [colours.size - 1].pack("C") + colours.drop(1).map { |c| [c].pack("N") }.join + idx
          return [colours.size - 1, Zlib::Deflate.deflate(blob, 9)]
        end
        shift += 1
      end
    end
  end
end
