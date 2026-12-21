;; bar64_effects.wat — 64 px NCE test effect：width／level extras + standard reverse。
(module
  (memory (export "memory") 1)
  (global $out (mut i32) (i32.const 0))
  (global $par (mut i32) (i32.const 0))
  (global $sch (mut i32) (i32.const 0))

  (func (export "nc_declare") (result i32)
    (i32.store8 (i32.const 32) (i32.const 1))
    (i32.store8 (i32.const 33) (i32.const 0))
    (i32.store16 (i32.const 34) (i32.const 1))
    (i32.store (i32.const 36) (i32.const 192))
    ;; IN params 2 + 2×(6+2) = 18 B
    (i32.store8 (i32.const 48) (i32.const 0))
    (i32.store8 (i32.const 49) (i32.const 0))
    (i32.store16 (i32.const 50) (i32.const 0xFFFF))
    (i32.store (i32.const 52) (i32.const 18))
    ;; schema 4 + 2×9 + ("width\0level\0"=12) = 34 B
    (i32.store8 (i32.const 64) (i32.const 1))
    (i32.store8 (i32.const 65) (i32.const 0))
    (i32.store16 (i32.const 66) (i32.const 0xFFFE))
    (i32.store (i32.const 68) (i32.const 34))
    (i32.const 3))

  (func (export "nc_bind") (result i32)
    (global.set $out (i32.load (i32.const 40)))
    (global.set $par (i32.load (i32.const 56)))
    (global.set $sch (i32.load (i32.const 72)))
    (i32.const 0))

  (func (export "nc_init") (result i32)
    (i32.store (global.get $sch) (i32.const 0x00010002)) ;; count=2, version=1
    ;; width: name_off 22, min 0, max 64, def 32
    (i32.store16 (i32.add (global.get $sch) (i32.const 4)) (i32.const 22))
    (i32.store16 (i32.add (global.get $sch) (i32.const 6)) (i32.const 0))
    (i32.store16 (i32.add (global.get $sch) (i32.const 8)) (i32.const 64))
    (i32.store16 (i32.add (global.get $sch) (i32.const 10)) (i32.const 32))
    (i32.store8 (i32.add (global.get $sch) (i32.const 12)) (i32.const 0))
    ;; level: name_off 28, min 0, max 255, def 128
    (i32.store16 (i32.add (global.get $sch) (i32.const 13)) (i32.const 28))
    (i32.store16 (i32.add (global.get $sch) (i32.const 15)) (i32.const 0))
    (i32.store16 (i32.add (global.get $sch) (i32.const 17)) (i32.const 255))
    (i32.store16 (i32.add (global.get $sch) (i32.const 19)) (i32.const 128))
    (i32.store8 (i32.add (global.get $sch) (i32.const 21)) (i32.const 0))
    ;; "width\0" at 22
    (i32.store (i32.add (global.get $sch) (i32.const 22)) (i32.const 0x74646977))
    (i32.store16 (i32.add (global.get $sch) (i32.const 26)) (i32.const 104))
    ;; "level\0" at 28
    (i32.store (i32.add (global.get $sch) (i32.const 28)) (i32.const 0x6576656c))
    (i32.store16 (i32.add (global.get $sch) (i32.const 32)) (i32.const 108))
    (i32.const 0))

  (func (export "nc_tick") (param $seq i32) (param $t i32) (result i32)
    (local $i i32) (local $idx i32) (local $o i32) (local $v i32)
    (local $width i32) (local $level i32) (local $rev i32)
    (local.set $width (i32.load16_u (i32.add (global.get $par) (i32.const 14))))
    (local.set $level (i32.load16_u (i32.add (global.get $par) (i32.const 16))))
    (local.set $rev (i32.load16_u (i32.add (global.get $par) (i32.const 6))))
    (local.set $i (i32.const 0))
    (block $done
      (loop $loop
        (br_if $done (i32.ge_u (local.get $i) (i32.const 64)))
        (local.set $idx (local.get $i))
        (if (local.get $rev)
          (then (local.set $idx (i32.sub (i32.const 63) (local.get $i)))))
        (if (i32.lt_u (local.get $idx) (local.get $width))
          (then (local.set $v (local.get $level)))
          (else (local.set $v (i32.const 0))))
        (local.set $o (i32.add (global.get $out) (i32.mul (local.get $i) (i32.const 3))))
        (i32.store8 (local.get $o) (local.get $v))
        (i32.store8 (i32.add (local.get $o) (i32.const 1)) (local.get $v))
        (i32.store8 (i32.add (local.get $o) (i32.const 2)) (local.get $v))
        (local.set $i (i32.add (local.get $i) (i32.const 1)))
        (br $loop)))
    (i32.const 0)))
