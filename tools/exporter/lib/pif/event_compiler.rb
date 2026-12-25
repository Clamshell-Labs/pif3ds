# frozen_string_literal: true

require_relative "rmxp"
require_relative "bytecode"
require_relative "script_compiler"
require_relative "audio_export"

module PIF
  # Compiles RPG Maker XP event command lists (and move routes) into event
  # bytecode. Branches, loops, labels and choices become jumps, so the runtime
  # never walks indentation. Commands with no console equivalent yet are
  # recorded in the coverage report.
  class EventCompiler
    # frontier.inc: the Battle Tower opponents' overworld sheets, by class.
    FRONTIER_SHEETS = File.read(File.expand_path("../../../../src/convert/frontier.inc", __dir__), encoding: "UTF-8")
                          .scan(/^PIF_BT_CLASS\("\w+", "(.*)"\)$/).flatten.freeze

    # Commands that only affect presentation we don't have yet. They compile to
    # nothing; the report counts them.
    IGNORED = {
      104 => "text options", 108 => "comment", 408 => "comment",
      221 => "prepare transition", 222 => "execute transition",
      234 => "picture tone",
      251 => "stop SE", 133 => "battle end ME",
    }.freeze

    # Shared report across everything compiled with one Coverage.
    class Coverage
      attr_accessor :commands, :scripts_ok
      attr_reader :ignored, :unsupported, :scripts_failed, :failures

      def initialize
        @commands = 0
        @ignored = Hash.new(0)
        @unsupported = Hash.new(0)
        @scripts_ok = 0
        @scripts_failed = 0
        @failures = Hash.new { |h, k| h[k] = { "count" => 0, "reason" => nil, "sample" => nil } }
      end

      def script_failed(src, reason)
        @scripts_failed += 1
        head = src.strip[/\A!?[A-Za-z_$@:][\w$:.]*[?!=]?/] || src.strip[0, 24]
        f = @failures[head]
        f["count"] += 1
        f["reason"] ||= reason
        f["sample"] ||= src.strip.gsub(/\s*\n\s*/, " | ")[0, 160]
      end

      def to_h
        {
          "commands" => @commands,
          "scripts_translated" => @scripts_ok,
          "scripts_untranslated" => @scripts_failed,
          "ignored_commands" => @ignored.sort.to_h { |k, v| ["#{k} #{IGNORED[k]}", v] },
          "unsupported_commands" => @unsupported.sort_by { |k, _| k.to_s }.to_h,
          "untranslated_scripts" => @failures.sort_by { |_, v| -v["count"] }.to_h
        }
      end
    end

    # sheet_index: character sheet name => atlas sheet (nil for common events,
    # whose graphic changes cannot be resolved against a map's atlas).
    def initialize(coverage, sheet_index: nil, constant: nil)
      @cov = coverage
      @sheet_index = sheet_index
      @constant = constant
    end

    # Returns [blob, route_addr or nil] for a page (list + optional
    # autonomous route) or a common event (list only).
    def compile(list, route = nil)
      @asm = Bytecode::Assembler.new
      @routes = []
      @labels = Hash.new { |h, k| h[k] = @asm.label }
      @placed_labels = {}
      compile_list(list || [])
      @asm.op(:END)
      @labels.each { |name, l| @asm.place(l) unless @placed_labels[name] } # missing labels jump to the end
      @asm.op(:END) unless @labels.empty?
      page_route = route && emit_route(route)
      @routes.each { |label, r| @asm.place(label); emit_route_body(r) }
      blob = @asm.finish
      [blob, page_route]
    end

    # Bytecode for a script switch ("s:expr"): leaves the value, then END.
    def compile_expression(src)
      @asm = Bytecode::Assembler.new
      ScriptCompiler.new(@asm, constant: @constant).expression(src)
      @asm.op(:END)
      @asm.finish
    end

    # Character sheet names that move routes in these lists change to.
    def self.route_sheets(lists_and_routes)
      out = []
      lists_and_routes.each do |list, route|
        (list || []).each do |c|
          if RMXP.iv(c, :code) == 355 && RMXP.iv(c, :parameters)[0].to_s.include?("pbBattleChallengeGraphic")
            out.concat(FRONTIER_SHEETS)
          end
          next unless RMXP.iv(c, :code) == 209
          out.concat(route_graphics(RMXP.iv(c, :parameters)[1]))
        end
        out.concat(route_graphics(route)) if route
      end
      out.uniq
    end

    def self.route_graphics(route)
      (RMXP.iv(route, :list) || []).filter_map do |mc|
        next unless RMXP.iv(mc, :code) == 41
        name = RMXP.iv(mc, :parameters)[0].to_s
        name.empty? ? nil : name
      end
    end

    private

    def a = @asm

    Ctrl = Struct.new(:kind, :indent, :a, :b, :has_else)

    def compile_list(list)
      ctrl = []
      i = 0
      while i < list.size
        cmd = list[i]
        code = RMXP.iv(cmd, :code)
        indent = RMXP.iv(cmd, :indent).to_i
        params = RMXP.iv(cmd, :parameters) || []
        @cov.commands += 1 unless [0, 401, 655, 408, 509].include?(code)
        case code
        when 0 then nil # end of a branch block; structure comes from 411/412/404/413
        when 101 then i = text(list, i)
        when 102 then choices(params, indent, ctrl)
        when 402, 403
          c = ctrl.reverse.find { |x| x.kind == :choice && x.indent == indent }
          if c
            if c.a # end the previous branch; its test jumps here when it fails
              a.jump(:JMP, c.b)
              a.place(c.a)
            end
            nxt = a.label
            a.op(:DUP)
            a.push_int(code == 402 ? params[0].to_i : 4)
            a.op(:EQ)
            a.jump(:JF, nxt)
            c.a = nxt
          end
        when 404
          c = close(ctrl, :choice, indent)
          if c
            a.place(c.a) if c.a
            a.place(c.b)
            a.op(:POP)
          end
        when 103
          native_call("__input_number", [params[1].to_i])
          a.op(:SET_VAR, "v", params[0].to_i)
        when 111
          skip = a.label
          condition(params)
          a.jump(:JF, skip)
          ctrl << Ctrl.new(:if, indent, skip, a.label, false)
        when 411
          c = ctrl.reverse.find { |x| x.kind == :if && x.indent == indent }
          if c
            a.jump(:JMP, c.b)
            a.place(c.a)
            c.has_else = true
          end
        when 412
          c = close(ctrl, :if, indent)
          if c
            a.place(c.a) unless c.has_else
            a.place(c.b)
          end
        when 112
          ctrl << Ctrl.new(:loop, indent, a.here, a.label, false)
        when 413
          c = close(ctrl, :loop, indent)
          if c
            a.jump(:JMP, c.a)
            a.place(c.b)
          end
        when 113
          c = ctrl.reverse.find { |x| x.kind == :loop }
          a.jump(:JMP, c.b) if c
        when 115 then a.op(:END)
        when 116 then a.op(:ERASE)
        when 117 then a.op(:CALL_COMMON, "v", params[0].to_i)
        when 118
          name = params[0].to_s
          a.place(@labels[name]) unless @placed_labels[name]
          @placed_labels[name] = true
        when 119 then a.jump(:JMP, @labels[params[0].to_s])
        when 121 then a.op(:SWITCHES, "vvC", params[0], params[1], params[2].to_i.zero? ? 1 : 0)
        when 122 then control_variables(params)
        when 123 then a.op(:SELFSW, "CC", "ABCD".index(params[0].to_s) || 0, params[1].to_i.zero? ? 1 : 0)
        when 124 then native_call("__control_timer", [params[0].to_i, params[1].to_i])
        when 125 then change_gold(params)
        when 201 then transfer(params)
        when 202 then set_event_location(params)
        when 106 then a.op(:WAIT, "v", (params[0].to_i * 3).clamp(0, 0xFFFF))
        when 208 then a.op(:TRANSPARENT, "C", params[0].to_i.zero? ? 1 : 0)
        when 209
          label = a.label
          @routes << [label, params[1]]
          a.op(:MOVE_ROUTE, "s<", params[0].to_i)
          a.addr(label)
        when 210 then a.op(:WAIT_MOVE)
        when 223 then tone(params[0], params[1])
        when 204 then map_setting(params)
        when 205
          r, g, b = RMXP.iv(params[0], :rgba) || [0, 0, 0, 0]
          a.op(:FOG_TONE, "s<s<s<v", r.round, g.round, b.round, (params[1].to_i * 3).clamp(0, 0xFFFF))
        when 203 then a.op(:SCROLL, "Cs<C", params[0].to_i, params[1].to_i, params[2].to_i)
        when 224
          rgba = RMXP.iv(params[0], :rgba) || [0, 0, 0, 0]
          a.op(:FLASH, "CCCCv", *rgba.map { |v| v.round.clamp(0, 255) }, (params[1].to_i * 3).clamp(0, 0xFFFF))
        when 225
          a.op(:SHAKE, "CCv", params[0].to_i, params[1].to_i, (params[2].to_i * 3).clamp(0, 0xFFFF))
        when 207 then a.op(:ANIMATION, "s<C", params[0].to_i, params[1].to_i)
        when 206 then a.op(:FOG_FADE, "Cv", params[0].to_i.clamp(0, 255), (params[1].to_i * 3).clamp(0, 0xFFFF))
        when 231, 232 then picture(code, params)
        when 233 then a.op(:PIC_ROTATE, "Cs<", params[0], params[1])
        when 235 then a.op(:PIC_ERASE, "C", params[0])
        when 236 then native_call("setWeather", params.first(3).map(&:to_i)).op(:POP)
        when 352 then native_call("pbSaveScreen", []).op(:POP)
        when 354 then native_call("toTitle", []).op(:POP)
        when 314 then native_call("pbHealAll", []).op(:POP)
        when 241 then audio_call("pbBGMPlay", :bgm, params[0])
        when 245 then audio_call("pbBGSPlay", :bgs, params[0])
        when 249 then audio_call("pbMEPlay", :me, params[0])
        when 250 then audio_call("pbSEPlay", :se, params[0])
        when 132 then audio_call("$PokemonGlobal.nextBattleBGM=", :bgm, params[0], with_volume: false)
        when 242 then native_call("__bgm_fade", [params[0].to_i]).op(:POP)
        when 246 then native_call("__bgs_fade", [params[0].to_i]).op(:POP)
        when 247 then native_call("__bgm_memorize", []).op(:POP)
        when 248 then native_call("__bgm_restore", []).op(:POP)
        when 355 then i = script(list, i)
        when 655, 401, 509 then nil # consumed by 355 / 101 / 209
        else
          if IGNORED.key?(code)
            @cov.ignored[code] += 1
          else
            @cov.unsupported[code] += 1
            a.op(:UNSUPPORTED, "v", code)
          end
        end
        i += 1
      end
      # Unterminated structures (malformed lists): their exits lead here.
      ctrl.each do |c|
        a.place(c.a) if c.a && c.a.pos.nil?
        a.place(c.b) if c.b && c.b.pos.nil?
      end
    end

    def close(ctrl, kind, indent)
      idx = ctrl.rindex { |x| x.kind == kind && x.indent == indent }
      idx && ctrl.delete_at(idx)
    end

    # Change Map Settings; 2 = the battle background, which the maps' own data decides.
    def map_setting(p)
      name = p[1].to_s
      case p[0].to_i
      when 0
        a.op(:PANORAMA).str(name.empty? ? "" : "Panoramas/#{name}").raw("s<", p[2].to_i)
      when 1
        a.op(:FOG).str(name.empty? ? "" : "Fogs/#{name}")
         .raw("CCvs<s<", p[3].to_i.clamp(0, 255), *p[4..7].map(&:to_i))
      end
    end

    # Blend modes are left out: no picture the port has uses one.
    def picture(code, p)
      flags = (p[2].to_i.zero? ? 0 : Bytecode::PIC_CENTRED) | (p[3].to_i.zero? ? 0 : Bytecode::PIC_VARIABLES)
      args = [p[0], flags, *p[4..7].map(&:to_i), p[8].to_i.clamp(0, 255)]
      if code == 231
        a.op(:PIC_SHOW, "CCs<s<vvC", *args).str(p[1].to_s)
      else
        a.op(:PIC_MOVE, "CCs<s<vvCv", *args, (p[1].to_i * 3).clamp(0, 0xFFFF))
      end
    end

    # The Sealed Chamber's walls: pictures of braille behind an empty message.
    # The runtime has no event pictures, so the message says what they spell.
    BRAILLE = {
      "braille_lore1a" => "A thousand years ago\nwe had nowhere to live.",
      "braille_lore1b" => "We asked the great titan.\nIt made islands for us.",
      "braille_lore2a" => "Our population grew.\nLand became scarce.",
      "braille_lore2b" => "The exhausted great titan\ncould create no more.",
      "braille_lore3a" => "The great titan told us:\nuse what I gave you.",
      "braille_lore3b" => "Rock, ice and metal fused.\nThree new titans were born.",
      "braille_lore4a" => "With their powers united\nKanto rose from the sea.",
      "braille_lore4b" => "Their labor finished,\nthe titans now rest here.",
      "braille_rockice" => "In line to the statue\nall stones must queue.",
      "braille_steelrock" => "Most precious are the rarest.\nThey must remain untarnished.",
      "braille_icesteel" => "Go from rock bottom\nto the top of the podium."
    }.freeze

    # 101 + 401 lines, joined the way Interpreter#command_101 does.
    def text(list, i)
      msg = RMXP.iv(list[i], :parameters)[0].to_s.dup
      j = i + 1
      while j < list.size && RMXP.iv(list[j], :code) == 401
        t = RMXP.iv(list[j], :parameters)[0].to_s
        msg << " " if t != "" && !msg.end_with?(" ")
        msg << t
        j += 1
      end
      if msg.empty? && i.positive? && RMXP.iv(list[i - 1], :code) == 231
        msg = BRAILLE.fetch(RMXP.iv(list[i - 1], :parameters)[1].to_s, msg)
      end
      k = j
      k += 1 while k < list.size && [108, 408, 118].include?(RMXP.iv(list[k], :code))
      keep = k < list.size && RMXP.iv(list[k], :code) == 102
      a.op(:TEXT).str(msg).raw("C", keep ? Bytecode::TEXT_KEEP_OPEN : 0)
      j - 1
    end

    def choices(params, indent, ctrl)
      list = params[0] || []
      cancel = params[1].to_i
      a.op(:CHOICES, "CC", list.size, cancel)
      list.each { |t| a.str(t) }
      ctrl << Ctrl.new(:choice, indent, nil, a.label, false)
    end

    def condition(p)
      case p[0]
      when 0
        a.op(:GET_SW, "v", p[1])
        a.op(:NOT) if p[2].to_i == 1
      when 1
        a.op(:GET_VAR, "v", p[1])
        p[2].to_i.zero? ? a.push_int(p[3]) : a.op(:GET_VAR, "v", p[3])
        a.op(%i[EQ GE LE GT LT NE][p[4].to_i] || :EQ)
      when 2
        a.op(:GET_SELF, "C", "ABCD".index(p[1].to_s) || 0)
        a.op(:NOT) if p[2].to_i == 1
      when 6
        a.op(:GET_CHAR, "s<C", p[1].to_i, 2)
        a.push_int(p[2])
        a.op(:EQ)
      when 7
        native_call("$Trainer.money", [])
        a.push_int(p[1])
        a.op(p[2].to_i.zero? ? :GE : :LE)
      when 11
        native_call("Input.press?", [p[1].to_i])
      when 3 then native_call("__timer_test", [p[1].to_i, p[2].to_i])
      when 12
        mark = a.mark
        begin
          ScriptCompiler.new(a, constant: @constant).expression(p[1].to_s)
          @cov.scripts_ok += 1
        rescue ScriptCompiler::Untranslatable => e
          a.rollback(mark)
          @cov.script_failed(p[1].to_s, e.message)
          a.op(:SCRIPT_UNSUPPORTED).str(p[1].to_s)
          a.op(:PUSH_BOOL, "C", 0) # untranslated conditions are false
        end
      else
        @cov.unsupported["111/#{p[0]}"] += 1
        a.op(:PUSH_BOOL, "C", 0)
      end
    end

    def control_variables(p)
      case p[3].to_i
      when 0 then a.push_int(p[4])
      when 1 then a.op(:GET_VAR, "v", p[4])
      when 2
        # min + rand(max - min + 1)
        a.push_int(p[4])
        a.push_int(p[5].to_i - p[4].to_i + 1)
        native_call("rand", nil, argc: 1)
        a.op(:ADD)
      when 6 then a.op(:GET_CHAR, "s<C", p[4].to_i, p[5].to_i)
      when 7
        case p[4].to_i
        when 0 then a.op(:GET_CHAR, "s<C", -1, 6) # map id
        when 1 then native_call("$Trainer.pokemon_party.length", [])
        when 2 then native_call("$Trainer.money", [])
        else
          @cov.unsupported["122/7/#{p[4]}"] += 1
          a.push_int(0)
        end
      else
        @cov.unsupported["122/#{p[3]}"] += 1
        a.push_int(0)
      end
      a.op(:VAROP, "vvC", p[0], p[1], p[2].to_i)
    end

    def change_gold(p)
      # Operand: constant or variable; op 0 increase, 1 decrease.
      p[1].to_i.zero? ? a.push_int(p[2]) : a.op(:GET_VAR, "v", p[2])
      a.op(:NEG) if p[0].to_i == 1
      native_call("__add_money", nil, argc: 1).op(:POP)
    end

    def transfer(p)
      if p[0].to_i.zero?
        a.push_int(p[1]).push_int(p[2]).push_int(p[3])
      else
        a.op(:GET_VAR, "v", p[1]).op(:GET_VAR, "v", p[2]).op(:GET_VAR, "v", p[3])
      end
      a.op(:TRANSFER, "CC", p[4].to_i, p[5].to_i.zero? ? 1 : 0)
    end

    def set_event_location(p)
      mode = p[1].to_i
      case mode
      when 0 then a.push_int(p[2]).push_int(p[3])
      when 1 then a.op(:GET_VAR, "v", p[2]).op(:GET_VAR, "v", p[3])
      else a.push_int(p[2]).push_int(0)
      end
      a.op(:SET_EVENT_POS, "s<CC", p[0].to_i, mode == 2 ? 2 : 0, p[4].to_i)
    end

    def tone(t, frames)
      r, g, b, gray = RMXP.iv(t, :rgba) || [0, 0, 0, 0]
      a.op(:TONE, "s<s<s<s<v", r.round, g.round, b.round, gray.round, (frames.to_i * 3).clamp(0, 0xFFFF))
    end

    # Play BGM / ME / SE commands become the script calls that do the same:
    # pbBGMPlay(name, volume, pitch). The name is noted for audio.pak.
    def audio_call(native, cat, file, with_volume: true)
      name = file && RMXP.iv(file, :name).to_s
      return if name.nil? || name.empty? && native != "pbBGMPlay"
      AudioRefs.note(cat, name)
      a.op(:PUSH_STR).str(name)
      if with_volume
        a.push_int((RMXP.iv(file, :volume) || 100).to_i)
        a.push_int((RMXP.iv(file, :pitch) || 100).to_i)
      end
      a.op(:CALL, "vC", Natives.id(native), with_volume ? 3 : 1).op(:POP)
    end

    def native_call(name, args, argc: nil)
      id = Natives.id(name) or raise "unknown native #{name}"
      (args || []).each { |v| a.push_int(v) }
      a.op(:CALL, "vC", id, argc || args.size)
    end

    def script(list, i)
      src = RMXP.iv(list[i], :parameters)[0].to_s.dup
      j = i + 1
      while j < list.size && RMXP.iv(list[j], :code) == 655
        src << "\n" << RMXP.iv(list[j], :parameters)[0].to_s
        j += 1
      end
      # The next opponent's look: the classes' sheets in this map's atlas.
      if src.include?("pbBattleChallengeGraphic") && @sheet_index
        src = "bcGraphic(\"#{FRONTIER_SHEETS.map { |n| @sheet_index[n] || -1 }.join(',')}\")"
      end
      mark = a.mark
      begin
        ScriptCompiler.new(a, constant: @constant).statements(src)
        @cov.scripts_ok += 1
      rescue ScriptCompiler::Untranslatable => e
        a.rollback(mark)
        @cov.script_failed(src, e.message)
        a.op(:SCRIPT_UNSUPPORTED).str(src)
      end
      j - 1
    end

    # Route: u8 flags, then commands (u8 code + arguments), 0-terminated.
    def emit_route(route)
      label = a.here
      emit_route_body(route)
      label.pos
    end

    # playAnimation(Settings::SLEEP_ANIMATION_ID, @event.x, @event.y) in a move
    # route: the animation, or nil.
    def route_animation(script)
      return unless script.include?("playAnimation(") || script.include?("addUserAnimation(")
      return 26 if script.include?("SLEEP_ANIMATION_ID")
      31 if script.include?("PUDDLE_ANIMATION_ID")
    end

    def emit_route_body(route)
      flags = 0
      flags |= Bytecode::ROUTE_FLAG_REPEAT if RMXP.iv(route, :repeat)
      flags |= Bytecode::ROUTE_FLAG_SKIPPABLE if RMXP.iv(route, :skippable)
      a.raw("C", flags)
      (RMXP.iv(route, :list) || []).each do |mc|
        code = RMXP.iv(mc, :code).to_i
        p = RMXP.iv(mc, :parameters) || []
        if code == 45 && (anim = route_animation(p[0].to_s))
          a.raw("CC", code, anim)
          next
        end
        case code
        when 0 then break
        when Bytecode::ROUTE_JUMP then a.raw("Ccc", code, p[0].to_i.clamp(-128, 127), p[1].to_i.clamp(-128, 127))
        when Bytecode::ROUTE_WAIT then a.raw("Cv", code, (p[0].to_i * 3).clamp(0, 0xFFFF))
        when Bytecode::ROUTE_SWITCH_ON, Bytecode::ROUTE_SWITCH_OFF then a.raw("Cv", code, p[0].to_i)
        when Bytecode::ROUTE_SPEED, Bytecode::ROUTE_FREQ then a.raw("CC", code, p[0].to_i.clamp(1, 6))
        when Bytecode::ROUTE_GRAPHIC
          name = p[0].to_s
          sheet = if name.empty? then Bytecode::NO_SHEET
                  elsif @sheet_index then @sheet_index[name] || Bytecode::NO_SHEET
                  else
                    @cov.unsupported["route graphic in common event"] += 1
                    Bytecode::NO_SHEET
                  end
          a.raw("CvCC", code, sheet, p[2].to_i, p[3].to_i)
        when Bytecode::ROUTE_OPACITY then a.raw("CC", code, p[0].to_i.clamp(0, 255))
        when 1..40 then a.raw("C", code)
        when 43, 44 then nil # blending, SE
        else @cov.unsupported["route #{code}"] += 1
        end
      end
      a.raw("C", 0)
    end
  end
end
