# frozen_string_literal: true

module PIF
  # QUST and QSTL: the quests of Quests.rb and TRQuests.rb, sorted by id hash,
  # and what the quest log shows with them. Twin of
  # src/convert/quest_export.cpp; layout in docs/FORMATS.md.
  module QuestExport
    KINDS = %w[HotelQuest FieldQuest LegendaryQuest TRQuest MainQuest].freeze
    LINE = /^\s*"(\w+)"\s*=>\s*Quest\.new\(\s*"\w+",\s*_INTL\("((?:[^"\\]|\\.)*)"\),\s*_INTL\("((?:[^"\\]|\\.)*)"[^"]*"([^"]*)",\s*_INTL\("([^"]*)"\),\s*(\w+)Color\)/

    module_function

    # [[id hash, {name:, desc:, place:, sprite:, kind:}], ...]
    def quests(game)
      list = {}
      text = ->(s) { s.gsub(/\\(.)/, '\1').sub(" ({1}/{2})", "").strip }
      game.scripts.select { |f| %w[Quests.rb TRQuests.rb].include?(File.basename(f)) }.each do |f|
        File.read(f, encoding: "UTF-8").scrub.each_line do |line|
          next unless (m = LINE.match(line))
          list[Bytecode.symbol_hash(m[1])] ||= { name: text.(m[2]), desc: text.(m[3]), sprite: m[4], place: text.(m[5]),
                                                 kind: KINDS.index(m[6]) || 0 }
        end
      end
      list.sort_by(&:first)
    end

    # A quest giver's sheet: [frame width, height] at half size, or nil.
    def sheet(game, name)
      return nil if name.empty? || name.match?(%r{[/\\.]})
      path = game.path("Graphics/Characters/#{name}.png")
      return nil unless File.size?(path).to_i >= 24
      w, h = File.binread(path, 8, 16).unpack("N2")
      w.between?(8, 512) && h.between?(8, 512) ? [w / 8, h / 8] : nil
    end

    # QUST: u16 count, u16 0, then per quest {u32 id hash, u32 name offset, u32
    # description offset, u8 kind (KINDS), u8 0 x 3}, then the strings.
    def record(game)
      list = quests(game)
      base = 4 + (16 * list.size)
      strings = +"".b
      add = ->(t) { (base + strings.bytesize).tap { strings << t.b << "\0" } }
      index = +"".b
      list.each { |hash, q| index << [hash, add.(q[:name]), add.(q[:desc]), q[:kind]].pack("VVVCx3") }
      [list.size, 0].pack("vv") + index + strings
    end

    # QSTL, in QUST's order: u16 count, u16 0, then per quest {u32 place offset,
    # u32 picture (PICT name hash, 0 = none), u8 frame width, u8 height, u16 0},
    # then the places.
    def log_record(game)
      list = quests(game)
      base = 4 + (12 * list.size)
      strings = +"".b
      index = +"".b
      list.each do |_, q|
        w, h = sheet(game, q[:sprite])
        index << [base + strings.bytesize, w ? Bytecode.symbol_hash("quest/#{q[:sprite]}") : 0, w.to_i, h.to_i, 0].pack("VVCCv")
        strings << q[:place].b << "\0"
      end
      [list.size, 0].pack("vv") + index + strings
    end

    # Name in PICT and path under Graphics/.
    def pictures(game)
      quests(game).map { |_, q| q[:sprite] }.uniq.select { |s| sheet(game, s) }.map { |s| ["quest/#{s}", "Characters/#{s}.png"] }
    end
  end
end
