# frozen_string_literal: true

require_relative "rmxp"
require_relative "bytecode"
require_relative "ruby_literal"
require_relative "player_export"
require_relative "gallery_export"
require_relative "egg_export"

module PIF
  # NUL-terminated UTF-8 strings appended after a record's fixed part.
  # Offsets are from the record start (base = size of the fixed part).
  class StringTable
    attr_reader :bytes

    def initialize(base)
      @base = base
      @bytes = +"".b
      @index = {}
    end

    def add(s)
      s = s.to_s.dup.force_encoding("UTF-8").scrub.b
      @index[s] ||= (@base + @bytes.bytesize).tap { @bytes << s << "\0" }
    end
  end

  # Pokémon data for data.pak: species in scope (SPEC), all moves (MOVE),
  # abilities (ABIL), types with the effectiveness chart (TYPE), natures
  # (NATR) and growth-rate EXP tables (GROW). Layouts: docs/FORMATS.md.
  #
  # Scope (D-101): every species (Gen 1 only until then, D-027) plus the
  # three-way fusions the exported maps reference through encounters, scripts (including B<body>H<head> fusion
  # symbols) and trainer parties. Fusions are every ordered pair in scope.
  class MonExport
    STATS = %i[HP ATTACK DEFENSE SPECIAL_ATTACK SPECIAL_DEFENSE SPEED].freeze
    GENDER_KIND = { AlwaysMale: 1, AlwaysFemale: 2, Genderless: 3 }.freeze
    FUSION_SYMBOL = /\AB(\d+)H(\d+)\z/
    FOSSILS = %i[B89H110 KABUTOPS OMASTAR ARMALDO CRADILY CRANIDOS SHIELDON].freeze
    SPEC_SIZE = 84
    MOVE_SIZE = 28

    attr_reader :report, :scope

    # [type, name, version] of the trainers the exported maps battle.
    def trainer_keys = (@trainer_keys || [])

    # The species symbol of id number n (:BULBASAUR), or nil.
    def species_symbol(n)
      sp = species_by_number[n]
      sp && RMXP.iv(sp, :id)
    end

    def initialize(game, maps: [], species: nil)
      @game = game
      @maps = maps
      @species_arg = species
      @report = {}
    end

    def species_data = (@species_data ||= RMXP.load(@game.path("Data/species.dat")))
    def moves_data = (@moves_data ||= RMXP.load(@game.path("Data/moves.dat")))
    def abilities_data = (@abilities_data ||= RMXP.load(@game.path("Data/abilities.dat")))
    def types_data = (@types_data ||= RMXP.load(@game.path("Data/types.dat")))

    # Unique objects sorted by id_number (the .dat hashes are keyed both by
    # symbol and by number).
    def unique(hash) = hash.values.uniq { |o| RMXP.iv(o, :id) }.sort_by { |o| RMXP.iv(o, :id_number) }

    def species_by_number
      @species_by_number ||= unique(species_data).to_h { |s| [RMXP.iv(s, :id_number), s] }
    end

    # IF 6.9 writes fusions as "HEAD/BODY" (species symbols or dex numbers), head
    # first; FusedSpecies#normalize_id. Number = body * NB_POKEMON + head.
    def slash_fusion_number(str)
      head, body = str.split("/", 2).map do |part|
        part.match?(/\A\d+\z/) ? part.to_i : RMXP.iv(species_data.fetch(part.to_sym), :id_number)
      end
      (body * nb_pokemon) + head
    end

    def nb_pokemon = (@nb_pokemon ||= @game.script_constant("NB_POKEMON"))

    # The game's Data/name, or an empty hash when this version has no such file.
    def data_file?(name) = File.exist?(@game.path("Data/#{name}"))
    def data_file(name) = data_file?(name) ? RMXP.load(@game.path("Data/#{name}")) : {}

    # Records to add to data.pak, as [fourcc, payload] pairs.
    def records
      @scope = compute_scope
      moves = unique(moves_data)
      @move_index = moves.each_with_index.to_h { |m, i| [RMXP.iv(m, :id), i] }
      abilities = unique(abilities_data)
      @ability_index = abilities.each_with_index.to_h { |a, i| [RMXP.iv(a, :id), i] }
      @growth = literal_table("GrowthRate")
      @growth_index = @growth.each_with_index.to_h { |g, i| [g[:id], i] }
      genders = literal_table("GenderRatio").to_h { |g| [g[:id], g[:female_chance]] }
      @female_chance = genders
      [
        ["SPEC", spec_record],
        ["MOVE", move_record(moves)],
        ["ABIL", ability_record(abilities)],
        ["TYPE", type_record],
        ["NATR", nature_record],
        ["GROW", growth_record],
        ["ENCT", encounter_record],
        ["TRNR", trainer_record],
        *([["ENCM", encounter_record("encounters_remix.dat")]] if data_file?("encounters_remix.dat")),
        *([["TRNM", trainer_record("trainers_remix.dat", wide: true)]] if data_file?("trainers_remix.dat")),
        *([["TRNX", trainer_record("trainers_expert.dat", wide: true)]] if data_file?("trainers_expert.dat")),
        *([["BTTR", frontier_record]] if frontier_record),
        *([["GALR", gallery_record]] if gallery_record),
        ["LRNM", learnable_record],
        *([["E4RM", league_record]] if league_record),
        ["EGGS", EggExport.record(self, @move_index)],
        *([["EGGI", egg_art_record]] if egg_art_record),
        *([["LCAP", level_cap_record]] if level_cap_record)
      ]
    end

    # LCAP (IF 6.9+): u8 NB_BADGES, u8 count, u16 0, then count x u8 caps from
    # Settings::LEVEL_CAPS_KANTO (index = badges). Absent for older games.
    def level_cap_record
      return @level_cap_record if defined?(@level_cap_record)
      caps = (@game.script_constant("LEVEL_CAPS_KANTO") rescue nil)
      @level_cap_record = if caps.is_a?(Array) && !caps.empty?
                            nb = (@game.script_constant("NB_BADGES") rescue nil) || caps.size
                            [nb, caps.size, 0].pack("CCv") + caps.map { |c| c.to_i.clamp(0, 255) }.pack("C*")
                          end
    end

    # Species the game swaps into trainer parties (Settings::*_PLACEHOLDER_*):
    # the rival's starter (a game variable) and game variables 1 to 3.
    PLACEHOLDERS = { MEW: 250, DIALGA: 1, PALKIA: 2, GIRATINA: 3 }.freeze
    PLACEHOLDER_FLAG = 0x8000_0000
    TRAINER_SIZE = 32
    TRAINER_MON_SIZE = 16

    # TRNR: the trainers the exported maps battle (GameData::Trainer, classic
    # mode). u16 count, u16 0, then per trainer (sorted by type hash, name,
    # version) {u32 type symbol hash, u32 name offset, u32 type name offset,
    # u16 version, u8 skill level, u8 type gender, u16 type id_number, u8
    # party size, u8 0, u32 party offset}; at the party offset, per Pokémon
    # {u32 species id (fusion id; PLACEHOLDER_FLAG | variable for the
    # placeholder species), u8 level, u8 ability index, u8 gender, u8 nature
    # (0xFF = unset), u16 moves[4] (0xFFFF = none; none set = level-up
    # moves)}. Offsets are from the record start. Fields the runtime doesn't
    # use (items, IVs, EVs, nicknames) are listed in the export report.
    # SPEC and mons.pak number the three-way fusions (999999 on) from 60000.
    TRIPLE_ID = 999_999
    def self.pack_species(n) = n >= TRIPLE_ID ? n - TRIPLE_ID + 60_000 : n

    # wide: 40-byte Pokémon with the fields only Remix and Expert Mode's teams set.
    def trainer_record(file = "trainers.dat", wide: false)
      tdata = data_file(file)
      tt_path = @game.path("Data/trainer_types.dat")
      ttypes = File.exist?(tt_path) ? RMXP.load(tt_path) : {}
      natures = literal_table("Nature").to_h { |n| [n[:id], n[:id_number]] }
      ignored = []
      list = (@trainer_keys || []).uniq.filter_map do |type, name, version|
        t = tdata[[type, name, version]] or next
        tt = ttypes[type] or next
        [type, name, version, t, tt]
      end
      list.sort_by! { |type, name, version| [sym_hash(type), name, version] }
      base = 4 + (TRAINER_SIZE * list.size)
      party_bytes = +"".b
      parties = list.map do |type, name, version, t, _tt|
        mons = RMXP.iv(t, :pokemon) || []
        items = RMXP.iv(t, :items) || []
        bytes = mons.map do |pk|
          known = %i[species level moves ability_index gender nature item ability]
          known += %i[iv ev happiness] if wide
          extra = pk.keys - known
          ignored << "#{type} #{name} #{version}: #{extra.join(',')}" unless extra.empty?
          sym = pk[:species]
          species = if PLACEHOLDERS.key?(sym)
                      PLACEHOLDER_FLAG | PLACEHOLDERS[sym]
                    elsif (m = FUSION_SYMBOL.match(sym.to_s))
                      (m[1].to_i * nb_pokemon) + m[2].to_i
                    elsif sym.to_s.include?("/")
                      slash_fusion_number(sym.to_s)
                    else
                      RMXP.iv(species_data.fetch(sym), :id_number)
                    end
          moves = (pk[:moves] || []).map { |mv| @move_index.fetch(mv) }
          moves += [0xFFFF] * (4 - moves.size)
          nature = pk[:nature] ? natures.fetch(pk[:nature]) : 0xFF
          row = [species, pk[:level], pk[:ability_index] || 0xFF, pk[:gender] || 0xFF, nature, *moves.first(4),
                 sym_hash(pk[:item])].pack("VCCCCv4V")
          next row unless wide
          spreads = [pk[:iv], pk[:ev]].flat_map { |h| STATS.map { |st| h ? h[st].to_i.clamp(0, 255) : 0 } }
          flags = (pk[:iv] ? 1 : 0) | (pk[:ev] ? 2 : 0) | (pk[:happiness] ? 4 : 0)
          row + [sym_hash(pk[:ability]), *spreads, flags, pk[:happiness].to_i.clamp(0, 255), 0].pack("VC12CCv")
        end.join
        [mons.size, items.size, bytes + items.map { |it| sym_hash(it) }.pack("V*")]
      end
      party_offsets = []
      parties.each do |_n, _items, bytes|
        party_offsets << party_bytes.bytesize
        party_bytes << bytes
      end
      strings_base = base + party_bytes.bytesize
      strings = StringTable.new(strings_base)
      fixed = list.each_with_index.map do |(type, name, version, t, tt), i|
        skill = RMXP.iv(tt, :skill_level) || RMXP.iv(tt, :base_money) || 0
        lose = RMXP.iv(t, :real_lose_text) || "..."
        [sym_hash(type), strings.add(name), strings.add(RMXP.iv(tt, :real_name)), version, skill.clamp(0, 255),
         RMXP.iv(tt, :gender).to_i, RMXP.iv(tt, :id_number), parties[i][0], parties[i][1],
         base + party_offsets[i], strings.add(lose), (RMXP.iv(tt, :base_money) || 30).clamp(0, 0xFFFF), 0]
          .pack("VVVvCCvCCVVvv")
      end.join
      @report["trainers"] = list.size unless wide
      @report["trainer_fields_ignored"] = ignored.uniq unless ignored.empty? || wide
      [list.size, wide ? 40 : 0].pack("vv") + fixed + party_bytes + strings.bytes
    end

    # E4RM: the Pokémon the Elite Four and the Champion pick from in League
    # rematches (E4_POKEMON_POOL), nil when the League isn't exported.
    def league_record
      return @league_record if defined?(@league_record)
      pool = league_pool
      return @league_record = nil unless pool
      natures = literal_table("Nature").to_h { |n| [n[:id], n[:id_number]] }
      first = 0
      index = pool.map { |type, mons| [sym_hash(type), first, mons.size].pack("Vvv").tap { first += mons.size } }
      rows = pool.values.flatten.map do |pk|
        body, head = Array(pk[:species]).map { |s| RMXP.iv(species_data.fetch(s), :id_number) }
        moves = (pk[:moves] || []).map { |mv| @move_index.fetch(mv) }.first(4)
        moves += [0xFFFF] * (4 - moves.size)
        [head ? (body * nb_pokemon) + head : body, pk[:level], pk[:tier], natures[pk[:nature]] || 0xFF, 0, *moves,
         sym_hash(pk[:item]), sym_hash(pk[:ability])].pack("VCCCCv4VV")
      end
      @league_record = [pool.size, 0].pack("vv") + index.join + rows.join
    end

    def league_pool
      return unless @maps.include?(315)
      @game.script_constant("E4_POKEMON_POOL") rescue nil
    end

    def egg_art_record = (@egg_art_record ||= EggExport.art_record(@game, self))
    def gallery_record = (@gallery_record ||= GalleryExport.record(@game, self))

    # BTTR: every trainer class, then the Battle Tower's trainers
    # (trainer_lists.dat, the default list). Absent without that file.
    def frontier_record
      return @frontier_record if defined?(@frontier_record)
      path = @game.path("Data/trainer_lists.dat")
      types_path = @game.path("Data/trainer_types.dat")
      rows = (File.exist?(path) && RMXP.load(path).find { |l| l[5] } || [])[0]
      return @frontier_record = nil unless rows && File.exist?(types_path)
      types = RMXP.load(types_path)
      classes = types.keys.grep(Symbol)
      strings = StringTable.new(4 + (12 * classes.size) + (16 * rows.size))
      out = [classes.size, rows.size].pack("vv")
      classes.each do |c|
        tt = types[c]
        money = RMXP.iv(tt, :base_money)
        skill = RMXP.iv(tt, :skill_level) || money || 0
        out << [sym_hash(c), strings.add(RMXP.iv(tt, :real_name)), skill.clamp(0, 255), (money || 30).clamp(0, 0xFFFF)].pack("VVvv")
      end
      rows.each do |r|
        out << [classes.index(r[0]) || 0, 0, strings.add(r[1]), strings.add(r[2]), strings.add(r[4])].pack("vvVVV")
      end
      @frontier_record = out + strings.bytes
    end

    # Encounter types the runtime knows, in its order (src/world/encounters.h).
    ENCOUNTER_TYPES = %i[
      Land LandDay LandNight LandMorning LandAfternoon LandEvening Land1 Land2 Land3
      Cave CaveDay CaveNight CaveMorning CaveAfternoon CaveEvening
      Water WaterDay WaterNight WaterMorning WaterAfternoon WaterEvening
      OldRod GoodRod SuperRod RockSmash
    ].freeze

    # ENCT: wild encounter tables of the exported maps (classic mode,
    # version 0). u16 map count, u16 0, then per map {u16 map id, u16 table
    # count, u32 offset from the record start}, sorted by map id. At the
    # offset, per table {u8 type, u8 step chance, u8 entry count, u8 0}
    # followed by entry count x {u16 species id_number, u8 chance, u8 min
    # level, u8 max level, u8 0}. Entries are pre-sorted by chance with the
    # game's own (unstable) sort, as choose_wild_pokemon does each time.
    def encounter_record(file = "encounters.dat")
      data = data_file(file)
      maps = {}
      data.each_value do |e|
        next unless RMXP.iv(e, :version).to_i.zero?
        id = RMXP.iv(e, :map)
        next unless @maps.include?(id)
        steps = RMXP.iv(e, :step_chances) || {}
        tables = []
        (RMXP.iv(e, :types) || {}).each do |type, slots|
          t = ENCOUNTER_TYPES.index(type)
          next if t.nil? || slots.nil? || slots.empty?
          list = slots.map(&:dup)
          list.sort! { |a, b| b[0] <=> a[0] }
          entries = list.filter_map do |chance, sym, lo, hi|
            sp = species_data[sym]
            n = sp && RMXP.iv(sp, :id_number)
            next unless n && @scope.include?(n)
            [n, chance, lo, hi]
          end
          next if entries.empty?
          tables << [t, steps[type].to_i.clamp(0, 255), entries]
        end
        maps[id] = tables unless tables.empty?
      end
      @report["encounter_maps"] = maps.size if file == "encounters.dat"
      head = [maps.size, 0].pack("vv")
      body = +"".b
      base = 4 + (8 * maps.size)
      index = +"".b
      maps.keys.sort.each do |id|
        index << [id, maps[id].size, base + body.bytesize].pack("vvV")
        maps[id].each do |t, step, entries|
          body << [t, step, entries.size, 0].pack("CCCC")
          entries.each { |n, chance, lo, hi| body << [n, chance, lo, hi, 0].pack("vCCCC") }
        end
      end
      head + index + body
    end

    # ---- scope -----------------------------------------------------------

    def compute_scope
      ids = {}
      refs = referenced_species # also collects the maps' trainers
      if @species_arg
        @species_arg.each { |n| ids[n] = "--species" }
      else
        (1..nb_pokemon).each { |n| ids[n] = n <= 151 ? "gen1" : "all" }
        refs.each { |n, why| ids[n] ||= why }
      end
      ids.select! { |n, _| species_by_number.key?(n) }
      @report["species"] = ids.size
      @report["species_beyond_gen1"] = ids.reject { |n, _| n <= 151 }
                                          .map { |n, why| "#{RMXP.iv(species_by_number[n], :id)} (#{why})" }
      ids.keys.sort
    end

    def referenced_species
      out = {}
      add_sym = lambda do |sym, why|
        if (m = FUSION_SYMBOL.match(sym.to_s))
          out[m[1].to_i] ||= why
          out[m[2].to_i] ||= why
        elsif sym.to_s.include?("/")
          slash_fusion_number(sym.to_s).divmod(nb_pokemon).each { |n| out[n] ||= why }
        elsif (sp = species_data[sym])
          out[RMXP.iv(sp, :id_number)] ||= why
        end
      end
      (data_file("encounters.dat").values + data_file("encounters_remix.dat").values).each do |e|
        next unless @maps.include?(RMXP.iv(e, :map))
        (RMXP.iv(e, :types) || {}).each_value do |slots|
          slots.each { |slot| add_sym.call(slot[1], "encounter map #{RMXP.iv(e, :map)}") }
        end
      end
      trainers = []
      @maps.each do |id|
        a = ""
        each_script_text(@game.map(id)) do |text|
          text.scan(/:([A-Za-z][A-Za-z0-9_]*)/).flatten.each { |n| add_sym.call(n.to_sym, "script map #{id}") }
          text.scan(/TrainerBattle\w*\((?:PBTrainers::|:)(\w+),\s*"([^"]+)".*?\),\s*(?:false|true),\s*(\d+)/) do |t, n, v|
            trainers << [t.to_sym, n, v.to_i]
          end
          # Calls without a version (or end speech) battle version 0.
          text.scan(/TrainerBattle\((?:PBTrainers::|:)(\w+),\s*"([^"]+)"\s*(?:,\s*_I\("[^"]*"\))?\s*\)/) do |t, n|
            trainers << [t.to_sym, n, 0]
          end
          # pbDoubleTrainerBattle(type, name, version, (speech), type, name, version, ...)
          text.scan(/DoubleTrainerBattle\((?:PBTrainers::|:)(\w+),\s*"([^"]+)",\s*(\d+),.*?\),\s*(?:PBTrainers::|:)(\w+),\s*"([^"]+)",\s*(\d+)/) do |m|
            trainers << [m[0].to_sym, m[1], m[2].to_i] << [m[3].to_sym, m[4], m[5].to_i]
          end
          # pbRegisterPartner, where the type or the name may be in `a`, set the line before.
          a = $1 if text =~ /\Aa\s*=\s*(?:PBTrainers::|:|")(\w+)/
          text.scan(/pbRegisterPartner\((?:PBTrainers::)?(\w+),\s*"?(\w+)"?,\s*(\d+)\)/) do |t, n, v|
            trainers << [(t == "a" ? a : t).to_sym, n == "a" ? a : n, v.to_i]
          end
          # type_expert_battle(:TYPE): the type's only trainer.
          text.scan(/type_expert_battle\(:(\w+)\)/) do |(t)|
            next unless File.exist?(@game.path("Data/trainers.dat"))
            key = RMXP.load(@game.path("Data/trainers.dat")).keys.find { |k| k.is_a?(Array) && k[0] == :"TYPE_EXPERT_#{t}" }
            trainers << key if key
          end
          # Miguel's team at this level is every fossil the player didn't pick.
          FOSSILS.each { |n| add_sym.call(n, "script map #{id}") } if text.include?("fossilsGuyBattle")
        end
      end
      # The Pokémon that roam Johto and the Sevii Islands (Settings::ROAMING_SPECIES).
      %i[ENTEI RAIKOU SUICUNE].each { |n| add_sym.call(n, "roaming") } if @maps.include?(262)
      %i[LATIAS LATIOS FEEBAS].each { |n| add_sym.call(n, "roaming") } if @maps.include?(526)
      # League rematches.
      (league_pool || {}).each_value do |mons|
        mons.each { |pk| Array(pk[:species]).each { |s| add_sym.call(s, "League rematch") } }
      end
      add_sym.call(:MINIOR_C, "Shields Down") if league_pool # what it turns MINIOR_M into
      # Wild battles in the common events the maps call (the sand piles).
      called_common_events.each do |id|
        ev = @game.common_events[id] or next
        (RMXP.iv(ev, :list) || []).each do |c|
          next unless [355, 655, 111].include?(RMXP.iv(c, :code))
          text = RMXP.iv(c, :parameters).map(&:to_s).join(" ")
          text.scan(/pbWildBattle\(:([A-Za-z0-9_]+)/).flatten.each { |n| add_sym.call(n.to_sym, "common event #{id}") }
        end
      end
      @trainer_keys = trainers.uniq
      %w[trainers.dat trainers_remix.dat trainers_expert.dat].each do |file|
        tdata = data_file(file)
        trainers.uniq.each do |key|
          t = tdata[key] or next
          (RMXP.iv(t, :pokemon) || []).each { |pk| add_sym.call(pk[:species], "trainer #{key[0]} #{key[1]}") }
        end
      end
      out
    end

    def called_common_events
      @maps.flat_map do |id|
        (RMXP.iv(@game.map(id), :events) || {}).values.flat_map do |ev|
          (RMXP.iv(ev, :pages) || []).flat_map do |pg|
            (RMXP.iv(pg, :list) || []).select { |c| RMXP.iv(c, :code) == 117 }.map { |c| RMXP.iv(c, :parameters)[0] }
          end
        end
      end.uniq
    end

    def each_script_text(map, &blk)
      (RMXP.iv(map, :events) || {}).each_value do |ev|
        (RMXP.iv(ev, :pages) || []).each do |pg|
          (RMXP.iv(pg, :list) || []).each do |c|
            next unless [355, 655, 111].include?(RMXP.iv(c, :code))
            blk.call(RMXP.iv(c, :parameters).map(&:to_s).join(" "))
          end
        end
      end
    end

    # ---- records ---------------------------------------------------------

    # Hard-coded GameData tables the game registers in its scripts.
    def literal_table(name)
      @game.script_sources.flat_map do |src|
        next [] unless src.include?("GameData::#{name}.register")
        RubyLiteral.call_args(src, ["GameData", name], "register", lenient: true)
      end
    end

    def sym_hash(s) = s.nil? ? 0 : Bytecode.symbol_hash(s) & 0xFFFFFFFF

    def spec_record
      nat = @game.script_constant("NAT_DEX_MAPPING") rescue {}
      split = @game.script_constant("SPLIT_NAMES")
      base = 4 + (SPEC_SIZE * @scope.size)
      strings = StringTable.new(base)
      fixed = +"".b
      lists = +"".b
      list_base = nil
      entries = []
      skipped_evos = []
      @scope.each do |n|
        sp = species_by_number[n]
        iv = ->(k) { RMXP.iv(sp, k) }
        nat_dex = nat[n] || n
        prefix, suffix = split[nat_dex] || ["", ""]
        moves = (iv.(:moves) || []).map { |lvl, mv| [lvl.to_i, @move_index.fetch(mv)] }
        evos = (iv.(:evolutions) || []).filter_map do |target, method, param, prevo|
          next if prevo # the list also names what this species evolves from
          tn = RMXP.iv(species_data[target], :id_number)
          unless @scope.include?(tn)
            skipped_evos << "#{iv.(:id)}->#{target}"
            next
          end
          p = case param
              when Integer then param
              when Symbol then Bytecode.symbol_hash(param)
              else 0
              end
          [tn, sym_hash(method), p]
        end
        entries << [sp, nat_dex, prefix, suffix, moves, evos]
      end
      # Lists follow the strings; compute their offsets after the strings.
      entries.each do |sp, nat_dex, prefix, suffix, _moves, _evos|
        strings.add(RMXP.iv(sp, :real_name))
        strings.add(prefix)
        strings.add(suffix)
      end
      list_base = base + strings.bytes.bytesize
      list_base += (4 - (list_base % 4)) % 4
      entries.each do |sp, nat_dex, prefix, suffix, moves, evos|
        iv = ->(k) { RMXP.iv(sp, k) }
        moves_off = list_base + lists.bytesize
        lists << [moves.size, 0].pack("vv")
        moves.each { |lvl, m| lists << [lvl, 0, m].pack("CCv") }
        evo_off = list_base + lists.bytesize
        lists << [evos.size, 0].pack("vv")
        evos.each { |t, m, p| lists << [t, 0, m, p].pack("vvVl<") }
        gr = iv.(:gender_ratio)
        abil = iv.(:abilities) || []
        hidden = iv.(:hidden_abilities) || []
        flags = iv.(:alwaysUseGeneratedSprite) ? 1 : 0
        e = [self.class.pack_species(iv.(:id_number)), self.class.pack_species(nat_dex), sym_hash(iv.(:id)),
             strings.add(iv.(:real_name)), strings.add(prefix), strings.add(suffix)].pack("vvVVVV")
        e << [type_number(iv.(:type1)), type_number(iv.(:type2) || iv.(:type1))].pack("CC")
        e << STATS.map { |s| iv.(:base_stats)[s].to_i }.pack("C6")
        e << STATS.map { |s| iv.(:evs)[s].to_i }.pack("C6")
        e << [iv.(:base_exp).to_i, @growth_index.fetch(iv.(:growth_rate)), GENDER_KIND[gr] || 0,
              @female_chance[gr].to_i, iv.(:catch_rate).to_i, iv.(:happiness).to_i, flags].pack("vCCCCCC")
        e << [ability(abil[0]), ability(abil[1]), ability(hidden[0]), ability(hidden[1])].pack("v4")
        e << [iv.(:height).to_i, iv.(:weight).to_i].pack("vv")
        e << [iv.(:back_sprite_x), iv.(:back_sprite_y), iv.(:front_sprite_x), iv.(:front_sprite_y),
              iv.(:front_sprite_altitude), iv.(:shadow_x)].map(&:to_i).pack("c6")
        e << [iv.(:shadow_size).to_i, (PlayerExport::SHAPES.index(iv.(:shape).to_s) || -1) + 1, 0].pack("CCv")
        e << [moves_off, evo_off].pack("VV")
        e << %i[wild_item_common wild_item_uncommon wild_item_rare].map { |k| sym_hash(iv.(k)) }.pack("V3")
        raise "SPEC entry size #{e.bytesize}" unless e.bytesize == SPEC_SIZE
        fixed << e
      end
      @report["evolutions_out_of_scope"] = skipped_evos
      pad = "\0" * (list_base - base - strings.bytes.bytesize)
      [@scope.size, nb_pokemon].pack("vv") + fixed + strings.bytes + pad + lists
    end

    def ability(sym) = sym.nil? ? 0xFFFF : @ability_index.fetch(sym)

    def type_number(sym) = RMXP.iv(types_data.fetch(sym), :id_number)

    def targets
      @targets ||= literal_table("Target").map { |t| t[:id] }
    end

    def move_record(moves)
      base = 4 + (MOVE_SIZE * moves.size)
      strings = StringTable.new(base)
      fixed = +"".b
      moves.each do |m|
        iv = ->(k) { RMXP.iv(m, k) }
        flags = iv.(:flags).to_s.each_char.sum { |c| c.between?("a", "z") ? (1 << (c.ord - 97)) : 0 }
        fixed << [sym_hash(iv.(:id)), strings.add(iv.(:real_name)), strings.add(iv.(:real_description)),
                  strings.add(iv.(:function_code)), type_number(iv.(:type)), iv.(:category).to_i,
                  iv.(:base_damage).to_i.clamp(0, 255), iv.(:accuracy).to_i.clamp(0, 255), iv.(:total_pp).to_i,
                  iv.(:effect_chance).to_i, iv.(:priority).to_i, targets.index(iv.(:target)) || 0xFF,
                  flags].pack("VVVVCCCCCCcCV")
      end
      @report["moves"] = moves.size
      [moves.size, 0].pack("vv") + fixed + strings.bytes
    end

    def ability_record(abilities)
      base = 4 + (12 * abilities.size)
      strings = StringTable.new(base)
      fixed = abilities.map do |a|
        [sym_hash(RMXP.iv(a, :id)), strings.add(RMXP.iv(a, :real_name)),
         strings.add(RMXP.iv(a, :real_description))].pack("VVV")
      end.join
      [abilities.size, 0].pack("vv") + fixed + strings.bytes
    end

    # LRNM: who can be taught what (Pokemon#compatible_with_move?: tutor, egg
    # and level-up moves). u16 rows, u16 species, u16 machines, u16 0; per
    # machine (by item hash) u32 item hash, u16 row, u16 0; per row (by MOVE
    # index) u16 MOVE index, u16 0 and a bit per SPEC entry, padded to 4 bytes.
    def learnable_record
      by_number = unique(species_data).to_h { |s| [RMXP.iv(s, :id_number), s] }
      tutor = {}
      all = @scope.map do |n|
        s = by_number[n]
        (RMXP.iv(s, :tutor_moves) || []).each { |m| tutor[m] = true if @move_index[m] }
        ((RMXP.iv(s, :tutor_moves) || []) + (RMXP.iv(s, :egg_moves) || []) +
         (RMXP.iv(s, :moves) || []).map { |pair| pair[1] }).to_h { |m| [m, true] }
      end
      machines = @game.items.values.uniq.select { |it| RMXP.iv(it, :move) && @move_index[RMXP.iv(it, :move)] }
                      .sort_by { |it| sym_hash(RMXP.iv(it, :id)) }
      machines.each { |it| tutor[RMXP.iv(it, :move)] = true }
      rows = tutor.keys.sort_by { |m| @move_index[m] }
      row_of = rows.each_with_index.to_h
      size = (all.size + 31) / 32 * 4
      out = [rows.size, all.size, machines.size, 0].pack("v4")
      machines.each { |it| out << [sym_hash(RMXP.iv(it, :id)), row_of[RMXP.iv(it, :move)], 0].pack("Vvv") }
      rows.each do |m|
        bits = Array.new(size, 0)
        all.each_with_index { |set, i| bits[i / 8] |= 1 << (i % 8) if set[m] }
        out << [@move_index[m], 0].pack("vv") << bits.pack("C*")
      end
      out
    end

    # Effectiveness: 0 immune, 1 not very effective, 2 normal, 4 super.
    def type_record
      types = unique(types_data)
      count = RMXP.iv(types.last, :id_number) + 1
      by_num = types.to_h { |t| [RMXP.iv(t, :id_number), t] }
      base = 4 + (12 * count) + (count * count)
      strings = StringTable.new(base)
      fixed = +"".b
      count.times do |n|
        t = by_num[n]
        flags = t ? ((RMXP.iv(t, :special_type) ? 1 : 0) | (RMXP.iv(t, :pseudo_type) ? 2 : 0)) : 2
        fixed << [t ? sym_hash(RMXP.iv(t, :id)) : 0, strings.add(t ? RMXP.iv(t, :real_name) : ""), flags, 0, 0, 0].pack("VVCCCC")
      end
      chart = +"".b
      count.times do |atk|
        atk_sym = by_num[atk] && RMXP.iv(by_num[atk], :id)
        count.times do |dfn|
          d = by_num[dfn]
          eff = 2
          if d && atk_sym
            if (RMXP.iv(d, :immunities) || []).include?(atk_sym) then eff = 0
            elsif (RMXP.iv(d, :weaknesses) || []).include?(atk_sym) then eff = 4
            elsif (RMXP.iv(d, :resistances) || []).include?(atk_sym) then eff = 1
            end
          end
          chart << eff.chr
        end
      end
      @report["types"] = count
      [count, 0].pack("vv") + fixed + chart + strings.bytes
    end

    def nature_record
      natures = literal_table("Nature").sort_by { |n| n[:id_number] }
      base = 4 + (12 * natures.size)
      strings = StringTable.new(base)
      fixed = natures.map do |n|
        up = down = 0
        (n[:stat_changes] || []).each do |stat, amount|
          (amount.positive? ? (up = STATS.index(stat)) : (down = STATS.index(stat)))
        end
        [sym_hash(n[:id]), strings.add(n[:name]), up, down, 0].pack("VVCCv")
      end.join
      @report["natures"] = natures.size
      [natures.size, 0].pack("vv") + fixed + strings.bytes
    end

    def growth_record
      max = @game.script_constant("MAXIMUM_LEVEL") rescue 100
      out = [@growth.size, max].pack("vv")
      @growth.each do |g|
        values = g[:exp_values] or raise "growth rate #{g[:id]} has no literal exp table"
        raise "growth rate #{g[:id]} table shorter than level #{max}" if values.size <= max
        out << [sym_hash(g[:id])].pack("V") << values[0..max].map { |v| [v, 0].max }.pack("V*")
      end
      out
    end
  end
end
