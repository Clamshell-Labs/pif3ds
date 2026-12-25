# frozen_string_literal: true

require "ripper"
require_relative "bytecode"
require_relative "natives"
require_relative "audio_export"

module PIF
  # Translates the inline Ruby of event scripts (Script commands, script
  # conditions, "s:" switches) into event bytecode. Only a small, literal
  # subset of Ruby is understood: calls listed in Natives, switch and variable
  # access, arithmetic, comparisons, boolean logic and if/elsif/else. Anything
  # else raises Untranslatable, and the caller records it in the coverage report.
  class ScriptCompiler
    class Untranslatable < StandardError; end

    SYMBOL_MODULES = %w[PBItems PBSpecies PBTrainers PBMoves PBTypes PBAbilities Input].freeze
    BINOPS = { :== => :EQ, :!= => :NE, :< => :LT, :<= => :LE, :> => :GT, :>= => :GE,
               :+ => :ADD, :- => :SUB, :* => :MUL, :/ => :DIV, :% => :MOD }.freeze

    # Local variables live in the top game variables, which the game itself
    # does not use (scripts run one at a time, so they never overlap).
    LOCAL_BASE = 4064
    MAX_LOCALS = 32

    # constant: ->(name) { literal value or raise } for script constants like VAR_FOSSIL.
    def initialize(asm, constant: nil)
      @asm = asm
      @constant = constant
      @locals = {}
    end

    def self.parse(src)
      sexp = Ripper.sexp(src)
      raise Untranslatable, "syntax error" unless sexp
      sexp[1]
    end

    # Scripts the compiler can't follow as written, rewritten into ones it
    # can: src/convert/rewrites.inc, shared with the C++ compiler.
    REWRITES = File.read(File.expand_path("../../../../src/convert/rewrites.inc", __dir__), encoding: "UTF-8")
                   .scan(/^PIF_REWRITE\((\w), R"~\((.*?)\)~", R"~\((.*?)\)~", R"~\((.*?)\)~"\)$/).map do |mode, needle, pattern, rep|
      [mode, needle, Regexp.new(mode == "W" ? "\\A(?:#{pattern})\\z" : pattern), rep]
    end.freeze

    def self.expand(rep, m)
      rep.gsub(/\$\{(\d)(?::([^}]*))?\}/) { m[$1.to_i] || $2.to_s }
    end

    # The party pickers take a block that says which Pokémon qualify. It
    # becomes a string of tests joined by ";" (see World::mon_matches).
    def self.choose_filter(flat)
      m = /\A(?:Kernel\.)?(pbChoosePokemon|PokemonSelection\.choose)\((.*?), ?proc ?\{ ?\| ?(\w+) ?\| ?(.*?) ?\} ?\)\z/.match(flat)
      return nil unless m
      v = m[3]
      tests = { "T" => /\A#{v}\.hasType\?\([:"](\w+)"?\)\z/, "L" => /\A#{v}\.level ?>= ?(\d+)\z/,
                "S" => /\A#{v}\.species ?== ?(?:PBSpecies::|:)(\w+)\z/, "M" => /\A#{v}\.knowsMove\?\(:(\w+)\)\z/,
                "P" => /\A#{v}\.personalID == pbGet\((\d+)\)\z/,
                "C" => /\AGameData::Species\.get\(#{v}\.dexNum\)\.catch_rate ?<= ?(\d+)\z/,
                "E" => /\A\(pbGetEvolvedFormData\(#{v}\.species\)\.length == 0 \|\| pbGetEvolvedFormData\(#{v}\.species\) == nil\)()\z/ }
      body = m[4].sub(/\A!#{v}\.egg\? (?=#{v}\.)/, "") # two statements: only the last one counts
      filter = body.split("&&", -1).map(&:strip).filter_map do |clause|
        next if /\A(?:!#{v}\.egg\?|!\(#{v}\.isShadow\? rescue false\)|!#{v}\.isShadow\?)\z/.match?(clause)
        tag, re = tests.find { |_, t| t.match?(clause) }
        return nil unless tag
        tag + re.match(clause)[1]
      end
      "#{m[1]}(#{m[2]}, \"#{filter.join(';')}\")"
    end

    def self.rewrite(src)
      src = src.dup.force_encoding("UTF-8")
      flat = src.gsub(/\s+/, " ").strip
      picked = choose_filter(flat)
      return picked if picked
      whole = false
      REWRITES.each do |mode, needle, re, rep|
        if mode == "W"
          next if whole || !flat.include?(needle)
          m = re.match(flat) or next
          src = expand(rep, m).tr("~", "\n")
          whole = true
        elsif src.include?(needle)
          src = src.gsub(re) { expand(rep, Regexp.last_match) }
        end
      end
      src
    end

    # Statements; leaves nothing on the stack.
    def statements(src)
      stmts(self.class.parse(self.class.rewrite(src)))
    end

    # One value on the stack (the last statement's value).
    def expression(src)
      list = self.class.parse(self.class.rewrite(src)).reject { |s| s[0] == :void_stmt }
      raise Untranslatable, "empty condition" if list.empty?
      list[0...-1].each { |s| stmt(s) }
      expr(list[-1])
    end

    private

    def a = @asm

    def stmts(list)
      list.each { |s| stmt(s) }
    end

    def stmt(n)
      case n[0]
      when :void_stmt then nil
      when :assign then assign(n[1], n[2])
      when :opassign then opassign(n)
      when :if, :unless then if_stmt(n)
      when :if_mod, :unless_mod then if_mod(n)
      when :method_add_arg, :fcall, :vcall, :call, :command, :command_call
        if (sv = setter_call(n))
          sv
        else
          expr(n)
          a.op(:POP)
        end
      else
        expr(n)
        a.op(:POP)
      end
    end

    # pbSet(n, v) as a statement.
    def setter_call(n)
      name, args = call_parts(n)
      return nil unless name == "pbSet" && args.size == 2
      id = var_index(args[0])
      expr(args[1])
      a.op(:SET_VAR, "v", id)
      true
    end

    def assign(target, value)
      case target[0]
      when :aref_field
        recv = gvar(target[1])
        idx = arg_list(target[2])
        if %w[$game_switches $game_variables].include?(recv) && idx.size == 1
          id = int_literal(idx[0])
          expr(value)
          a.op(recv == "$game_switches" ? :SET_SW : :SET_VAR, "v", id)
          return
        end
        if target[1][0] == :call
          name = "#{path(target[1])}[]="
          call_native(name, idx + [value], [])
          a.op(:POP)
          return
        end
      when :var_field
        tok = target[1]
        if tok[0] == :@ident
          expr(value)
          a.op(:SET_VAR, "v", local(tok[1], create: true))
          return
        end
      when :field
        name = "#{path(target[1])}.#{target[3][1]}="
        call_native(name, [value], [])
        a.op(:POP)
        return
      end
      raise Untranslatable, "assignment to #{target[0]}"
    end

    def opassign(n)
      target, op, value = n[1], n[2][1], n[3]
      raise Untranslatable, "opassign" unless target[0] == :aref_field && gvar(target[1]) == "$game_variables"
      id = int_literal(arg_list(target[2])[0])
      binop = BINOPS[op.delete_suffix("=").to_sym] or raise Untranslatable, "op #{op}"
      a.op(:GET_VAR, "v", id)
      expr(value)
      a.op(binop)
      a.op(:SET_VAR, "v", id)
    end

    def if_stmt(n)
      done = a.label
      branch = n
      loop do
        cond, body, rest = branch[1], branch[2], branch[3]
        skip = a.label
        expr(cond)
        a.op(:NOT) if branch[0] == :unless
        a.jump(:JF, skip)
        stmts(body)
        a.jump(:JMP, done)
        a.place(skip)
        break unless rest
        if rest[0] == :else
          stmts(rest[1])
          break
        end
        branch = rest # :elsif
      end
      a.place(done)
    end

    def if_mod(n)
      skip = a.label
      expr(n[1])
      a.op(:NOT) if n[0] == :unless_mod
      a.jump(:JF, skip)
      stmt(n[2])
      a.place(skip)
    end

    def expr(n)
      case n[0]
      when :@int then a.push_int(Integer(n[1].delete("_")))
      when :string_literal then a.op(:PUSH_STR).str(string_literal(n))
      when :symbol_literal, :dyna_symbol then symbol(symbol_name(n))
      when :var_ref then var_ref(n[1])
      when :const_path_ref then a.push_int(Bytecode.symbol_hash(const_symbol(n)))
      when :paren then paren(n)
      when :binary then binary(n)
      when :unary then unary(n)
      when :aref then aref(n)
      when :ifop then ifop(n)
      when :method_add_arg, :fcall, :vcall, :call, :command, :command_call then call(n)
      when :array then symbol_array(n)
      else raise Untranslatable, "#{n[0]} expression"
      end
    end

    def paren(n)
      inner = n[1]
      inner = inner.reject { |s| s[0] == :void_stmt } if inner.is_a?(Array) && inner[0].is_a?(Array)
      inner = inner[-1] if inner.is_a?(Array) && inner[0].is_a?(Array)
      expr(inner)
    end

    def var_ref(tok)
      case tok[0]
      when :@kw
        case tok[1]
        when "true" then a.op(:PUSH_BOOL, "C", 1)
        when "false", "nil" then a.op(:PUSH_BOOL, "C", 0)
        else raise Untranslatable, "keyword #{tok[1]}"
        end
      when :@ivar
        raise Untranslatable, "ivar #{tok[1]}" unless tok[1] == "@event_id"
        a.op(:GET_EVENT_ID)
      when :@const then constant(tok[1])
      when :@ident then a.op(:GET_VAR, "v", local(tok[1]))
      else raise Untranslatable, "#{tok[0]} #{tok[1]}"
      end
    end

    def constant(name)
      raise Untranslatable, "constant #{name}" unless @constant
      v = begin
        @constant.call(name)
      rescue StandardError
        raise Untranslatable, "constant #{name}"
      end
      case v
      when Integer then a.push_int(v)
      when String then a.op(:PUSH_STR).str(v)
      when Symbol then symbol(v)
      when true, false then a.op(:PUSH_BOOL, "C", v ? 1 : 0)
      when Array
        # A symbol table (GYM_TYPES_CLASSIC) becomes "A,B,C", like symbol_array.
        raise Untranslatable, "constant #{name}" unless v.all? { |e| e.is_a?(Symbol) }
        a.op(:PUSH_STR).str(v.join(","))
      else raise Untranslatable, "constant #{name}"
      end
    end

    def binary(n)
      l, op, r = n[1], n[2], n[3]
      case op
      when :"&&", :and
        done = a.label
        expr(l)
        a.jump(:JF_KEEP, done)
        expr(r)
        a.place(done)
      when :"||", :or
        done = a.label
        expr(l)
        a.jump(:JT_KEEP, done)
        expr(r)
        a.place(done)
      else
        code = BINOPS[op] or raise Untranslatable, "operator #{op}"
        expr(l)
        expr(r)
        a.op(code)
      end
    end

    def unary(n)
      expr(n[2])
      case n[1]
      when :!, :not then a.op(:NOT)
      when :-@ then a.op(:NEG)
      else raise Untranslatable, "unary #{n[1]}"
      end
    end

    def ifop(n)
      other = a.label
      done = a.label
      expr(n[1])
      a.jump(:JF, other)
      expr(n[2])
      a.jump(:JMP, done)
      a.place(other)
      expr(n[3])
      a.place(done)
    end

    def aref(n)
      recv = gvar(n[1])
      idx = arg_list(n[2])
      raise Untranslatable, "index of #{recv || n[1][0]}" unless idx.size == 1
      case recv
      when "$game_switches" then a.op(:GET_SW, "v", int_literal(idx[0]))
      when "$game_variables" then a.op(:GET_VAR, "v", int_literal(idx[0]))
      else raise Untranslatable, "index of #{recv || n[1][0]}"
      end
    end

    def call(n)
      name, args, recv_args = call_parts(n)
      case name
      when "pbGet"
        raise Untranslatable, "pbGet arity" unless args.size == 1
        return a.op(:GET_VAR, "v", var_index(args[0]))
      when "pbSet"
        raise Untranslatable, "pbSet as a value"
      when "_I", "_INTL"
        raise Untranslatable, "#{name} with arguments" unless args.size == 1
        return expr(args[0])
      when "get_character"
        raise Untranslatable, "get_character arity" unless args.size == 1
        return expr(args[0])
      end
      # pbToneChangeAll(Tone.new(r, g, b, gray), frames)
      if name == "pbToneChangeAll" && args.size == 2 && tone_new?(args[0])
        args = arg_list(args[0][2]) + [args[1]]
      end
      call_native(name, args, recv_args)
    end

    def tone_new?(n)
      n[0] == :method_add_arg && n[1][0] == :call && path(n[1][1]) == "Tone" && n[1][3][1] == "new"
    end

    # Script calls whose literal first argument names a sound for audio.pak.
    AUDIO_NATIVES = { "pbBGMPlay" => :bgm, "pbMEPlay" => :me, "pbSEPlay" => :se, "pbBGSPlay" => :bgs,
                      "$PokemonGlobal.nextBattleBGM=" => :bgm }.freeze

    def call_native(name, args, recv_args)
      all = recv_args + args
      id = Natives.id(name) or raise Untranslatable, "call #{name}"
      min, max = Natives::TABLE[name]
      raise Untranslatable, "#{name} takes #{min}..#{max} arguments" unless all.size.between?(min, max)
      if (cat = AUDIO_NATIVES[name]) && all[0] && all[0][0] == :string_literal
        AudioRefs.note(cat, string_literal(all[0]))
      end
      all.each { |x| expr(x) }
      a.op(:CALL, "vC", id, all.size)
    end

    # Splits a call node into [canonical name, args, receiver args].
    def call_parts(n)
      case n[0]
      when :vcall, :fcall then [strip_kernel(n[1][1]), [], []]
      when :command then [strip_kernel(n[1][1]), arg_list(n[2]), []]
      when :method_add_arg
        name, _, recv_args = call_parts(n[1])
        [name, arg_list(n[2]), recv_args]
      when :call, :command_call
        meth = n[3] == :call ? "call" : n[3][1]
        args = n[0] == :command_call ? arg_list(n[4]) : []
        recv = n[1]
        if (p = path_or_nil(recv))
          [strip_kernel("#{p}.#{meth}"), args, path_args(recv)]
        else
          [".#{meth}", args, [recv]]
        end
      else raise Untranslatable, "call #{n[0]}"
      end
    end

    def strip_kernel(name) = name.sub(/\AKernel\./, "")

    # Receiver chains with a fixed spelling: $gvar, Const, Const::Const,
    # get_character(n) and pbGetTimeNow; arguments are collected by path_args.
    def path_or_nil(n)
      path(n)
    rescue Untranslatable
      nil
    end

    def path(n)
      case n[0]
      when :var_ref
        tok = n[1]
        return tok[1] if %i[@gvar @const].include?(tok[0])
      when :const_path_ref then return "#{path(n[1])}::#{n[2][1]}"
      when :vcall, :fcall then return n[1][1]
      when :method_add_arg
        inner = path(n[1])
        return "#{inner}()" if inner == "get_character"
        return inner if arg_list(n[2]).empty?
      when :call
        return "#{path(n[1])}.#{n[3][1]}" if n[3] != :call
      end
      raise Untranslatable, "receiver #{n[0]}"
    end

    def path_args(n)
      case n[0]
      when :method_add_arg then path_args(n[1]) + arg_list(n[2])
      when :call then path_args(n[1])
      else []
      end
    end

    def arg_list(n)
      return [] if n.nil? || n == false
      n = n[1] if n[0] == :arg_paren
      return [] if n.nil?
      if n[0] == :args_add_block
        raise Untranslatable, "block argument" if n[2]
        n = n[1]
      end
      raise Untranslatable, "splat or block arguments" if n.is_a?(Array) && n[0].is_a?(Symbol)
      n.each { |x| raise Untranslatable, "#{x[0]} argument" if %i[bare_assoc_hash args_add_star].include?(x[0]) }
      n
    end

    def local(name, create: false)
      return @locals[name] if @locals.key?(name)
      raise Untranslatable, "unknown local #{name}" unless create
      raise Untranslatable, "too many locals" if @locals.size >= MAX_LOCALS
      @locals[name] = LOCAL_BASE + @locals.size
    end

    def gvar(n)
      n[0] == :var_ref && n[1][0] == :@gvar ? n[1][1] : nil
    end

    def int_literal(n)
      return Integer(n[1].delete("_")) if n[0] == :@int
      if n[0] == :var_ref && n[1][0] == :@const && @constant
        v = (@constant.call(n[1][1]) rescue nil)
        return v if v.is_a?(Integer)
      end
      raise Untranslatable, "non-literal index"
    end

    def var_index(n) = int_literal(n)

    def string_literal(n)
      parts = n[1]
      raise Untranslatable, "string" unless parts[0] == :string_content
      parts[1..].map do |p|
        raise Untranslatable, "string interpolation" unless p[0] == :@tstring_content
        unescape(p[1])
      end.join
    end

    # Ripper hands back the source text of double-quoted strings; undo the
    # escapes the game's scripts use ("\\PN" is the two characters \PN).
    def unescape(s)
      s.gsub(/\\(.)/m) { |m| { "n" => "\n", "t" => "\t", "\\" => "\\", "\"" => "\"", "'" => "'" }[$1] || m }
    end

    # :B<body>H<head> names a fusion. Essentials accepts the fusion's dex
    # number (body * NB_POKEMON + head) anywhere it takes a species, so push
    # that; the runtime cannot invert a symbol hash. Other symbols: hash.
    def symbol(name)
      if (m = /\AB(\d+)H(\d+)\z/.match(name.to_s)) && @constant
        nb = @constant.call("NB_POKEMON") rescue nil
        return a.push_int((m[1].to_i * nb) + m[2].to_i) if nb.is_a?(Integer)
      end
      a.push_int(Bytecode.symbol_hash(name))
    end

    # An array of symbols (a Mart's stock) becomes one string, "A,B,C"; the
    # natives that take such lists split it. Other arrays stay untranslatable.
    def symbol_array(n)
      items = n[1] || []
      items = items[1] if items[0] == :args_add_star
      names = items.map do |e|
        raise Untranslatable, "array expression" unless e.is_a?(Array) && %i[symbol_literal dyna_symbol].include?(e[0])
        symbol_name(e)
      end
      a.op(:PUSH_STR).str(names.join(","))
    end

    def symbol_name(n)
      if n[0] == :symbol_literal
        s = n[1]
        s = s[1] if s[0] == :symbol
        return s[1]
      end
      string_literal([:string_literal, n[1]])
    end

    def const_symbol(n)
      parent = path(n[1])
      raise Untranslatable, "constant #{parent}::#{n[2][1]}" unless SYMBOL_MODULES.include?(parent)
      n[2][1]
    end
  end
end
