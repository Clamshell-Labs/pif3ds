# frozen_string_literal: true

require "digest"
require "fileutils"
require "open3"
require "tmpdir"
require_relative "anim_export"
require_relative "rmxp"
require_relative "bytecode"
require_relative "pack_writer"

module PIF
  # Names of the sounds the exported events and scripts play, collected while
  # they compile (event commands 241/245/249/250, pbBGMPlay/pbMEPlay/pbSEPlay/pbBGSPlay with
  # a literal name).
  module AudioRefs
    CATEGORIES = %i[bgm me se bgs].freeze

    def self.all = (@all ||= Hash.new { |h, k| h[k] = {} })
    def self.reset! = (@all = nil)

    def self.note(cat, name)
      name = name.to_s
      return if name.empty?
      cat = :me if name.include?("Audio/ME/")
      cat = :se if name.include?("Audio/SE/")
      cat = :bgm if name.include?("Audio/BGM/")
      all[cat][name] = true
    end

    # The runtime's key for a sound: FNV-1a of "<cat>/<base name>", ASCII
    # lower-cased, without directories or extension (docs/FORMATS.md AIDX).
    def self.key(cat, name)
      base = File.basename(name.to_s.tr("\\", "/"))
      base = base.sub(/\.(ogg|mp3|wav|mid|midi|wma)\z/i, "")
      Bytecode.symbol_hash("#{cat}/#{base.b.downcase}")
    end
  end

  # Writes audio.pak: the music and sounds the exported scope plays, transcoded
  # to Ogg Vorbis (BGM/ME stereo 32 kHz, SE and cries mono 22.05 kHz) by
  # ffmpeg, which the user supplies. See docs/FORMATS.md "audio.pak" and D-058.
  class AudioExport
    CAT_ID = { bgm: 0, me: 1, se: 2, cry: 3, bgs: 4 }.freeze
    DIRS = { bgm: "Audio/BGM", me: "Audio/ME", se: "Audio/SE", cry: "Audio/SE/Cries", bgs: "Audio/BGS" }.freeze
    EXTS = %w[.ogg .mp3 .wav .wma].freeze

    # ADEF slots, in order (the runtime's audio::Default enum).
    DEFAULTS = %i[wild_bgm trainer_bgm wild_victory trainer_victory leader_victory capture_me
                  evolution_bgm evolution_me cursor_se decision_se cancel_se buzzer_se save_se
                  heal_me item_me title_bgm credits_bgm surf_bgm bicycle_bgm].freeze

    # Sounds the runtime plays by name (pbItemBall's and pbAddPokemon's MEs).
    EXTRA = [[:se, "PC open"], [:se, "PC access"], [:se, "PC close"], [:se, "BW_exp"], [:se, "Paralyze3"],
             [:se, "GUI storage pick up"], [:me, "Item get"], [:me, "Key item get"], [:me, "Voltorb Flip Win"], [:me, "match_call"], [:me, "Pkmn get"],
             [:me, "rocketQuest"], [:me, "Register phone"], [:me, "Voltorb Flip Game Over"], [:me, "SlotsWin"],
             [:me, "SlotsBigWin"], [:se, "SlotsCoin"], [:se, "SlotsStop"], [:se, "Voltorb Flip Explosion"],
             [:se, "Voltorb Flip Level Dropped"], [:se, "Voltorb Flip Mark"], [:se, "Voltorb Flip Point"],
             [:se, "Voltorb Flip Tile"], [:se, "Battle ball shake"], [:se, "Battle recall"],
             [:se, "Battle throw"], [:se, "Battle ball hit"], [:se, "Battle jump to ball"],
             [:se, "Battle ball drop"], [:se, "Battle catch click"],
             [:se, "step_tall_grass"], [:se, "wooden_bridge"], [:se, "puddle"],
             [:se, "Cut"], [:se, "Rock Smash"],
             [:bgm, "Legendary Birds"],
             [:bgm, "Pokemon HeartGold and SoulSilver - Wild Pokemon Battle (Kanto)"],
             [:bgm, "ultra_metropolis"]].freeze

    attr_reader :report

    # AIDX byte 13 (the runtime's audio::Codec). raw: copy the game's own
    # files instead of transcoding (what the on-device converter does, C3).
    CODEC = { vorbis: 0, mp3: 1, wav: 2 }.freeze

    def self.sniff(bytes)
      return :vorbis if bytes.start_with?("OggS".b)
      return :wav if bytes.start_with?("RIFF".b) && bytes.byteslice(8, 4) == "WAVE".b
      return :mp3 if bytes.start_with?("ID3".b) || (bytes.getbyte(0) == 0xFF && (bytes.getbyte(1).to_i & 0xE0) == 0xE0)
      nil
    end

    def initialize(game, maps:, trainer_types: [], species: [], cache_dir: nil, jobs: 4, ffmpeg: "ffmpeg", raw: false)
      @raw = raw
      @game = game
      @maps = maps
      @trainer_types = trainer_types.uniq
      @species = species
      @cache_dir = cache_dir
      @jobs = jobs
      @ffmpeg = ffmpeg
      @report = { "missing" => [], "tracks" => 0 }
    end

    def self.ffmpeg_available?(ffmpeg = "ffmpeg")
      _, st = Open3.capture2e(ffmpeg, "-hide_banner", "-version")
      st.success?
    rescue SystemCallError
      false
    end

    def build
      want = {} # [cat, key] => source path
      add = lambda do |cat, name|
        next if name.nil? || name.to_s.empty?
        src = resolve(cat, name)
        if src.nil?
          @report["missing"] << "#{cat}/#{name}"
          next
        end
        want[[cat, AudioRefs.key(cat, name)]] ||= src
      end

      ambience = map_ambience
      ambience.each_value { |name, *| add.call(:bgs, name) }
      maps = map_bgms
      maps.each { |_id, (name, *)| add.call(:bgm, name) if name }
      AudioRefs.all.each { |cat, names| names.each_key { |n| add.call(cat, n) } }
      trainers = trainer_bgms
      trainers.each_value { |name| add.call(:bgm, name) }
      EXTRA.each { |cat, name| add.call(cat, name) }
      AnimExport.sounds(@game).each { |name| add.call(:se, name) }
      defaults = default_names
      defaults.each { |cat, name| add.call(cat, name) if name }
      cries = @species.filter_map do |id, sym|
        src = resolve(:cry, sym.to_s)
        src ? [id, src] : nil
      end
      cries.each { |id, src| want[[:cry, Bytecode.symbol_hash("cry/#{id}")]] ||= src }

      encoded = transcode_all(want)
      entries = encoded.sort_by { |(_cat, key), _| key }
      idx = +"".b
      dat = +"".b
      entries.each do |(cat, key), bytes|
        codec = @raw ? CODEC[AudioExport.sniff(bytes)] : 0
        idx << [key, dat.bytesize, bytes.bytesize, CAT_ID[cat], codec, 0].pack("VVVCCv")
        dat << bytes
        dat << ("\0" * ((-dat.bytesize) % 4))
      end
      map_table = lambda do |list, cat|
        list.sort.reduce([list.size, 0].pack("vv")) do |b, (id, (name, auto, vol, pitch))|
          b << [id, auto ? 1 : 0, vol.clamp(0, 255), pitch.clamp(0, 255), 0, 0,
                name ? AudioRefs.key(cat, name) : 0].pack("vCCCCvV")
        end
      end
      atrn = [trainers.size, 0].pack("vv")
      trainers.sort_by { |t, _| Bytecode.symbol_hash(t) }.each do |t, name|
        atrn << [Bytecode.symbol_hash(t), AudioRefs.key(:bgm, name)].pack("VV")
      end
      adef = DEFAULTS.map do |slot|
        cat, name = defaults[DEFAULTS.index(slot)]
        name ? AudioRefs.key(cat, name) : 0
      end.pack("V*")
      @report["tracks"] = entries.size
      @report["bytes_audio"] = dat.bytesize
      @report["by_category"] = entries.group_by { |(cat, _), _| cat.to_s }.transform_values(&:size)
      # The index records come first so the runtime can read them and stream
      # ADAT from the file.
      PackWriter.new(PackWriter::KIND_AUDIO).add("AIDX", [entries.size, 0].pack("vv") + idx)
                .add("AMAP", map_table.(maps, :bgm)).add("ABGS", map_table.(ambience, :bgs)).add("ATRN", atrn).add("ADEF", adef).add("ADAT", dat)
    end

    private

    # map id => [bgm name or nil, autoplay, volume, pitch]
    def map_bgms
      @maps.to_h do |id|
        m = @game.map(id)
        b = RMXP.iv(m, :bgm)
        auto = RMXP.iv(m, :autoplay_bgm) ? true : false
        name = b && RMXP.iv(b, :name).to_s
        name = nil if name.nil? || name.empty?
        [id, [auto ? name : nil, auto && !name.nil?, (b && RMXP.iv(b, :volume) || 100).to_i,
              (b && RMXP.iv(b, :pitch) || 100).to_i]]
      end
    end

    # The maps that start a background sound of their own, or silence it (nil
    # name). One whose file is missing changes nothing.
    def map_ambience
      @maps.each_with_object({}) do |id, h|
        m = @game.map(id)
        b = RMXP.iv(m, :bgs)
        next unless b && RMXP.iv(m, :autoplay_bgs)
        name = RMXP.iv(b, :name).to_s
        next unless name.empty? || resolve(:bgs, name)
        h[id] = [name.empty? ? nil : name, true, (RMXP.iv(b, :volume) || 80).to_i, (RMXP.iv(b, :pitch) || 100).to_i]
      end
    end

    def trainer_bgms
      path = @game.path("Data/trainer_types.dat")
      types = File.exist?(path) ? RMXP.load(path) : {}
      @trainer_types.each_with_object({}) do |t, h|
        tt = types[t] or next
        bgm = RMXP.iv(tt, :battle_BGM).to_s
        h[t.to_s] = bgm unless bgm.empty?
      end
    end

    def metadata
      path = @game.path("Data/metadata.dat")
      md = File.exist?(path) ? RMXP.load(path) : {}
      md.is_a?(Hash) ? md[0] : nil
    end

    # A Settings constant (001_Settings.rb), or upstream's value when the
    # scripts don't define it as a literal.
    def setting(name, fallback)
      v = @game.respond_to?(:script_constant) ? (@game.script_constant(name) rescue nil) : nil
      v.is_a?(String) && !v.empty? ? v : fallback
    end

    # What the game's title screen plays: IF's GenOneStyle title (IntroScreen.rb)
    # picks its own track; Essentials' default is $data_system.title_bgm.
    def title_bgm
      src = @game.scripts.find { |f| File.basename(f) == "IntroScreen.rb" }
      # `bgm = "Track"`, or since 6.9.5 `bgm = Settings::KANTO ? "Track" : "other"`:
      # the first name on the line that the game folder has.
      line = src && File.read(src, encoding: "UTF-8").scrub[/class GenOneStyle.*?\bbgm\s*=([^\n]*)/m, 1]
      own = line.to_s.scan(/"([^"]+)"/).flatten.find { |n| resolve(:bgm, n) }
      return own if own
      x = RMXP.iv(@game.system, :title_bgm)
      name = x && RMXP.iv(x, :name).to_s
      name.nil? || name.empty? ? nil : name
    end

    def se_name(key)
      x = RMXP.iv(@game.system, key)
      x && RMXP.iv(x, :name).to_s
    end

    # pbPlayCursorSE & co.: the system's sound, or Essentials' own when it names none.
    def gui_se(key, fallback)
      name = se_name(key)
      name.to_s.empty? && resolve(:se, fallback) ? fallback : name
    end

    # [cat, name] per DEFAULTS slot, as pbGetWildBattleBGM & co. pick them
    # when no map or trainer overrides them.
    def default_names
      md = metadata
      wild = md && RMXP.iv(md, :wild_battle_BGM).to_s
      trainer = md && RMXP.iv(md, :trainer_battle_BGM).to_s
      capture = md && RMXP.iv(md, :wild_capture_ME).to_s
      surf = md && RMXP.iv(md, :surf_BGM).to_s
      bike = md && RMXP.iv(md, :bicycle_BGM).to_s
      [
        [:bgm, wild.to_s.empty? ? "Battle wild" : wild],
        [:bgm, trainer.to_s.empty? ? "Battle trainer" : trainer],
        [:me, setting("WILD_VICTORY_MUSIC", "wild-victory")],
        [:me, setting("TRAINER_VICTORY_MUSIC", "trainer-victory")],
        [:me, setting("LEADER_VICTORY_MUSIC", "Battle victory leader")],
        [:me, capture.to_s.empty? ? "Battle capture success" : capture],
        [:bgm, "Evolution"],
        [:me, "Evolution success"],
        [:se, gui_se(:cursor_se, "GUI sel cursor")],
        [:se, gui_se(:decision_se, "GUI sel decision")],
        [:se, gui_se(:cancel_se, "GUI sel cancel")],
        [:se, gui_se(:buzzer_se, "GUI sel buzzer")],
        [:se, se_name(:save_se)],
        [:me, "Pokemon Healing"],
        [:me, "Item get"],
        [:bgm, title_bgm],
        [:bgm, "Credits"], # Scene_Credits::BGM
        [:bgm, surf.to_s.empty? ? "Surfing" : surf],
        [:bgm, bike.to_s.empty? ? "Bicycle" : bike]
      ]
    end

    def dir_index(dir)
      @dir_index ||= {}
      @dir_index[dir] ||= begin
        full = @game.path(dir)
        # Sorted (lower-cased, like the converter's file index) so that when two
        # files share a name, e.g. "x.mp3" and "x.ogg", every machine picks the same.
        files = File.directory?(full) ? Dir.children(full).sort_by { |f| [f.tr("A-Z", "a-z").b, f.b] } : []
        files.each_with_object({}) do |f, h|
          ext = File.extname(f).downcase
          next unless EXTS.include?(ext)
          k = norm(File.basename(f, File.extname(f)))
          h[k] ||= File.join(full, f)
        end
      end
    end

    def norm(s) = s.to_s.dup.force_encoding("UTF-8").scrub.unicode_normalize(:nfc).downcase

    # The file a sound name refers to: its category's folder first, then the
    # others (scripts sometimes play an ME through pbBGMPlay and so on).
    def resolve(cat, name)
      base = File.basename(name.to_s.tr("\\", "/"))
      base = base.sub(/\.(ogg|mp3|wav|mid|midi|wma)\z/i, "")
      order = %i[cry bgs].include?(cat) ? [cat] : [cat] + (%i[bgm me se] - [cat])
      order.each do |c|
        hit = dir_index(DIRS[c])[norm(base)]
        return hit if hit
      end
      cat == :se ? dir_index("Audio/SE/steps")[norm(base)] : nil
    end

    def args_for(cat)
      if %i[bgm me].include?(cat)
        %w[-ac 2 -ar 32000 -c:a libvorbis -q:a 1]
      else
        %w[-ac 1 -ar 22050 -c:a libvorbis -q:a 2]
      end
    end

    def transcode_all(want)
      return copy_all(want) if @raw
      out = {}
      list = want.to_a
      queue = Queue.new
      list.each { |x| queue << x }
      mutex = Mutex.new
      workers = Array.new([@jobs, 1].max) do
        Thread.new do
          loop do
            item = begin
              queue.pop(true)
            rescue ThreadError
              break
            end
            (cat, key), src = item
            bytes = transcode(cat, src)
            mutex.synchronize do
              if bytes
                out[[cat, key]] = bytes
              else
                @report["missing"] << "#{cat}: #{File.basename(src)} (ffmpeg failed)"
              end
            end
          end
        end
      end
      workers.each(&:join)
      out
    end

    def copy_all(want)
      want.each_with_object({}) do |((cat, key), src), out|
        bytes = File.binread(src)
        if AudioExport.sniff(bytes)
          out[[cat, key]] = bytes
        else
          @report["missing"] << "#{cat}: #{File.basename(src)} (not ogg, mp3 or wav)"
        end
      end
    end

    def transcode(cat, src)
      args = args_for(cat)
      digest = Digest::SHA1.hexdigest([src, File.size(src), File.mtime(src).to_i, args].join("|"))
      cached = @cache_dir && File.join(@cache_dir, "#{digest}.ogg")
      return File.binread(cached) if cached && File.file?(cached)
      tmp = cached ? "#{cached}.tmp.ogg" : File.join(Dir.tmpdir, "pif_audio_#{digest}.ogg")
      FileUtils.mkdir_p(File.dirname(tmp))
      cmd = [@ffmpeg, "-hide_banner", "-loglevel", "error", "-y", "-i", src, "-vn", "-map_metadata", "-1", *args, tmp]
      _, st = Open3.capture2e(*cmd)
      return nil unless st.success? && File.file?(tmp)
      bytes = File.binread(tmp)
      if cached
        File.rename(tmp, cached)
      else
        File.delete(tmp)
      end
      bytes
    end
  end
end
