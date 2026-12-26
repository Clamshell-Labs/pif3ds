#!/usr/bin/env ruby
# frozen_string_literal: true

# Battle oracle: runs the game's OWN battle engine (Data/Scripts, loaded in
# the game's order under small stubs for the graphics layer) on generated
# scenarios and writes what happened: every message and HP change. The C++
# engine replays the same scenarios (tools/golden/battle_main.cpp) and
# `make battle-golden` diffs the two logs.
#
# Both sides share one random number generator (xorshift32, D-037): every
# Kernel#rand call in the battle is replaced by it, so the C++ engine must
# draw random numbers in the same order as upstream to produce the same log.
# Move choices come from a fixed policy instead of the AI or a player.
#
#   ruby tools/golden/battle_golden.rb --game DIR --data build/packs/data.pak \
#        --out build/golden/battle_ruby.txt [--count 200] [--seed 1]
#
# Output stays in build/ (it is derived from game data).
require "optparse"
require "fileutils"

opts = { count: 200, seed: 1 }
OptionParser.new do |o|
  o.on("--game DIR") { |v| opts[:game] = v }
  o.on("--data FILE") { |v| opts[:data] = v }
  o.on("--out FILE") { |v| opts[:out] = v }
  o.on("--count N", Integer) { |v| opts[:count] = v }
  o.on("--seed N", Integer) { |v| opts[:seed] = v }
  o.on("--only N", Integer, "run one scenario (debugging)") { |v| opts[:only] = v }
  o.on("--exp", "the player's side gains EXP, levels and learns moves") { opts[:exp] = true }
  o.on("--encounters", "wild encounter rules instead of battles (tools/golden/encounter_main.cpp)") { opts[:encounters] = true }
  o.on("--weather", "battles start in the overworld's weather, and wild Pokémon flee") { opts[:weather] = true }
  o.on("--catch", "wild battles: the player throws balls from a random Bag and runs") { opts[:catch] = true }
  o.on("--bag", "both sides use items (the foe with --ai): medicine, X items, flutes...") { opts[:bag] = true }
  o.on("--moves LIST", Array, "every Pokémon knows one of these moves (testing new move effects); ALL gives it four of any") { |v| opts[:moves] = v }
  o.on("--abilities LIST", Array, "every Pokémon has one of these abilities (testing new ones); ALL means any the engine has") { |v| opts[:abilities] = v }
  o.on("--species LIST", Array, "every Pokémon is one of these or half of one (testing form changes)") { |v| opts[:species] = v }
  o.on("--items [LIST]", Array, "Pokémon hold items (three in four, any the battle knows, or one of LIST)") { |v| opts[:items] = v || [] }
  o.on("--trainers", "the exported trainers' parties (GameData::Trainer#to_trainer) instead of battles") { opts[:trainers] = true }
  o.on("--hard", "with --trainers: as on hard difficulty") { opts[:hard] = true }
  o.on("--mode MODE", "with --trainers or --encounters: remix or expert") { |v| opts[:mode] = v }
  o.on("--sides", "battles of up to three on a side, with partners and pairs of trainers") { opts[:sides] = true }
  o.on("--ai", "the foe uses the game's AI (trainer types with three skill levels)") { opts[:ai] = true }
end.parse!
abort("usage: battle_golden.rb --game DIR --data data.pak --out FILE") unless opts[:game] && opts[:data] && opts[:out]
%i[game data out].each { |k| opts[k] = File.expand_path(opts[k]) }
GAME = opts[:game]
SCRIPTS = File.join(GAME, "Data", "Scripts")
$VERBOSE = nil

# ---- graphics-layer stubs (the battle engine itself is loaded unchanged) ----
class Stub
  def initialize(*); end
  def method_missing(*) = Stub.new
  def respond_to_missing?(*) = true
  def self.method_missing(*) = Stub.new
end
%w[Bitmap Sprite Viewport Plane Window Tilemap Font Audio Graphics Input Win32API].each do |n|
  Object.const_set(n, Class.new(Stub))
end
Color = Struct.new(:red, :green, :blue, :alpha) do
  def initialize(r = 0, g = 0, b = 0, a = 255) = super
  def set(*) = self
end
Tone = Color
Rect = Struct.new(:x, :y, :width, :height)
class Table; def initialize(*); end; end
module RPG; class Sprite; end; class Cache; end; class Event; end; class MapInfo; end; class Map; end; class AudioFile < Stub; end; end
module System; def self.method_missing(*) = nil; end
def load_data(f) = File.open(File.join(GAME, f.sub(%r{\A/}, "")), "rb") { |io| Marshal.load(io) }
def _INTL(fmt, *args)
  s = fmt.to_s.dup
  args.each_with_index { |a, i| s = s.gsub("{#{i + 1}}", a.to_s) }
  s
end
def _MAPINTL(_map, fmt, *args) = _INTL(fmt, *args)
def echoln(*) = nil
def echo(*) = nil

# ---- load the game's scripts in the game's order -----------------------------
# 6.9 bundles the Hoenn side game; the launcher sets GAME_ID before the scripts run.
module Settings; GAME_ID = :IF_KANTO unless const_defined?(:GAME_ID); end
files = []
walk = lambda do |dir|
  Dir.children(dir).sort.each do |e|
    f = File.join(dir, e)
    if File.directory?(f) then walk.call(f)
    elsif e.end_with?(".rb") then files << f
    end
  end
end
walk.call(SCRIPTS)
files.reject! { |f| f =~ /DownloadedSettings|999_Main|052_Tests/ }
failed = []
files.each do |f|
  eval(File.read(f, encoding: "UTF-8"), TOPLEVEL_BINDING, f)
rescue Exception => e # rubocop:disable Lint/RescueException -- UI scripts need a display; skip them
  failed << "#{f.sub("#{SCRIPTS}/", '')}: #{e.class}: #{e.message[0, 160]}"
end
battle_files_failed = failed.grep(/011_Battle|014_Pokemon|010_Data|048_Fusion/)
abort("battle scripts failed to load:\n#{battle_files_failed.join("\n")}") unless battle_files_failed.empty?

# ---- after-load overrides ----------------------------------------------------
def pbGetLanguage = 2
def pbPrintException(e) = raise(e)
module PBDebug
  def self.logonerr = yield
  def self.log(*) = nil
end
def pbSEPlay(*) = nil  # fleeing plays a sound
def pbGetTimeNow = Time.new(2000, 1, 1, 12, 0, 0)  # evolutions by day; the game's clock needs its graphics
[GameData::Move, GameData::Ability, GameData::Item, GameData::Type, GameData::Species, GameData::TrainerType].each do |k|
  k.class_eval { def name = @real_name.dup.force_encoding(Encoding::UTF_8) }
end

# The shared random number generator (D-037).
module GoldenRng
  @state = 1
  class << self
    attr_accessor :state

    def next_u32
      x = @state
      x ^= (x << 13) & 0xFFFFFFFF
      x ^= x >> 17
      x ^= (x << 5) & 0xFFFFFFFF
      @state = x.zero? ? 0x2545F491 : x
    end
  end
end
# Upstream (001_Technical/002_RubyUtilities.rb) routes every rand call,
# Object#rand included, through Kernel.rand, which draws with Kernel.oldRand
# (rand() with no argument is oldRand(2)). Replacing oldRand puts all of
# them on the shared generator and keeps upstream's argument handling.
class << Kernel
  def oldRand(n = nil)
    raise ArgumentError, "rand(#{n.inspect}) is not supported by the golden RNG" unless n.nil? || n.is_a?(Integer)
    return GoldenRng.next_u32 / 4_294_967_296.0 if n.nil? || n.zero?
    v = GoldenRng.next_u32 % n
    # RNGLOG=1: log every draw with its caller (debugging the C++ port).
    if $golden_log && ENV["RNGLOG"]
      who = caller_locations(1, 6).map(&:label).reject { |l| l =~ /rand|Rand/ }.first
      $golden_log << "[rand #{n} #{v}] #{who}"
    end
    v
  end
end

# Logs messages and HP; picks moves by the fixed policy (D-037).
class GoldenScene < PokeBattle_DebugSceneNoLogging
  attr_reader :log

  def initialize
    super
    @log = []
  end

  def pbDisplayMessage(msg, _brief = false) = @log << msg
  def pbDisplayPausedMessage(msg) = @log << msg
  def pbDisplayConfirmMessage(msg)
    @log << "#{msg} [yes]"
    true
  end
  def pbHPChanged(b, old, _anim = false) = @log << "[hp #{b.index} #{old}->#{b.hp}]"
  def pbHitAndHPLossAnimation(targets) = targets.each { |t| @log << "[hp #{t[0].index} #{t[1]}->#{t[0].hp}]" }
  def pbShowAbilitySplash(b, *) = @log << "[ability #{b.index} #{b.abilityName}]"
  def pbCommandMenu(idx, first) = GoldenPolicy.command(@battle, idx, self, first)
  def pbChooseTarget(idx, target_data, _visible = nil) = GoldenPolicy.target(@battle, idx, target_data)
  attr_accessor :asked_turn

  def asked = @asked ||= {}
  def pbDisplay(msg, *) = ($golden_items && @log << msg)
  def pbItemMenu(idx, _first)
    if (item = GoldenPolicy.item(@battle))
      use = GameData::Item.get(item).battle_use
      t = @battle.turnCount
      party = @battle.pbParty(idx)[0, @battle.pbTeamLengthFromBattlerIndex(idx)]
      target = case use
               when 1, 2, 6, 7 then t % party.length
               when 3, 8 then @battle.battlers[idx].pokemonIndex
               else -1
               end
      move = [2, 7].include?(use) ? t % party[target].moves.length : -1
      return yield(item, use, target, move, self)
    end
    ball = GoldenPolicy.ball
    yield(ball, GameData::Item.get(ball).battle_use, GoldenPolicy.ball_target(@battle), -1, self) if ball
  end

  def pbFightMenu(idx, _mega = false)
    return yield(-3) if @battle.pbCanShift?(idx) && (@battle.turnCount + idx) % 4 == 1
    yield GoldenPolicy.move_index(@battle, idx)
  end

  def pbPartyScreen(idx, _can_cancel = false) = (yield GoldenPolicy.replacement(@battle, idx), self)
  def pbForgetMove(_pkmn, _move) = 0
  def pbEXPBar(*) = nil
  def pbLevelUp(*) = nil
  def method_missing(*) = nil
  def respond_to_missing?(*) = true
end

# Move choice: the first move, counting from (turn + battler index) mod 4,
# that the battle lets the battler choose; Struggle when none.
module GoldenPolicy
  def self.move_index(battle, idx)
    b = battle.battlers[idx]
    n = b.moves.length
    n.times do |k|
      i = (battle.turnCount + idx + k) % n
      return i if battle.pbCanChooseMove?(idx, i, false)
    end
    -1
  end

  # --catch, wild battles only: run every 7th round, throw a ball on every
  # third round or once the foe is at half HP or less, else fight. Asked a
  # second time in a round (the action was refused), fight.
  # --sides: a Pokémon changes with another every sixth round, and the second
  # one goes back to the first one's choice every fifth.
  def self.command(battle, idx, scene, first)
    unless battle.singleBattle?
      t = battle.turnCount
      unless scene.asked[[t, idx]]
        scene.asked[[t, idx]] = true
        return -1 if !first && t % 5 == 3
        new = replacement(battle, idx)
        return 2 if (t + idx) % 6 == 4 && new >= 0 && battle.pbCanSwitch?(idx, new)
      end
    end
    if $golden_items && idx.zero? && battle.turnCount.odd? && scene.asked_turn != battle.turnCount
      return 0 unless item(battle)
      scene.asked_turn = battle.turnCount
      return 1
    end
    return 0 unless $golden_catch && battle.wildBattle? && idx.zero?
    t = battle.turnCount
    return 0 if scene.asked_turn == t
    foe = battle.battlers[ball_target(battle)]
    if t % 7 == 6
      scene.asked_turn = t
      return 3
    end
    if ball && (t % 3 == 2 || foe.hp * 2 <= foe.totalhp)
      scene.asked_turn = t
      return 1
    end
    0
  end

  # --bag: one of the player's items by the round, if any is left.
  def self.item(battle)
    return unless $golden_items
    item = $golden_items[battle.turnCount / 2 % $golden_items.size]
    item if $PokemonBag.pbQuantity(item).positive?
  end

  def self.ball = $golden_bag&.find { |b| $PokemonBag.pbQuantity(b).positive? }

  # Any foe still standing, by the round: 6.9 lets a ball be thrown with several there.
  def self.ball_target(battle)
    foes = battle.battlers.select { |b| b&.opposes? && !b.fainted? }.map(&:index)
    foes.empty? ? 1 : foes[battle.turnCount % foes.length]
  end

  # A move that picks one target: any it can hit, by the round.
  def self.target(battle, idx, data)
    return idx if data.num_targets != 1 || data.id == :RandomNearFoe
    can = battle.battlers.select { |b| b && !b.fainted? && battle.pbMoveCanTarget?(idx, b.index, data) }.map(&:index)
    can.empty? ? idx : can[(battle.turnCount + idx) % can.length]
  end

  def self.replacement(battle, idx)
    battle.eachInTeamFromBattlerIndex(idx) do |pkmn, i|
      return i if pkmn.able? && !battle.pbFindBattler(i, idx)
    end
    -1
  end
end

# Without --ai the foe follows the fixed policy too.
module GoldenFoePolicy
  def pbDefaultChooseEnemyCommand(idx)
    return super if $golden_ai
    i = GoldenPolicy.move_index(@battle, idx)
    if i.negative?
      @battle.pbAutoChooseMove(idx)
    else
      @battle.pbRegisterMove(idx, i, false)
      b = @battle.battlers[idx]
      @battle.pbRegisterTarget(idx, @battle.singleBattle? ? b.pbDirectOpposing(true).index : GoldenPolicy.target(@battle, idx, b.moves[i].pbTarget(b)))
    end
  end

  def pbDefaultChooseNewEnemy(idx, party)
    return super if $golden_ai
    GoldenPolicy.replacement(@battle, idx)
  end
end
PokeBattle_AI.prepend(GoldenFoePolicy)

# --bag: trainers only use items in internal battles too.
module GoldenFoeItems
  def pbEnemyItemToUse(idx)
    return super unless $golden_items
    old = @battle.internalBattle
    @battle.internalBattle = true
    super
  ensure
    @battle.internalBattle = old if $golden_items
  end
end
PokeBattle_AI.prepend(GoldenFoeItems)

# Battles that stall end in a draw after 100 rounds (the C++ side does the same).
module GoldenTurnLimit
  def pbEndOfRoundPhase
    super
    @decision = 5 if @decision.zero? && @turnCount >= 100
  end
end
PokeBattle_Battle.prepend(GoldenTurnLimit)

# In the PC game a foe's used-up item is taken from the player's Bag if there is
# one like it. The port leaves the Bag alone.
module GoldenFoeBag
  def pbRemoveItem(permanent = true)
    return super if !permanent || pbOwnedByPlayer?
    setInitialItem(nil) if item == initialItem
    super(false)
  end
end
PokeBattle_Battler.prepend(GoldenFoeBag)

# --exp: EXP is only given in internal battles; turn that on just for
# pbGainExp so nothing else (obedience, prize money) changes.
module GoldenExp
  def pbGainExp
    return super unless $golden_exp
    old = @internalBattle
    @internalBattle = true
    super
  ensure
    @internalBattle = old if $golden_exp
  end
end
PokeBattle_Battle.prepend(GoldenExp)

# Both halves of a fusion ready to evolve: the game asks the player; the
# oracle reports both choices instead (head evolved, body evolved).
class Pokemon
  def prompt_evolution_choice(body_evolution, head_evolution)
    b = @species_data.body_pokemon
    hd = @species_data.head_pokemon
    nb = Settings::NB_POKEMON
    id = ->(sym) { GameData::Species.get(sym).id_number }
    ["both", (id.(b) * nb) + id.(head_evolution), (id.(body_evolution) * nb) + id.(hd)]
  end
end

# --catch: the Bag is only open in internal battles; open it for the Bag
# command alone. Caught Pokémon are logged instead of stored (no PC here).
module GoldenCatch
  def pbItemMenu(idx, first)
    return super unless $golden_catch || $golden_items
    old = @internalBattle
    @internalBattle = true
    super
  ensure
    @internalBattle = old if $golden_catch || $golden_items
  end

  def pbRecordAndStoreCaughtPokemon
    return super unless $golden_catch
    @caughtPokemon.each do |p|
      $golden_caught << "caught #{p.species_data.id_number} #{p.level} #{p.hp} #{pbGetBallType(p.poke_ball)} #{p.happiness} " \
                         "#{p.gender} #{p.ability_index} #{p.shiny? || p.glitter ? 1 : 0} " \
                         "#{%i[HP ATTACK DEFENSE SPECIAL_ATTACK SPECIAL_DEFENSE SPEED].map { |s| p.iv[s] }.join('/')}"
    end
    @caughtPokemon.clear
  end
end
PokeBattle_Battle.prepend(GoldenCatch)

# The evolution check as the port sees it: evolutions into species outside
# the exported scope are dropped by the exporter (D-027), so they read as
# "no evolution" (or as the other half's, for a fusion with both ready).
def evo_line(pkmn)
  nb = Settings::NB_POKEMON
  in_scope = ->(id) { id <= nb ? SCOPE.include?(id) : SCOPE.include?((id - 1) / nb) && SCOPE.include?(id - ((id - 1) / nb * nb)) }
  evo = pkmn.check_evolution_on_level_up
  if evo.is_a?(Array)
    head_ok = in_scope.(evo[1])
    body_ok = in_scope.(evo[2])
    return evo.join(" ") if head_ok && body_ok
    return body_ok ? evo[2].to_s : (head_ok ? evo[1].to_s : "0")
  end
  return "0" unless evo
  id = GameData::Species.get(evo).id_number
  in_scope.(id) ? id.to_s : "0"
end

# ---- scenarios ---------------------------------------------------------------
pak = File.binread(opts[:data])
_magic, _ver, _kind, count, toc_off = pak.unpack("a4vvVV")
spec_off = count.times.map { |i| pak.byteslice(toc_off + (i * 16), 16).unpack("a4VVV") }.find { |r| r[0] == "SPEC" }&.at(1)
abort("data.pak has no SPEC record") unless spec_off
# Without the three-way fusions (60000 on), which never fuse further.
SCOPE = pak.byteslice(spec_off, 2).unpack1("v").times.map { |i| pak.byteslice(spec_off + 4 + (i * 84), 2).unpack1("v") }.reject { |n| n >= 60_000 || (573..576).cover?(n) }
# 573 to 576 are left out: the port gives their fusions another half of a name.

# Building a fusion's species data (done many times per battle) draws rand(2)
# three times to pick its wild held items. Those draws are not battle
# mechanics (the port doesn't pick a wild Pokémon's item yet, D-038), so they
# come from a separate generator here instead of the shared one.
GameData::FusedSpecies.class_eval do
  def get_wild_item(body_item, _head_item) = body_item
end

# 6.9's GameData.load opens "Data/..." relative to the game folder.
Dir.chdir(GAME)
GameData::Type.load
GameData::Ability.load
GameData::Move.load
GameData::Item.load
GameData::Species.load
GameData::TrainerType.load

if opts[:moves] == ["ALL"]
  opts[:moves] = GameData::Move::DATA.keys.grep(Symbol) - %i[METRONOME STRUGGLE]
  opts[:move_slots] = 4
end
if opts[:abilities] == ["ALL"]
  # The first group isn't ported (almost all of it on no Pokémon in the game);
  # no Pokémon in the game has the second.
  opts[:abilities] = GameData::Ability::DATA.keys.grep(Symbol) -
                     %i[
    AERILATE AURABREAK BATTLEBOND BEASTBOOST BERSERK COMATOSE CORROSION DARKAURA DEFEATIST
    DELTASTREAM DESOLATELAND ELECTRICSURGE FAIRYAURA FORECAST FULLMETALBODY FURCOAT
    GALVANIZE GRASSPELT GRASSYSURGE HEATPROOF LIQUIDVOICE LONGREACH MEGALAUNCHER
    MISTYSURGE NEUROFORCE NORMALIZE PARENTALBOND POWERCONSTRUCT PRIMORDIALSEA PSYCHICSURGE
    RKSSYSTEM SCHOOLING SHADOWSHIELD SLUSHRUSH STAKEOUT STAMINA SURGESURFER TOUGHCLAWS
    TOXICBOOST TRIAGE WATERBUBBLE ZENMODE
  ] -
                     %i[SYMBIOSIS RECEIVER POWEROFALCHEMY SOULHEART FLOWERVEIL AROMAVEIL VICTORYSTAR BATTERY FLOWERGIFT CHEEKPOUCH]
end
GoldenMap = Struct.new(:map_id) do
  def initialize = super(0)
  def method_missing(*) = nil
  def respond_to_missing?(*) = true
end
def mk(name) = (Object.const_get(name).new rescue Stub.new)

h = ->(sym) { sym.nil? ? 0 : PIF_HASH.call(sym.to_s) }
PIF_HASH = lambda do |s|
  x = 0x811c9dc5
  s.each_byte { |b| x = ((x ^ b) * 0x01000193) & 0xFFFFFFFF }
  x
end
# The balls the port can throw (src/battle/capture.cpp).
BALLS = %i[POKEBALL GREATBALL SAFARIBALL ULTRABALL MASTERBALL NETBALL DIVEBALL NESTBALL REPEATBALL
           TIMERBALL LUXURYBALL PREMIERBALL DUSKBALL HEALBALL QUICKBALL CHERISHBALL FASTBALL LEVELBALL
           HEAVYBALL LOVEBALL FRIENDBALL SPORTBALL GENDERBALL TRADEBALL ABILITYBALL VIRUSBALL SHINYBALL
           PERFECTBALL].freeze
# --bag: the items of src/battle/battle_items.cpp that the game has.
if opts[:bag]
  BAG = File.read(File.join(__dir__, "../../src/battle/battle_items.cpp"), encoding: "UTF-8").scan(/^    \{"([A-Z0-9]+)"_h, Kind/)
            .flatten.map(&:to_sym).select { |i| GameData::Item.exists?(i) }
end
STATS = %i[HP ATTACK DEFENSE SPECIAL_ATTACK SPECIAL_DEFENSE SPEED].freeze

def mon_line(side, pkmn, h)
  id = pkmn.species_data.id_number
  ["mon #{side} #{id} #{pkmn.level} #{h.(pkmn.nature_id)} #{h.(pkmn.ability_id)} #{pkmn.gender} #{pkmn.personalID}",
   "#{pkmn.hp} #{pkmn.exp} #{pkmn.happiness}",
   STATS.map { |s| pkmn.iv[s] }.join(" "), STATS.map { |s| pkmn.ev[s] }.join(" "),
   STATS.map { |s| s == :HP ? pkmn.totalhp : pkmn.send({ ATTACK: :attack, DEFENSE: :defense, SPECIAL_ATTACK: :spatk, SPECIAL_DEFENSE: :spdef, SPEED: :speed }[s]) }.join(" "),
   "#{pkmn.moves.length} " + pkmn.moves.map { |m| "#{h.(m.id)} #{m.pp}" }.join(" "),
   *(pkmn.item_id ? [h.(pkmn.item_id)] : [])].join(" | ")
end

# --items: every item with an effect of its own in battle, but Poké Balls: upstream takes
# another of a used up item from the player's Bag even when it was the foe's
# (Battler::remove_item only does that for the player's), and --catch puts
# balls in the Bag.
HELD = if opts[:items]
         names = opts[:items].map(&:to_sym)
         if names.empty?
           names = Dir[File.join(SCRIPTS, "011_Battle", "**", "*.rb")]
                   .flat_map { |f| File.readlines(f, encoding: "UTF-8").select { |l| f =~ /BattleHandlers_Items/ || l =~ /(Active|has)Item\?/ } }
                   .flat_map { |l| l.scan(/:([A-Z][A-Z0-9_]+)/).flatten }
                   .uniq.sort.map(&:to_sym)
         end
         names.select { |i| GameData::Item.exists?(i) && !GameData::Item.get(i).is_poke_ball? }
       end
if opts[:items]
  # Incinerate reads the item's name after taking the item: "'s  was
  # incinerated!". The port shows the name.
  PokeBattle_Move_0F5.class_eval do
    def pbEffectWhenDealingDamage(_user, target)
      return if target.damageState.substitute || target.damageState.berryWeakened
      return unless target.item&.is_berry?
      name = target.itemName
      target.pbRemoveItem
      @battle.pbDisplay("#{target.pbThis}'s #{name} was incinerated!")
    end
  end

  # Eviolite: evolutions into species outside the exported scope don't count
  # (the exporter drops them, D-027).
  BattleHandlers::DamageCalcTargetItem.add(:EVIOLITE, proc { |_item, _user, target, _move, mults, _base, _type|
    id = target.pokemon.species_data.id_number
    nb = Settings::NB_POKEMON
    halves = id <= nb ? [id] : [(id - 1) / nb, id - ((id - 1) / nb * nb)]
    evolves = halves.any? do |half|
      GameData::Species.get(half).get_evolutions(true).any? { |evo| SCOPE.include?(GameData::Species.get(evo[0]).id_number) }
    end
    mults[:defense_multiplier] *= 1.5 if evolves
  })
end

# Trainer types for --ai, one per AI band: Lass (skill 16), the rival's
# second type (36, "some skill") and Brock (100, best).
AI_TYPES = %i[LASS RIVAL2 LEADER_Brock].freeze

FileUtils.mkdir_p(File.dirname(opts[:out]))

# --encounters: walk STEPS steps in grass on every map with encounters, for
# several hours and lead Pokémon, through the game's own PokemonEncounters
# and the steps of pbBattleOnStepTaken (which would then start a battle).
if opts[:encounters]
  GameData::EncounterType.load rescue nil
  GameData::Encounter.load
  GameData::EncounterModern.load if opts[:mode] == "remix"
  GameData::TerrainTag.load rescue nil
  enct_off = count.times.map { |i| pak.byteslice(toc_off + (i * 16), 16).unpack("a4VVV") }.find { |r| r[0] == "ENCT" }&.at(1)
  abort("data.pak has no ENCT record") unless enct_off
  maps = pak.byteslice(enct_off, 2).unpack1("v").times.map { |i| pak.byteslice(enct_off + 4 + (8 * i), 2).unpack1("v") }
  grass = GameData::TerrainTag.get(:Grass)
  EncMap = Struct.new(:map_id) do
    def terrain_tag(*) = GameData::TerrainTag.get(:Grass)
    def method_missing(*) = nil
    def respond_to_missing?(*) = true
  end
  EncSystem = Struct.new(:encounter_disabled)
  $golden_hour = 12
  def pbGetTimeNow = Time.new(2000, 1, 1, $golden_hour, 0, 0)
  def darknessEffectOnCurrentMap = false
  leads = [[nil, 10], [:STATIC, 10], [:INTIMIDATE, 12], [:ILLUMINATE, 5], [:HUSTLE, 5], [:STENCH, 30]]
  steps = 400
  gen = Random.new(opts[:seed])
  out = File.open(opts[:out], "w")
  n = 0
  maps.each do |map_id|
    [3, 8, 12, 15, 18, 22].each do |hour|
      leads.each do |ability, lead_level|
        $golden_hour = hour
        $game_switches = mk(:Game_Switches)
        $game_switches[SWITCH_MODERN_MODE] = true if opts[:mode] == "remix"
        $game_variables = mk(:Game_Variables)
        $game_system = EncSystem.new(false)
        $game_map = EncMap.new(map_id)
        $game_player = Stub.new
        $PokemonGlobal = mk(:PokemonGlobalMetadata)
        $PokemonTemp = mk(:PokemonTemp)
        $PokemonMap = mk(:PokemonMapMetadata)
        $Trainer = Player.new("Red", :POKEMONTRAINER_Red)
        GoldenRng.state = 12_345
        lead = Pokemon.new(:PIKACHU, lead_level)
        lead.ability = ability if ability
        $Trainer.party = [lead]
        seed = gen.rand(1 << 31) | 1
        GoldenRng.state = seed
        enc = PokemonEncounters.new
        enc.setup(map_id)
        $PokemonEncounters = enc
        out.puts "enc #{n} #{map_id} #{hour} #{h.(lead.ability_id)} #{lead_level} #{seed}"
        $golden_log = ENV["RNGLOG"] ? [] : nil
        steps.times do |i|
          if $golden_log
            out.puts(*$golden_log) unless $golden_log.empty?
            $golden_log.clear
            out.puts "[step #{i}]"
          end
          next unless enc.encounter_possible_here?
          type = enc.encounter_type
          next unless type
          next unless enc.encounter_triggered?(type, false)
          if respond_to?(:generateWildEncounter, true) # 6.9
            e = generateWildEncounter(type)
            next unless e
          else # 6.4
            e = getEncounter(type)
            if isFusedEncounter
              f = getEncounter(type)
              e[0] = getFusionSpeciesSymbol(e[0], f[0]) if e[0] != f[0]
            end
          end
          next unless enc.allow_encounter?(e, false)
          out.puts "#{i} #{GameData::Species.get(e[0]).id_number} #{e[1]}"
          enc.reset_step_count # pbBattleAnimation, as the battle starts
        end
        out.puts "end"
        n += 1
      end
    end
  end
  out.close
  $stderr.puts "wrote #{opts[:out]}: #{n} walks over #{maps.size} maps"
  exit
end
# --trainers: every trainer in data.pak's TRNR record (or the mode's), built by the game
# (pbLoadTrainer) with the rival's starter placeholder set to Bulbasaur.
if opts[:trainers]
  record = { "remix" => "TRNM", "expert" => "TRNX" }.fetch(opts[:mode], "TRNR")
  trnr_off, trnr_size = count.times.map { |i| pak.byteslice(toc_off + (i * 16), 16).unpack("a4VVV") }.find { |r| r[0] == record }&.values_at(1, 2)
  abort("data.pak has no #{record} record") unless trnr_off
  rec = pak.byteslice(trnr_off, trnr_size)
  cstr = ->(off) { rec.byteslice(off, rec.bytesize - off).unpack1("Z*").force_encoding(Encoding::UTF_8) }
  GameData::Trainer.load
  GameData::TrainerModern.load if opts[:mode] == "remix"
  GameData::TrainerExpert.load if opts[:mode] == "expert"
  types = {}
  GameData::TrainerType.each { |t| types[h.(t.id)] = t.id }
  out = File.open(opts[:out], "w")
  rec.unpack1("v").times do |i|
    type_hash, name_off, _tn, version = rec.byteslice(4 + (32 * i), 14).unpack("VVVv")
    name = cstr.(name_off)
    $game_switches = mk(:Game_Switches)
    $game_switches[666] = true if opts[:hard]  # SWITCH_GAME_DIFFICULTY_HARD
    $game_switches[SWITCH_MODERN_MODE] = true if opts[:mode] == "remix"
    $game_switches[SWITCH_EXPERT_MODE] = true if opts[:mode] == "expert"
    $game_variables = mk(:Game_Variables)
    $game_variables[250] = :BULBASAUR
    $Trainer = Player.new("Red", :POKEMONTRAINER_Red)
    GoldenRng.state = 777 + i
    trainer = pbLoadTrainer(types.fetch(type_hash), name, version)
    out.puts "trainer #{type_hash} #{version} #{trainer.party.size} #{name}"
    trainer.party.each { |p| out.puts mon_line(1, p, h) }
  end
  out.close
  $stderr.puts "wrote #{opts[:out]}"
  exit
end
out = File.open(opts[:out], "w")
gen = Random.new(opts[:seed])
counts = Hash.new(0)
opts[:count].times do |n|
  # Scenario contents come from gen; the battle itself from GoldenRng.
  wild = gen.rand(2).zero?
  sizes = [1 + gen.rand(3), wild ? 1 : 1 + gen.rand(3)]
  if opts[:sides]
    mode = wild ? %w[2v2 1v2 2v2 2v3 1v3 3v3][gen.rand(6)] : %w[2v2 1v2 2v2 2v1 1v3 3v3 2v2 3v2][gen.rand(8)]
    small = mode !~ /3/
    # Ally: a partner; pair: two trainers against the player.
    ally = mode =~ /^2/ && gen.rand(2).zero?
    pair = !wild && small && mode !~ /1$/ && gen.rand(2).zero?
    teams = [ally ? [1 + gen.rand(3), 1 + gen.rand(3)] : [1 + gen.rand(4)],
             if wild then [mode[2].to_i]
             else pair ? [1 + gen.rand(3), 1 + gen.rand(3)] : [2 + gen.rand(3)] end]
    sizes = teams.map(&:sum)
  end
  pick = lambda do
    b = SCOPE[gen.rand(SCOPE.size)]
    hd = gen.rand(3).zero? ? 0 : SCOPE[gen.rand(SCOPE.size)]
    if opts[:species]
      one = GameData::Species.get(opts[:species][gen.rand(opts[:species].size)].to_sym).id_number
      hd.zero? || gen.rand(2).zero? ? b = one : hd = one
    end
    sym = hd.zero? ? GameData::Species.get(b).id : :"B#{b}H#{hd}"
    GoldenRng.state = gen.rand(1 << 31) | 1
    pkmn = Pokemon.new(sym, 2 + gen.rand(24))
    pkmn.form_simple = 0 if %i[PUMPKABOO GOURGEIST].include?(sym)  # their sizes aren't in the packs
    (opts[:move_slots] || 1).times { |i| pkmn.moves[i] = Pokemon::Move.new(opts[:moves][gen.rand(opts[:moves].size)].to_sym) } if opts[:moves]
    pkmn.ability = opts[:abilities][gen.rand(opts[:abilities].size)].to_sym if opts[:abilities]
    pkmn.shiny = false # else it depends on the scenario before (the owner's id), and shinies are easier to catch
    pkmn.item = HELD[gen.rand(HELD.size)] if HELD && gen.rand(4).positive?
    pkmn
  end
  $golden_log = nil
  $game_temp = mk(:Game_Temp)
  $PokemonTemp = mk(:PokemonTemp)
  $PokemonGlobal = mk(:PokemonGlobalMetadata)
  $PokemonSystem = mk(:PokemonSystem)
  $game_switches = mk(:Game_Switches)
  $game_variables = mk(:Game_Variables)
  $PokemonBag = mk(:PokemonBag)
  $game_map = GoldenMap.new
  $game_player = Stub.new
  $Trainer = Player.new("Red", :POKEMONTRAINER_Red)
  parties = sizes.map { |k| Array.new(k) { pick.call } }
  $Trainer.party = teams ? parties[0][0, teams[0][0]] : parties[0]
  # --ai: one trainer type per skill band (basic 16, high 36... see AI_TYPES).
  foe = wild ? nil : NPCTrainer.new("Mimi", opts[:ai] ? AI_TYPES[n % AI_TYPES.size] : :LASS)
  foe&.party = teams ? parties[1][0, teams[1][0]] : parties[1]
  partner = second = nil
  if teams && teams[0][1]
    partner = NPCTrainer.new("Gary", AI_TYPES[(n + 1) % AI_TYPES.size])
    partner.party = parties[0][teams[0][0]..]
  end
  if teams && teams[1][1]
    second = NPCTrainer.new("Ann", AI_TYPES[(n + 2) % AI_TYPES.size])
    second.party = parties[1][teams[1][0]..]
  end
  seed = gen.rand(1 << 31) | 1
  bag = []
  if opts[:catch] && wild
    (1 + gen.rand(2)).times { bag << [BALLS[gen.rand(BALLS.size)], 1 + gen.rand(3)] }
  end
  items = opts[:bag] ? Array.new(4) { BAG[gen.rand(BAG.size)] }.uniq : nil
  foe_items = opts[:bag] && foe && opts[:ai] ? Array.new(1 + gen.rand(4)) { BAG[gen.rand(gen.rand(2) * (BAG.size - 5) + 5)] } : nil
  foe_items = foe_items[0, 1] * 4 if foe_items && gen.rand(3).zero?
  next if opts[:only] && n != opts[:only]  # after every draw from gen, so scenario n is the same
  out.puts "scenario #{n} #{wild ? 'wild' : 'trainer'} #{seed}#{opts[:ai] ? ' ai' : ''}"
  out.puts "trainer #{foe.skill_level}|#{foe.trainer_type_name}|#{foe.full_name}" if foe && opts[:ai]
  if teams
    out.puts "sides #{mode[0]} #{mode[2]} #{partner ? teams[0][0] : 0} #{second ? teams[1][0] : 0}"
    out.puts "partner #{partner.skill_level}|#{partner.trainer_type_name}|#{partner.full_name}" if partner
    out.puts "second #{second.skill_level}|#{second.trainer_type_name}|#{second.full_name}" if second
  end
  parties.each_with_index { |party, side| party.each { |p| out.puts mon_line(side, p, h) } }
  $PokemonStorage = mk(:PokemonStorage)
  $golden_catch = opts[:catch] && wild
  $golden_bag = bag.map(&:first).uniq
  $golden_caught = []
  bag.each { |b, q| $PokemonBag.pbStoreItem(b, q) }
  out.puts "bag " + bag.map { |b, q| "#{h.(b)} #{q}" }.join(" ") unless bag.empty?
  $golden_items = items
  items&.each { |i| $PokemonBag.pbStoreItem(i, 1 + (seed % 2)) }
  out.puts "items " + items.map { |i| "#{h.(i)} #{1 + (seed % 2)}" }.join(" ") if items
  out.puts "foeitems " + foe_items.map { |i| h.(i) }.join(" ") if foe_items
  weather = %i[Sun Rain Sandstorm Hail StrongWinds][seed % 5] if opts[:weather]
  flees = opts[:weather] && wild && seed % 3 == 0
  out.puts "weather #{%i[Sun Rain Sandstorm Hail StrongWinds].index(weather)} #{seed / 7 % 2} #{flees ? 1 : 0}" if weather
  out.puts "begin"
  scene = GoldenScene.new
  $golden_log = scene.log
  battle = PokeBattle_Battle.new(scene, parties[0], parties[1], partner ? [$Trainer, partner] : $Trainer, second ? [foe, second] : foe)
  if teams
    battle.setBattleMode(mode)
    battle.party1starts = partner ? [0, teams[0][0]] : [0]
    battle.party2starts = second ? [0, teams[1][0]] : [0]
  end
  battle.internalBattle = false
  battle.items = second ? [foe_items.dup, foe_items.reverse] : [foe_items.dup] if foe_items
  if weather
    battle.defaultWeather = weather
    battle.wind_side = seed / 7 % 2
    battle.rules["alwaysflee"] = flees
  end
  $golden_exp = opts[:exp]
  $golden_ai = opts[:ai]
  GoldenRng.state = seed
  result = begin
    battle.pbStartBattle
  rescue StandardError => e
    out.puts(*scene.log)
    out.puts "error #{e.class}: #{e.message.lines.first&.strip} @ #{e.backtrace.first(ENV["BT"] ? 8 : 1).map { |l| l.sub("#{SCRIPTS}/", "") }.join(" < ")}"
    counts[:error] += 1
    next out.puts("end")
  end
  out.puts(*scene.log)
  out.puts "result #{result} turns #{battle.turnCount}"
  if $golden_catch
    $golden_caught.each { |l| out.puts l }
    out.puts "bagleft " + $golden_bag.map { |b| "#{h.(b)} #{$PokemonBag.pbQuantity(b)}" }.join(" ")
  end
  out.puts "itemsleft " + items.map { |i| $PokemonBag.pbQuantity(i) }.join(" ") if items
  out.puts "held " + parties[0].map { |p| h.(p.item_id) }.join(" ") if HELD
  if opts[:exp]
    parties[0].each_with_index do |p, i|
      out.puts "after #{i} #{p.level} #{p.exp} #{p.hp} | #{STATS.map { |st| p.ev[st] }.join(' ')} | " \
               "#{p.totalhp} #{p.attack} #{p.defense} #{p.spatk} #{p.spdef} #{p.speed} | #{p.happiness} | " +
               p.moves.map { |m| "#{h.(m.id)} #{m.pp}" }.join(" ")
      line = evo_line(p)
      out.puts "evo #{i} #{line}"
      next unless line =~ /\A\d+\z/ && line != "0"
      # PokemonEvolutionScene#pbEvolutionSuccess: new species, calc_stats.
      p.species = GameData::Species.get(line.to_i).id
      p.calc_stats
      out.puts "evolved #{i} #{p.hp} #{p.totalhp} #{p.attack} #{p.defense} #{p.spatk} #{p.spdef} #{p.speed} #{h.(p.ability_id)}"
    end
  end
  out.puts "end"
  counts[result] += 1
end
out.close
$stderr.puts "wrote #{opts[:out]}: #{counts.inspect}"
