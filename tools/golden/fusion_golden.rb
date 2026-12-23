#!/usr/bin/env ruby
# frozen_string_literal: true

# Golden vectors for fusion composition, computed by the game's OWN Ruby code
# (GameData::FusedSpecies from 048_Fusion/FusedSpecies.rb, Pokemon#calcHP,
# #calcStat and #reset_moves from 014_Pokemon/001_Pokemon.rb), loaded from the
# user's game folder under minimal stubs. tools/golden/golden_main.cpp prints
# the same lines from the C++ runtime; `make golden` diffs the two.
#
#   ruby tools/golden/fusion_golden.rb --game DIR --data build/packs/data.pak --out build/golden/fusion_ruby.txt
#
# The species list is read from data.pak (SPEC) so both sides cover the same
# pairs. Output stays in build/ (it is derived from game data).
require "optparse"
require "fileutils"
require "ripper"
$LOAD_PATH.unshift(File.join(__dir__, "..", "exporter", "lib"))
require "pif/rmxp"
require "pif/bytecode"
require "pif/ruby_literal"

opts = {}
OptionParser.new do |o|
  o.on("--game DIR") { |v| opts[:game] = v }
  o.on("--data FILE") { |v| opts[:data] = v }
  o.on("--out FILE") { |v| opts[:out] = v }
  o.on("--limit N", Integer, "only the first N species (quick runs)") { |v| opts[:limit] = v }
end.parse!
abort("usage: fusion_golden.rb --game DIR --data data.pak --out FILE") unless opts[:game] && opts[:data] && opts[:out]
SCRIPTS = File.join(opts[:game], "Data", "Scripts")

# ---- stubs the upstream code needs ------------------------------------------
def _INTL(fmt, *args)
  s = fmt.dup
  args.each_with_index { |a, i| s = s.gsub("{#{i + 1}}", a.to_s) }
  s
end

# 6.9 picks fused-name tables by language.
def getCurrentLanguage = :ENGLISH

module GameData
  class Stat
    MAIN = %i[HP ATTACK DEFENSE SPECIAL_ATTACK SPECIAL_DEFENSE SPEED].freeze
    Entry = Struct.new(:id)
    def self.each_main(&blk) = MAIN.each { |s| blk.call(Entry.new(s)) }
  end

  class Species
    attr_reader :id, :id_number, :species, :form, :real_name, :type1, :type2, :base_stats, :evs,
                :base_exp, :growth_rate, :gender_ratio, :catch_rate, :happiness, :moves, :tutor_moves,
                :egg_moves, :abilities, :hidden_abilities, :wild_item_common, :wild_item_uncommon,
                :wild_item_rare, :egg_groups, :hatch_steps, :evolutions, :height, :weight, :color,
                :shape, :back_sprite_x, :back_sprite_y, :front_sprite_x, :front_sprite_y,
                :front_sprite_altitude, :shadow_x, :shadow_size, :real_category

    # 6.9 keeps dex entries outside species.dat (nil here); fused dex text isn't compared.
    def real_pokedex_entry = @real_pokedex_entry || ""

    def category = @real_category
    def self.data = $species_dat
    def self.get(id)
      return $by_number.fetch(id) if id.is_a?(Integer)
      $species_dat.fetch(id)
    end
  end
end

# Upstream moves script files between folders across versions (6.4: 048_Fusion/,
# 6.9: 052_InfiniteFusion/Fusion/Data/), so fall back to a unique basename match.
def source_file(rel)
  path = File.join(SCRIPTS, rel)
  unless File.file?(path)
    hits = Dir[File.join(SCRIPTS, "**", File.basename(rel))]
    abort("#{rel}: found #{hits.size} candidates in #{SCRIPTS}") unless hits.size == 1
    path = hits.first
  end
  File.read(path, encoding: "UTF-8")
end

# A `def name ... end` block copied verbatim from upstream source.
def upstream_method(rel, name)
  lines = source_file(rel).lines
  start = lines.index { |l| l =~ /^\s*def #{name}\b/ } or abort("#{name} not found in #{rel}")
  indent = lines[start][/^\s*/]
  stop = (start + 1...lines.size).find { |i| lines[i] =~ /^#{indent}end\b/ }
  lines[start..stop].join
end

$species_dat = PIF::RMXP.load(File.join(opts[:game], "Data", "species.dat"))
$by_number = $species_dat.values.uniq(&:id).to_h { |s| [s.id_number, s] }
types = PIF::RMXP.load(File.join(opts[:game], "Data", "types.dat"))
NB_POKEMON = PIF::RubyLiteral.constant(source_file("001_Settings.rb"), "NB_POKEMON")
eval(source_file("048_Fusion/SplitNames.rb"), TOPLEVEL_BINDING, "SplitNames.rb") # literal tables
eval(source_file("048_Fusion/FusedSpecies.rb"), TOPLEVEL_BINDING, "FusedSpecies.rb")
# Dex text isn't compared, and 6.9 builds it from data this stub lacks.
GameData::FusedSpecies.class_eval { def calculate_dex_entry = "" }

class Pokemon
  Move = Struct.new(:id)
end

class GoldenMon
  MAX_MOVES = 4
  attr_accessor :level, :species_data

  def getMoveList = species_data.moves
end
%w[calcHP calcStat reset_moves].each do |m|
  GoldenMon.class_eval(upstream_method("014_Pokemon/001_Pokemon.rb", m), "001_Pokemon.rb")
end
# 6.9 records learned moves from reset_moves (bookkeeping only, no effect on the moveset).
if source_file("014_Pokemon/001_Pokemon.rb") =~ /^\s*def add_learned_move\b/
  GoldenMon.class_eval(upstream_method("014_Pokemon/001_Pokemon.rb", "add_learned_move"), "001_Pokemon.rb")
end
GoldenMon.class_eval { def initialize = (@moves = []) }
GoldenMon.class_eval { attr_reader :moves }

natures = Dir[File.join(SCRIPTS, "**", "*.rb")].flat_map do |f|
  src = File.read(f, encoding: "UTF-8")
  src.include?("GameData::Nature.register") ? PIF::RubyLiteral.call_args(src, %w[GameData Nature], "register", lenient: true) : []
end.sort_by { |n| n[:id_number] }

# ---- species list from data.pak ---------------------------------------------
pak = File.binread(opts[:data])
_magic, _ver, _kind, count, toc_off = pak.unpack("a4vvVV")
spec_off = count.times.map { |i| pak.byteslice(toc_off + (i * 16), 16).unpack("a4VVV") }.find { |r| r[0] == "SPEC" }&.at(1)
abort("data.pak has no SPEC record") unless spec_off
n_spec = pak.byteslice(spec_off, 2).unpack1("v")
scope = n_spec.times.map { |i| pak.byteslice(spec_off + 4 + (i * 84), 2).unpack1("v") }
scope = scope.first(opts[:limit]) if opts[:limit]

h = ->(sym) { sym.nil? ? 0 : PIF::Bytecode.symbol_hash(sym) & 0xFFFFFFFF }
tnum = ->(sym) { types.fetch(sym).instance_variable_get(:@id_number) }
in_scope = scope.to_h { |n| [n, true] }

def evo_target_number(sym)
  if (m = /\AB(\d+)H(\d+)\z/.match(sym.to_s))
    [m[1].to_i, m[2].to_i]
  else
    [GameData::Species.get(sym).id_number, 0]
  end
end

line = lambda do |body, head, sp|
  stats = GameData::Stat::MAIN
  out = ["#{body} #{head}", sp.id_number.to_s, sp.real_name.to_s,
         "#{tnum.(sp.type1)} #{tnum.(sp.type2 || sp.type1)}",
         stats.map { |s| sp.base_stats[s] }.join(" "),
         stats.map { |s| sp.evs[s] }.join(" "),
         "#{sp.base_exp} #{h.(sp.growth_rate)} #{sp.catch_rate} #{sp.happiness}",
         (0..1).map { |i| h.(sp.abilities[i]) }.join(" "),
         (0..3).map { |i| h.(sp.hidden_abilities[i]) }.join(" "),
         sp.moves.map { |l, m| "#{l}:#{h.(m)}" }.join(" ")]
  evos = sp.evolutions.filter_map do |target, method, param, prevo|
    next if prevo
    b, hd = evo_target_number(target)
    next unless in_scope[b] && (hd.zero? || in_scope[hd])
    p = param.is_a?(Symbol) ? [PIF::Bytecode.symbol_hash(param)].pack("V").unpack1("l<") : param.to_i
    "#{hd.zero? ? b : (b * NB_POKEMON) + hd}:#{h.(method)}:#{p}"
  end
  out << evos.join(" ")
  # Stats and starting moves through the game's own formulas, with inputs
  # derived from the pair so every pair exercises different values.
  mon = GoldenMon.new
  mon.species_data = sp
  lvl = ((body * 7) + (head * 3)) % 100 + 1
  nat = natures[(body + head) % natures.size]
  mod = stats.to_h { |s| [s, 100] }
  (nat[:stat_changes] || []).each { |s, d| mod[s] += d }
  vals = stats.each_with_index.map do |s, i|
    iv = ((body * 7) + (head * 3) + i) % 32
    ev = ((body * 13) + (head * 5) + (i * 41)) % 253
    s == :HP ? mon.calcHP(sp.base_stats[s], lvl, iv, ev) : mon.calcStat(sp.base_stats[s], lvl, iv, ev, mod[s])
  end
  out << "L#{lvl} #{vals.join(' ')}"
  [5, 20, 50].each do |l|
    mon.level = l
    mon.reset_moves
    out << mon.moves.map { |m| h.(m.id) }.join(" ")
  end
  out.join("|")
end

FileUtils.mkdir_p(File.dirname(opts[:out]))
File.open(opts[:out], "w") do |f|
  scope.each do |body|
    f.puts line.call(body, 0, GameData::Species.get(body))
    scope.each do |head|
      f.puts line.call(body, head, GameData::FusedSpecies.new(:"B#{body}H#{head}"))
    end
  end
end
warn "wrote #{opts[:out]}: #{scope.size} species, #{scope.size**2} fusions"
