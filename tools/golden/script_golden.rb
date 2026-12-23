#!/usr/bin/env ruby
# frozen_string_literal: true

# Every event script in the game (Script commands, script conditions, "s:"
# switches) compiled by the Ruby ScriptCompiler. pif_convert scripts reads the
# same list and must print the same lines.
#   ruby tools/golden/script_golden.rb --game DIR --list scripts.txt > scripts_ruby.txt
require "optparse"
$LOAD_PATH.unshift(File.join(__dir__, "..", "exporter", "lib"))
require "pif/game_source"
require "pif/script_compiler"

game_dir = list_path = nil
OptionParser.new do |o|
  o.on("--game DIR") { |v| game_dir = v }
  o.on("--list FILE", "write the script list here (input for pif_convert scripts)") { |v| list_path = v }
end.parse!
abort("--game and --list are required") unless game_dir && list_path
game = PIF::GameSource.new(game_dir)

scripts = {} # [kind, src] => true, first-seen order
add_list = lambda do |list|
  (list || []).each_with_index do |c, i|
    code = PIF::RMXP.iv(c, :code)
    params = PIF::RMXP.iv(c, :parameters) || []
    if code == 355
      src = params[0].to_s.dup
      j = i + 1
      while j < list.size && PIF::RMXP.iv(list[j], :code) == 655
        src << "\n" << PIF::RMXP.iv(list[j], :parameters)[0].to_s
        j += 1
      end
      scripts[["S", src]] = true
    elsif code == 111 && params[0] == 12
      scripts[["E", params[1].to_s]] = true
    end
  end
end
game.map_infos.keys.sort.each do |id|
  next unless File.file?(game.path(format("Data/Map%03d.rxdata", id)))
  (PIF::RMXP.iv(game.map(id), :events) || {}).each_value do |ev|
    (PIF::RMXP.iv(ev, :pages) || []).each { |pg| add_list.call(PIF::RMXP.iv(pg, :list)) }
  end
end
game.common_events.each { |ce| add_list.call(PIF::RMXP.iv(ce, :list)) if ce }
(PIF::RMXP.iv(game.system, :switches) || []).each do |n|
  scripts[["E", n.to_s[2..]]] = true if n.to_s.start_with?("s:")
end

constant = game.method(:script_constant)
File.open(list_path, "wb") do |f|
  scripts.each_key { |kind, src| f.puts("#{kind} #{src.b.unpack1('H*')}") }
end
scripts.each_key do |kind, src|
  asm = PIF::Bytecode::Assembler.new
  sc = PIF::ScriptCompiler.new(asm, constant: constant)
  out = begin
    kind == "S" ? sc.statements(src) : sc.expression(src)
    asm.finish.unpack1("H*")
  rescue PIF::ScriptCompiler::Untranslatable
    "!"
  end
  puts "#{kind} #{src.b.unpack1('H*')} #{out}"
end
