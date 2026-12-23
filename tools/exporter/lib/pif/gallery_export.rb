# frozen_string_literal: true

module PIF
  # GALR: who drew how many sprites, for Goldenrod's art gallery, and for its
  # upper floor how complete each species is (SpriteCreditsUtils.rb). Layout:
  # docs/FORMATS.md. Twin of src/convert/gallery_export.cpp.
  module GalleryExport
    TOP = 5
    LINE = 10
    MIN_SPRITES = 6 # fewer can't fill the gallery
    FLAGS = "Graphics/Pictures/Trainer Card/backgrounds/flags"

    module_function

    def record(game, mons)
      path = game.sprite_credits_path
      return unless File.file?(path)
      nb = mons.nb_pokemon
      sprites = {} # [head, body, letters] => artist; the last line wins
      File.foreach(path, encoding: "UTF-8") do |line|
        name, artist = line.scrub.split(",", 3)
        artist = artist.to_s.sub(/#\d*\s*\z/, "").strip
        m = /\A(\d{1,4})(?:\.(\d{1,4}))?([a-zA-Z]{0,3})\z/.match(name.to_s)
        next if artist.empty? || !m
        head = m[1].to_i
        body = m[2].to_i
        next if head < 1 || head > nb || body > nb
        sprites[[head, body, m[3]]] = artist
      end
      return if sprites.empty?

      per_artist = Hash.new(0)
      unique = Hash.new(0)
      by_species = Hash.new { |h, k| h[k] = Hash.new(0) }
      by_artist = Hash.new { |h, k| h[k] = Hash.new(0) }
      drawn = 0
      sprites.each do |(head, body, letters), artist|
        per_artist[artist] += 1
        drawn += 1 if letters.empty?
        parts = [head, body].uniq - [0]
        parts.each do |n|
          by_species[n][artist] += 1
          by_artist[artist][n] += 1
          unique[n] += 1 if letters.empty? && body.positive?
        end
      end
      artists = ranked(per_artist).select { |_a, n| n >= MIN_SPRITES }
      flags = team_flags(game, mons, nb)

      strings = StringTable.new(12 + (16 * artists.size) + (40 * nb) + (56 * flags.size))
      top = lambda do |tally|
        t = ranked(tally).first(TOP)
        (Array.new(TOP) { |i| t[i] ? strings.add(t[i][0]) : 0 } + Array.new(TOP) { |i| t[i] ? t[i][1] : 0 }).pack("V5v5")
      end
      species_name = ->(n) { (s = mons.species_by_number[n]) ? RMXP.iv(s, :real_name) : "???" }
      out = [artists.size, nb, flags.size, 0, drawn].pack("v4V")
      artists.each do |artist, n|
        fav, count = by_artist[artist].min_by { |id, c| [-c, id] }
        out << [strings.add(artist), strings.add(species_name.(fav)), n, fav, count, 0].pack("VVv4")
      end
      (1..nb).each do |n|
        out << [strings.add(species_name.(n)), unique[n], 0].pack("Vvv") << top.(by_species[n]) << [0].pack("v")
      end
      flags.each do |name, line|
        sum = Hash.new(0)
        line.each { |n| by_species[n].each { |a, c| sum[a] += c } }
        out << [strings.add(name)].pack("V") << Array.new(LINE) { |i| line[i] || 0 }.pack("v*") << top.(sum) << [0].pack("v")
      end
      out + strings.bytes
    end

    def ranked(tally) = tally.sort_by { |a, n| [-n, a.b] }

    # Trainer Card flags: a species and its whole evolution line (get_related_species).
    def team_flags(game, mons, nb)
      data = mons.species_data
      Dir.glob(File.join(game.path(FLAGS), "*_FLAG.png")).filter_map do |file|
        sp = data[File.basename(file, "_FLAG.png").to_sym] or next
        first = sp
        5.times do
          before = (RMXP.iv(first, :evolutions) || []).find { |e| e[3] } or break
          first = data[before[0]]
        end
        line = [RMXP.iv(first, :id_number)]
        i = 0
        while i < line.size
          (RMXP.iv(mons.species_by_number[line[i]], :evolutions) || []).each do |target, _method, _param, prevo|
            n = RMXP.iv(data[target], :id_number)
            line << n unless prevo || n > nb || line.size >= LINE || line.include?(n)
          end
          i += 1
        end
        [RMXP.iv(sp, :real_name).dup.force_encoding("UTF-8"), line]
      end.sort_by { |name, _l| name.b }
    end
  end
end
