# frozen_string_literal: true

# A tiny made-up game (two maps, three species), for tests: no real game data.
# The exporter's tests read it in Ruby, and the Windows converter's in CI
# (tools/winconvert/test/make_game.rb).
require "fileutils"
require "json"
$LOAD_PATH.unshift(File.expand_path("../lib", __dir__))
require "pif/sprite_export"
require "pif/map_export"
require "pif/player_export"

class Table
  def self.build(xs, ys, zs, values)
    t = allocate
    t.instance_variable_set(:@xsize, xs)
    t.instance_variable_set(:@ysize, ys)
    t.instance_variable_set(:@zsize, zs)
    t.instance_variable_set(:@data, values)
    t
  end

  def _dump(_level) = [3, @xsize, @ysize, @zsize, @data.size].pack("V5") + @data.pack("s<*")
end

module RPG
  class Map; end
  class MoveRoute; end
  class MoveCommand; end
  class CommonEvent; end
  class System; end
  class MapInfo; end
  class Tileset; end
  class EventCommand; end
  class Event
    class Page
      class Condition; end
      class Graphic; end
    end
  end
end

class MapMetadata; end
class PBAnimations < Array; end
class PBAnimation < Array; end
class PBAnimTiming; end
module GameData
  class Item; end
  class Species; end
  class Move; end
  class Ability; end
  class Type; end
  class Trainer; end
  class TrainerType; end
end

module Fixture
  module_function

  def obj(klass, ivars)
    klass.allocate.tap { |o| ivars.each { |k, v| o.instance_variable_set(:"@#{k}", v) } }
  end

  # 2x-upscaled solid 32px tile.
  def solid32(rgba)
    PIF::Image.new(32, 32, rgba.pack("C4") * (32 * 32))
  end

  def solid(w, h, rgba) = PIF::Image.new(w, h, rgba.pack("C4") * (w * h))

  def cmd(code, indent, params) = obj(RPG::EventCommand, code:, indent:, parameters: params)

  def route(codes, repeat: false)
    list = codes.map { |c, *params| obj(RPG::MoveCommand, code: c, parameters: params) }
    obj(RPG::MoveRoute, repeat:, skippable: false, list: list + [obj(RPG::MoveCommand, code: 0, parameters: [])])
  end

  def page(graphic: "", tile: 0, trigger: 0, list: [], switch1: nil, through: false, dir: 2, self_a: false)
    cond = obj(RPG::Event::Page::Condition, switch1_valid: !switch1.nil?, switch2_valid: false,
                                            variable_valid: false, self_switch_valid: self_a,
                                            switch1_id: switch1 || 1, switch2_id: 1, variable_id: 1,
                                            variable_value: 0, self_switch_ch: "A")
    g = obj(RPG::Event::Page::Graphic, tile_id: tile, character_name: graphic, character_hue: 0,
                                       direction: dir, pattern: 0, opacity: 255, blend_type: 0)
    obj(RPG::Event::Page, condition: cond, graphic: g, move_type: 0, move_speed: 3, move_frequency: 3,
                          move_route: route([]),
                          walk_anime: true, step_anime: false, direction_fix: false, through:,
                          always_on_top: false, trigger:, list: list + [cmd(0, 0, [])])
  end

  def event(id, x, y, pages, name: "EV#{id}") = obj(RPG::Event, id:, name:, x:, y:, pages:)

  def player_graphics(root)
    base = File.join(root, "Graphics/Characters/player")
    { "base/overworld/default/walk_default" => solid(64, 64, [100, 100, 100, 255]),
      "base/overworld/default/run_default" => solid(64, 64, [110, 110, 110, 255]),
      "clothes/red/clothes_walk_red" => solid(64, 64, [200, 0, 0, 128]),
      "clothes/red/clothes_run_red" => solid(64, 64, [200, 0, 0, 128]),
      "hair/red/hair_1_red" => solid(64, 64, [0, 0, 0, 0]),
      "hair/red/hair_3_red" => solid(64, 64, [0, 0, 0, 0]),
      "hat/red/hat_red" => PIF::Image.new(16, 64, ([255, 255, 255, 255] * 128 + [0] * 512).pack("C*") * 4),
      "clothes/leaf/clothes_walk_leaf" => solid(64, 64, [0, 200, 0, 255]),
      "clothes/leaf/clothes_run_leaf" => solid(64, 64, [0, 200, 0, 255]),
      "base/overworld/default/bike_default" => solid(64, 64, [120, 120, 120, 255]),
      "base/overworld/default/surf_default" => solid(64, 64, [130, 130, 130, 255]),
      "base/overworld/default/dive_default" => solid(64, 64, [140, 140, 140, 255]),
      **PIF::PlayerExport::SHAPES.to_h { |k| ["surf_base/divemon_#{k}", solid(64, 64, [0, 0, 60, 255])] },
      **["board", *PIF::PlayerExport::SHAPES].to_h { |k| ["surf_base/surfmon_#{k}", solid(64, 64, [0, 0, 90, 255])] } }.each do |rel, img|
      path = File.expand_path(File.join(base, rel + ".png"))
      FileUtils.mkdir_p(File.dirname(path))
      img.save(path)
    end
  end

  # One hat, one hairstyle and one piece of clothing with data, which the
  # overworld sheets above don't need.
  # Players' entries for fusions, and the sentences the others are made of.
  def pokedex(root)
    dir = File.join(root, "Data/pokedex")
    FileUtils.mkdir_p(dir)
    entry = ->(sprite, text, author) { { sprite: "#{sprite}.png", entry: text, author: } }
    File.write(File.join(dir, "dex.json"), JSON.pretty_generate([
      entry.("2.1a", "POKENAME is the main one. Pok\u00e9mon!", "someone"), entry.("2.1", "The other drawing.", "second artist"),
      entry.("2.1a", "Also POKENAME.", "third"), entry.("77.1", "Out of scope.", "x"), entry.("oops", "No sprite.", "x"),
      entry.("3.1", "", "x")
    ]))
    File.write(File.join(dir, "all_entries.json"),
               JSON.generate({ "1" => ["\"LEAFO eats\\n light. It naps.\"\n"], "2" => ["Birdo flies. birdo sings"], "9" => ["Nobody."] }))
  end

  def outfits(root)
    dir = File.join(root, "Data/outfits")
    FileUtils.mkdir_p(dir)
    hat = { id: "red", name: "Red\u2019s \"cap\"", description: "A\ncap", price: 500, tags: "default, hat",
            storelocation: "pewter", regiontags: "", pokemontags: "pikachu" }
    File.write(File.join(dir, "hats_data.json"), JSON.generate([{ id: "" }, hat, { id: "gone", name: "Gone", price: nil, extra: [1, { a: 2 }] }], ascii_only: true))
    File.write(File.join(dir, "hairstyles_data.json"), JSON.generate([{ id: "red", name: "Red", price: 1, tags: "default" }]))
    File.write(File.join(dir, "clothes_data.json"), JSON.generate([{ id: "red", name: "Red outfit", price: 3000, tags: "default" }]))
  end

  # Three species, four moves, five types: enough to check every SPEC/MOVE/
  # ABIL/TYPE/NATR/GROW field and fusion composition on the C++ side.
  def mon_data(root)
    cubes = (0..10).map { |n| n**3 }
    File.write(File.join(root, "Data/Scripts/MonTables.rb"), <<~RUBY)
      GameData::GrowthRate.register({ :id => :Medium, :name => _INTL("Medium"), :exp_values => [-1, #{cubes[1..].join(", ")}] })
      GameData::GrowthRate.register({ :id => :Fast, :name => _INTL("Fast"), :exp_values => [-1, #{cubes[1..].map { |c| c * 4 / 5 }.join(", ")}],
                                      :exp_formula => proc { |level| level ** 3 } })
      GameData::GenderRatio.register({ :id => :Genderless, :name => _INTL("Genderless") })
      GameData::GenderRatio.register({ :id => :Female50Percent, :name => _INTL("F50"), :female_chance => 128 })
      #{%i[None User NearAlly UserOrNearAlly UserAndAllies NearFoe RandomNearFoe AllNearFoes Foe AllFoes NearOther].map { |t| "GameData::Target.register({ :id => :#{t}, :name => _INTL(\"#{t}\") })" }.join("\n      ")}
      GameData::Nature.register({ :id => :HARDY, :id_number => 0, :name => _INTL("Hardy") })
      GameData::Nature.register({ :id => :LONELY, :id_number => 1, :name => _INTL("Lonely"),
                                  :stat_changes => [[:ATTACK, 10], [:DEFENSE, -10]] })
      GameData::Target.register({ :id => :User, :name => _INTL("User") })
      GameData::Target.register({ :id => :NearAlly, :name => _INTL("NearAlly") })
      GameData::Target.register({ :id => :UserOrNearAlly, :name => _INTL("UserOrNearAlly") })
      GameData::Target.register({ :id => :UserAndAllies, :name => _INTL("UserAndAllies") })
      GameData::Target.register({ :id => :NearFoe, :name => _INTL("NearFoe") })
      GameData::Target.register({ :id => :RandomNearFoe, :name => _INTL("RandomNearFoe") })
      GameData::Target.register({ :id => :AllNearFoes, :name => _INTL("AllNearFoes") })
      GameData::Target.register({ :id => :Foe, :name => _INTL("Foe") })
      GameData::Target.register({ :id => :AllFoes, :name => _INTL("AllFoes") })
      GameData::Target.register({ :id => :NearOther, :name => _INTL("NearOther") })
      module GameData
        SPLIT_NAMES = [["", ""], ["Leaf", "fo"], ["Birf", "do"], ["Roc", "ko"]]
      end
    RUBY
    type = lambda do |id, n, weak: [], resist: [], immune: []|
      obj(GameData::Type, id:, id_number: n, real_name: id.to_s.capitalize, pseudo_type: false,
                          special_type: %i[GRASS].include?(id), weaknesses: weak, resistances: resist, immunities: immune)
    end
    types = [type.(:NORMAL, 0, weak: [:ROCK]), type.(:FLYING, 1, weak: [:ROCK], resist: [:GRASS]),
             type.(:GRASS, 2, weak: [:FLYING], resist: [:GRASS]), type.(:ROCK, 3, weak: [:GRASS], resist: %i[NORMAL FLYING]),
             type.(:GHOST, 4, immune: [:NORMAL])]
    File.binwrite(File.join(root, "Data/types.dat"), Marshal.dump(types.to_h { |t| [t.instance_variable_get(:@id), t] }))
    abil = %i[OVERGROW KEENEYE STURDY CHLOROPHYLL].each_with_index.map do |id, i|
      obj(GameData::Ability, id:, id_number: i + 1, real_name: id.to_s.capitalize, real_description: "About #{id}.")
    end
    File.binwrite(File.join(root, "Data/abilities.dat"), Marshal.dump(abil.to_h { |a| [a.instance_variable_get(:@id), a] }))
    mv = lambda do |id, n, t, power, pp, flags|
      obj(GameData::Move, id:, id_number: n, real_name: id.to_s.capitalize, function_code: "000", base_damage: power,
                          type: t, category: 0, accuracy: 100, total_pp: pp, effect_chance: 0, target: :NearOther,
                          priority: 0, flags:, real_description: "Move #{id}.")
    end
    moves = [mv.(:TACKLE, 1, :NORMAL, 40, 35, "abef"), mv.(:GUST, 2, :FLYING, 40, 35, "bef"),
             mv.(:VINEWHIP, 3, :GRASS, 45, 25, "abef"), mv.(:ROCKTHROW, 4, :ROCK, 50, 15, "bef"),
             mv.(:FLY, 5, :FLYING, 90, 15, "abef")]
    File.binwrite(File.join(root, "Data/moves.dat"), Marshal.dump(moves.to_h { |m| [m.instance_variable_get(:@id), m] }))
    stats = ->(a) { %i[HP ATTACK DEFENSE SPECIAL_ATTACK SPECIAL_DEFENSE SPEED].zip(a).to_h }
    sp = lambda do |id, n, t1, t2, base, growth, gender, abilities, hidden, moves, evos|
      obj(GameData::Species, id:, id_number: n, species: id, form: 0, real_name: id.to_s.capitalize, real_category: "Test #{%w[none Seed Tiny Rock][n]}",
                             real_pokedex_entry: "#{id.to_s.capitalize} is number #{n}. It rests.", type1: t1, type2: t2,
                             base_stats: stats.(base), evs: stats.([0, 0, 0, n == 1 ? 1 : 0, 0, n == 2 ? 1 : 0]),
                             base_exp: 50 + n, growth_rate: growth, gender_ratio: gender, catch_rate: 40 + n, happiness: 70,
                             moves:, abilities:, hidden_abilities: hidden, evolutions: evos, height: 7, weight: 69,
                             back_sprite_x: 0, back_sprite_y: 3, front_sprite_x: 1, front_sprite_y: -2,
                             front_sprite_altitude: 0, shadow_x: 0, shadow_size: 2, alwaysUseGeneratedSprite: false,
                             hatch_steps: 1000 * n, egg_groups: [[:Undiscovered], %i[Monster Grass], %i[Monster Field], [:Field]][n],
                             egg_moves: n == 1 ? [:GUST] : [], incense: nil,
                             wild_item_common: (:ORANBERRY if n == 1), wild_item_uncommon: (:ORANBERRY if n == 1),
                             wild_item_rare: { 1 => :ORANBERRY, 2 => :LEFTOVERS }[n])
    end
    species = [
      sp.(:LEAFO, 1, :GRASS, :GRASS, [45, 49, 49, 65, 65, 45], :Medium, :Female50Percent, [:OVERGROW], [:CHLOROPHYLL],
          [[1, :TACKLE], [3, :VINEWHIP], [7, :TACKLE]], [[:ROCKO, :Level, 7, false]]),
      sp.(:BIRDO, 2, :NORMAL, :FLYING, [40, 45, 40, 35, 35, 56], :Fast, :Female50Percent, [:KEENEYE], [],
          [[1, :TACKLE], [5, :GUST]], []),
      sp.(:ROCKO, 3, :ROCK, :ROCK, [40, 80, 100, 30, 30, 20], :Medium, :Genderless, [:STURDY], [],
          [[1, :TACKLE], [1, :ROCKTHROW]], [[:LEAFO, nil, nil, true]])
    ]
    by = {}
    species.each { |s| by[s.instance_variable_get(:@id)] = s; by[s.instance_variable_get(:@id_number)] = s }
    File.binwrite(File.join(root, "Data/species.dat"), Marshal.dump(by))
    trainers(root)
    battlers(root)
  end

  # The town map: two places to land, a cave's square without one.
  def town_map(root)
    places = [[25, 3, "Fixture Town", "", 1, 2, 1, nil], [30, 3, "North", "Old Tower", 2, 1, 1, nil],
              [25, 9, "Fixture Cave", "", nil, nil, nil, nil], [99, 3, "Off the map", "", 1, 1, 1, nil]]
    File.binwrite(File.join(root, "Data/town_map.dat"), Marshal.dump({ 0 => ["Region", "map.png", places] }))
    dir = File.join(root, "Graphics/Pictures/map")
    FileUtils.mkdir_p(dir)
    solid(820, 628, [40, 80, 160, 255]).save(File.join(dir, "map.png"))
  end

  # Two trainer types and the two trainers map 2 battles: Joey (default
  # moves, a fusion and the rival-starter placeholder MEW, which is not a
  # fixture species) and Rocky (listed moves, ability index, nature).
  def trainers(root)
    tt = lambda do |id, n, name, skill, gender|
      obj(GameData::TrainerType, id:, id_number: n, real_name: name, base_money: skill, skill_level: skill, gender:)
    end
    types = [tt.(:YOUNGSTER, 3, "Youngster", 16, 0), tt.(:LEADER_Rocky, 7, "Gym Leader", 100, 1)]
    File.binwrite(File.join(root, "Data/trainer_types.dat"), Marshal.dump(types.to_h { |t| [t.instance_variable_get(:@id), t] }))
    tr = lambda do |type, name, version, mons|
      obj(GameData::Trainer, id: [type, name, version], id_number: 0, trainer_type: type, real_name: name, version:,
                             items: [], real_lose_text: "...", pokemon: mons)
    end
    list = [tr.(:YOUNGSTER, "Joey", 0, [{ species: :BIRDO, level: 6 }, { species: :B3H1, level: 7 }, { species: :MEW, level: 5 }]),
            tr.(:LEADER_Rocky, "Rocky", 1, [{ species: :ROCKO, level: 9, moves: %i[ROCKTHROW TACKLE], ability_index: 0,
                                              nature: :LONELY, item: :LEFTOVERS }])]
    # Expert Mode's Rocky: an ability by name, IVs, EVs and happiness.
    stats = %i[HP ATTACK DEFENSE SPECIAL_ATTACK SPECIAL_DEFENSE SPEED]
    expert = [tr.(:LEADER_Rocky, "Rocky", 1, [{ species: :ROCKO, level: 10, ability: :KEENEYE, happiness: 7,
                                                iv: stats.to_h { |s| [s, 31] }, ev: stats.each_with_index.to_h { |s, i| [s, i * 4] } }])]
    { "trainers" => list, "trainers_expert" => expert }.each do |file, l|
      File.binwrite(File.join(root, "Data/#{file}.dat"), Marshal.dump(l.to_h { |t| [t.instance_variable_get(:@id), t] }))
    end
  end

  # Sprite sheets: base sprites for all three, a custom sheet for head 2 with
  # a "main" alt letter for body 1, an autogen sheet for head 1 whose cell for
  # body 3 is empty (falls back to the base sprite).
  def battlers(root)
    sq = lambda do |w, cells|
      img = PIF::Image.new(w, 96)
      cells.each { |n, rgba| img.blit!(solid(80, 80, rgba), (n * 96) + 8, 8) }
      img
    end
    base = File.join(root, "Graphics/CustomBattlers/spritesheets/spritesheets_base")
    custom = File.join(root, "Graphics/CustomBattlers/spritesheets/spritesheets_custom/2")
    auto = File.join(root, "Graphics/Battlers/spritesheets_autogen")
    [base, custom, auto, File.join(root, "Data/sprites")].each { |d| FileUtils.mkdir_p(d) }
    { 1 => [0, 200, 0, 255], 2 => [200, 200, 200, 255], 3 => [120, 90, 60, 255] }.each do |n, c|
      sq.call(192, n == 1 ? [[0, c], [1, [160, 0, 160, 255]]] : [[0, c]]).save(File.join(base, "#{n}.png")) # 1a: an alternate
    end
    sq.call(192, [[1, [255, 0, 0, 255]]]).save(File.join(custom, "2.png"))
    sq.call(192, [[1, [0, 0, 255, 255]]]).save(File.join(custom, "2a.png"))
    sq.call(384, [[1, [10, 20, 30, 255]], [2, [250, 128, 0, 255]]]).save(File.join(auto, "1.png"))
    File.write(File.join(root, "Data/sprites/CUSTOM_SPRITES"), "2.1.png\n2.1a.png\n")
    File.write(File.join(root, "Data/sprites/BASE_SPRITES"), "1.png\n1a.png\n1b.png\n2.png\n3.png\n") # 1b has no picture
    File.write(File.join(root, "Data/sprites/Sprite Credits.csv"), "1,leaf artist#1234,main,\n2.1,someone,alt,\n2.1a,someone,main,\n1a,second artist,alt,\n")
  end

  # What moves look like: Tackle for each side, Gust for both (with a second
  # hit) and the burn everyone shares. The sheet's cells are 192 pixels wide.
  def battle_art(root)
    cel = lambda do |x, y, pattern, focus, **more|
      c = [x, y, 100, 0, 0, 0, 1, pattern, 255, nil, nil, 100] + Array.new(13, 0) + [1, focus]
      more.each { |k, v| k == :tone ? c[16, 4] = v : c[{ mirror: 4, blend: 5, opacity: 8, zoom_y: 11 }.fetch(k)] = v }
      c
    end
    timing = ->(frame, type, name, **more) { obj(PBAnimTiming, frame:, timingType: type, name:, volume: 80, pitch: 100, **more) }
    user = cel.(128, 224, -1, 2)
    target = cel.(384, 96, -2, 1)
    anim = ->(name, frames, timing = [], hue = 0) { obj(PBAnimation, id: 0, name:, graphic: name.empty? ? "" : "Sheet", hue:, array: frames, timing:, speed: 20) }
    tackle = anim.("Move:TACKLE", [[user, target], [cel.(148, 204, -1, 2), target, cel.(256, 160, 1, 3)], [user, cel.(384, 96, -2, 1, tone: [255, -40, 0, 0])]],
                   [timing.(0, 0, "Hit"), timing.(1, 0, "")])
    back = anim.("OppMove:TACKLE", [[user, target, cel.(384, 96, 0, 1, mirror: 1)]])
    gust = anim.("Move:GUST", Array.new(5) { [user, target] },
                 [timing.(0, 1, "wind", bgX: 0, bgY: 0, opacity: 0, colorRed: 0, colorGreen: 0, colorBlue: 0, colorAlpha: 0),
                  timing.(0, 2, "", duration: 4, bgX: 40, opacity: 200)])
    gust2 = anim.("Move:GUST", [[user, target, cel.(384, 96, 0, 1)]], [], 120)
    burn = anim.("Common:Burn", [[user, target, cel.(128, 224, 6, 2)]])
    all = obj(PBAnimations, array: [anim.("", [[user, target]]), tackle, back, gust, gust2, burn, nil], selected: 0)
    File.binwrite(File.join(root, "Data/PkmnAnimations.rxdata"), Marshal.dump(all))
    File.binwrite(File.join(root, "Data/move2anim.dat"), Marshal.dump([[nil, 1, 3], [nil, 2]]))
    dirs = %w[Animations Battlebacks/battlebg Battlebacks/base].map { |d| File.join(root, "Graphics", d) }
    dirs.each { |d| FileUtils.mkdir_p(d) }
    sheet = PIF::Image.new(960, 384)
    sheet.blit!(solid(96, 64, [255, 0, 0, 255]), 48, 64)
    sheet.blit!(solid(192, 192, [0, 0, 255, 128]), 192, 0)
    sheet.blit!(solid(20, 20, [255, 160, 0, 255]), 192, 192)
    sheet.save(File.join(dirs[0], "sheet.png"))
    solid(512, 384, [200, 220, 255, 255]).save(File.join(dirs[0], "Wind.png"))
    { "field" => [0, 160, 0, 255], "field_night" => [0, 40, 0, 255], "indoora" => [90, 90, 90, 255], "water" => [0, 0, 160, 255] }
      .each { |n, c| solid(512, 288, c).save(File.join(dirs[1], "#{n}.png")) }
    { "grass" => [0, 200, 0, 255], "indoora" => [120, 120, 120, 255], "water" => [40, 40, 200, 255] }
      .each { |n, c| solid(256, 64, c).save(File.join(dirs[2], "#{n}.png")) }
  end

  def build(root)
    %w[Data/Scripts Graphics/Tilesets Graphics/Autotiles Graphics/Characters].each { |d| FileUtils.mkdir_p(File.join(root, d)) }
    # Tileset graphic: 8 tiles wide, 2 rows. Tile 0 (id 384) green, 1 grey rock,
    # 2 transparent, 3 has a non-2x pixel (lossy), 4 brown (priority 1).
    sheet = PIF::Image.new(256, 64)
    sheet.blit!(solid32([40, 160, 60, 255]), 0, 0)
    sheet.blit!(solid32([90, 90, 90, 255]), 32, 0)
    lossy = solid32([200, 200, 40, 255])
    lossy.rgba[0, 4] = [255, 0, 0, 255].pack("C4")
    sheet.blit!(lossy, 96, 0)
    sheet.blit!(solid32([120, 80, 40, 255]), 128, 0)
    sheet.save(File.join(root, "Graphics/Tilesets/test.png"))
    # Autotile "water": 2 frames, 96x128 each; frame 0 blue, frame 1 cyan.
    water = PIF::Image.new(192, 128)
    water.blit!(PIF::Image.new(96, 128, [30, 60, 200, 255].pack("C4") * (96 * 128)), 0, 0)
    water.blit!(PIF::Image.new(96, 128, [30, 200, 220, 255].pack("C4") * (96 * 128)), 96, 0)
    water.save(File.join(root, "Graphics/Autotiles/water.png"))

    patterns = Array.new(6) { Array.new(8) { [27, 28, 33, 34] } }
    File.write(File.join(root, "Data/Scripts/001_Settings.rb"), "GAME_VERSION = '9.9.9'\nNB_POKEMON = 10\nMAXIMUM_LEVEL = 10\nNB_BADGES = 8\nLEVEL_CAPS_KANTO = [8, 10]\n")
    File.write(File.join(root, "Data/Scripts/Quests.rb"), <<~'RUBY')
      QUESTS = {
        "pewter_1" => Quest.new("pewter_1", _INTL("Nectar garden"), _INTL("Bring \"Honey\" to the lady. ({1}/{2})", 1, 2), "npc", _INTL("Pewter City"), HotelQuestColor),
        "0" => Quest.new("0", _INTL("Steal it"), _INTL("Take what they have."), "not_there", _INTL("Route 24"), TRQuestColor),
      }
    RUBY
    mon_data(root)
    File.write(File.join(root, "Data/Scripts/TileHelper.rb"), "AUTOTILE_PATTERNS = #{patterns.inspect}\n")
    File.write(File.join(root, "Data/Scripts/Terrain.rb"), <<~RUBY)
      GameData::TerrainTag.register({ :id => :None, :id_number => 0 })
      GameData::TerrainTag.register({ :id => :Grass, :id_number => 2, :land_wild_encounters => true, :shows_grass_rustle => true })
      GameData::TerrainTag.register({ :id => :Water, :id_number => 7, :can_surf => true, :can_fish => true })
      GameData::TerrainTag.register({ id: :Bridge, id_number: 4, bridge: true })
    RUBY

    n = 384 + 16
    passages = Array.new(n, 0)
    priorities = Array.new(n, 0)
    terrain = Array.new(n, 0)
    priorities[0] = 5
    passages[385] = 0x0f
    (48...96).each { |i| passages[i] = 0x0f; terrain[i] = 7 }
    priorities[388] = 1
    terrain[384] = 2
    tileset = obj(RPG::Tileset, tileset_name: "test", autotile_names: ["water", "", "", "", "", "", ""],
                                passages: Table.build(n, 1, 1, passages), priorities: Table.build(n, 1, 1, priorities),
                                terrain_tags: Table.build(n, 1, 1, terrain))
    File.binwrite(File.join(root, "Data/Tilesets.rxdata"), Marshal.dump([nil, tileset]))
    File.binwrite(File.join(root, "Data/MapInfos.rxdata"),
                  Marshal.dump({ 1 => obj(RPG::MapInfo, name: "Fixture Town"), 2 => obj(RPG::MapInfo, name: "North") }))
    # 4x3 map. Layer 0: grass, water(autotile 48), rock, lossy; layer 1: one
    # high-priority tile and one transparent tile; layer 2 empty.
    l0 = [384, 48, 385, 387, 384, 384, 384, 384, 384, 384, 384, 384]
    l1 = [0, 0, 0, 0, 388, 386, 0, 0, 0, 0, 0, 0]
    l2 = Array.new(12, 0)
    # Events: an NPC, a door whose warp depends on a switch (default state takes
    # the else branch), a tile-graphic sign and one with a missing graphic.
    door_list = [cmd(111, 0, [0, 5, 0]), cmd(201, 1, [0, 9, 1, 1, 2, 0]), cmd(0, 1, []),
                 cmd(411, 0, []), cmd(201, 1, [0, 2, 2, 1, 8, 1]), cmd(0, 1, []), cmd(412, 0, [])]
    # A talker: text with choices, switch/variable/self-switch changes,
    # translated and untranslated scripts, a move route and a common event.
    talk = [cmd(101, 0, ["Hi \\PN! Pick one."]), cmd(102, 0, [%w[Red Blue], 2]),
            cmd(402, 0, [0, "Red"]), cmd(121, 1, [10, 10, 0]), cmd(0, 1, []),
            cmd(402, 0, [1, "Blue"]), cmd(122, 1, [11, 11, 0, 0, 42]), cmd(0, 1, []),
            cmd(404, 0, []), cmd(123, 0, ["A", 0]), cmd(355, 0, ["pbSet(12, 7)"]),
            cmd(355, 0, ["Kernel.pbReceiveItem(:POTION)"]), cmd(355, 0, ["totally_unknown_call(1)"]),
            cmd(209, 0, [0, route([[19]])]), cmd(509, 0, [nil]), cmd(210, 0, []),
            cmd(117, 0, [1]), cmd(250, 0, [nil])]
    events = {
      1 => event(1, 3, 2, [page(graphic: "npc", dir: 4)]),
      2 => event(2, 0, 2, [page(trigger: 1, list: door_list), page(switch1: 7)]),
      3 => event(3, 2, 2, [page(tile: 385)]),
      4 => event(4, 1, 2, [page(graphic: "missing_sheet")]),
      6 => event(6, 1, 0, [page(graphic: "npc", dir: 2,
                                list: [cmd(355, 0, ["pbAddPokemon(:LEAFO,5)"]), cmd(355, 0, ["pbAddPokemonSilent(:B2H1,6)"])])]),
      5 => event(5, 3, 1, [page(graphic: "npc", dir: 2, list: talk),
                           page(graphic: "npc", dir: 2, self_a: true, list: [cmd(101, 0, ["Bye."])])])
    }
    common = [nil, obj(RPG::CommonEvent, id: 1, name: "CE", trigger: 0, switch_id: 1,
                                         list: [cmd(101, 0, ["From a common event."]), cmd(121, 0, [20, 20, 0]),
                                                cmd(0, 0, [])])]
    File.binwrite(File.join(root, "Data/CommonEvents.rxdata"), Marshal.dump(common))
    switches = Array.new(31, "")
    switches[30] = 's:tsOff?("A")'
    File.binwrite(File.join(root, "Data/System.rxdata"), Marshal.dump(obj(RPG::System, switches:)))
    potion = obj(GameData::Item, id: :POTION, id_number: 1, real_name: "Potion", real_name_plural: "Potions",
                                 pocket: 2, price: 300, real_description: "Restores 20 HP.", field_use: 1,
                                 battle_use: 1)
    ball = obj(GameData::Item, id: :POKEBALL, id_number: 2, real_name: "Poké Ball", real_name_plural: "Poké Balls",
                               pocket: 3, price: 200, real_description: "A ball.", field_use: 0, battle_use: 3, type: 3)
    premier = obj(GameData::Item, id: :PREMIERBALL, id_number: 3, real_name: "Premier Ball",
                                  real_name_plural: "Premier Balls", pocket: 3, price: 20, real_description: "Rare.",
                                  field_use: 0, battle_use: 3, type: 3)
    parcel = obj(GameData::Item, id: :OAKSPARCEL, id_number: 4, real_name: "Oak's Parcel",
                                 real_name_plural: "Oak's Parcels", pocket: 8, price: 0, real_description: "A parcel.",
                                 field_use: 0, battle_use: 0, type: 6)
    held = { ORANBERRY: "Oran Berry", LEFTOVERS: "Leftovers", EXPSHARE: "Exp. Share" }.each_with_index.to_h do |(id, name), i|
      [id, obj(GameData::Item, id:, id_number: 5 + i, real_name: name, real_name_plural: name, pocket: 1, price: 10,
                               real_description: "Held.", field_use: 0, battle_use: 0)]
    end
    File.binwrite(File.join(root, "Data/items.dat"),
                  Marshal.dump({ POTION: potion, POKEBALL: ball, PREMIERBALL: premier, OAKSPARCEL: parcel, **held }))
    map = obj(RPG::Map, tileset_id: 1, width: 4, height: 3, data: Table.build(4, 3, 3, l0 + l1 + l2), events:)
    File.binwrite(File.join(root, "Data/Map001.rxdata"), Marshal.dump(map))
    fights = [cmd(355, 0, ['pbTrainerBattle(PBTrainers::YOUNGSTER,"Joey",_I("Lost!"),false,0,false)']),
              cmd(355, 0, ['pbTrainerBattle(PBTrainers::LEADER_Rocky,"Rocky",_I("Hm!"),false,1,false)'])]
    naming = [cmd(355, 0, ['$game_variables[12] = pbEnterNPCName(_INTL("Rival name?"), 1, 7, "Gary")'])]
    map2 = obj(RPG::Map, tileset_id: 1, width: 4, height: 2, data: Table.build(4, 2, 3, Array.new(24, 384)),
                         events: { 1 => event(1, 0, 0, [page(graphic: "npc", dir: 2, list: fights)]),
                                   2 => event(2, 3, 0, [page(graphic: "npc", dir: 2, list: naming)]) })
    File.binwrite(File.join(root, "Data/Map002.rxdata"), Marshal.dump(map2))
    # Two trainers who both look at (1, 2), and someone who fights along.
    pair = [["YOUNGSTER", "Joey", 0], ["LEADER_Rocky", "Rocky", 1]].map do |type, name, version|
      [cmd(355, 0, [%(pbTrainerBattle(PBTrainers::#{type},"#{name}",_I("#{name} lost!"),false,#{version},false))])]
    end
    along = ['pbRegisterPartner(PBTrainers::LEADER_Rocky,"Rocky",1)', 'setBattleRule("noMoney")',
             "pbDoubleWildBattle(:BIRDO,5,:ROCKO,6,1,false)", "pbDeregisterPartner"].map { |s| cmd(355, 0, [s]) }
    map3 = obj(RPG::Map, tileset_id: 1, width: 3, height: 3, data: Table.build(3, 3, 3, Array.new(27, 384)),
                         events: { 1 => event(1, 1, 0, [page(graphic: "npc", dir: 2, trigger: 2, list: pair[0])], name: "Trainer(3)"),
                                   2 => event(2, 0, 2, [page(graphic: "npc", dir: 6, trigger: 2, list: pair[1])], name: "Trainer(3)"),
                                   3 => event(3, 2, 0, [page(graphic: "npc", dir: 2, list: along)]) })
    File.binwrite(File.join(root, "Data/Map003.rxdata"), Marshal.dump(map3))
    File.binwrite(File.join(root, "Data/map_connections.dat"), Marshal.dump([[1, "N", 0, 2, "S", 0]]))
    File.binwrite(File.join(root, "Data/map_metadata.dat"), Marshal.dump({ 1 => obj(MapMetadata, snap_edges: true, outdoor_map: true, town_map_position: [0, 25, 3]) }))
    town_map(root)
    # NPC sheet: 64x96 (16x24 frames at 2x), each row a different colour.
    npc = PIF::Image.new(64, 96)
    4.times { |r| npc.blit!(solid(64, 24, [50 * r, 100, 150, 255]), 0, r * 24) }
    npc.save(File.join(root, "Graphics/Characters/npc.png"))
    player_graphics(root)
    outfits(root)
    pokedex(root)
    battle_art(root)
  end
end
