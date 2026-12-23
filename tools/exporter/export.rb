#!/usr/bin/env ruby
# frozen_string_literal: true

# PIF-3DS exporter: reads a user-supplied Infinite Fusion folder and writes
# binary packs for the 3DS runtime. Never writes into the game folder.
#
#   ruby tools/exporter/export.rb --game /path/to/game [--out build/packs] [--maps 42,78] [--preview]
#
# Output goes to build/ (git-ignored). Copy build/packs/*.pak to
# sdmc:/3ds/pif3ds/packs/ on the SD card.
require "json"
require "optparse"
require "fileutils"
$LOAD_PATH.unshift(File.join(__dir__, "lib"))
require "pif/game_source"
require "pif/map_export"
require "pif/data_export"
require "pif/sprite_export"
require "pif/audio_export"

opts = { out: "build/packs", maps: [42], preview: false, cache: "build/cache/images", sprites: true, audio: true, jobs: 4 }
OptionParser.new do |o|
  o.banner = "usage: export.rb --game DIR [options]"
  o.on("--game DIR", "Infinite Fusion folder (contains Data/, Graphics/)") { |v| opts[:game] = v }
  o.on("--out DIR", "pack output dir (default build/packs)") { |v| opts[:out] = v }
  o.on("--maps LIST", "comma-separated map ids (default 42 = Pallet Town)") { |v| opts[:maps] = v.split(",").map { |s| Integer(s, 10) } }
  o.on("--species LIST", "species id numbers in scope, e.g. 1-151,163 (default: Gen 1 + what the maps use)") do |v|
    opts[:species] = v.split(",").flat_map { |r| a, b = r.split("-").map { |x| Integer(x, 10) }; (a..(b || a)).to_a }
  end
  o.on("--preview", "also write atlas PNGs to <out>/../preview") { opts[:preview] = true }
  o.on("--no-cache", "do not cache decoded PNGs") { opts[:cache] = nil }
  o.on("--no-sprites", "skip mons.pak (battler sprites; slow on the first run)") { opts[:sprites] = false }
  o.on("--no-audio", "skip audio.pak (needs ffmpeg on the PATH)") { opts[:audio] = false }
  o.on("--audio-raw", "audio.pak holds the game's own ogg/mp3/wav files (no ffmpeg), as the converter writes it") { opts[:audio_raw] = true }
  o.on("--logo PNG", "launch screen logo (default: the game's own Graphics/Titles/pokelogo.png)") { |v| opts[:logo] = v }
  o.on("--jobs N", Integer, "worker processes for sprite sheets (default 4)") { |v| opts[:jobs] = v }
end.parse!
abort("--game is required") unless opts[:game]

game = PIF::GameSource.new(opts[:game], cache_dir: opts[:cache])
FileUtils.mkdir_p(opts[:out])
manifest = { "exporter" => 1, "source" => game.version, "packs" => {} }

write = lambda do |name, pack, report|
  bytes = pack.to_s
  File.binwrite(File.join(opts[:out], name), bytes)
  manifest["packs"][name] = { "bytes" => bytes.bytesize, "crc32" => format("%08x", Zlib.crc32(bytes)) }.merge(report || {})
  warn format("wrote %-14s %8d bytes", name, bytes.bytesize)
end

coverage = PIF::EventCompiler::Coverage.new
common_events = []
opts[:maps].each do |id|
  m = PIF::MapExport.new(game, id, coverage: coverage)
  pack = m.build
  common_events.concat(m.common_events)
  write.call(format("map_%03d.pak", id), pack, m.report)
  lossy = m.report["lossy_tile_ids"]
  warn "  map #{id} #{m.report['name']}: #{m.report['atlas_tiles']} atlas tiles, #{lossy.size} lossy 2x tiles" unless lossy.empty?
  next unless opts[:preview]
  dir = File.join(File.dirname(File.expand_path(opts[:out])), "preview")
  FileUtils.mkdir_p(dir)
  m.atlas.save(File.join(dir, format("atlas_%03d.png", id)))
  m.chars.atlas&.save(File.join(dir, format("chars_%03d.png", id)))
end

# Data pack last: it holds the common events the maps call.
data = PIF::DataExport.new(game, common_events: common_events.uniq, coverage: coverage,
                                 maps: opts[:maps], species: opts[:species], logo: opts[:logo])
write.call("data.pak", data.build, data.report)
write.call("wear.pak", PIF::WearExport.pack(game), {})
if opts[:preview]
  dir = File.join(File.dirname(File.expand_path(opts[:out])), "preview")
  FileUtils.mkdir_p(dir)
  data.player_atlas.atlas.save(File.join(dir, "player.png"))
end

# Battler sprites for every species and fusion in scope.
if opts[:sprites]
  sprites = PIF::SpriteExport.new(game, data.species_scope, cache_dir: opts[:cache] && File.dirname(opts[:cache]),
                                                            jobs: opts[:jobs])
  write.call("mons.pak", sprites.build, sprites.report)
  warn format("mons: %d sprites %s, %d base fallbacks", sprites.report["sprites"], sprites.report["sources"].inspect,
              sprites.report["fallbacks"].size)
end

# Music and sounds (D-058): what the maps, events and battles play, transcoded
# by the user's ffmpeg.
if opts[:audio]
  if opts[:audio_raw] || PIF::AudioExport.ffmpeg_available?
    species = data.species_scope.filter_map { |id| (sym = data.mons.species_symbol(id)) ? [id, sym] : nil }
    audio = PIF::AudioExport.new(game, maps: opts[:maps], trainer_types: data.mons.trainer_keys.map(&:first),
                                       species: species, jobs: opts[:jobs], raw: opts[:audio_raw],
                                       cache_dir: opts[:cache] && File.join(File.dirname(opts[:cache]), "audio"))
    write.call("audio.pak", audio.build, audio.report)
    warn format("audio: %d sounds, %d missing", audio.report["tracks"], audio.report["missing"].size)
  else
    warn "audio: ffmpeg not found, skipping audio.pak (install ffmpeg or pass --no-audio)"
  end
end

# What the event compiler could not translate (docs/FORMATS.md "Coverage report").
cov = coverage.to_h
File.write(File.join(opts[:out], "event_coverage.json"), JSON.pretty_generate(cov))
warn format("events: %d commands, %d/%d scripts translated (see event_coverage.json)",
            cov["commands"], cov["scripts_translated"], cov["scripts_translated"] + cov["scripts_untranslated"])

File.write(File.join(opts[:out], "manifest.json"), JSON.pretty_generate(manifest))
