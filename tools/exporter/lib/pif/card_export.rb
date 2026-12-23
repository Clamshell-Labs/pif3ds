# frozen_string_literal: true

require_relative "bytecode"

module PIF
  # CARD: the Trainer Card's backgrounds, and the pictures the card is drawn
  # from. Twin of src/convert/card_export.cpp; layout in docs/FORMATS.md, read
  # by src/world/cards.h.
  module CardExport
    FOLDER = "Trainer Card/backgrounds/"
    PLAYER = "Characters/player/"

    module_function

    # [id, switch, city] in purchaseCardBackground's order, then what the art
    # gallery sells.
    def cards(game)
      constant = ->(name) { game.script_constant(name) rescue nil }
      found = (constant["CARD_BACKGROUND_CITY_EXCLUSIVES"] || {}).map { |id, city| [id, 0, city.to_s] }
      found += (constant["CARD_BACKGROUND_DEFAULT_PURCHASABLE"] || []).map { |id| [id, 0, ""] }
      found += (constant["CARD_BACKGROUND_UNLOCKABLES"] || {}).map { |id, needs| [id, needs, ""] }
      flags = Dir.glob("#{game.path("Graphics/Pictures/#{FOLDER}flags")}/*_FLAG.png").map { |f| File.basename(f, ".png") }
      found += flags.sort_by(&:b).map { |f| ["flags/#{f}", 0xFFFF, ""] }
      found << ["500000", 0xFFFF, ""]
      found.select { |id, *| File.file?(game.path("Graphics/Pictures/#{FOLDER}#{id}.png")) }
    end

    # getDisplayedName
    def shown_name(id)
      id.downcase.tr("_", " ").sub(%r{\Aflags/}, "team ").split.map { |w| w[0].upcase + w[1..] }.join(" ")
    end

    def record(game)
      list = cards(game)
      strings = +"".b
      seen = {}
      rows = list.map do |id, needs, city|
        name = shown_name(id)
        at = seen[name] ||= (4 + (16 * list.size) + strings.bytesize).tap { strings << name.b << "\0" }
        [Bytecode.symbol_hash(FOLDER + id), city.empty? ? 0 : Bytecode.symbol_hash(city), needs, 0, at].pack("VVvvV")
      end
      [list.size, 0].pack("vv") + rows.join + strings
    end

    # [name in PICT, path under Graphics/] of the pictures the game has.
    def pictures(game)
      list = %w[overlay overlay_postgame icon_badges].map { |n| ["Trainer Card/#{n}", "Pictures/Trainer Card/#{n}.png"] }
      list << ["teamFlagFrame", "Pictures/teamFlagFrame.png"]
      list += cards(game).map { |id, *| [FOLDER + id, "Pictures/#{FOLDER}#{id}.png"] }
      # What the player on it holds; the player is drawn from wear.pak.
      balls = Dir.glob("#{game.path("Graphics/#{PLAYER}balls")}/*.png").map { |f| File.basename(f, ".png") }.sort_by(&:b)
      list += balls.map { |n| [n, "#{PLAYER}balls/#{n}.png"] } # by the item's own symbol
      # The same balls as they are thrown in battle (src/screens/battle.cpp).
      list += balls.flat_map do |n|
        [["#{n}/thrown", "Battle animations/ball_#{n}.png"], ["#{n}/open", "Battle animations/ball_#{n}_open.png"]]
      end
      list.select { |_, f| File.file?(game.path("Graphics/#{f}")) }
    end
  end
end
