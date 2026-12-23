# frozen_string_literal: true

# Writes the exporter tests' made-up game to a folder, with a font and three
# sounds, so the whole converter can run in CI without a byte of the real game.
#   ruby tools/winconvert/test/make_game.rb FOLDER [FONT.ttf]
require_relative "../../exporter/test/fixture"

root, font = ARGV
abort "usage: make_game.rb FOLDER [FONT.ttf]" unless root
Fixture.build(root)
if font
  FileUtils.mkdir_p(File.join(root, "Fonts"))
  ["power green.ttf", "power green small.ttf"].each { |f| FileUtils.cp(font, File.join(root, "Fonts", f)) }
end
pcm = Array.new(800) { |i| i % 40 < 20 ? 6000 : -6000 }.pack("s<*")
wav = ["RIFF", 36 + pcm.bytesize, "WAVEfmt ", 16, 1, 1, 8000, 16_000, 2, 16, "data", pcm.bytesize].pack("a4Va8VvvVVvva4V") + pcm
["SE/Cut", "SE/puddle", "SE/Anim/Hit", "ME/Item get"].each do |n|
  path = File.join(root, "Audio", "#{n}.wav")
  FileUtils.mkdir_p(File.dirname(path))
  File.binwrite(path, wav)
end
