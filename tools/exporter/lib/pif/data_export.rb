# frozen_string_literal: true

require_relative "pack_writer"
require_relative "player_export"
require_relative "event_compiler"
require_relative "natives"
require_relative "mon_export"
require_relative "title_export"
require_relative "anim_export"
require_relative "card_export"
require_relative "town_map_export"
require_relative "wear_export"
require_relative "game_art"

module PIF
  # Builds data.pak: the terrain-tag property table (TERR), the baked player
  # character sheets (CHDR/CHTX), common events (CEVT), script switches
  # (SSWS), the native call names (NATV), item names (ITMN) and details (ITMD).
  class DataExport
    # Bit positions; must match src/world/terrain.h.
    TERRAIN_FLAGS = %i[
      ledge shows_grass_rustle land_wild_encounters double_wild_encounters
      can_surf can_fish can_dive waterfall waterfall_crest deep_bush must_walk
      ice ignore_passability bridge waterCurrent shows_reflections
    ].freeze
    TERRAIN_SLOTS = 64

    attr_reader :report, :player_atlas

    def initialize(game, common_events: [], coverage: EventCompiler::Coverage.new, maps: [], species: nil, logo: nil)
      @game = game
      @logo = logo
      @mons = MonExport.new(game, maps: maps, species: species)
      @common_event_ids = common_events
      @coverage = coverage
    end

    def build
      regs = @game.script_calls(%w[GameData TerrainTag], "register")
      raise "no GameData::TerrainTag.register calls found" if regs.empty?
      table = Array.new(TERRAIN_SLOTS, 0)
      regs.each do |h|
        n = h[:id_number]
        next unless n.is_a?(Integer) && n >= 0 && n < TERRAIN_SLOTS
        bits = 0
        TERRAIN_FLAGS.each_with_index { |f, i| bits |= (1 << i) if h[f] }
        table[n] = bits # later registrations win, as in GameData::register
      end
      player = PlayerExport.new(@game)
      @player_atlas = player.build_atlas
      chdr, chtx = @player_atlas.build
      @report = { "terrain_tags" => regs.size }.merge(player.report)
      cevt = common_events
      ssws = script_switches
      itmn = item_names
      itmd = item_details
      mon_records = @mons.records
      @report["mons"] = @mons.report
      w = PackWriter.new(PackWriter::KIND_DATA)
                .add("TERR", table.pack("V*"))
                .add("CHDR", chdr)
                .add("CHTX", chtx)
                .add("CEVT", cevt)
                .add("SSWS", ssws)
                .add("NATV", Natives.record)
                .add("ITMN", itmn)
                .add("ITMD", itmd)
      mon_records.each { |fourcc, payload| w.add(fourcc, payload) }
      logo, logo_report = TitleExport.logo_record(@game, @logo)
      cred, cred_report = TitleExport.credits_record(@game)
      @report.merge!(logo_report, cred_report)
      w.add("LOGO", logo) if logo
      w.add("CRED", cred) if cred
      w.add("QUST", quests)
      art = GameArt.record(@game)
      w.add("GART", art) if art
      weather = GameArt.record(@game, GameArt::WEATHER)
      w.add("WTHR", weather) if weather
      w.add("PICT", GameArt.pictures(@game))
      w.add("MNAM", map_names)
      w.add("ANIM", AnimExport.record(@game))
      w.add("CARD", CardExport.record(@game))
      w.add("WEAR", WearExport.record(@game))
      w.add("TMAP", TownMapExport.record(@game))
      w
    end

    def species_scope = @mons.scope
    def mons = @mons

    private

    # MNAM: every map's name. u16 count, u16 0, then per map {u16 id, u16 0,
    # u32 offset from the record start}, then the names, NUL-terminated.
    def map_names
      ids = @game.map_infos.keys.sort
      index = +"".b
      body = +"".b
      ids.each do |id|
        index << [id, 0, 4 + (8 * ids.size) + body.bytesize].pack("vvV")
        body << @game.map_name(id).b << "\0"
      end
      [ids.size, 0].pack("vv") + index + body
    end

    def constant = @game.method(:script_constant)

    # Common events the exported maps call, and the ones those call.
    # CEVT: u16 count (highest id + 1), u16 0, then per id {u32 blob offset
    # from the record start, u16 blob length, u8 trigger, u8 0, u16 switch id,
    # u16 0}, then the blobs. Ids not exported have length 0.
    def common_events
      all = @game.common_events
      want = {}
      todo = @common_event_ids + [106, 86, 88, 89] # the Emergency Whistle's and the nightmare's effects, which run by themselves
      until todo.empty?
        id = todo.shift
        ce = all[id]
        next if want.key?(id) || ce.nil?
        want[id] = ce
        (RMXP.iv(ce, :list) || []).each do |c|
          todo << RMXP.iv(c, :parameters)[0].to_i if RMXP.iv(c, :code) == 117
        end
      end
      count = want.empty? ? 0 : want.keys.max + 1
      compiler = EventCompiler.new(@coverage, sheet_index: nil, constant: constant)
      index = +"".b
      body = +"".b
      base = 4 + (12 * count)
      count.times do |id|
        ce = want[id]
        if ce
          blob, = compiler.compile(RMXP.iv(ce, :list))
          index << [base + body.bytesize, blob.bytesize, RMXP.iv(ce, :trigger).to_i, 0,
                    RMXP.iv(ce, :switch_id).to_i, 0].pack("VvCCvv")
          body << blob
        else
          index << [0, 0, 0, 0, 0, 0].pack("VvCCvv")
        end
      end
      @report["common_events"] = want.keys.sort
      [count, 0].pack("vv") + index + body
    end

    # Switches named "s:<ruby>" are computed by evaluating the Ruby. Those we
    # can translate are stored as expression bytecode.
    # SSWS: u16 count, u16 0, then per switch {u16 id, u16 0, u32 offset from
    # the record start, u16 length, u16 0}, then the blobs.
    def script_switches
      names = RMXP.iv(@game.system, :switches) || []
      compiler = EventCompiler.new(@coverage, sheet_index: nil, constant: constant)
      out = []
      skipped = []
      names.each_with_index do |n, id|
        next unless n.to_s.start_with?("s:")
        src = n.to_s[2..]
        begin
          out << [id, compiler.compile_expression(src)]
        rescue ScriptCompiler::Untranslatable
          skipped << id
        end
      end
      @report["script_switches"] = out.size
      @report["script_switches_untranslated"] = skipped
      base = 4 + (12 * out.size)
      index = +"".b
      body = +"".b
      out.each do |id, blob|
        index << [id, 0, base + body.bytesize, blob.bytesize, 0].pack("vvVvv")
        body << blob
      end
      [out.size, 0].pack("vv") + index + body
    end

    # ITMN: u16 count, u16 0, then per item {u32 symbol hash, u32 name offset,
    # u32 plural offset (from the record start), u16 id number, u8 pocket,
    # u8 0}, then NUL-terminated UTF-8 names. Sorted by hash.
    def item_names
      items = @game.items.values.sort_by { |it| Bytecode.symbol_hash(RMXP.iv(it, :id)) }
      base = 4 + (16 * items.size)
      index = +"".b
      strings = +"".b
      intern = {}
      add = lambda do |t|
        t = t.to_s.dup.force_encoding("UTF-8").scrub.b
        intern[t] ||= (base + strings.bytesize).tap { strings << t << "\0" }
      end
      items.each do |it|
        index << [Bytecode.symbol_hash(RMXP.iv(it, :id)), add.call(RMXP.iv(it, :real_name)),
                  add.call(RMXP.iv(it, :real_name_plural)), RMXP.iv(it, :id_number).to_i,
                  RMXP.iv(it, :pocket).to_i, 0].pack("VVVvCC")
      end
      @report["items"] = items.size
      [items.size, 0].pack("vv") + index + strings
    end

    # QUST: the quests of Quests.rb and TRQuests.rb, sorted by id hash. u16
    # count, u16 0, then per quest {u32 id hash, u32 name offset, u32
    # description offset, u8 kind (QUEST_KINDS), u8 0 x 3}, then the strings.
    QUEST_KINDS = %w[HotelQuest FieldQuest LegendaryQuest TRQuest MainQuest].freeze
    QUEST_LINE = /^\s*"(\w+)"\s*=>\s*Quest\.new\(\s*"\w+",\s*_INTL\("((?:[^"\\]|\\.)*)"\),\s*_INTL\("((?:[^"\\]|\\.)*)"[^"]*"[^"]*",\s*_INTL\("[^"]*"\),\s*(\w+)Color\)/
    def quests
      list = {}
      @game.scripts.select { |f| %w[Quests.rb TRQuests.rb].include?(File.basename(f)) }.each do |f|
        File.read(f, encoding: "UTF-8").scrub.each_line do |line|
          next unless (m = QUEST_LINE.match(line))
          text = ->(s) { s.gsub(/\\(.)/, '\1').sub(" ({1}/{2})", "").strip }
          list[Bytecode.symbol_hash(m[1])] ||= [text.(m[2]), text.(m[3]), QUEST_KINDS.index(m[4]) || 0]
        end
      end
      base = 4 + (16 * list.size)
      strings = +"".b
      add = ->(t) { (base + strings.bytesize).tap { strings << t.b << "\0" } }
      index = +"".b
      list.sort.each { |hash, (name, desc, kind)| index << [hash, add.(name), add.(desc), kind].pack("VVVCx3") }
      @report["quests"] = list.size
      [list.size, 0].pack("vv") + index + strings
    end

    # ITMD: item details in ITMN order. u16 count, u16 0, then per item
    # {u32 description offset, u32 price, u8 field_use, u8 battle_use,
    # u8 type, u8 0}, then NUL-terminated UTF-8 descriptions.
    def item_details
      items = @game.items.values.sort_by { |it| Bytecode.symbol_hash(RMXP.iv(it, :id)) }
      base = 4 + (12 * items.size)
      index = +"".b
      strings = +"".b
      intern = {}
      add = lambda do |t|
        t = t.to_s.dup.force_encoding("UTF-8").scrub.b
        intern[t] ||= (base + strings.bytesize).tap { strings << t << "\0" }
      end
      items.each do |it|
        index << [add.call(RMXP.iv(it, :real_description)), RMXP.iv(it, :price).to_i.clamp(0, 0xFFFFFFFF),
                  RMXP.iv(it, :field_use).to_i & 0xFF, RMXP.iv(it, :battle_use).to_i & 0xFF,
                  RMXP.iv(it, :type).to_i & 0xFF, 0].pack("VVCCCC")
      end
      [items.size, 0].pack("vv") + index + strings
    end
  end
end
