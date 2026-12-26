# parson 模糊測試專案報告

**軟體測試 · 期末專案 · 類別二:Fuzz Testing**
第 6 組 · 112550054、112550018
測試對象:[parson](https://github.com/kgabis/parson),commit `ec53fb6`(C 語言 JSON library)

> 本報告延續期中報告(`Fuzzing parson Progress Report.pdf`)。期中階段已在 **x86(i5-1235U)** 上完成
> 5×4h 的主要 baseline campaign;期末階段我們落實了當時「未來工作」所列的每一項強化
> (UBSan、JSON dictionary、CmpLog、differential testing、LeakSanitizer、CI),並在
> **Apple Silicon(arm64 M4)** 上進行了一次獨立的重現實驗(replication)。

---

## 1. 簡介

parson 是一個單一檔案的 C 語言 JSON library:能 parse、建構與 serialize,並支援 `obj.a.b` 這類
dot-notation 的巢狀查詢。它以 C 寫成(無邊界檢查)、處理不受信任的輸入,卻**沒有**在自己的 repo 內
附上 fuzzing harness,也不在 OSS-Fuzz 之中,因此很適合作為 coverage-guided fuzzing 的對象。

**研究問題**:在固定時間預算下,AFL++ 搭配 sanitizer 能對 parson 達到多少 code coverage、能否找出
memory 或 undefined-behaviour 的 bug?以及——當「找不到 crash」時,如何以多重獨立方法提高這個負面
結果的可信度?

---

## 2. 方法

### 2.1 可重現的環境

所有建置與執行都在**單一以 digest 鎖定的 Docker image** 內完成,確保 compiler、fuzzer 與 coverage
工具共用同一套 LLVM,使 profile 永遠能正確載入;兩位組員也從同一份 Dockerfile 建出完全相同的 toolchain。

| 項目 | 版本 |
|---|---|
| Image | `aflplusplus/aflplusplus`,以 digest 鎖定 |
| Fuzzer | AFL++ 5.04a |
| Compiler / Coverage | clang、LLVM 20.1.2 / llvm-cov |
| Sanitizer | AddressSanitizer、UndefinedBehaviorSanitizer、LeakSanitizer |
| 測試對象 | parson,commit `ec53fb6`(鎖定於 `PARSON_VERSION`) |
| 參考 parser | cJSON,commit `6d9f244`(鎖定於 `CJSON_VERSION`) |

### 2.2 Harness 設計(`harness/fuzz_parse.c`)

單一 harness 涵蓋 parson **98.6% 的公開 API**;同一份原始碼可用 `afl-clang-fast`(persistent mode)
或一般 clang(replay)編譯。

- **3-byte header**:byte 0 為 flags(控制 escape、float format、comments、mutate、file I/O、比較等
  路徑),byte 1–2 為一個 12-bit 的 `fail_at`,指定讓第 N 次 allocation 失敗。因此單一 binary 就能嘗試
  多種設定組合。
- **`feed_strings()`**:將 fuzz 產生的 bytes(原始輸入、tree 的 key 與 value)餵進所有接收字串的 API
  (`init_string*`、`set_string*`、`dotset_string*`、`append/replace_string*`),這是唯一能觸及 parson
  UTF-8 validator(`is_valid_utf8`)的路徑。
- **完整 API walk**:parse → 走訪每個 getter → serialize(string / pretty / buffer)→ deep copy →
  equals → validate → mutate → file round-trip。

### 2.3 Oracle(讓隱性 bug 顯性化)

| Oracle | 捕捉的對象 |
|---|---|
| AddressSanitizer | overflow、use-after-free 等 memory error → crash |
| Fault injection | 每個輸入讓**剛好一次** allocation 失敗,強制走 parson 的 error-handling / cleanup |
| In-harness leak check | 每個輸入跑完後,若仍有未釋放的 parson allocation(`g_live != 0`)即 `abort()` |
| UBSan replay | integer / shift overflow、錯誤的 float→int cast、misaligned access(ASan 看不到的 UB) |
| LeakSanitizer replay | process 結束時仍未釋放的 heap block(與 allocator 無關,與 in-harness 計數互為獨立驗證) |
| Differential oracle | 與 cJSON 的 parse 結果比對(見 §2.5) |

> 註:由於 AFL++ persistent mode 每個 process 會跑 10,000 個輸入,「結束才報告」的 leak sanitizer
> 會太晚觸發,因此 in-harness leak check **必須逐輸入(per-input)** 執行;LeakSanitizer 則以 replay
> binary 另行執行。

### 2.4 Seed 與 corpus

8 個小而主題化、可直接在編輯器閱讀的 seed(`seeds/`),由 `tools/make_corpus.sh` 各加上 5 種 header,
展開為 40–45 個 corpus 輸入:

| Seed | 目標 |
|---|---|
| `strings_escapes` | escape、unicode、surrogate pair、control character |
| `numbers` | exponent、2^53 邊界、極大 / 極小值 |
| `nesting_arrays` | 空容器、混合與巢狀 array |
| `dotted_keys` | 帶 `.` 的 key、duplicate key、空 key |
| `comments_ws` | block / line comment |
| `deep_nesting` / `deep_nesting_limit` | 2050 層(超限,reject)與 2049 層(恰在 `MAX_NESTING`,accept) |
| `seed1`、`seed2` | 兩份原始文件 |

### 2.5 Differential testing(`harness/diff_parse.c`)

將同一段 raw bytes 同時餵給 parson 的 `json_parse_string` 與 cJSON 的 `cJSON_Parse`,以三態比對
(equal / differ / skip):

- **兩者皆 reject** → 一致,略過。
- **兩者皆 accept 但 tree 不同** → **semantic disagreement**,`abort()`(由 AFL 記為 crash)。這是
  高訊號的案例:兩個 parser 都判定「valid」,卻對值不一致。
- **僅一方 accept** → accept/reject 的差異,計數但不視為 crash(JSON parser 在邊界上合法地不同)。

### 2.6 評測設計(遵循 Klees et al., CCS 2018)

**5 個獨立 run、固定時間預算(4h)、相同的 binary 與 corpus,僅 RNG seed(1–5)不同。** 每個 run
記錄 line / branch coverage(llvm-cov)、saved crash 與 time-to-first-crash,並回報 **median 與 range**
(而非單一 run)。`tools/run_campaign.sh` 會在設定不公平或不可重現時(核心不對等、corpus 過期、
git tree 不乾淨……)拒絕執行。

---

## 3. 結果

### 3.1 主要 baseline campaign — x86(i5-1235U,5×4h,20 core-hours)

| 指標 | 數值 |
|---|---|
| Executions(5 runs 合計) | **405.7 M** |
| `parson.c` 之 line coverage(median) | **96.8 %** |
| Branch coverage(median) | **94.7 %** |
| Crashes / Hangs | **0 / 0** |
| 執行到的 function | parson.c 的**每一個** function,每個 run 皆執行到 |

逐 run 結果(5 個 E-core,每核一個 run):

| Run | Executions | Execs/s | Queue | Lines % | Branches % | Crashes |
|---|---|---|---|---|---|---|
| 1 | 68,627,103 | 4,766 | 1,231 | 96.80 | 94.64 | 0 |
| 2 | 84,867,799 | 5,894 | 1,207 | 96.90 | 94.72 | 0 |
| 3 | 97,031,815 | 6,738 | 1,214 | 96.90 | 94.72 | 0 |
| 4 | 81,832,513 | 5,683 | 1,221 | 96.80 | 94.72 | 0 |
| 5 | 73,365,042 | 5,095 | 1,247 | 96.80 | 94.72 | 0 |
| **Median** | **81,832,513** | **5,683** | **1,221** | **96.80** | **94.72** | **0** |

吞吐量(throughput)在相同核心上相差達 41%,但 coverage 幾乎不動——顯示覆蓋率已飽和,且與吞吐量脫鉤。

### 3.2 Coverage 隨 harness 改良而成長(ablation,單一 run,x86)

| 階段 | Line % | Branch % |
|---|---|---|
| 2 行 harness | 42.7 | 50.9 |
| + API walk + seeds | 82.4 | 80.5 |
| + UTF-8 strings(`feed_strings`) | 84.8 | 84.8 |
| + fault injection | 93.4 | 91.5 |
| 最終 campaign | 96.8 | 94.7 |

**關鍵觀察:harness 的設計比 run 的長度更能提升覆蓋率。**(各階段的 corpus 與長度也不同,故無法單獨
歸因於某一項改動。)

### 3.3 Coverage 很早就飽和(x86)

- 每個 run 約 **11–28 分鐘**即達到其最終 edge 的 99%。
- 最後一個新 edge 出現在 **1–3.3 小時**之間。
- 第 1 → 4 小時 queue 僅成長 +6–8%,且末 10 分鐘仍持續新增 queue,卻未帶來新覆蓋。
- 結論:**長時間 run 主要是在搜尋罕見的 crash,而非提升覆蓋率。**

### 3.4 重現實驗(replication)— arm64(Apple Silicon M4,5×4h)

在不同架構上獨立重跑,以驗證結果可重現。此為**補充數據**(native arm64,不同 codegen / libc;Docker
VM 的 overhead 使 execs/s 較低且較不穩定,故效能數字不與 x86 直接比較)。

| Run | Executions | Execs/s | Queue | Lines % | Branches % | Crashes |
|---|---|---|---|---|---|---|
| 1 | 57,943,932 | 4,024 | 1,241 | 97.00 | 94.55 | 0 |
| 2 | 67,831,690 | 4,711 | 1,167 | 97.00 | 94.80 | 0 |
| 3 | 53,638,908 | 3,725 | 1,239 | 96.90 | 94.80 | 0 |
| 4 | 57,624,867 | 4,002 | 1,309 | 96.90 | 94.80 | 0 |
| 5 | 44,259,956 | 3,074 | 1,248 | 96.90 | 94.80 | 0 |
| **Median** | **57,624,867** | **4,002** | **1,241** | **96.90** | **94.80** | **0** |

~281 M executions、**0 crash / 0 hang**,coverage 與 x86 baseline 一致(line 96.9% vs 96.8%,
branch 94.8% vs 94.7%)。**跨架構結果幾乎相同,支持覆蓋率與安全結論的可重現性。**

### 3.5 新增 oracle 的結果(期末階段)

| 強化項目 | 做法 | 結果 |
|---|---|---|
| **UBSan replay** | 以 `build/fuzz_ubsan` 重放 corpus + queue | 無 undefined behaviour |
| **LeakSanitizer** | `build/fuzz_lsan`,`detect_leaks=1`,重放 6,249 inputs(45 seeds + 全部 queue) | **0 leak**,與 in-harness 計數互證 |
| **JSON dictionary + CmpLog** | `tools/json.dict`、`AFL_LLVM_CMPLOG=1`、`afl-fuzz -c` | 已整合進 campaign 與 CI |
| **Differential vs cJSON** | 3×1h AFL campaign(`runs/diff1..3`,arm64),~107 M executions | **0 semantic disagreement**;135 accept/reject 中 10 筆為 parson bug |
| **CI** | `.github/workflows/ci.yml`,每次 push 跑 build + 60s smoke-fuzz + UBSan + diff smoke | green |

Differential 的 135 筆 accept/reject 差異,逐筆依第一個符合的原因分類(heuristic),並以最小輸入在兩個
parser 上逐一確認:

| 方向 | 原因 | 筆數 | 依 RFC 8259 |
|---|---|---|---|
| parson accept / cJSON reject | trailing comma(`[1,]`) | 14 | 不合法,parson 寬鬆 |
| | **top-level 單獨的 `-` 被解析成 0** | **10** | **不合法,parson bug** |
| | nesting 深度介於 cJSON(約 1000)與 parson(2049)之間 | 7 | 合法,上限由實作決定 |
| cJSON accept / parson reject | duplicate key | 35 | 允許 |
| | 格式錯誤的 `\u` escape(cJSON 靜默回傳 `""`) | 17 | 不合法,parson 正確 |
| | leading zero(`00`、`-02`) | 14 | 不合法,parson 正確 |
| | 字串內未 escape 的 control character | 13 | 不合法,parson 正確 |
| | control byte 被當成 whitespace | 13 | 不合法,parson 正確 |
| | exponent overflow(`1e400`,cJSON 存成 inf、輸出 `null`) | 12 | parson 拒絕較安全 |

---

## 4. 發現

### 4.1 由 harness 找到的真實問題:`json_parse_string_with_comments(NULL)`

`json_parse_string_with_comments(NULL)` 會在 `strdup` 內 crash,而 `json_parse_string(NULL)` 會安全
回傳 `NULL`——兩個對稱的 API 行為並不一致。**嚴重度低**(需要 caller 自行傳入 NULL),但確實是 parson
的缺陷。已完成最小 ASan reproducer(`findings/null_deref_parse_with_comments.c`)與上游 issue 草稿
(`findings/UPSTREAM_ISSUE.md`,尚未回報)。

### 4.2 由 differential campaign 找到的 bug:單獨的 `-` 被解析成數字 0

`json_parse_string("-")` 會回傳數字 `0`(`--------`、`-abc`、`- 1` 亦同),cJSON 則全部拒絕。原因在
`parse_number_value`(`parson.c:1107-1119`):`strtod` 一個字元都沒轉換,長度為 0,而
`is_decimal(string, 0)`(`parson.c:412`)的檢查都需要長度大於 1,迴圈也不會執行,於是回傳 true。在容器內
(`[-]`)殘留的 `-` 會讓外層 parse 失敗,所以只在 top level 出現。這是 **已知但尚未修復** 的上游問題:open PR
kgabis/parson#232(2026-11-01,未合併)描述了相同行為。我們的 campaign 是 **獨立重新發現** 它。Reproducer:
`findings/bare_minus_parses_as_zero.c`。

同一個 PR 也修正相反方向的錯誤:parson **拒絕合法** 的 `0e5`、`-0e-5`。cJSON 接受這些,所以 oracle 能偵測,
但 3×1h 的 fuzzing 沒有產生能單獨觸發它的輸入。

### 4.3 兩個設計層面的行為差異(非 bug)

- **duplicate-key**:parson 拒絕、cJSON 接受,依 RFC 8259 兩者皆合法。
- **nesting 邊界**:確認 parson 接受 2049 層、拒絕 2050 層(`MAX_NESTING=2048`,`parson.c:933`)。

### 4.4 未覆蓋的最後約 3%,多為防禦性程式碼

最佳 run 仍有 **63 行** `parson.c` 未覆蓋(覆蓋率 96.9%),經閱讀原始碼歸類為:serializer 失敗後的
error return、exhaustive switch 的 default 分支、caller 已先行做過的檢查,以及少數非常特定位置的 I/O
與 allocation 失敗。

### 4.5 「0 crash」代表什麼

406 M(x86)+ 281 M(arm64)個輸入,在 ASan + fault injection + per-input leak check 之下
**無 crash、無 hang、無 leak**,UBSan 與 LeakSanitizer 也都乾淨——**在 memory safety 上,此 harness
下的 parson 是穩健的**。這是一個值得報告的負面結果,但不等同於「parson 絕對安全」(見 §5)。

對照之下,能抓到 **correctness** 問題的是 differential oracle:它找到了 sanitizer 原則上看不到的
bare-minus bug(§4.2)。只靠 sanitizer 的 crash oracle 會漏掉「接受不合法輸入並產生錯誤值」這類 bug,這正是
加入 differential testing 的價值。

---

## 5. 效度威脅與限制

- **run 次數太少**:5 runs × 4h;Klees et al. 建議至少 30 runs × 24h。
- **單一機器**:x86 僅使用 E-core,且相同核心的吞吐量相差 41%。
- **缺少 seed baseline**:未與 minimal / empty seed 做 head-to-head 比較,無法量化 corpus 的貢獻。
- **oracle 未經驗證**:未植入已知 bug 來驗證 oracle,0 crash 也可能代表 oracle 太弱。
- **coverage 來自 replay**:覆蓋率來自重放 saved queue,而非即時量測。
- **arm64 為補充**:不同架構 / libc,效能數字不與 x86 比較。
- **Differential oracle 的盲點**:只看得到兩個 parser 的「差異」。兩者都接受的不合法輸入(`1.`、`-.5`、
  `1 x` 後綴資料、字串內的 invalid UTF-8)無法被偵測。

---

## 6. 結論與未來工作

本專案建立了一套可重現、API 覆蓋率高(98.6% functions、約 97% lines、約 94.8% branches)的 parson
fuzzing pipeline,並以 Klees 式方法在兩種架構上得到一致的 memory-safety 負面結果,同時以多重獨立 oracle
強化其可信度。Differential testing 另外找到一個 correctness bug:top-level 的 `-` 被解析成 0
(上游 PR #232 已知、未合併)。最有價值的下一步是 **驗證 oracle**:

1. **Plant bugs**——植入已知 bug,確認 fuzzer 能找到(直接回應「oracle 是否夠強」)。
2. **Ablation study**——empty / themed / AI-generated seed 的 head-to-head 比較。
3. **更多統計量**——至少 30 runs × 24h,並維持等吞吐量。
4. **Structure-aware mutation** 與更多參考 parser。
5. **回饋社群**——正式回報 NULL crash,並將 harness 提供給 parson 專案。

---

## 附錄:檔案對照

| 報告內容 | 來源 |
|---|---|
| Harness / oracle | `harness/fuzz_parse.c`、`harness/diff_parse.c` |
| 建置 / 執行 / 覆蓋 | `docker/build.sh`、`docker/build_diff.sh`、`tools/run_campaign.sh`、`tools/collect.sh`、`docker/coverage.sh` |
| UBSan / Leak replay | `tools/replay_ubsan.sh`、`tools/replay_leak.sh` |
| 設計決策 | `DECISION.md` |
| Findings | `findings/null_deref_parse_with_comments.c`、`findings/bare_minus_parses_as_zero.c`、`findings/UPSTREAM_ISSUE.md`、`findings/diff_parson_vs_cjson.md`、`findings/leak_check.md` |
| x86 baseline 原始數據 | `Fuzzing parson Progress Report.pdf` |
| arm64 補充 run | `MAC_CAMPAIGN.md`、`runs/mac_summary.md` |
| CI | `.github/workflows/ci.yml` |
