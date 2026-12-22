;; dvd_effects.wat — DVD 式單像素彈跳（NCE ABI v2）。
;;
;; 一粒像素喺 W×H 格入面彈；其餘格仔全黑（冇背景光）。
;; 每次撞到邊界就轉下一隻色（8 色循環）；撞角都當一次碰撞（只轉一色）。
;;
;; 唔似舊 pong8 永遠沿同一條對角線來回：呢個效果「大致有方向」——
;;   · x 每步 ±16 subpixel（= 1 px）；y 每步 ±{4,8,12} subpixel（0.25–0.75 px）
;;   · 每次撞牆（非撞角）有 50% 機會將 |vy| ± jitter subpixel（clamp 4..12）
;;   → 斜率不停喺 0.25..0.75 之間游走，會巡勻成個 W×H 格（唔會定格一條對角）。
;;
;; OUT region 0 = 256 px × 3 B = 768 B（row-major y*W+x，RGB byte 直出）；
;;   實際用 W×H px（W×H ≤ 256；預設 8×8），其餘 bytes 每 tick 清 0。
;; extras（slot 6..10，次序）：
;;   width      2..64 def 8
;;   height     2..64 def 8      （W*H > 256 → height = 256/W）
;;   ball_speed 1..8  def 3      （每步 interval = 120000/speed µs）
;;   jitter     0..8  def 4      （0 = 唔微調：固定 2:1 斜線；4 = 每次撞牆 50% 機會 ±4 subpx）
;;   brightness 0..255 def 85    （0 = 全黑；85 ≈ 1/3 光；255 = 原本全光）
;; x − y 冇固定 parity（y 速度唔係 1 px）：撞角唔會被避開／亦唔會必然出現；
;; 一旦撞角：兩軸同時反轉，只當一次碰撞。
(module
  (memory (export "memory") 1)
  (global $out (mut i32) (i32.const 0))
  (global $par (mut i32) (i32.const 0))
  (global $sch (mut i32) (i32.const 0))

  ;; 調色盤 @ 4096（8 色 × 3 B：紅、橙、黃、綠、青、藍、紫、粉）
  ;; （唔放 1024：schema region 對準後佔 960..1030，會撞。）
  (data (i32.const 4096)
    "\ff\30\30\ff\8c\18\ff\e8\30\40\ff\60\30\e4\ff\40\70\ff\a8\54\ff\ff\48\c8")

  ;; state @ 32768（i32）：
  ;; 32768 x16 | 32772 y16 | 32776 vx | 32780 vy | 32784 last_step_us
  ;; 32788 interval_us | 32792 color_idx | 32796 steps | 32800 bounces
  ;; 32804 W | 32808 H | 32812 rng | 32816 jitter | 32820 brightness

  (func $abs (param $v i32) (result i32)
    (if (result i32) (i32.lt_s (local.get $v) (i32.const 0))
      (then (i32.sub (i32.const 0) (local.get $v)))
      (else (local.get $v))))

  ;; 回傳 ±$mag，符號跟 $sign_src。
  (func $signed_mag (param $mag i32) (param $sign_src i32) (result i32)
    (if (result i32) (i32.lt_s (local.get $sign_src) (i32.const 0))
      (then (i32.sub (i32.const 0) (local.get $mag)))
      (else (local.get $mag))))

  ;; 重設波：置中、vx=+16 (1 px/step)、vy=+8 (0.5 px/step)、color=0、rng=seed。
  (func $reset_ball
    (local $w i32) (local $h i32)
    (local.set $w (i32.load (i32.const 32804)))
    (local.set $h (i32.load (i32.const 32808)))
    (i32.store (i32.const 32768) (i32.mul (i32.shr_u (local.get $w) (i32.const 1)) (i32.const 16)))
    (i32.store (i32.const 32772) (i32.mul (i32.shr_u (local.get $h) (i32.const 1)) (i32.const 16)))
    (i32.store (i32.const 32776) (i32.const 16))
    (i32.store (i32.const 32780) (i32.const 8))
    (i32.store (i32.const 32792) (i32.const 0))
    (i32.store (i32.const 32812) (i32.const 305419896))   ;; 0x12345678 seed
    (i32.store (i32.const 32796) (i32.const 0))
    (i32.store (i32.const 32800) (i32.const 0)))

  ;; 每 tick 讀 params（nc_init 早過 host 寫 params；用戶改參數即時生效）。
  ;; 尺寸變 → reset_ball。W/H clamp：2..64、W*H ≤ 256；ball_speed 1..8；jitter 0..8；
  ;; brightness 0..255（乘落 palette 再 /255，0 = 黑）。
  (func $load_params
    (local $w i32) (local $h i32) (local $oldw i32) (local $oldh i32)
    (local $sp i32) (local $jt i32) (local $br i32)
    (local.set $oldw (i32.load (i32.const 32804)))
    (local.set $oldh (i32.load (i32.const 32808)))
    (local.set $w (i32.load16_u (i32.add (global.get $par) (i32.const 14))))
    (if (i32.lt_u (local.get $w) (i32.const 2)) (then (local.set $w (i32.const 2))))
    (if (i32.gt_u (local.get $w) (i32.const 64)) (then (local.set $w (i32.const 64))))
    (local.set $h (i32.load16_u (i32.add (global.get $par) (i32.const 16))))
    (if (i32.lt_u (local.get $h) (i32.const 2)) (then (local.set $h (i32.const 2))))
    (if (i32.gt_u (local.get $h) (i32.const 64)) (then (local.set $h (i32.const 64))))
    ;; 256 px 上限（OUT 768 B）：W*H > 256 → H = 256/W（W ≤ 64 → H ≥ 4）
    (if (i32.gt_u (i32.mul (local.get $w) (local.get $h)) (i32.const 256))
      (then (local.set $h (i32.div_u (i32.const 256) (local.get $w)))))
    (i32.store (i32.const 32804) (local.get $w))
    (i32.store (i32.const 32808) (local.get $h))
    (if (i32.or (i32.ne (local.get $oldw) (local.get $w))
                (i32.ne (local.get $oldh) (local.get $h)))
      (then (call $reset_ball)))
    ;; ball_speed = slot 8（params + 18）
    (local.set $sp (i32.load16_u (i32.add (global.get $par) (i32.const 18))))
    (if (i32.lt_u (local.get $sp) (i32.const 1)) (then (local.set $sp (i32.const 1))))
    (if (i32.gt_u (local.get $sp) (i32.const 8)) (then (local.set $sp (i32.const 8))))
    (i32.store (i32.const 32788) (i32.div_u (i32.const 120000) (local.get $sp)))
    ;; jitter = slot 9（params + 20）
    (local.set $jt (i32.load16_u (i32.add (global.get $par) (i32.const 20))))
    (if (i32.gt_u (local.get $jt) (i32.const 8)) (then (local.set $jt (i32.const 8))))
    (i32.store (i32.const 32816) (local.get $jt))
    ;; brightness = slot 10（params + 22）
    (local.set $br (i32.load16_u (i32.add (global.get $par) (i32.const 22))))
    (if (i32.gt_u (local.get $br) (i32.const 255)) (then (local.set $br (i32.const 255))))
    (i32.store (i32.const 32820) (local.get $br)))

  ;; 一步：subpixel 移動 → 超界鏡像反彈 → 撞邊轉色 → 50% 機會 ±jitter 微調 |vy|。
  (func $step
    (local $nx i32) (local $ny i32) (local $vx i32) (local $vy i32)
    (local $hx i32) (local $hy i32) (local $maxx i32) (local $maxy i32)
    (local $a i32) (local $rng i32) (local $jt i32)
    (local.set $vx (i32.load (i32.const 32776)))
    (local.set $vy (i32.load (i32.const 32780)))
    (local.set $nx (i32.add (i32.load (i32.const 32768)) (local.get $vx)))
    (local.set $ny (i32.add (i32.load (i32.const 32772)) (local.get $vy)))
    (local.set $hx (i32.const 0))
    (local.set $hy (i32.const 0))
    (local.set $maxx (i32.mul (i32.sub (i32.load (i32.const 32804)) (i32.const 1)) (i32.const 16)))
    (local.set $maxy (i32.mul (i32.sub (i32.load (i32.const 32808)) (i32.const 1)) (i32.const 16)))
    ;; X 牆：|vx|=16 ≤ maxx（W≥2 時 maxx≥16）→ 一次鏡像已返範圍。
    (if (i32.lt_s (local.get $nx) (i32.const 0))
      (then (local.set $nx (i32.sub (i32.const 0) (local.get $nx)))
            (local.set $hx (i32.const 1))))
    (if (i32.gt_s (local.get $nx) (local.get $maxx))
      (then (local.set $nx (i32.sub (i32.shl (local.get $maxx) (i32.const 1)) (local.get $nx)))
            (local.set $hx (i32.const 1))))
    ;; Y 牆：|vy| ≤ 12 ≤ maxy → 一次鏡像已返範圍。
    (if (i32.lt_s (local.get $ny) (i32.const 0))
      (then (local.set $ny (i32.sub (i32.const 0) (local.get $ny)))
            (local.set $hy (i32.const 1))))
    (if (i32.gt_s (local.get $ny) (local.get $maxy))
      (then (local.set $ny (i32.sub (i32.shl (local.get $maxy) (i32.const 1)) (local.get $ny)))
            (local.set $hy (i32.const 1))))
    (if (local.get $hx) (then (local.set $vx (i32.sub (i32.const 0) (local.get $vx)))))
    (if (local.get $hy) (then (local.set $vy (i32.sub (i32.const 0) (local.get $vy)))))
    (if (i32.or (local.get $hx) (local.get $hy))
      (then
        ;; 一次碰撞（撞角都當一次）→ 下一隻色
        (i32.store (i32.const 32792)
          (i32.and (i32.add (i32.load (i32.const 32792)) (i32.const 1)) (i32.const 7)))
        (i32.store (i32.const 32800)
          (i32.add (i32.load (i32.const 32800)) (i32.const 1)))
        ;; 非撞角：50% 機會 ±jitter 微調 |vy|（4..12）；x 速度固定。
        (if (i32.eqz (i32.and (local.get $hx) (local.get $hy)))
          (then
            (local.set $rng
              (i32.add (i32.mul (i32.load (i32.const 32812)) (i32.const 1664525))
                       (i32.const 1013904223)))
            (i32.store (i32.const 32812) (local.get $rng))
            (if (i32.and (local.get $rng) (i32.const 0x10000))
              (then
                (local.set $jt (i32.load (i32.const 32816)))
                (local.set $a (call $abs (local.get $vy)))
                (if (i32.and (local.get $rng) (i32.const 0x20000))
                  (then (local.set $a (i32.add (local.get $a) (local.get $jt))))
                  (else (local.set $a (i32.sub (local.get $a) (local.get $jt)))))
                (if (i32.lt_s (local.get $a) (i32.const 4))
                  (then (local.set $a (i32.const 4))))
                (if (i32.gt_s (local.get $a) (i32.const 12))
                  (then (local.set $a (i32.const 12))))
                (local.set $vy (call $signed_mag (local.get $a) (local.get $vy)))))))))
    (i32.store (i32.const 32768) (local.get $nx))
    (i32.store (i32.const 32772) (local.get $ny))
    (i32.store (i32.const 32776) (local.get $vx))
    (i32.store (i32.const 32780) (local.get $vy))
    (i32.store (i32.const 32796)
      (i32.add (i32.load (i32.const 32796)) (i32.const 1))))

  ;; 畫：清空 768 B → 只畫一粒（round(x16/16), round(y16/16)）→ 8 色 palette × brightness / 255。
  (func $draw
    (local $i i32) (local $o i32) (local $ci i32) (local $p i32)
    (local $x i32) (local $y i32) (local $w i32) (local $br i32)
    (local.set $i (i32.const 0))
    (block $cd
      (loop $cl
        (br_if $cd (i32.ge_u (local.get $i) (i32.const 768)))
        (i32.store (i32.add (global.get $out) (local.get $i)) (i32.const 0))
        (local.set $i (i32.add (local.get $i) (i32.const 4)))
        (br $cl)))
    (local.set $w (i32.load (i32.const 32804)))
    ;; (x16 + 8) >> 4 = round-to-nearest cell；x16 ∈ [0,(W-1)*16] → cell ∈ [0,W-1]
    (local.set $x (i32.shr_u (i32.add (i32.load (i32.const 32768)) (i32.const 8)) (i32.const 4)))
    (local.set $y (i32.shr_u (i32.add (i32.load (i32.const 32772)) (i32.const 8)) (i32.const 4)))
    (local.set $ci (i32.load (i32.const 32792)))
    (local.set $br (i32.load (i32.const 32820)))
    (local.set $p (i32.add (i32.const 4096) (i32.mul (local.get $ci) (i32.const 3))))
    (local.set $o (i32.add (global.get $out)
      (i32.mul (i32.add (i32.mul (local.get $y) (local.get $w)) (local.get $x))
               (i32.const 3))))
    (i32.store8 (local.get $o)
      (i32.div_u (i32.mul (i32.load8_u (local.get $p)) (local.get $br)) (i32.const 255)))
    (i32.store8 (i32.add (local.get $o) (i32.const 1))
                (i32.div_u (i32.mul (i32.load8_u (i32.add (local.get $p) (i32.const 1))) (local.get $br)) (i32.const 255)))
    (i32.store8 (i32.add (local.get $o) (i32.const 2))
                (i32.div_u (i32.mul (i32.load8_u (i32.add (local.get $p) (i32.const 2))) (local.get $br)) (i32.const 255))))

  (func (export "nc_declare") (result i32)
    ;; region 0: OUT 256 px × 3 B = 768 B
    (i32.store8 (i32.const 32) (i32.const 1))
    (i32.store8 (i32.const 33) (i32.const 0))
    (i32.store16 (i32.const 34) (i32.const 1))
    (i32.store (i32.const 36) (i32.const 768))
    ;; region 1: IN params 2 + 2×11 = 24 B（6 標準 + 5 extras）
    (i32.store8 (i32.const 48) (i32.const 0))
    (i32.store8 (i32.const 49) (i32.const 0))
    (i32.store16 (i32.const 50) (i32.const 0xFFFF))
    (i32.store (i32.const 52) (i32.const 24))
    ;; region 2: OUT extras schema 4 + 5×9 + names(6+7+11+7+11=42) = 91 B
    (i32.store8 (i32.const 64) (i32.const 1))
    (i32.store8 (i32.const 65) (i32.const 0))
    (i32.store16 (i32.const 66) (i32.const 0xFFFE))
    (i32.store (i32.const 68) (i32.const 91))
    (i32.const 3))

  (func (export "nc_bind") (result i32)
    (global.set $out (i32.load (i32.const 40)))
    (global.set $par (i32.load (i32.const 56)))
    (global.set $sch (i32.load (i32.const 72)))
    (i32.const 0))

  (func (export "nc_init") (result i32)
    ;; extras schema: count=5, version=1
    (i32.store (global.get $sch) (i32.const 0x00010005))
    ;; entry0 width @+4: name_off 49, min 2, max 64, def 8, type u16
    (i32.store16 (i32.add (global.get $sch) (i32.const 4)) (i32.const 49))
    (i32.store16 (i32.add (global.get $sch) (i32.const 6)) (i32.const 2))
    (i32.store16 (i32.add (global.get $sch) (i32.const 8)) (i32.const 64))
    (i32.store16 (i32.add (global.get $sch) (i32.const 10)) (i32.const 8))
    (i32.store8 (i32.add (global.get $sch) (i32.const 12)) (i32.const 0))
    ;; entry1 height @+13: name_off 55, min 2, max 64, def 8
    (i32.store16 (i32.add (global.get $sch) (i32.const 13)) (i32.const 55))
    (i32.store16 (i32.add (global.get $sch) (i32.const 15)) (i32.const 2))
    (i32.store16 (i32.add (global.get $sch) (i32.const 17)) (i32.const 64))
    (i32.store16 (i32.add (global.get $sch) (i32.const 19)) (i32.const 8))
    (i32.store8 (i32.add (global.get $sch) (i32.const 21)) (i32.const 0))
    ;; entry2 ball_speed @+22: name_off 62, min 1, max 8, def 3
    (i32.store16 (i32.add (global.get $sch) (i32.const 22)) (i32.const 62))
    (i32.store16 (i32.add (global.get $sch) (i32.const 24)) (i32.const 1))
    (i32.store16 (i32.add (global.get $sch) (i32.const 26)) (i32.const 8))
    (i32.store16 (i32.add (global.get $sch) (i32.const 28)) (i32.const 3))
    (i32.store8 (i32.add (global.get $sch) (i32.const 30)) (i32.const 0))
    ;; entry3 jitter @+31: name_off 73, min 0, max 8, def 4
    (i32.store16 (i32.add (global.get $sch) (i32.const 31)) (i32.const 73))
    (i32.store16 (i32.add (global.get $sch) (i32.const 33)) (i32.const 0))
    (i32.store16 (i32.add (global.get $sch) (i32.const 35)) (i32.const 8))
    (i32.store16 (i32.add (global.get $sch) (i32.const 37)) (i32.const 4))
    (i32.store8 (i32.add (global.get $sch) (i32.const 39)) (i32.const 0))
    ;; entry4 brightness @+40: name_off 80, min 0, max 255, def 85
    (i32.store16 (i32.add (global.get $sch) (i32.const 40)) (i32.const 80))
    (i32.store16 (i32.add (global.get $sch) (i32.const 42)) (i32.const 0))
    (i32.store16 (i32.add (global.get $sch) (i32.const 44)) (i32.const 255))
    (i32.store16 (i32.add (global.get $sch) (i32.const 46)) (i32.const 85))
    (i32.store8 (i32.add (global.get $sch) (i32.const 48)) (i32.const 0))
    ;; names: "width\0" @49
    (i32.store (i32.add (global.get $sch) (i32.const 49)) (i32.const 0x74646977))
    (i32.store16 (i32.add (global.get $sch) (i32.const 53)) (i32.const 0x0068))
    ;; "height\0" @55
    (i32.store (i32.add (global.get $sch) (i32.const 55)) (i32.const 0x67696568))
    (i32.store16 (i32.add (global.get $sch) (i32.const 59)) (i32.const 0x7468))
    (i32.store8 (i32.add (global.get $sch) (i32.const 61)) (i32.const 0))
    ;; "ball_speed\0" @62
    (i32.store (i32.add (global.get $sch) (i32.const 62)) (i32.const 0x6c6c6162))
    (i32.store (i32.add (global.get $sch) (i32.const 66)) (i32.const 0x6570735f))
    (i32.store16 (i32.add (global.get $sch) (i32.const 70)) (i32.const 0x6465))
    (i32.store8 (i32.add (global.get $sch) (i32.const 72)) (i32.const 0))
    ;; "jitter\0" @73
    (i32.store (i32.add (global.get $sch) (i32.const 73)) (i32.const 0x7474696a))
    (i32.store16 (i32.add (global.get $sch) (i32.const 77)) (i32.const 0x7265))
    (i32.store8 (i32.add (global.get $sch) (i32.const 79)) (i32.const 0))
    ;; "brightness\0" @80
    (i32.store (i32.add (global.get $sch) (i32.const 80)) (i32.const 0x67697262))
    (i32.store (i32.add (global.get $sch) (i32.const 84)) (i32.const 0x656e7468))
    (i32.store16 (i32.add (global.get $sch) (i32.const 88)) (i32.const 0x7373))
    (i32.store8 (i32.add (global.get $sch) (i32.const 90)) (i32.const 0))
    ;; 初始 state：W=H=8、jitter=4、brightness=85、last=0、interval=40000（speed 3）；
    ;; reset_ball 計 pos/vel/color/rng。
    (i32.store (i32.const 32804) (i32.const 8))
    (i32.store (i32.const 32808) (i32.const 8))
    (i32.store (i32.const 32816) (i32.const 4))
    (i32.store (i32.const 32820) (i32.const 85))
    (i32.store (i32.const 32784) (i32.const 0))
    (i32.store (i32.const 32788) (i32.const 40000))
    (call $reset_ball)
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
