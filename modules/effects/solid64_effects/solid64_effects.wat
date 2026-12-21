;; solid64_effects.wat — 64 px NCE test effect：solid RGB with three extras r/g/b.
(module
  (memory (export "memory") 1)
  (global $out (mut i32) (i32.const 0))
  (global $par (mut i32) (i32.const 0))
  (global $sch (mut i32) (i32.const 0))

  (func (export "nc_declare") (result i32)
    ;; region 0: OUT 64 px × RGB = 192 B
    (i32.store8 (i32.const 32) (i32.const 1))
    (i32.store8 (i32.const 33) (i32.const 0))
    (i32.store16 (i32.const 34) (i32.const 1))
    (i32.store (i32.const 36) (i32.const 192))
    ;; region 1: IN params, 2 + 2×(6+3) = 20 B, name_id 0xFFFF
    (i32.store8 (i32.const 48) (i32.const 0))
    (i32.store8 (i32.const 49) (i32.const 0))
    (i32.store16 (i32.const 50) (i32.const 0xFFFF))
    (i32.store (i32.const 52) (i32.const 20))
    ;; region 2: OUT extras schema, 4 + 3×9 + ("r\0g\0b\0"=6) = 37 B
    (i32.store8 (i32.const 64) (i32.const 1))
    (i32.store8 (i32.const 65) (i32.const 0))
    (i32.store16 (i32.const 66) (i32.const 0xFFFE))
    (i32.store (i32.const 68) (i32.const 37))
    (i32.const 3))

  (func (export "nc_bind") (result i32)
    (global.set $out (i32.load (i32.const 40)))
    (global.set $par (i32.load (i32.const 56)))
    (global.set $sch (i32.load (i32.const 72)))
    (i32.const 0))

  (func (export "nc_init") (result i32)
    (i32.store (global.get $sch) (i32.const 0x00010003)) ;; count=3, version=1
    ;; r: name_off 31, min 0, max 255, def 128
    (i32.store16 (i32.add (global.get $sch) (i32.const 4)) (i32.const 31))
    (i32.store16 (i32.add (global.get $sch) (i32.const 6)) (i32.const 0))
    (i32.store16 (i32.add (global.get $sch) (i32.const 8)) (i32.const 255))
    (i32.store16 (i32.add (global.get $sch) (i32.const 10)) (i32.const 128))
    (i32.store8 (i32.add (global.get $sch) (i32.const 12)) (i32.const 0))
    ;; g: name_off 33, min 0, max 255, def 80
    (i32.store16 (i32.add (global.get $sch) (i32.const 13)) (i32.const 33))
    (i32.store16 (i32.add (global.get $sch) (i32.const 15)) (i32.const 0))
    (i32.store16 (i32.add (global.get $sch) (i32.const 17)) (i32.const 255))
    (i32.store16 (i32.add (global.get $sch) (i32.const 19)) (i32.const 80))
    (i32.store8 (i32.add (global.get $sch) (i32.const 21)) (i32.const 0))
    ;; b: name_off 35, min 0, max 255, def 32
    (i32.store16 (i32.add (global.get $sch) (i32.const 22)) (i32.const 35))
    (i32.store16 (i32.add (global.get $sch) (i32.const 24)) (i32.const 0))
    (i32.store16 (i32.add (global.get $sch) (i32.const 26)) (i32.const 255))
    (i32.store16 (i32.add (global.get $sch) (i32.const 28)) (i32.const 32))
    (i32.store8 (i32.add (global.get $sch) (i32.const 30)) (i32.const 0))
    ;; names r\0 g\0 b\0
    (i32.store8 (i32.add (global.get $sch) (i32.const 31)) (i32.const 114))
    (i32.store8 (i32.add (global.get $sch) (i32.const 32)) (i32.const 0))
    (i32.store8 (i32.add (global.get $sch) (i32.const 33)) (i32.const 103))
    (i32.store8 (i32.add (global.get $sch) (i32.const 34)) (i32.const 0))
    (i32.store8 (i32.add (global.get $sch) (i32.const 35)) (i32.const 98))
    (i32.store8 (i32.add (global.get $sch) (i32.const 36)) (i32.const 0))
    (i32.const 0))

  (func (export "nc_tick") (param $seq i32) (param $t i32) (result i32)
    (local $i i32) (local $o i32) (local $r i32) (local $g i32) (local $b i32)
    ;; extras slots 6/7/8 → params + 2 + 2*slot = +14/+16/+18
    (local.set $r (i32.load16_u (i32.add (global.get $par) (i32.const 14))))
    (local.set $g (i32.load16_u (i32.add (global.get $par) (i32.const 16))))
    (local.set $b (i32.load16_u (i32.add (global.get $par) (i32.const 18))))
    (local.set $i (i32.const 0))
    (block $done
      (loop $loop
        (br_if $done (i32.ge_u (local.get $i) (i32.const 64)))
        (local.set $o (i32.add (global.get $out) (i32.mul (local.get $i) (i32.const 3))))
        (i32.store8 (local.get $o) (local.get $r))
        (i32.store8 (i32.add (local.get $o) (i32.const 1)) (local.get $g))
        (i32.store8 (i32.add (local.get $o) (i32.const 2)) (local.get $b))
        (local.set $i (i32.add (local.get $i) (i32.const 1)))
        (br $loop)))
    (i32.const 0)))
