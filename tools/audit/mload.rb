# Lenient Marshal loader: auto-creates any missing class/module, handles RGSS _load types.
class Object
  def self.const_missing(n); c = Class.new; const_set(n, c); c; end
end
class Module
  def const_missing(n)
    c = Class.new
    c.define_singleton_method(:const_missing) { |m| x = Class.new; const_set(m, x); x }
    const_set(n, c); c
  end
end
module RPG; end
class Table
  attr_reader :xs, :ys, :zs, :data
  def self._load(s)
    t = allocate; dim, xs, ys, zs, n = s.unpack('V5')
    t.instance_variable_set(:@xs, xs); t.instance_variable_set(:@ys, ys); t.instance_variable_set(:@zs, zs)
    t.instance_variable_set(:@data, s[20, n*2].unpack('s<*')); t
  end
  def [](x, y=0, z=0); @data[x + y*@xs + z*@xs*@ys]; end
end
class Color; def self._load(s); o=allocate; o.instance_variable_set(:@v, s.unpack('E4')); o; end; end
class Tone;  def self._load(s); o=allocate; o.instance_variable_set(:@v, s.unpack('E4')); o; end; end
def mload(path)
  File.open(path, 'rb') do |f|
    Marshal.load(f, ->(o){
      # auto-define classes referenced by name on load
      o
    })
  end
rescue ArgumentError => e
  if e.message =~ /undefined class\/module (\S+)/
    name = $1
    parts = name.split('::'); mod = Object
    parts.each { |p| mod = mod.const_defined?(p, false) ? mod.const_get(p, false) : mod.const_missing(p.to_sym) }
    retry
  end
  raise
end
