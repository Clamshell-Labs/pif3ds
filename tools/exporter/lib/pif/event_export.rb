# frozen_string_literal: true

require_relative "rmxp"
require_relative "event_compiler"

module PIF
  # Encodes a map's events as the EVNT record (placement, pages, graphics)
  # and their command lists as the ESCR record (event bytecode); see
  # docs/FORMATS.md "Events" and "Event scripts".
  class EventExport
    NONE = 0xFFFF

    COND_SWITCH1 = 1
    COND_SWITCH2 = 2
    COND_VARIABLE = 4
    COND_SELF = 8

    PF_WALK_ANIME = 1
    PF_STEP_ANIME = 2
    PF_DIRECTION_FIX = 4
    PF_THROUGH = 8
    PF_ALWAYS_ON_TOP = 16
    PF_NAMED_GRAPHIC = 64 # character_name set (solid in RMXP even if the file is missing)
    PF_DOOR = 32 # a building door ("Home door", doors charsets): the runtime hides the player above it (D-059)

    EVENT_SIZE = 12
    PAGE_SIZE = 32

    attr_reader :sheet_names, :tile_ids, :report, :common_events

    # coverage: EventCompiler::Coverage shared across the export.
    # constant: script constant resolver for the script compiler.
    def initialize(map, coverage: EventCompiler::Coverage.new, constant: nil)
      @events = (RMXP.iv(map, :events) || {}).sort.map(&:last)
      @coverage = coverage
      @constant = constant
      @sheet_names = []
      @tile_ids = []
      @common_events = []
      @report = { "events" => @events.size, "pages" => 0 }
      @events.each do |ev|
        (RMXP.iv(ev, :pages) || []).each do |pg|
          list = RMXP.iv(pg, :list) || []
          list.each { |c| @common_events << RMXP.iv(c, :parameters)[0].to_i if RMXP.iv(c, :code) == 117 }
          @sheet_names.concat(EventCompiler.route_sheets([[list, custom_route(pg)]]))
          g = RMXP.iv(pg, :graphic)
          name = RMXP.iv(g, :character_name).to_s
          tile = RMXP.iv(g, :tile_id).to_i
          if tile >= 384
            @tile_ids << tile
          elsif !name.empty?
            @sheet_names << name
          end
        end
      end
      @sheet_names.uniq!
      @tile_ids.uniq!
      @common_events.uniq!
    end

    # Page move route when it runs on its own (move type 3 = custom).
    def custom_route(pg) = RMXP.iv(pg, :move_type).to_i == 3 ? RMXP.iv(pg, :move_route) : nil

    # ESCR: u16 page count, u16 0, then per page {u32 blob offset from the
    # record start, u16 blob length, u16 autonomous route address or 0xFFFF},
    # then the blobs.
    def build_scripts(sheet_index)
      compiler = EventCompiler.new(@coverage, sheet_index: sheet_index, constant: @constant)
      blobs = []
      @events.each do |ev|
        (RMXP.iv(ev, :pages) || []).each do |pg|
          blobs << compiler.compile(RMXP.iv(pg, :list), custom_route(pg))
        end
      end
      head = [blobs.size, 0].pack("vv")
      off = 4 + (8 * blobs.size)
      index = +"".b
      body = +"".b
      blobs.each do |blob, route|
        index << [off + body.bytesize, blob.bytesize, route || NONE].pack("Vvv")
        body << blob
      end
      @report["script_bytes"] = body.bytesize
      @report["largest_page_script"] = blobs.map { |b, _| b.bytesize }.max || 0
      head + index + body
    end

    # Sight from the event's name (Game_Player#pbTriggeredTrainerEvents and
    # #pbTriggeredCounterEvents): "Trainer(n)" -> n, "Counter(n)" -> 0x80 | n.
    def sight(ev)
      name = RMXP.iv(ev, :name).to_s
      if (m = name.match(/trainer\((\d+)\)/i)) then [m[1].to_i, 0x7F].min
      elsif (m = name.match(/counter\((\d+)\)/i)) then 0x80 | [m[1].to_i, 0x7F].min
      else 0
      end
    end

    # sheet_index: name => character atlas index (or nil when missing).
    # tile_local: raw tile id => local tile index in the map's TTAB.
    def build(sheet_index, tile_local)
      evs = +"".b
      pages = +"".b
      page_count = 0
      @events.each do |ev|
        pgs = RMXP.iv(ev, :pages) || []
        evs << [RMXP.iv(ev, :id), RMXP.iv(ev, :x), RMXP.iv(ev, :y), page_count, pgs.size, sight(ev)].pack("vs<s<vvv")
        door = door?(ev)
        pgs.each { |pg| pages << encode_page(pg, sheet_index, tile_local, door) }
        page_count += pgs.size
      end
      @report["pages"] = page_count
      [@events.size, page_count, 0].pack("vvV") + evs + pages
    end

    private

    def door?(ev)
      return true if RMXP.iv(ev, :name).to_s =~ /(?<!out)door/i # not "OutdoorLight"
      (RMXP.iv(ev, :pages) || []).any? { |pg| RMXP.iv(RMXP.iv(pg, :graphic), :character_name).to_s =~ /\Adoors?/i }
    end

    def encode_page(pg, sheet_index, tile_local, door = false)
      c = RMXP.iv(pg, :condition)
      g = RMXP.iv(pg, :graphic)
      cond = 0
      cond |= COND_SWITCH1 if RMXP.iv(c, :switch1_valid)
      cond |= COND_SWITCH2 if RMXP.iv(c, :switch2_valid)
      cond |= COND_VARIABLE if RMXP.iv(c, :variable_valid)
      cond |= COND_SELF if RMXP.iv(c, :self_switch_valid)
      self_ch = "ABCD".index(RMXP.iv(c, :self_switch_ch).to_s) || 0

      name = RMXP.iv(g, :character_name).to_s
      tile = RMXP.iv(g, :tile_id).to_i
      sheet = NONE
      local = NONE
      if tile >= 384
        local = tile_local.fetch(tile)
      elsif !name.empty?
        sheet = sheet_index[name] || NONE
      end

      flags = 0
      flags |= PF_WALK_ANIME if RMXP.iv(pg, :walk_anime)
      flags |= PF_STEP_ANIME if RMXP.iv(pg, :step_anime)
      flags |= PF_DIRECTION_FIX if RMXP.iv(pg, :direction_fix)
      flags |= PF_THROUGH if RMXP.iv(pg, :through)
      flags |= PF_ALWAYS_ON_TOP if RMXP.iv(pg, :always_on_top)
      flags |= PF_DOOR if door
      flags |= PF_NAMED_GRAPHIC unless name.empty?

      [cond, self_ch,
       RMXP.iv(c, :switch1_id).to_i, RMXP.iv(c, :switch2_id).to_i,
       RMXP.iv(c, :variable_id).to_i, RMXP.iv(c, :variable_value).to_i.clamp(0, 0xFFFF),
       sheet, local,
       RMXP.iv(g, :direction).to_i, RMXP.iv(g, :pattern).to_i, RMXP.iv(g, :opacity).to_i,
       RMXP.iv(pg, :trigger).to_i, RMXP.iv(pg, :move_type).to_i, RMXP.iv(pg, :move_speed).to_i,
       RMXP.iv(pg, :move_frequency).to_i, flags,
       0, 0, 0, 0, 0, 0].pack("CCvvvvvvCCCCCCCCvs<s<CCv") # last 10 bytes reserved
    end

  end
end
