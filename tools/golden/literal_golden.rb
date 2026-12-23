#!/usr/bin/env ruby
# frozen_string_literal: true

# Dumps what the Ruby exporter reads from the game's scripts without running
# them (RubyLiteral via GameSource): every constant any script assigns, and the
# GameData::<X>.register tables. The C++ converter (pif_convert literals) must
# print the same lines.
#   ruby tools/golden/literal_golden.rb --game DIR > literals_ruby.txt
require "optparse"
$LOAD_PATH.unshift(File.join(__dir__, "..", "exporter", "lib"))
require "pif/game_source"

game_dir = nil
OptionParser.new { |o| o.on("--game DIR") { |v| game_dir = v } }.parse!
abort("--game is required") unless game_dir
game = PIF::GameSource.new(game_dir)

def esc(s) = s.b.gsub("\\", "\\\\\\\\").gsub("\n", "\\n").gsub("\t", "\\t").gsub("\r", "\\r")

def dump(v)
  case v
  when nil then "nil"
  when true then "true"
  when false then "false"
  when Integer then v.to_s
  when String then "\"#{esc(v)}\""
  when Symbol then ":#{esc(v.to_s)}"
  when Array then "[#{v.map { |x| dump(x) }.join(',')}]"
  when Hash then "{#{v.map { |k, x| "#{dump(k)}=>#{dump(x)}" }.join(',')}}"
  else raise "unexpected #{v.class}"
  end
end

names = game.script_sources.flat_map { |s| s.scan(/(?<![\w:.@$])([A-Z][A-Za-z0-9_]*)\s*=(?![=~>])/).flatten }.uniq.sort
names.each do |n|
  v = begin
    dump(game.script_constant(n))
  rescue StandardError
    "!"
  end
  puts "const #{n} #{v}" unless v == "!"
end

tables = game.script_sources.flat_map { |s| s.scan(/GameData::(\w+)\.register/).flatten }.uniq.sort
tables.each do |t|
  lenient = t != "TerrainTag"
  rows = begin
    game.script_sources.flat_map do |src|
      next [] unless src.include?("GameData::#{t}.register")
      PIF::RubyLiteral.call_args(src, ["GameData", t], "register", lenient: lenient)
    end
  rescue PIF::RubyLiteral::NotLiteral
    nil
  end
  if rows.nil?
    puts "table #{t} !"
  else
    rows.each { |r| puts "table #{t} #{dump(r)}" }
  end
end
