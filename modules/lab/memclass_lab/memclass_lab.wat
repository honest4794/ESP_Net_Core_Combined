;; memclass_lab.wat — .nct 測試任務：分開申請 SRAM／PSRAM host buffer，
;; 做 roundtrip（guest -> host buffer -> guest）並定期用 nc_print 發 log。
;;
;; nc_buf_alloc(0, n) = internal SRAM；nc_buf_alloc(1, n) = PSRAM。
;; Host 唔會 fallback 去另一種 RAM；唔夠就回 -1。
(module
  (import "env" "nc_print"     (func $print     (param i32 i32) (result i32)))
  (import "env" "nc_print_i32" (func $print_i32 (param i32)     (result i32)))
  (import "env" "nc_buf_alloc" (func $buf_alloc (param i32 i32) (result i32)))
  (import "env" "nc_buf_write" (func $buf_write (param i32 i32 i32 i32) (result i32)))
  (import "env" "nc_buf_read"  (func $buf_read  (param i32 i32 i32 i32) (result i32)))

  (memory (export "memory") 1)

  ;; data 放 +512 之後，避開 ABI descriptor (+0..+160) 同 guest scratch。
  (data (i32.const 512) "memclass init: sram_handle=")   ;; 27 B
  (data (i32.const 544) "psram_handle=")                  ;; 13 B
  (data (i32.const 576) "roundtrip_sram=")                ;; 15 B
  (data (i32.const 608) "roundtrip_psram=")               ;; 16 B
  (data (i32.const 640) "memclass tick count=")           ;; 20 B

  (global $hs (mut i32) (i32.const -1))
  (global $hp (mut i32) (i32.const -1))
  (global $n  (mut i32) (i32.const 0))

  ;; 0 regions：呢個測試只用 nc_buf_* host buffers，唔用 region。
  (func (export "nc_declare") (result i32) (i32.const 0))
  (func (export "nc_bind")    (result i32) (i32.const 0))

  ;; guest 0x2048: store pattern -> host buffer -> zero -> read back -> compare
  (func $roundtrip (param $h i32) (result i32)
    (i32.store (i32.const 2048) (i32.const 305419896))   ;; 0x12345678
    (drop (call $buf_write (local.get $h) (i32.const 0)
                           (i32.const 2048) (i32.const 4)))
    (i32.store (i32.const 2048) (i32.const 0))
    (drop (call $buf_read (local.get $h) (i32.const 0)
                          (i32.const 2048) (i32.const 4)))
    (i32.eq (i32.load (i32.const 2048)) (i32.const 305419896)))

  (func (export "nc_init") (result i32) (i32.const 0))

  ;; 每 50 tick（約 0.5 s）印 periodic log；讀一次兩個 buffer 作 sanity。
  (func (export "nc_tick") (param $seq i32) (param $t i32) (result i32)
    (global.set $n (i32.add (global.get $n) (i32.const 1)))
    ;; tick 50（約 0.5 s）先 allocate：呢個時候 nclog 一定已經起，
    ;; host 嘅 nc_buf_alloc log 唔會喺 boot 前掉失。
    (if (i32.eq (global.get $n) (i32.const 50))
      (then
        (global.set $hs (call $buf_alloc (i32.const 0) (i32.const 1024)))  ;; SRAM
        (global.set $hp (call $buf_alloc (i32.const 1) (i32.const 8192)))  ;; PSRAM
        (drop (call $print (i32.const 512) (i32.const 27)))
        (drop (call $print_i32 (global.get $hs)))
        (drop (call $print (i32.const 544) (i32.const 13)))
        (drop (call $print_i32 (global.get $hp)))
        (drop (call $print (i32.const 576) (i32.const 15)))
        (drop (call $print_i32 (call $roundtrip (global.get $hs))))
        (drop (call $print (i32.const 608) (i32.const 16)))
        (drop (call $print_i32 (call $roundtrip (global.get $hp))))))
    (if (i32.eq (i32.rem_u (global.get $n) (i32.const 50)) (i32.const 0))
      (then
        (drop (call $print (i32.const 640) (i32.const 20)))
        (drop (call $print_i32 (global.get $n)))
        (drop (call $print (i32.const 576) (i32.const 15)))
        (drop (call $print_i32 (call $roundtrip (global.get $hs))))
        (drop (call $print (i32.const 608) (i32.const 16)))
        (drop (call $print_i32 (call $roundtrip (global.get $hp))))))
    (i32.const 0)))
