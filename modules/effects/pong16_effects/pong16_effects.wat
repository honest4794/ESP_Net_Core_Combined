;; pong16_effects.wat — 16×16 (256 px) NCE Pong：2×2 波 + 兩塊自動拍 + 中線。
;; OUT = 256 px × 3 B = 768 B；row-major y*16+x。
;; extras: ball_speed (1..8, def 3) → 每步間隔 = 120000/ball_speed us；
;;         paddle_h (2..8, def 4)。
(module
  (memory (export "memory") 1)

  (global $out (mut i32) (i32.const 0))
  (global $par (mut i32) (i32.const 0))
  (global $sch (mut i32) (i32.const 0))

  ;; ── state @ 32768 (0x8000) ──
  ;; 32768 bx | 32772 by | 32776 vx | 32780 vy | 32784 ly | 32788 ry
  ;; 32792 last_step_us | 32796 rng | 32800 paddle_h | 32804 interval_us
  ;; 32808 steps | 32812 scoreL | 32816 scoreR

  (func $put (param $x i32) (param $y i32) (param $r i32) (param $g i32) (param $b i32)
    (local $o i32)
    (local.set $o (i32.add (global.get $out)
      (i32.mul (i32.add (i32.mul (local.get $y) (i32.const 16)) (local.get $x)) (i32.const 3))))
    (i32.store8 (local.get $o) (local.get $r))
    (i32.store8 (i32.add (local.get $o) (i32.const 1)) (local.get $g))
    (i32.store8 (i32.add (local.get $o) (i32.const 2)) (local.get $b)))

  (func $rect (param $x i32) (param $y i32) (param $w i32) (param $h i32)
              (param $r i32) (param $g i32) (param $b i32)
    (local $i i32) (local $j i32) (local $xe i32) (local $ye i32)
    (local.set $xe (i32.add (local.get $x) (local.get $w)))
    (local.set $ye (i32.add (local.get $y) (local.get $h)))
    (local.set $j (local.get $y))
    (block $rows
      (loop $rl
        (br_if $rows (i32.ge_u (local.get $j) (local.get $ye)))
        (local.set $i (local.get $x))
        (block $cols
          (loop $cl
            (br_if $cols (i32.ge_u (local.get $i) (local.get $xe)))
            (call $put (local.get $i) (local.get $j) (local.get $r) (local.get $g) (local.get $b))
            (local.set $i (i32.add (local.get $i) (i32.const 1)))
            (br $cl)))
        (local.set $j (i32.add (local.get $j) (i32.const 1)))
        (br $rl))))

  ;; 隨機 vy ±1（xorshift LCG）
  (func $rand_vy
    (local $r i32)
    (local.set $r (i32.add (i32.mul (i32.load (i32.const 32796)) (i32.const 1664525))
                           (i32.const 1013904223)))
    (i32.store (i32.const 32796) (local.get $r))
    (if (i32.and (local.get $r) (i32.const 512))
      (then (i32.store (i32.const 32780) (i32.const 1)))
      (else (i32.store (i32.const 32780) (i32.const -1)))))

  ;; 重新發球：置中，隨機 vx ±1 + vy ±1
  (func $serve
    (local $r i32)
    (i32.store (i32.const 32768) (i32.const 7))
    (i32.store (i32.const 32772) (i32.const 7))
    (local.set $r (i32.add (i32.mul (i32.load (i32.const 32796)) (i32.const 1664525))
                           (i32.const 1013904223)))
    (i32.store (i32.const 32796) (local.get $r))
    (if (i32.and (local.get $r) (i32.const 256))
      (then (i32.store (i32.const 32776) (i32.const 1)))
      (else (i32.store (i32.const 32776) (i32.const -1))))
    (call $rand_vy))

  (func $step
    (local $ph i32) (local $tgt i32) (local $v i32) (local $by i32) (local $bx i32)

    (local.set $ph (i32.load (i32.const 32800)))

    ;; paddle 每步追波（16×16 太細，慢半步就會成日漏波）；每步都追 → 來回對打
    ;; left paddle: target = ball centre − ph/2
        (local.set $tgt (i32.sub (i32.add (i32.load (i32.const 32772)) (i32.const 1))
                                 (i32.div_u (local.get $ph) (i32.const 2))))
        (local.set $v (i32.load (i32.const 32784)))
        (if (i32.lt_s (local.get $v) (local.get $tgt)) (then (local.set $v (i32.add (local.get $v) (i32.const 1)))))
        (if (i32.gt_s (local.get $v) (local.get $tgt)) (then (local.set $v (i32.sub (local.get $v) (i32.const 1)))))
        (if (i32.lt_s (local.get $v) (i32.const 0)) (then (local.set $v (i32.const 0))))
        (if (i32.gt_s (local.get $v) (i32.sub (i32.const 16) (local.get $ph)))
          (then (local.set $v (i32.sub (i32.const 16) (local.get $ph)))))
        (i32.store (i32.const 32784) (local.get $v))
        ;; right paddle
        (local.set $v (i32.load (i32.const 32788)))
        (if (i32.lt_s (local.get $v) (local.get $tgt)) (then (local.set $v (i32.add (local.get $v) (i32.const 1)))))
        (if (i32.gt_s (local.get $v) (local.get $tgt)) (then (local.set $v (i32.sub (local.get $v) (i32.const 1)))))
        (if (i32.lt_s (local.get $v) (i32.const 0)) (then (local.set $v (i32.const 0))))
        (if (i32.gt_s (local.get $v) (i32.sub (i32.const 16) (local.get $ph)))
          (then (local.set $v (i32.sub (i32.const 16) (local.get $ph)))))
        (i32.store (i32.const 32788) (local.get $v))

    ;; 波：x/y 各行一步
    (i32.store (i32.const 32768)
      (i32.add (i32.load (i32.const 32768)) (i32.load (i32.const 32776))))
    (i32.store (i32.const 32772)
      (i32.add (i32.load (i32.const 32772)) (i32.load (i32.const 32780))))

    ;; 上下牆 bounce
    (if (i32.lt_s (i32.load (i32.const 32772)) (i32.const 0))
      (then (i32.store (i32.const 32772) (i32.const 0))
            (i32.store (i32.const 32780) (i32.const 1))))
    (if (i32.gt_s (i32.load (i32.const 32772)) (i32.const 14))
      (then (i32.store (i32.const 32772) (i32.const 14))
            (i32.store (i32.const 32780) (i32.const -1))))

    ;; 左拍撞擊（ball 3×3 [bx,bx+2] × [by,by+2]；拍 x=1..2, y=ly..ly+ph-1）
    (if (i32.lt_s (i32.load (i32.const 32776)) (i32.const 0))
      (then
        (if (i32.le_s (i32.load (i32.const 32768)) (i32.const 1))
          (then
            (if (i32.and
                  (i32.ge_s (i32.add (i32.load (i32.const 32772)) (i32.const 1)) (i32.load (i32.const 32784)))
                  (i32.le_s (i32.load (i32.const 32772))
                            (i32.add (i32.load (i32.const 32784)) (i32.sub (local.get $ph) (i32.const 1)))))
              (then
                (i32.store (i32.const 32776) (i32.const 1))
                (i32.store (i32.const 32768) (i32.const 2))
                (call $rand_vy)))))))

    ;; 右拍撞擊（拍 x=61..62）
    (if (i32.gt_s (i32.load (i32.const 32776)) (i32.const 0))
      (then
        (if (i32.ge_s (i32.load (i32.const 32768)) (i32.const 13))
          (then
            (if (i32.and
                  (i32.ge_s (i32.add (i32.load (i32.const 32772)) (i32.const 1)) (i32.load (i32.const 32788)))
                  (i32.le_s (i32.load (i32.const 32772))
                            (i32.add (i32.load (i32.const 32788)) (i32.sub (local.get $ph) (i32.const 1)))))
              (then
                (i32.store (i32.const 32776) (i32.const -1))
                (i32.store (i32.const 32768) (i32.const 12))
                (call $rand_vy)))))))

    ;; 出界：俾另一邊一分，然後重新發球
    (if (i32.lt_s (i32.load (i32.const 32768)) (i32.const 0))
      (then (i32.store (i32.const 32816) (i32.add (i32.load (i32.const 32816)) (i32.const 1)))
            (call $serve)))
    (if (i32.gt_s (i32.load (i32.const 32768)) (i32.const 14))
      (then (i32.store (i32.const 32812) (i32.add (i32.load (i32.const 32812)) (i32.const 1)))
            (call $serve)))

    (i32.store (i32.const 32808) (i32.add (i32.load (i32.const 32808)) (i32.const 1))))

  (func $draw
    (local $i i32)
    ;; 深藍背景
    (call $rect (i32.const 0) (i32.const 0) (i32.const 16) (i32.const 16)
                (i32.const 3) (i32.const 6) (i32.const 18))
    ;; 中線：每 4 行畫 1×2 暗藍 dash（x=31）
    (local.set $i (i32.const 0))
    (block $nd
      (loop $nl
        (br_if $nd (i32.ge_u (local.get $i) (i32.const 16)))
        (call $rect (i32.const 7) (local.get $i) (i32.const 1) (i32.const 2)
                    (i32.const 40) (i32.const 70) (i32.const 110))
        (local.set $i (i32.add (local.get $i) (i32.const 4)))
        (br $nl)))
    ;; 左拍：青藍；右拍：粉紅
    (call $rect (i32.const 0) (i32.load (i32.const 32784)) (i32.const 2)
                (i32.load (i32.const 32800)) (i32.const 60) (i32.const 220) (i32.const 255))
    (call $rect (i32.const 14) (i32.load (i32.const 32788)) (i32.const 2)
                (i32.load (i32.const 32800)) (i32.const 255) (i32.const 96) (i32.const 140))
    ;; 波：3×3 米白
    (call $rect (i32.load (i32.const 32768)) (i32.load (i32.const 32772))
                (i32.const 2) (i32.const 2) (i32.const 255) (i32.const 240) (i32.const 170)))

  (func (export "nc_declare") (result i32)
    ;; region 0: OUT 256 px × 3 B = 768 B
    (i32.store8 (i32.add (global.get $sch) (i32.const 32)) (i32.const 1))
    (i32.store8 (i32.add (global.get $sch) (i32.const 33)) (i32.const 0))
    (i32.store16 (i32.const 34) (i32.const 1))
    (i32.store (i32.const 36) (i32.const 768))
    ;; region 1: IN params 2 + 2×(6+2) = 18 B
    (i32.store8 (i32.const 48) (i32.const 0))
    (i32.store8 (i32.const 49) (i32.const 0))
    (i32.store16 (i32.const 50) (i32.const 0xFFFF))
    (i32.store (i32.const 52) (i32.const 18))
    ;; region 2: OUT extras schema 4 + 2×9 + ("ball_speed\0"=11 + "paddle_h\0"=9) = 42 B
    (i32.store8 (i32.const 64) (i32.const 1))
    (i32.store8 (i32.const 65) (i32.const 0))
    (i32.store16 (i32.const 66) (i32.const 0xFFFE))
    (i32.store (i32.const 68) (i32.const 42))
    (i32.const 3))

  (func (export "nc_bind") (result i32)
    (global.set $out (i32.load (i32.const 40)))
    (global.set $par (i32.load (i32.const 56)))
    (global.set $sch (i32.load (i32.const 72)))
    (i32.const 0))

  (func (export "nc_init") (result i32)
    (local $sp i32) (local $ph i32)
    ;; extras schema: count=2, version=1
    (i32.store (global.get $sch) (i32.const 0x00010002))
    ;; ball_speed: name_off 22, min 1, max 8, def 3, type 0
    (i32.store16 (i32.add (global.get $sch) (i32.const 4)) (i32.const 22))
    (i32.store16 (i32.add (global.get $sch) (i32.const 6)) (i32.const 1))
    (i32.store16 (i32.add (global.get $sch) (i32.const 8)) (i32.const 8))
    (i32.store16 (i32.add (global.get $sch) (i32.const 10)) (i32.const 3))
    (i32.store8 (i32.add (global.get $sch) (i32.const 12)) (i32.const 0))
    ;; paddle_h: name_off 33, min 4, max 20, def 10, type 0
    (i32.store16 (i32.add (global.get $sch) (i32.const 13)) (i32.const 33))
    (i32.store16 (i32.add (global.get $sch) (i32.const 15)) (i32.const 2))
    (i32.store16 (i32.add (global.get $sch) (i32.const 17)) (i32.const 8))
    (i32.store16 (i32.add (global.get $sch) (i32.const 19)) (i32.const 4))
    (i32.store8 (i32.add (global.get $sch) (i32.const 21)) (i32.const 0))
    (i32.store8 (i32.add (global.get $sch) (i32.const 22)) (i32.const 98))
    (i32.store8 (i32.add (global.get $sch) (i32.const 23)) (i32.const 97))
    (i32.store8 (i32.add (global.get $sch) (i32.const 24)) (i32.const 108))
    (i32.store8 (i32.add (global.get $sch) (i32.const 25)) (i32.const 108))
    (i32.store8 (i32.add (global.get $sch) (i32.const 26)) (i32.const 95))
    (i32.store8 (i32.add (global.get $sch) (i32.const 27)) (i32.const 115))
    (i32.store8 (i32.add (global.get $sch) (i32.const 28)) (i32.const 112))
    (i32.store8 (i32.add (global.get $sch) (i32.const 29)) (i32.const 101))
    (i32.store8 (i32.add (global.get $sch) (i32.const 30)) (i32.const 101))
    (i32.store8 (i32.add (global.get $sch) (i32.const 31)) (i32.const 100))
    (i32.store8 (i32.add (global.get $sch) (i32.const 32)) (i32.const 0))
    (i32.store8 (i32.add (global.get $sch) (i32.const 33)) (i32.const 112))
    (i32.store8 (i32.add (global.get $sch) (i32.const 34)) (i32.const 97))
    (i32.store8 (i32.add (global.get $sch) (i32.const 35)) (i32.const 100))
    (i32.store8 (i32.add (global.get $sch) (i32.const 36)) (i32.const 100))
    (i32.store8 (i32.add (global.get $sch) (i32.const 37)) (i32.const 108))
    (i32.store8 (i32.add (global.get $sch) (i32.const 38)) (i32.const 101))
    (i32.store8 (i32.add (global.get $sch) (i32.const 39)) (i32.const 95))
    (i32.store8 (i32.add (global.get $sch) (i32.const 40)) (i32.const 104))
    (i32.store8 (i32.add (global.get $sch) (i32.const 41)) (i32.const 0))
    ;; 讀 extras slots 6/7（params + 2 + 2*slot）
    (local.set $sp (i32.load16_u (i32.add (global.get $par) (i32.const 14))))
    (if (i32.lt_u (local.get $sp) (i32.const 1)) (then (local.set $sp (i32.const 1))))
    (if (i32.gt_u (local.get $sp) (i32.const 8)) (then (local.set $sp (i32.const 8))))
    (i32.store (i32.const 32804) (i32.div_u (i32.const 120000) (local.get $sp)))
    (local.set $ph (i32.load16_u (i32.add (global.get $par) (i32.const 16))))
    (if (i32.lt_u (local.get $ph) (i32.const 2)) (then (local.set $ph (i32.const 2))))
    (if (i32.gt_u (local.get $ph) (i32.const 8)) (then (local.set $ph (i32.const 8))))
    (i32.store (i32.const 32800) (local.get $ph))
    ;; 初始狀態
    (i32.store (i32.const 32768) (i32.const 7))
    (i32.store (i32.const 32772) (i32.const 7))
    (i32.store (i32.const 32776) (i32.const 1))
    (i32.store (i32.const 32780) (i32.const 1))
    (i32.store (i32.const 32784) (i32.div_u (i32.sub (i32.const 16) (local.get $ph)) (i32.const 2)))
    (i32.store (i32.const 32788) (i32.div_u (i32.sub (i32.const 16) (local.get $ph)) (i32.const 2)))
    (i32.store (i32.const 32792) (i32.const 0))
    (i32.store (i32.const 32796) (i32.const 305419896))
    (i32.store (i32.const 32808) (i32.const 0))
    (i32.store (i32.const 32812) (i32.const 0))
    (i32.store (i32.const 32816) (i32.const 0))
    (i32.const 0))

  (func (export "nc_tick") (param $seq i32) (param $t i32) (result i32)
    (local $last i32) (local $iv i32)
    (local.set $iv (i32.load (i32.const 32804)))
    (local.set $last (i32.load (i32.const 32792)))
    (if (i32.ge_u (i32.sub (local.get $t) (local.get $last)) (local.get $iv))
      (then
        (i32.store (i32.const 32792) (local.get $t))
        (call $step)))
    (call $draw)
    (i32.const 0)))
