# frozen_string_literal: true

module PIF
  # EGGS and EGGI: what the Day Care and hatching need of each species in
  # scope, and the egg pictures. Layout: docs/FORMATS.md. Twin of
  # src/convert/egg_export.cpp.
  module EggExport
    GROUPS = %i[Monster Water1 Bug Flying Field Fairy Grass Humanlike Water3 Mineral Amorphous Water2 Ditto Dragon
                Undiscovered].freeze
    EGG_PX = 80
    SPRITE = 96
    CRACKS = 1000
    TRIPLE_EGG = 1005
    DIR = "Graphics/Battlers/Eggs"

    module_function

    def record(mons, move_index)
      scope = mons.scope
      base = 4 + (20 * scope.size)
      moves = +"".b
      rows = scope.map do |n|
        s = mons.species_by_number[n]
        groups = Array(RMXP.iv(s, :egg_groups)).filter_map { |g| GROUPS.index(g) }.uniq.sum { |k| 1 << k }
        baby, plain, incense = baby_of(mons, n)
        list = (RMXP.iv(s, :egg_moves) || []).filter_map { |m| move_index[m] }
        row = [RMXP.iv(s, :hatch_steps).to_i, groups, number(baby), number(plain),
               incense ? mons.sym_hash(incense) : 0, base + moves.bytesize, list.size, 0].pack("vvvvVVvv")
        moves << list.pack("v*")
        row
      end
      [scope.size, 0].pack("vv") + rows.join + moves
    end

    # SPEC numbers the three-way fusions from 60000.
    def number(n) = n >= 999_999 ? n - 999_999 + 60_000 : n

    # get_baby_species, as far back as the species in scope go. A step that
    # needs an incense (Chingling) is taken only by a parent that holds it.
    def baby_of(mons, n)
      baby = plain = n
      incense = nil
      5.times do
        before = (RMXP.iv(mons.species_by_number[baby], :evolutions) || []).find { |e| e[3] } or break
        target = RMXP.iv(mons.species_data[before[0]], :id_number)
        break unless mons.scope.include?(target)
        baby = target
        incense = RMXP.iv(mons.species_by_number[baby], :incense) || incense
        plain = baby unless incense
      end
      [baby, plain, incense]
    end

    def art_record(game, mons)
      arts = []
      load = lambda do |name|
        path = game.path("#{DIR}/#{name}.png")
        Image.load(path) if File.exist?(path)
      end
      add = lambda do |id, img, x0|
        blob = img && picture(img, x0)
        arts << [id, blob] if blob
      end
      add.call(0, load.call("000"), 0)
      mons.scope.each { |n| add.call(n, load.call(n), 0) if n < CRACKS }
      cracks = load.call("000_cracks")
      5.times { |i| add.call(CRACKS + i, cracks, i * EGG_PX * 2) }
      add.call(TRIPLE_EGG, load.call("egg_base"), 0)
      return if arts.empty?
      at = 4 + (12 * arts.size)
      index = arts.map { |id, blob| [id, 0, at, blob.bytesize].pack("vvVV").tap { at += blob.bytesize } }
      [arts.size, 0].pack("vv") + index.join + arts.map(&:last).join
    end

    # A picture at 2x: every other pixel, standing on the bottom of a battler's square.
    def picture(img, x0)
      return if x0 + (EGG_PX * 2) > img.width || EGG_PX * 2 > img.height
      side = "\0\0\0\0".b * ((SPRITE - EGG_PX) / 2)
      out = "\0\0\0\0".b * (SPRITE * (SPRITE - EGG_PX))
      EGG_PX.times do |y|
        out << side
        EGG_PX.times { |x| out << img.rgba.byteslice(((y * 2 * img.width) + x0 + (x * 2)) * 4, 4) }
        out << side
      end
      SpriteExport.encode(out).last
    end
  end
end
