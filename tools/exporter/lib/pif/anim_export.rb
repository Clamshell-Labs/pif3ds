# frozen_string_literal: true

require_relative "bytecode"
require_relative "rmxp"

module PIF
  # ANIM: the map's small animations (the "!" over a trainer, rustling grass),
  # from Data/Animations.rxdata. Twin of src/convert/anim_export.cpp; layout in
  # docs/FORMATS.md, read by src/world/map_anims.h.
  module AnimExport
    # The ones the maps' events and the engine show.
    IDS = [1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 24, 25, 26, 31].freeze

    module_function

    def each(game)
      path = game.path("Data/Animations.rxdata")
      return unless File.file?(path)
      all = RMXP.load(path)
      IDS.each { |id| yield id, all[id] if all[id] }
    end

    # The picture files, without folder and extension.
    def sheets(game)
      names = []
      each(game) { |_, a| names << RMXP.iv(a, :animation_name).to_s }
      names.uniq.reject(&:empty?)
    end

    def sounds(game)
      names = []
      each(game) { |_, a| timings(a).each { |t| names << t[4] } }
      names.uniq
    end

    # [frame, volume, pitch, 0, name] of each sound.
    def timings(anim)
      (RMXP.iv(anim, :timings) || []).filter_map do |t|
        se = RMXP.iv(t, :se)
        name = RMXP.iv(se, :name).to_s
        next if name.empty?
        [RMXP.iv(t, :frame).to_i, RMXP.iv(se, :volume).to_i, RMXP.iv(se, :pitch).to_i, 0, name]
      end
    end

    def record(game)
      blobs = {}
      each(game) { |id, a| blobs[id] = animation(a) }
      count = IDS.max + 1
      at = 4 + (4 * count)
      offsets = (0...count).map do |id|
        next 0 unless blobs[id]
        at.tap { at += blobs[id].bytesize }
      end
      [count, 0, *offsets].pack("vvV*") + (0...count).map { |id| blobs[id] || "".b }.join
    end

    def animation(a)
      frames = RMXP.iv(a, :frames).first(RMXP.iv(a, :frame_max).to_i)
      name = RMXP.iv(a, :name).to_s
      fps = name =~ /\[\s*(\d+?)\s*\]\s*$/ ? $1.to_i : 20
      starts = [0]
      cells = +"".b
      frames.each do |f|
        d = RMXP.iv(f, :cell_data)
        n = 0
        RMXP.iv(f, :cell_max).to_i.times do |c|
          pattern, x, y, zoom, angle, mirror, opacity, blend = (0..7).map { |k| d[c, k] }
          next if pattern.nil? || pattern.negative?
          cells << [pattern, opacity, blend, mirror, x, y, zoom, angle].pack("CCCCs<s<s<s<")
          n += 1
        end
        starts << (starts.last + n)
      end
      sounds = timings(a)
      out = [Bytecode.symbol_hash("Animations/#{RMXP.iv(a, :animation_name)}"), RMXP.iv(a, :animation_hue).to_i,
             RMXP.iv(a, :position).to_i, fps, frames.size, sounds.size, 0].pack("Vs<CCCCv")
      sounds.each { |f, v, p, z, n| out << [f, v, p, z, AudioRefs.key(:se, n)].pack("CCCCV") }
      out << starts.pack("v*")
      out << "\0\0" if starts.size.odd?
      out << cells
    end
  end
end
