;; log_tick_lab.wat — ABI v2 .nct 測試任務：每 50 個 tick（約 0.5 s）印一行 log。
;;
;; host 政策：.nct loop = nc_mod_period_ms() = 10 ms（v2 冇 fps）。
;; 也宣告一個 8 B OUT region（name_id=1）：seq/time 低 byte、0xAA、count；
;; status ncm modules[].out 可以直接睇到佢有寫入。
(module
  (import "env" "nc_print"     (func $print     (param i32 i32) (result i32)))
  (import "env" "nc_print_i32" (func $print_i32 (param i32) (result i32)))

  (memory (export "memory") 1)

  ;; +512／+640：static text（唔好同 +0..+160 的 ABI descriptor／region 表重疊）
  (data (i32.const 512) "periodic tick count=")
  (data (i32.const 640) "nc_init ok")

  (global $out (mut i32) (i32.const 0))
  (global $n   (mut i32) (i32.const 0))

  ;; ① declare：1 個 OUT region，8 bytes，name_id=1
  (func (export "nc_declare") (result i32)
    (i32.store8  (i32.const 32) (i32.const 1))   ;; dir = OUT
    (i32.store8  (i32.const 33) (i32.const 0))   ;; align = 0 -> 16
    (i32.store16 (i32.const 34) (i32.const 1))   ;; name_id = 1
    (i32.store   (i32.const 36) (i32.const 8))   ;; bytes = 8
    (i32.const 1))

  ;; ② bind：offset 由 host 填入 table entry +8
  (func (export "nc_bind") (result i32)
    (global.set $out (i32.load (i32.const 40)))
    (i32.const 0))

  ;; ③ init：印一次，證明 init 有行
  (func (export "nc_init") (result i32)
    (drop (call $print (i32.const 640) (i32.const 10)))
    (i32.const 0))

  ;; ④ tick：每 50 tick 印一次 text + count（0.5 s @10 ms host tick）
  (func (export "nc_tick") (param $seq i32) (param $t i32) (result i32)
    (global.set $n (i32.add (global.get $n) (i32.const 1)))
    (i32.store8 (global.get $out) (i32.and (local.get $seq) (i32.const 255)))
    (i32.store8 (i32.add (global.get $out) (i32.const 1))
                (i32.and (local.get $t) (i32.const 255)))
    (i32.store8 (i32.add (global.get $out) (i32.const 2)) (i32.const 170))
    (i32.store8 (i32.add (global.get $out) (i32.const 3))
                (i32.and (global.get $n) (i32.const 255)))
    (if (i32.eq
          (i32.rem_u (global.get $n) (i32.const 50))
          (i32.const 0))
      (then
        (drop (call $print (i32.const 512) (i32.const 20)))
        (drop (call $print_i32 (global.get $n)))))
    (i32.const 0)))
