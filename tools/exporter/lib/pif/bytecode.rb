# frozen_string_literal: true

module PIF
  # Event bytecode shared by map pages, common events and script switches.
  # Layout and semantics: docs/FORMATS.md "Event bytecode". The opcode values
  # must match src/world/script.h.
  module Bytecode
    OPS = {
      END: 0x00, JMP: 0x01, JF: 0x02, JF_KEEP: 0x03, JT_KEEP: 0x04, POP: 0x05, DUP: 0x06,
      PUSH_I32: 0x10, PUSH_STR: 0x11, GET_SW: 0x12, GET_VAR: 0x13, GET_SELF: 0x14,
      GET_EVENT_ID: 0x15, SET_SW: 0x16, SET_VAR: 0x17, GET_CHAR: 0x18, PUSH_BOOL: 0x19,
      EQ: 0x20, NE: 0x21, LT: 0x22, LE: 0x23, GT: 0x24, GE: 0x25,
      ADD: 0x26, SUB: 0x27, MUL: 0x28, DIV: 0x29, MOD: 0x2A, NOT: 0x2B, NEG: 0x2C,
      CALL: 0x30,
      TEXT: 0x40, CHOICES: 0x41, WAIT: 0x42, SWITCHES: 0x43, VAROP: 0x44, SELFSW: 0x45,
      TRANSFER: 0x46, SET_EVENT_POS: 0x47, MOVE_ROUTE: 0x48, WAIT_MOVE: 0x49, ERASE: 0x4A,
      CALL_COMMON: 0x4B, TONE: 0x4C, TRANSPARENT: 0x4D, UNSUPPORTED: 0x4E, SCRIPT_UNSUPPORTED: 0x4F,
      PIC_SHOW: 0x50, PIC_MOVE: 0x51, PIC_ROTATE: 0x52, PIC_ERASE: 0x53,
      PANORAMA: 0x54, FOG: 0x55, FOG_FADE: 0x56, FOG_TONE: 0x57,
      ANIMATION: 0x58, SCROLL: 0x59, FLASH: 0x5A, SHAKE: 0x5B
    }.freeze

    # Move route commands keep their RPG Maker codes; these carry arguments.
    ROUTE_JUMP = 14
    ROUTE_WAIT = 15
    ROUTE_SWITCH_ON = 27
    ROUTE_SWITCH_OFF = 28
    ROUTE_SPEED = 29
    ROUTE_FREQ = 30
    ROUTE_GRAPHIC = 41
    ROUTE_OPACITY = 42
    ROUTE_FLAG_REPEAT = 1
    ROUTE_FLAG_SKIPPABLE = 2

    PIC_CENTRED = 1
    PIC_VARIABLES = 2

    TEXT_KEEP_OPEN = 1 # choices follow: leave the message on screen

    NO_SHEET = 0xFFFF
    MAX_BLOB = 0xFFFF

    # 32-bit FNV-1a; how symbols (:POTION, PBItems::POTION) become integers.
    def self.symbol_hash(name)
      h = 0x811c9dc5
      name.to_s.each_byte { |b| h = ((h ^ b) * 0x01000193) & 0xFFFFFFFF }
      h
    end

    # Builds one self-contained blob: code, then move routes, then strings.
    # All addresses are byte offsets from the blob start (u16).
    class Assembler
      Label = Struct.new(:pos)

      attr_reader :code

      def initialize
        @code = +"".b
        @fixups = []   # [code offset, label]
        @strings = {}  # text => [code offsets]
      end

      def label = Label.new(nil)

      # Undo point for code that turns out to be untranslatable.
      def mark = [@code.bytesize, @fixups.size, @strings.transform_values(&:size)]

      def rollback(m)
        size, nfix, strs = m
        @code.slice!(size..)
        @fixups.slice!(nfix..)
        @strings.each_key { |k| strs.key?(k) ? @strings[k].slice!(strs[k]..) : @strings.delete(k) }
      end

      def place(label)
        label.pos = @code.bytesize
        label
      end

      def here = place(label)

      def op(name, fmt = nil, *args)
        @code << OPS.fetch(name).chr
        @code << args.pack(fmt) if fmt
        self
      end

      def raw(fmt, *args)
        @code << args.pack(fmt)
        self
      end

      def addr(label)
        @fixups << [@code.bytesize, label]
        @code << "\0\0"
        self
      end

      def str(text)
        text = text.to_s.dup.force_encoding("UTF-8").scrub.b
        # Message codes that play sounds (\me[Pkmn get]) go into audio.pak.
        text.scan(/\\(me|se)\[([^\]]*)\]/i) { |k, n| AudioRefs.note(k.downcase.to_sym, n) } if defined?(AudioRefs)
        (@strings[text] ||= []) << @code.bytesize
        @code << "\0\0"
        self
      end

      def jump(name, label)
        op(name)
        addr(label)
      end

      def push_int(v)
        v = v.to_i
        v -= 0x1_0000_0000 if v.between?(0x8000_0000, 0xFFFF_FFFF) # symbol hashes are u32
        v = v.clamp(-0x80000000, 0x7FFFFFFF)
        op(:PUSH_I32, "l<", v)
      end

      def finish
        out = @code.dup
        @fixups.each do |pos, label|
          raise "unplaced label" if label.pos.nil?
          out[pos, 2] = [label.pos].pack("v")
        end
        @strings.each do |text, positions|
          addr = out.bytesize
          len = [text.bytesize, 0xFFFF].min
          out << [len].pack("v") << text.byteslice(0, len) << "\0"
          positions.each { |pos| out[pos, 2] = [addr].pack("v") }
        end
        raise "event blob too large (#{out.bytesize} bytes)" if out.bytesize > MAX_BLOB
        out
      end
    end
  end
end
