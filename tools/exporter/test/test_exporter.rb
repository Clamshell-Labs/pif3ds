# frozen_string_literal: true

# Exporter tests against a synthetic game folder built here (no real game data).
#   ruby tools/exporter/test/test_exporter.rb
# Also writes the fixture packs to $PIF_FIXTURE_OUT (if set) so the C++ host
# tests can load real exporter output (cross-language contract test).
require "minitest/autorun"
require "tmpdir"
require "fileutils"
require "zlib"
$LOAD_PATH.unshift(File.expand_path("../lib", __dir__))
require "pif/game_source"
require "pif/map_export"
require "pif/data_export"
require "pif/bytecode"
require "pif/script_compiler"
require "pif/sprite_export"
require_relative "fixture"

def read_pack(bytes)
  magic, ver, kind, count, toc, crc, size = bytes.unpack("a4vvVVVV")
  recs = {}
  count.times do |i|
    id, off, len = bytes.byteslice(toc + i * 16, 16).unpack("a4VVV")
    recs[id] = bytes.byteslice(off, len)
  end
  { magic:, ver:, kind:, crc:, size:, recs: }
end

class ExporterTest < Minitest::Test
  def setup
    @dir = Dir.mktmpdir("pif-fixture")
    Fixture.build(@dir)
    @game = PIF::GameSource.new(@dir)
  end

  def teardown = FileUtils.rm_rf(@dir)

  def test_png_roundtrip
    img = PIF::Image.new(3, 2, (0...24).to_a.pack("C*"))
    back = PIF::Image.decode(img.to_png)
    assert_equal [3, 2], [back.width, back.height]
    assert_equal img.rgba, back.rgba
  end

  def test_ruby_literal_never_executes
    src = "X = [1, -2, [3], { a: :b, 'k' => nil, c: true }]\nY = system('echo hi')\n"
    assert_equal [1, -2, [3], { a: :b, "k" => nil, c: true }], PIF::RubyLiteral.constant(src, "X")
    assert_raises(PIF::RubyLiteral::NotLiteral) { PIF::RubyLiteral.constant(src, "Y") }
  end

  def test_version_and_terrain_table
    assert_equal "9.9.9", @game.version["game_version"]
    pack = read_pack(PIF::DataExport.new(@game).build.to_s)
    terr = pack[:recs]["TERR"].unpack("V*")
    assert_equal 64, terr.size
    assert_equal 0b110, terr[2]        # rustle + land encounters
    assert_equal 0b110000, terr[7]     # can_surf + can_fish
    assert_equal 1 << 13, terr[4]      # bridge (label-style hash)
  end

  def test_map_pack_contents
    exp = PIF::MapExport.new(@game, 1)
    bytes = exp.build.to_s
    pack = read_pack(bytes)
    assert_equal ["PIFK", 1, 2, bytes.bytesize], [pack[:magic], pack[:ver], pack[:kind], pack[:size]]
    assert_equal Zlib.crc32(bytes.byteslice(32..)), pack[:crc]
    hdr = pack[:recs]["MHDR"].unpack("v12")
    assert_equal [1, 4, 3, 1], hdr[0, 4]
    assert_equal "Fixture Town", pack[:recs]["NAME"]
    tiles = pack[:recs]["TTAB"].bytes.each_slice(8).map { |b| b.pack("C*").unpack("vCCCCv") }
    by_raw = tiles.to_h { |t| [t[0], t] }
    assert_equal [0, 5, 0, 2, 0xFFFF], by_raw[0][1..]           # empty tile keeps RMXP priority 5
    assert_equal 1, by_raw[48][4] & 1                           # animated
    assert_equal 2, by_raw[386][4] & 2                          # transparent -> empty
    assert_equal 1, by_raw[388][2]                              # priority carried
    anim = pack[:recs]["ANIM"].unpack("vvvv")
    assert_equal [0, 2, 250], anim[0, 3]
    assert_equal [387], exp.report["lossy_tile_ids"]
    # Animated frames are distinct 16px tiles in the atlas.
    frames = pack[:recs]["ANFR"].unpack("v*")
    refute_equal frames[0], frames[1]
  end

  def test_events_connections_and_characters
    exp = PIF::MapExport.new(@game, 1)
    pack = read_pack(exp.build.to_s)
    evnt = pack[:recs]["EVNT"]
    count, pages = evnt.unpack("vv")
    assert_equal [6, 8], [count, pages]
    evs = (0...count).map { |i| evnt.byteslice(8 + i * 12, 12).unpack("vs<s<vvv") }
    assert_equal [1, 3, 2, 0, 1], evs[0][0, 5]
    assert_equal [2, 0, 2, 1, 2], evs[1][0, 5]
    pg = (0...pages).map { |i| evnt.byteslice(8 + count * 12 + i * 32, 32).unpack("CCvvvvvvCCCCCCCCvs<s<CCv") }
    # NPC: sheet 0, facing left, walk_anime.
    assert_equal [0, 0xFFFF, 4], [pg[0][6], pg[0][7], pg[0][8]]
    # Door: player touch; its warps are in the page script (ESCR).
    door = pg[1]
    assert_equal 1, door[11]
    assert_equal [0, 0, 0, 0], door[16, 4]
    # Second door page needs switch 7.
    assert_equal [1, 7], [pg[2][0], pg[2][2]]
    # Sign: tile graphic mapped to its local TTAB index; missing sheet -> none.
    tiles = pack[:recs]["TTAB"].bytes.each_slice(8).map { |b| b.pack("C*").unpack1("v") }
    assert_equal 385, tiles[pg[3][7]]
    assert_equal 0xFFFF, pg[4][6]
    assert_equal ["missing_sheet"], exp.report["missing_character_sheets"]
    # Map 2 is attached north of map 1: its origin is 2 rows up.
    assert_equal [1, 0, 2, 0, -2, 0], pack[:recs]["CONN"].unpack("vvvs<s<v")
    # snap_edges, and outdoor_map with the bike it allows, from map metadata.
    assert_equal 1 | 4 | 16, pack[:recs]["MHDR"].unpack("v12")[11]
    # One 4x4 sheet of 8x12 frames.
    w, h, n = pack[:recs]["CHDR"].unpack("vvv")
    assert_equal [32, 48, 1], [w, h, n]
    assert_equal [0, 0, 8, 12], pack[:recs]["CHDR"].byteslice(8, 8).unpack("v4")
    assert_equal w * h * 4, pack[:recs]["CHTX"].bytesize
  end

  # ESCR index -> [blob, route address] per page.
  def page_scripts(escr)
    n, = escr.unpack("vv")
    (0...n).map do |i|
      off, len, route = escr.byteslice(4 + i * 8, 8).unpack("Vvv")
      [escr.byteslice(off, len), route]
    end
  end

  OPS = PIF::Bytecode::OPS

  def test_door_script_compiles_branches_to_jumps
    pack = read_pack(PIF::MapExport.new(@game, 1).build.to_s)
    door, route = page_scripts(pack[:recs]["ESCR"])[1]
    assert_equal 0xFFFF, route
    # GET_SW 5; JF else; push 9,1,1; TRANSFER dir 2 fade; JMP end;
    # else: push 2,2,1; TRANSFER dir 8 no fade; end: END
    ops = [OPS[:GET_SW], 5, OPS[:JF]].pack("CvC")
    assert door.start_with?(ops), door.unpack1("H*")
    else_at = door.byteslice(4, 2).unpack1("v")
    assert_equal OPS[:PUSH_I32], door.getbyte(else_at)
    assert_equal [2, 2, 1], door.byteslice(else_at, 15).unpack("Cl<Cl<Cl<").values_at(1, 3, 5)
    assert_equal [OPS[:TRANSFER], 8, 0], door.byteslice(else_at + 15, 3).unpack("CCC")
    assert_equal [OPS[:TRANSFER], 2, 1], door.byteslice(else_at - 6, 3).unpack("CCC")
  end

  def test_talker_script_and_coverage
    cov = PIF::EventCompiler::Coverage.new
    exp = PIF::MapExport.new(@game, 1, coverage: cov)
    pack = read_pack(exp.build.to_s)
    talk, = page_scripts(pack[:recs]["ESCR"])[5]
    # Text keeps the box open for the choices that follow.
    assert_equal [OPS[:TEXT]], talk.unpack("C")
    addr = talk.byteslice(1, 2).unpack1("v")
    len = talk.byteslice(addr, 2).unpack1("v")
    assert_equal "Hi \\PN! Pick one.", talk.byteslice(addr + 2, len)
    assert_equal PIF::Bytecode::TEXT_KEEP_OPEN, talk.getbyte(3)
    assert_equal [OPS[:CHOICES], 2, 2], talk.byteslice(4, 3).unpack("CCC")
    assert_includes talk, [OPS[:CALL_COMMON], 1].pack("Cv")
    assert_includes talk, [OPS[:CALL], PIF::Natives.id("pbReceiveItem"), 1].pack("CvC")
    assert_includes talk, [OPS[:SET_VAR], 12].pack("Cv")
    h = cov.to_h
    assert_equal 4, h["scripts_translated"] # 2 talker + 2 gift
    assert_equal 1, h["scripts_untranslated"]
    assert_equal "call totally_unknown_call", h["untranslated_scripts"]["totally_unknown_call"]["reason"]
    assert_nil h["ignored_commands"]["250 play SE"] # Play SE is a pbSEPlay call now (D-058)
    assert_equal [1], exp.common_events
  end

  def test_common_events_script_switches_natives_items
    pack = read_pack(PIF::DataExport.new(@game, common_events: [1]).build.to_s)
    count, = pack[:recs]["CEVT"].unpack("vv")
    assert_equal 2, count
    off, len, trig, _, sw = pack[:recs]["CEVT"].byteslice(4 + 12, 12).unpack("VvCCv")
    assert_equal [0, 1], [trig, sw]
    assert_equal OPS[:TEXT], pack[:recs]["CEVT"].getbyte(off)
    assert len.positive?
    n, = pack[:recs]["SSWS"].unpack("vv")
    assert_equal 1, n
    assert_equal 30, pack[:recs]["SSWS"].byteslice(4, 2).unpack1("v")
    names = pack[:recs]["NATV"].byteslice(2..).split("\0")
    assert_equal PIF::Natives::NAMES, names
    items = pack[:recs]["ITMN"]
    n_items, = items.unpack("vv")
    hashes = (0...n_items).map { |i| items.byteslice(4 + (16 * i), 4).unpack1("V") }
    assert_equal hashes.sort, hashes
    i = hashes.index(PIF::Bytecode.symbol_hash("POTION"))
    _, name_off = items.byteslice(4 + (16 * i), 8).unpack("VV")
    assert_equal "Potion", items.byteslice(name_off, 6)
    det = pack[:recs]["ITMD"]
    desc_off, price, field_use, battle_use = det.byteslice(4 + (12 * i), 10).unpack("VVCC")
    assert_equal [300, 1, 1], [price, field_use, battle_use]
    assert_equal "Restores 20 HP.", det.byteslice(desc_off, 15)
  end

  def test_mon_records
    data = PIF::DataExport.new(@game, maps: [1])
    pack = read_pack(data.build.to_s)
    spec = pack[:recs]["SPEC"]
    count, nb = spec.unpack("vv")
    assert_equal [3, 10], [count, nb]
    id, _nat, hash, name_off = spec.byteslice(4, 12 + 4).unpack("vvVV")
    assert_equal [1, PIF::Bytecode.symbol_hash("LEAFO")], [id, hash]
    assert_equal "Leafo", spec.byteslice(name_off, 5)
    # Leafo's evolution to Rocko is kept; Rocko's prevolution entry is not an evolution.
    evo_off = spec.byteslice(4 + 84 * 0 + 68, 4).unpack1("V")
    assert_equal 1, spec.byteslice(evo_off, 2).unpack1("v")
    evo_off = spec.byteslice(4 + 84 * 2 + 68, 4).unpack1("V")
    assert_equal 0, spec.byteslice(evo_off, 2).unpack1("v")
    assert_equal [0, 0, PIF::Bytecode.symbol_hash("LEFTOVERS")], spec.byteslice(4 + 84 + 72, 12).unpack("V3")
    assert_equal 5, pack[:recs]["MOVE"].unpack1("v")
    assert_equal 4, pack[:recs]["ABIL"].unpack1("v")
    assert_equal 5, pack[:recs]["TYPE"].unpack1("v")
    assert_equal 2, pack[:recs]["NATR"].unpack1("v")
    n, max = pack[:recs]["GROW"].unpack("vv")
    assert_equal [2, 10], [n, max]
    assert_equal 3, data.mons.report["species"]
    # Fusion symbols compile to the fusion's dex number (body * NB_POKEMON + head).
    escr = PIF::MapExport.new(@game, 1).build.to_s
    assert_includes escr, [OPS[:PUSH_I32], 21].pack("Cl<")
  end

  def test_trainer_record
    data = PIF::DataExport.new(@game, maps: [1, 2])
    trnr = read_pack(data.build.to_s)[:recs]["TRNR"]
    assert_equal 2, trnr.unpack1("v")
    rows = (0...2).map { |i| trnr.byteslice(4 + (32 * i), 32).unpack("VVVvCCvCCVVvv") }
    assert_equal rows.map(&:first).sort, rows.map(&:first)
    by_name = rows.to_h { |r| [trnr.byteslice(r[1], 16).unpack1("Z*"), r] }
    joey = by_name.fetch("Joey")
    assert_equal [PIF::Bytecode.symbol_hash("YOUNGSTER"), 0, 16, 0, 3, 3], joey.values_at(0, 3, 4, 5, 6, 7)
    assert_equal "Youngster", trnr.byteslice(joey[2], 16).unpack1("Z*")
    assert_equal "...", trnr.byteslice(joey[10], 16).unpack1("Z*")
    assert_equal 16, joey[11] # base money
    mons = (0...3).map { |k| trnr.byteslice(joey[9] + (20 * k), 20).unpack("VCCCCv4V") }
    assert_equal [2, 6, 0xFF, 0xFF, 0xFF, 0xFFFF], mons[0].values_at(0, 1, 2, 3, 4, 5)
    assert_equal (3 * 10) + 1, mons[1][0]                     # B3H1
    assert_equal 0x8000_0000 | 250, mons[2][0]                # MEW: the rival's starter
    rocky = by_name.fetch("Rocky")
    assert_equal [1, 100, 1, 1], rocky.values_at(3, 4, 5, 7)
    mon = trnr.byteslice(rocky[9], 20).unpack("VCCCCv4V")
    # Lonely; Rock Throw, Tackle; Leftovers
    assert_equal [3, 9, 0, 0xFF, 1, 3, 0, 0xFFFF, 0xFFFF, PIF::Bytecode.symbol_hash("LEFTOVERS")], mon
  end

  def test_sprite_pack_sources_and_encoding
    exp = PIF::SpriteExport.new(@game, [1, 2, 3], jobs: 1)
    pack = read_pack(exp.build.to_s)
    assert_equal 3, pack[:kind]
    midx = pack[:recs]["MIDX"]
    n = midx.unpack1("V")
    assert_equal 12, n # 3 species + 9 ordered pairs
    entries = (0...n).map { |i| midx.byteslice(8 + i * 16, 16).unpack("VVVCC") }
    by_key = entries.to_h { |k, *rest| [[k >> 16, k & 0xFFFF], rest] }
    assert_equal entries.map(&:first).sort, entries.map(&:first)
    assert_equal 0, by_key[[2, 1]][2] # custom ("a" is the main sprite)
    assert_equal 1, by_key[[1, 2]][2] # autogen
    assert_equal 2, by_key[[1, 3]][2] # empty autogen cell: base fallback
    assert_equal 2, by_key[[3, 1]][2] # no autogen sheet: base fallback
    off, size = by_key[[2, 1]]
    raw = Zlib::Inflate.inflate(pack[:recs]["MDAT"].byteslice(off, size))
    colours = raw.getbyte(0)
    assert_equal 1, colours
    assert_equal [0, 0, 255, 255], raw.byteslice(1, 4).unpack("C4")
    assert_equal 1 + 4 + (96 * 96), raw.bytesize
    assert_equal 1, raw.getbyte(5 + (8 * 96) + 8) # first opaque pixel
    assert_equal 0, raw.getbyte(5)                 # transparent corner
    assert_equal %w[1.3 2.2 2.3 3.1 3.2 3.3], exp.report["fallbacks"].sort
  end

  def test_audio_commands_and_keys
    PIF::AudioRefs.reset!
    # The runtime's key (src/audio/pack.cpp sound_key): FNV-1a of "<cat>/<base name>".
    assert_equal PIF::Bytecode.symbol_hash("me/wild-victory"), PIF::AudioRefs.key(:me, "../../Audio/ME/wild-victory.ogg")
    assert_equal PIF::Bytecode.symbol_hash("bgm/pallet town"), PIF::AudioRefs.key(:bgm, "Pallet Town")
    RPG.const_set(:AudioFile, Class.new) unless RPG.const_defined?(:AudioFile)
    file = Fixture.obj(RPG::AudioFile, name: "Door exit", volume: 80, pitch: 100)
    cov = PIF::EventCompiler::Coverage.new
    blob, = PIF::EventCompiler.new(cov).compile([Fixture.cmd(250, 0, [file]), Fixture.cmd(0, 0, [])])
    assert_includes blob, [OPS[:CALL], PIF::Natives.id("pbSEPlay"), 3].pack("CvC")
    assert_includes blob, "Door exit"
    assert PIF::AudioRefs.all[:se]["Door exit"]
    # Scripts with a literal name, and \me[] codes in text, are noted too.
    PIF::ScriptCompiler.new(PIF::Bytecode::Assembler.new).statements('pbMEPlay("Badge get")')
    PIF::Bytecode::Assembler.new.str("Got it!\\me[Pkmn get]")
    assert PIF::AudioRefs.all[:me]["Badge get"]
    assert PIF::AudioRefs.all[:me]["Pkmn get"]
  ensure
    PIF::AudioRefs.reset!
  end

  def test_script_compiler_subset
    asm = PIF::Bytecode::Assembler.new
    PIF::ScriptCompiler.new(asm).statements("$game_switches[3] = pbGet(4) >= 2 && !$game_switches[5]")
    code = asm.finish
    assert_equal [OPS[:GET_VAR], 4].pack("Cv"), code.byteslice(0, 3)
    assert_equal [OPS[:SET_SW], 3].pack("Cv"), code.byteslice(-3, 3)
    assert_raises(PIF::ScriptCompiler::Untranslatable) do
      PIF::ScriptCompiler.new(PIF::Bytecode::Assembler.new).statements("$x = 1")
    end
    assert_raises(PIF::ScriptCompiler::Untranslatable) do
      PIF::ScriptCompiler.new(PIF::Bytecode::Assembler.new).statements('pbMessage("#{name}")')
    end
    # Locals become reserved game variables.
    asm = PIF::Bytecode::Assembler.new
    PIF::ScriptCompiler.new(asm).statements("riv = 3\npbSet(12, riv + 1)")
    code = asm.finish
    assert_includes code, [OPS[:SET_VAR], PIF::ScriptCompiler::LOCAL_BASE].pack("Cv")
    assert_includes code, [OPS[:GET_VAR], PIF::ScriptCompiler::LOCAL_BASE].pack("Cv")
    # A Mart's stock array becomes one "A,B" string.
    asm = PIF::Bytecode::Assembler.new
    PIF::ScriptCompiler.new(asm).statements("pbPokemonMart([:POTION,\n:POKEBALL])")
    assert_includes asm.finish, "POTION,POKEBALL"
    assert_raises(PIF::ScriptCompiler::Untranslatable) do
      PIF::ScriptCompiler.new(PIF::Bytecode::Assembler.new).statements("pbPokemonMart([1, 2])")
    end
    # The gym scripts' type lookup is rewritten to one native call, with the
    # type table read from the game's scripts as a constant.
    gym = "if $game_switches[987]\ngymArray = pbGet(151)\nelse\ngymArray = GYM_TYPES_ARRAY\nend\n" \
          "currentGym = pbGet(152)\ntypeIndex = gymArray[currentGym]\ntype = PBTypes.getName(typeIndex)\n" \
          "$game_variables[5] = type"
    assert_equal "setGymTypeName(5, 152, GYM_TYPES_CLASSIC)", PIF::ScriptCompiler.rewrite(gym)
    asm = PIF::Bytecode::Assembler.new
    types = ->(name) { name == "GYM_TYPES_CLASSIC" ? %i[NORMAL ROCK WATER] : raise("no #{name}") }
    PIF::ScriptCompiler.new(asm, constant: types).statements(gym)
    assert_includes asm.finish, "NORMAL,ROCK,WATER"
  end

  def test_player_sheets_are_composited
    data = PIF::DataExport.new(@game)
    pack = read_pack(data.build.to_s)
    _w, _h, n = pack[:recs]["CHDR"].unpack("vvv")
    assert_equal 40, n
    atlas = data.player_atlas.atlas
    s = data.player_atlas.sheets[0]
    px = ->(x, y) { atlas.rgba.byteslice((y * atlas.width + x) * 4, 4).unpack("C4") }
    # Half-transparent red clothes over grey base: source-over blend.
    assert_equal [150, 50, 50, 255], px.call(s.x + 1, s.y + 7)
    # Hat (16 px wide at 2x) covers the left of every frame's top; odd
    # patterns raise it by 2 px (1 px at 1x), so their last hat row is base.
    assert_equal [255, 255, 255, 255], px.call(s.x, s.y + 1)
    assert_equal [255, 255, 255, 255], px.call(s.x + 8, s.y + 1)
    assert_equal [255, 255, 255, 255], px.call(s.x, s.y + 3)
    assert_equal [150, 50, 50, 255], px.call(s.x + 8, s.y + 3)
    girl = data.player_atlas.sheets[2]
    assert_equal [0, 200, 0, 255], px.call(girl.x, girl.y)
  end

  def test_wear_records
    rec = PIF::WearExport.record(@game)
    assert_equal [2, 1, 1, 6], rec.unpack("v4")
    id, _, name, desc, price, tag, tags, looks = rec.byteslice(8, 24).unpack("V5vCC")
    assert_equal [PIF::Bytecode.symbol_hash("red"), 500, 0, 4, 1], [id, price, tag, tags, looks]
    assert_equal "Red\u2019s \"cap\"".b, rec.byteslice(name..).unpack1("Z*")
    assert_equal "A\ncap", rec.byteslice(desc..).unpack1("Z*")
    assert_equal %w[DEFAULT HAT PEWTER POKEMON-PIKACHU].map { |t| PIF::Bytecode.symbol_hash(t) }, rec.byteslice(8 + 96, 16).unpack("V4")
    pack = read_pack(PIF::WearExport.pack(@game).to_s)
    count = pack[:recs]["WIDX"].unpack1("V")
    keys = count.times.map { |i| pack[:recs]["WIDX"].byteslice(4 + i * 12, 4).unpack1("V") }
    assert_equal keys.sort, keys
    assert_includes keys, PIF::Bytecode.symbol_hash("clothes_walk_red")
    assert_equal 6, pack[:kind]
  end

  def test_town_map_record
    rec = PIF::TownMapExport.record(@game)
    assert_equal [3, 2], rec.unpack("vv")
    x, y, map, fx, fy, name, detail = rec.byteslice(4 + 16, 16).unpack("CCvvvVV")
    assert_equal [30, 3, 2, 1, 1], [x, y, map, fx, fy]
    assert_equal ["North", "Old Tower"], [name, detail].map { |o| rec.byteslice(o..).unpack1("Z*") }
    assert_equal 0, rec.byteslice(4 + 34, 2).unpack1("v") # the cave: nowhere to land
    # Map 1 by its metadata, map 2 by its name.
    assert_equal [1, 25, 3, 2, 30, 3], rec.byteslice(4 + 48, 8).unpack("vCCvCC")
    assert_equal [["map/map", "Pictures/map/map.png"]], PIF::TownMapExport.pictures(@game)
  end

  # Golden hash: any change to exporter output must be deliberate. Update the
  # constant (and docs/FORMATS.md if the layout changed) when it is.
  GOLDEN_MAP_CRC = 0x2344decf

  def test_golden_hash
    bytes = PIF::MapExport.new(@game, 1).build.to_s
    data = PIF::DataExport.new(@game, maps: [1, 2, 3], common_events: [1]).build.to_s
    if (out = ENV["PIF_FIXTURE_OUT"])
      FileUtils.mkdir_p(out)
      File.binwrite(File.join(out, "map_001.pak"), bytes)
      File.binwrite(File.join(out, "data.pak"), data)
      File.binwrite(File.join(out, "wear.pak"), PIF::WearExport.pack(@game).to_s)
      [2, 3].each { |id| File.binwrite(File.join(out, format("map_%03d.pak", id)), PIF::MapExport.new(@game, id).build.to_s) }
      File.binwrite(File.join(out, "mons.pak"), PIF::SpriteExport.new(@game, [1, 2, 3], jobs: 1).build.to_s)
      FileUtils.rm_rf(File.join(out, "game")) # for the C++ converter's tests
      FileUtils.cp_r(@dir, File.join(out, "game"))
    end
    assert_equal format("%08x", GOLDEN_MAP_CRC), format("%08x", Zlib.crc32(bytes))
  end
end
