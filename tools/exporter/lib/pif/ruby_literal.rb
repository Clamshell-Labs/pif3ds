# frozen_string_literal: true

require "ripper"

module PIF
  # Extracts *literal* data (integers, strings, symbols, booleans, nil, arrays,
  # hashes) from Ruby source without executing it. Used to read tables the game
  # defines in its scripts (autotile patterns, terrain tags) from the user's own
  # copy, so the exporter never hard-codes or redistributes them.
  module RubyLiteral
    class NotLiteral < StandardError; end

    module_function

    # Value of `NAME = <literal>` (first match) in +source+.
    def constant(source, name)
      walk(Ripper.sexp(source)) do |node|
        next unless node.is_a?(Array) && node[0] == :assign
        target = node[1]
        next unless target.is_a?(Array) && target[0] == :var_field && target[1][1] == name
        return value(node[2])
      end
      raise NotLiteral, "constant #{name} not found"
    end

    # Literal first arguments of every call to `<receiver>.<method>(...)`.
    # receiver_path e.g. ["GameData", "TerrainTag"]. With lenient: true, hash
    # values that are not literal (procs, formulas) are left out instead of
    # failing the whole call.
    def call_args(source, receiver_path, method, lenient: false)
      out = []
      walk(Ripper.sexp(source)) do |node|
        next unless node.is_a?(Array) && node[0] == :method_add_arg
        call = node[1]
        next unless call.is_a?(Array) && call[0] == :call && call[3].is_a?(Array) && call[3][1] == method
        next unless const_path(call[1]) == receiver_path
        args = node[2]
        args = args[1] if args.is_a?(Array) && args[0] == :arg_paren
        list = args.is_a?(Array) && args[0] == :args_add_block ? args[1] : args
        out << value(list[0], lenient)
      end
      out
    end

    def const_path(node)
      case node && node[0]
      when :var_ref then [node[1][1]]
      when :const_path_ref then const_path(node[1]) + [node[2][1]]
      when :top_const_ref then [node[1][1]]
      end
    end

    def walk(node, &blk)
      return unless node.is_a?(Array)
      yield node
      node.each { |child| walk(child, &blk) }
    end

    def value(node, lenient = false)
      case node[0]
      when :@int then Integer(node[1].delete("_"), 0)
      when :unary
        raise NotLiteral, node.inspect unless node[1] == :-@
        -value(node[2])
      when :array
        node[1].nil? ? [] : node[1].map { |n| value(n, lenient) }
      when :hash
        assoc = node[1].nil? ? [] : node[1][1]
        assoc.each_with_object({}) do |(_, k, v), h|
          h[key(k)] = value(v, lenient)
        rescue NotLiteral
          raise unless lenient
        end
      when :bare_assoc_hash
        node[1].each_with_object({}) { |(_, k, v), h| h[key(k)] = value(v) }
      when :symbol_literal then node[1][1][1].to_sym
      when :dyna_symbol then string(node[1]).to_sym
      when :string_literal then string(node[1])
      when :var_ref
        case node[1][1]
        when "true" then true
        when "false" then false
        when "nil" then nil
        else raise NotLiteral, node.inspect
        end
      when :paren then value(node[1][0], lenient)
      when :method_add_arg
        # _INTL("text") is the game's translation hook: identity here.
        fn = node[1]
        raise NotLiteral, "call" unless fn[0] == :fcall && %w[_INTL _I].include?(fn[1][1])
        args = node[2]
        args = args[1] if args.is_a?(Array) && args[0] == :arg_paren
        value(args[1][0], lenient)
      else raise NotLiteral, node[0].to_s
      end
    end

    def key(node)
      return node[1].chomp(":").to_sym if node[0] == :@label
      value(node)
    end

    def string(content)
      parts = content[0] == :string_content ? content[1..] : content
      parts.map do |p|
        raise NotLiteral, "interpolated string" unless p[0] == :@tstring_content
        p[1]
      end.join
    end
  end
end
