# frozen_string_literal: true

# Marshal loading for RPG Maker XP / Pokémon Essentials data files.
#
# Marshal needs a class for every object it meets. We define the RGSS built-ins
# that use custom _load (Table, Color, Tone) and create any other class on
# demand as an empty shell, so we can read instance variables without running
# any game code.
module RPG; end

class Table
  attr_reader :xsize, :ysize, :zsize, :data

  def self._load(bytes)
    t = allocate
    _dim, xs, ys, zs, n = bytes.unpack("V5")
    t.instance_variable_set(:@xsize, xs)
    t.instance_variable_set(:@ysize, ys)
    t.instance_variable_set(:@zsize, zs)
    t.instance_variable_set(:@data, bytes.byteslice(20, n * 2).unpack("s<*"))
    t
  end

  def [](x, y = 0, z = 0)
    @data[x + (y * @xsize) + (z * @xsize * @ysize)]
  end
end

class Color
  def self._load(bytes) = allocate.tap { |o| o.instance_variable_set(:@rgba, bytes.unpack("E4")) }
end

class Tone
  def self._load(bytes) = allocate.tap { |o| o.instance_variable_set(:@rgba, bytes.unpack("E4")) }
end

module PIF
  module RMXP
    module_function

    def load(path)
      Marshal.load(decode(File.binread(path), path))
    rescue ArgumentError => e
      raise unless e.message =~ %r{undefined class/module (\S+)}
      define_shell($1)
      retry
    end

    # Since 6.x the game XORs its compiled GameData files with a 16-byte key kept
    # in its own scripts (Data/Scripts/001_Technical/000_Encryption.rb) and loads
    # them by XORing back, falling back to plain Marshal. We do the same. The key
    # is read from the player's copy, never stored here.
    def decode(raw, path)
      return raw if raw.start_with?("\x04\x08".b)
      key = xor_key(File.dirname(path))
      return raw unless key
      raw.bytes.each_with_index.map { |b, i| b ^ key[i % key.size] }.pack("C*")
    end

    def xor_key(data_dir)
      @xor_keys ||= {}
      return @xor_keys[data_dir] if @xor_keys.key?(data_dir)
      file = Dir.glob(File.join(data_dir, "Scripts", "**", "*Encryption*.rb")).min
      src = file && File.read(file)
      list = src && src[/ENCRYPTION_KEY\s*=\s*\[([^\]]*)\]/m, 1]
      @xor_keys[data_dir] = list && list.scan(/0x\h+|\d+/).map { |t| Integer(t) }
    end

    def define_shell(name)
      name.split("::").inject(Object) do |mod, part|
        if mod.const_defined?(part, false)
          mod.const_get(part, false)
        else
          mod.const_set(part, Class.new)
        end
      end
    end

    # Instance variable reader that tolerates missing ivars.
    def iv(obj, name) = obj.instance_variable_get(:"@#{name}")
  end
end
