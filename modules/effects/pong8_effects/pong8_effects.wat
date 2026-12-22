;; pong8_effects.wat — 8×8 單像素乒乓（NCE）。
;; 一粒像素喺 8×8 格入面彈；其他 63 格全黑（冇背景光）。
;; 每次撞到邊界就轉下一個顏色（8 色循環）；撞角都會旋轉但呢條路徑永遠唔會撞角。
;; OUT region 0 = 64 px × 3 B = 192 B（row-major y*8+x，RGB byte 直出）。
;; extras: ball_speed (1..8, def 3) → 每步間隔 = 120000/ball_speed µs。
(module
  (memory (export "memory") 1)
  (global $out (mut i32) (i32.const 0))
  (global $par (mut i32) (i32.const 0))
  (global $sch (mut i32) (i32.const 0))

  ;; 調色盤 @ 1024（8 色 × 3 B：紅、橙、黃、綠、青、藍、紫、粉）
  (data (i32.const 1024)
    "\ff\30\30\ff\8c\18\ff\e8\30\40\ff\60\30\e4\ff\40\70\ff\a8\54\ff\ff\48\c8")

  ;; state @ 32768:
  ;; 32768 x | 32772 y | 32776 vx | 32780 vy | 32784 last_step_us
  ;; 32788 interval_us | 32792 color_idx | 32796 steps | 32800 bounces

  (func $draw
    (local $i i32) (local $o i32) (local $ci i32) (local $p i32)
    (local $x i32) (local $y i32)
    ;; 清空 192 B：每一幀都係「淨係得嗰粒波」。
    (local.set $i (i32.const 0))
    (block $cd
      (loop $cl
        (br_if $cd (i32.ge_u (local.get $i) (i32.const 192)))
        (i32.store8 (i32.add (global.get $out) (local.get $i)) (i32.const 0))
        (local.set $i (i32.add (local.get $i) (i32.const 1)))
        (br $cl)))
    ;; 畫波：palette[color_idx] → pixel (x,y)
    (local.set $x (i32.load (i32.const 32768)))
    (local.set $y (i32.load (i32.const 32772)))
    (local.set $ci (i32.load (i32.const 32792)))
    (local.set $p (i32.add (i32.const 1024) (i32.mul (local.get $ci) (i32.const 3))))
    (local.set $o (i32.add (global.get $out)
      (i32.mul (i32.add (i32.mul (local.get $y) (i32.const 8)) (local.get $x))
               (i32.const 3))))
    (i32.store8 (local.get $o) (i32.load8_u (local.get $p)))
    (i32.store8 (i32.add (local.get $o) (i32.const 1))
                (i32.load8_u (i32.add (local.get $p) (i32.const 1))))
    (i32.store8 (i32.add (local.get $o) (i32.const 2))
                (i32.load8_u (i32.add (local.get $p) (i32.const 2)))))

  (func $step
    (local $x i32) (local $y i32) (local $hit i32)
    (local.set $x (i32.add (i32.load (i32.const 32768)) (i32.load (i32.const 32776))))
    (local.set $y (i32.add (i32.load (i32.const 32772)) (i32.load (i32.const 32780))))
    (local.set $hit (i32.const 0))
    ;; 左右牆
    (if (i32.lt_s (local.get $x) (i32.const 0))
      (then (local.set $x (i32.const 0))
            (i32.store (i32.const 32776) (i32.sub (i32.const 0) (i32.load (i32.const 32776))))
            (local.set $hit (i32.const 1))))
    (if (i32.gt_s (local.get $x) (i32.const 7))
      (then (local.set $x (i32.const 7))
            (i32.store (i32.const 32776) (i32.sub (i32.const 0) (i32.load (i32.const 32776))))
            (local.set $hit (i32.const 1))))
    ;; 上下牆
    (if (i32.lt_s (local.get $y) (i32.const 0))
      (then (local.set $y (i32.const 0))
            (i32.store (i32.const 32780) (i32.sub (i32.const 0) (i32.load (i32.const 32780))))
            (local.set $hit (i32.const 1))))
    (if (i32.gt_s (local.get $y) (i32.const 7))
      (then (local.set $y (i32.const 7))
            (i32.store (i32.const 32780) (i32.sub (i32.const 0) (i32.load (i32.const 32780))))
            (local.set $hit (i32.const 1))))
    (i32.store (i32.const 32768) (local.get $x))
    (i32.store (i32.const 32772) (local.get $y))
    ;; 撞到任何一邊 → 轉下一個顏色（一次碰撞 = 一次轉色）；撞角都只當一次。
    (if (local.get $hit)
      (then
        (i32.store (i32.const 32792)
          (i32.and (i32.add (i32.load (i32.const 32792)) (i32.const 1)) (i32.const 7)))
        (i32.store (i32.const 32800)
          (i32.add (i32.load (i32.const 32800)) (i32.const 1)))))
    (i32.store (i32.const 32796)
      (i32.add (i32.load (i32.const 32796)) (i32.const 1))))

  ;; ball_speed 係 extra slot 6（params + 14）。每 tick 讀：nc_init 早過 host 寫 params，
  ;; 而且用戶改參數要即時生效。0 → 當 1；>8 → 當 8。
  (func $load_params
    (local $sp i32)
    (local.set $sp (i32.load16_u (i32.add (global.get $par) (i32.const 14))))
    (if (i32.lt_u (local.get $sp) (i32.const 1)) (then (local.set $sp (i32.const 1))))
    (if (i32.gt_u (local.get $sp) (i32.const 8)) (then (local.set $sp (i32.const 8))))
    (i32.store (i32.const 32788) (i32.div_u (i32.const 120000) (local.get $sp))))

  (func (export "nc_declare") (result i32)
    ;; region 0: OUT 64 px × 3 B = 192 B
    (i32.store8 (i32.const 32) (i32.const 1))
    (i32.store8 (i32.const 33) (i32.const 0))
    (i32.store16 (i32.const 34) (i32.const 1))
    (i32.store (i32.const 36) (i32.const 192))
    ;; region 1: IN params 2 + 2×7 = 16 B（6 標準 + 1 extra）
    (i32.store8 (i32.const 48) (i32.const 0))
    (i32.store8 (i32.const 49) (i32.const 0))
    (i32.store16 (i32.const 50) (i32.const 0xFFFF))
    (i32.store (i32.const 52) (i32.const 16))
    ;; region 2: OUT extras schema 4 + 1×9 + "ball_speed\0"=11 → 24 B
    (i32.store8 (i32.const 64) (i32.const 1))
    (i32.store8 (i32.const 65) (i32.const 0))
    (i32.store16 (i32.const 66) (i32.const 0xFFFE))
    (i32.store (i32.const 68) (i32.const 24))
    (i32.const 3))

  (func (export "nc_bind") (result i32)
    (global.set $out (i32.load (i32.const 40)))
    (global.set $par (i32.load (i32.const 56)))
    (global.set $sch (i32.load (i32.const 72)))
    (i32.const 0))

  (func (export "nc_init") (result i32)
    ;; extras schema: count=1, version=1
    (i32.store (global.get $sch) (i32.const 0x00010001))
    ;; ball_speed: name_off 13, min 1, max 8, def 3, type u16
    (i32.store16 (i32.add (global.get $sch) (i32.const 4)) (i32.const 13))
    (i32.store16 (i32.add (global.get $sch) (i32.const 6)) (i32.const 1))
    (i32.store16 (i32.add (global.get $sch) (i32.const 8)) (i32.const 8))
    (i32.store16 (i32.add (global.get $sch) (i32.const 10)) (i32.const 3))
    (i32.store8 (i32.add (global.get $sch) (i32.const 12)) (i32.const 0))
    ;; "ball_speed\0" @ +13
    (i32.store (i32.add (global.get $sch) (i32.const 13)) (i32.const 0x6c6c6162))
    (i32.store (i32.add (global.get $sch) (i32.const 17)) (i32.const 0x6570735f))
    (i32.store16 (i32.add (global.get $sch) (i32.const 21)) (i32.const 0x6465))
    (i32.store8 (i32.add (global.get $sch) (i32.const 23)) (i32.const 0))
    ;; 初始狀態：x=0,y=1，vx=vy=1（斜向彈；x−y 為奇數 → 永遠唔會撞角）
    (i32.store (i32.const 32768) (i32.const 0))
    (i32.store (i32.const 32772) (i32.const 1))
    (i32.store (i32.const 32776) (i32.const 1))
    (i32.store (i32.const 32780) (i32.const 1))
    (i32.store (i32.const 32784) (i32.const 0))
    (i32.store (i32.const 32788) (i32.const 40000))   ;; 預設 speed 3 → 40 ms
    (i32.store (i32.const 32792) (i32.const 0))
    (i32.store (i32.const 32796) (i32.const 0))
    (i32.store (i32.const 32800) (i32.const 0))
    (i32.const 0))

  (func (export "nc_tick") (param $seq i32) (param $t i32) (result i32)
    (local $last i32) (local $iv i32)
    (call $load_params)
    (local.set $iv (i32.load (i32.const 32788)))
    (local.set $last (i32.load (i32.const 32784)))
    ;; unsigned 差值：t 係 32-bit µs，71.58 分鐘 wrap 都啱。
    (if (i32.ge_u (i32.sub (local.get $t) (local.get $last)) (local.get $iv))
      (then
        (i32.store (i32.const 32784) (local.get $t))
        (call $step)))
    (call $draw)
    (i32.const 0)))
