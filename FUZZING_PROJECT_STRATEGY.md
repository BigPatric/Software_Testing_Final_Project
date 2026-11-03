# 軟體測試期末專題提案：現代化模糊測試（Fuzzing）與 AI 輔助漏洞挖掘架構
**課程名稱：** 軟體測試（Software Testing）期末專案  
**團隊規模：** 2 人團隊（具備擴充為深度大型專案架構）  
**專案類別：** 
* **類別二：安全性測試與漏洞挖掘（Category 2 — Security Testing and Vulnerability Discovery）**
* **類別一：開源專案測試貢獻（Category 1 — Open Source Testing Contribution）**
* **選用主題：AI 輔助軟體測試（Optional Theme — AI-Assisted Software Testing）**

---

## 1. 專題總覽與課程要求對齊

本專案旨在透過**現代化覆蓋率導向模糊測試（Coverage-Guided Fuzzing）**結合 **AI/LLM 智慧種子生成與崩潰分析（AI-Assisted Crash Triage）**，對主流開源專案進行深度安全性分析與強韌度測試。

### 與評分標準（Grading Rubric）的精準契合：
1. **技術深度（Technical Depth, 25%）：** 採用工業級 Fuzzing 引擎（如 AFL++、LibFuzzer、Google Atheris），搭配編譯器檢測工具（ASan / UBSan / MSan）或差分測試（Differential Fuzzing）。
2. **測試品質與覆蓋率（Testing Quality & Coverage, 25%）：** 透過 Sanitizer、分支覆蓋率（Branch Coverage）、路徑覆蓋分析，量化測試前後的覆蓋率增長。
3. **專案執行與雙人協作（Project Execution & Collaboration, 18%）：** 採用標準 GitHub Flow，透過 GitHub Issues 進行任務規劃與 Bug 追蹤，以 Pull Request 進行雙人 Code Review 與分支合併。
4. **報告與測試策略（Report & Test Strategy, 20%）：** 嚴格落實課程規定的**「等價劃分（Equivalence Partitioning, EP）」**與**「邊界值分析（Boundary Value Analysis, BVA）」**，體現在種子庫設計與突變約束中。
5. **專案影響力與加分機會（Impact & Bonus Credit, 10% + 5~10%）：** 針對真實開源專案提交 Bug Report、負責任的漏洞揭露、發起修復 PR，衝擊 **CVE 編號** 或 **上游專案 Accepted PR**。

---

## 2. 兩人團隊分工架構（Big Work 規模設計）

為發揮 2 人團隊的最大戰力，專案劃分為兩大核心模組，兩人既有明確技術主軸，又在 GitHub PR 與整合測試中緊密協作：

```
+----------------------------------------------------------------------------------+
|                            雙人協作系統架構流程圖                                  |
+----------------------------------------------------------------------------------+

  [組員 A: Fuzzing 核心與 Harness 專家]              [組員 B: AI 增強與自動化分析專家]
                   |                                                 |
                   v                                                 v
  +---------------------------------+               +---------------------------------+
  | 1. 目標軟體逆向與攻擊面分析     |               | 1. LLM 語法結構感知種子生成器   |
  |    - 辨識高危險 API 與進入點    |               |    - 針對目標格式產生邊界語料   |
  +---------------------------------+               +---------------------------------+
                   |                                                 |
                   |               [種子庫注入 (Corpus)]              |
                   +-----------------------> <-----------------------+
                                             |
                                             v
                            +---------------------------------+
                            | 2. 覆蓋率引導 Fuzzing 執行引擎   |
                            |    - AFL++ / LibFuzzer / Atheris|
                            |    - ASan / UBSan 記憶體錯誤檢測|
                            +---------------------------------+
                                             |
                                    [捕獲崩潰 (Crash / DoS)]
                                             |
                                             v
  +---------------------------------+               +---------------------------------+
  | 3. Crash 最小化與重現 (Shrink)  |               | 3. LLM Crash Triage 代理人      |
  |    - GDB / LLDB 堆疊回溯        | <-----------> |    - 自動解析 Stack Trace       |
  |    - 根因分析 (RCA)             |               |    - 生成初步修復 Patch 與報告  |
  +---------------------------------+               +---------------------------------+
                   |                                                 |
                   +-----------------------> <-----------------------+
                                             |
                                             v
                            +---------------------------------+
                            | 4. 上游貢獻與負責任揭露         |
                            |    - 撰寫 Issue / 提交 GitHub PR|
                            |    - 爭取 CVE / Maintainer 認可 |
                            +---------------------------------+
```

### 組員 A（Systems & Fuzzing Core Lead）：
* **核心責任：**
  * 目標架構分析：繪製目標軟體的架構圖與攻擊面（Attack Surface Mapping）。
  * 撰寫高效能 Fuzzing Harness（進入點包裝器）。
  * 配置編譯期插樁（Instrumentation）與 Sanitizers（AddressSanitizer, UndefinedBehaviorSanitizer）。
  * 負責等價劃分（EP）與邊界值分析（BVA）的規格定義與種子約束。
  * 崩潰重現（Crash Reproduction）與動態除錯（GDB / Valgrind）。

### 組員 B（AI-Assisted & Pipeline Lead）：
* **核心責任：**
  * 開發 **LLM-Guided Smart Seed Generator**：利用大型語言模型突破目標檔案/語法校驗（如畸形 PDF、深層 XML、邊界 HTTP 請求）。
  * 開發 **AI-Assisted Crash Triage 系統**：當 Fuzzer 觸發 Crash 時，自動收集堆疊資訊、崩潰指令與上下文源碼，調用 LLM 生成漏洞根因報告（RCA）與修復補丁（Patch Proposal）。
  * 建置 GitHub Actions 自動化 CI 模糊測試管線（Continuous Fuzzing）。
  * 彙整專案進度、GitHub Issue 追蹤管理與對外 PR 提交協調。

---

## 3. 開源目標選型庫（不限於 MarkItDown，供挑選或交叉測試）

針對 2 人規模的大型專案，我們提供四組極具含金量且容易獲得具體成果（CVE / PR）的開源測試候選方案：

### 方案一：高危險記憶體安全與底層解析器（C / C++ / Rust 標的）⭐【衝擊力最高，極易拿 CVE】
* **候選專案：**
  * **`cJSON` / `yyjson`：** 超高速 JSON 解析函式庫，被廣泛嵌入各類物聯網與雲端系統。
  * **`stb_image` / `libjpeg-turbo`：** 影像解碼函式庫，格式複雜，畸形圖片容易導致記憶體緩衝區溢位。
  * **`curl` (針對特定協定解析模組) 或 `zlib` / `zstd` 壓縮模組。**
* **使用的 Fuzz 工具：** **AFL++**、**LibFuzzer**、搭配 **AddressSanitizer (ASan)** 與 **UBSan**。
* **技術亮點：** 捕捉真實的記憶體損壞漏洞（Buffer Overflow, Use-After-Free, Out-of-Bounds Read），這類漏洞是資安評比中權重最高、最容易被賦予 CVE 編號的類別。

---

### 方案二：跨專案「差分模糊測試」（Differential Fuzzing）雙核心對決 ⭐【學術與架構難度極佳】
* **核心概念：** 解決軟體測試中最困難的「測試神諭問題（Oracle Problem）」。同時對兩到三個功能相同但由不同團隊開發的開源解析器輸入相同的測試數據，只要輸出不一致，代表至少有一方存在邏輯漏洞或違反 RFC 規格！
* **對決標的範例：**
  1. **Markdown 規範對決：** `cmark` (官方 C 實作) vs `markdown-it-py` vs `mistune`。
  2. **PDF 解析對決：** `pypdf` vs `pdfminer.six` vs `PyMuPDF`。
  3. **高效 JSON 解析對決：** `simdjson` vs `yyjson` vs `serde_json`。
* **技術亮點：** 不需要等待程式崩潰（Crash），能自動抓出「規格偏離」、「拒絕服務邊界差異」、「靜默錯誤（Silent Corruption）」，工作量與技術深度完全符合 2 人大型專案需求。

---

### 方案三：現代 Web / 雲原生基礎架構解析器（Python / Go 標的）⭐【實用性強，貼近產業現狀】
* **候選專案：**
  * **`uvicorn` / `httptools`：** 現代 Python Web 服務的核心，測試 HTTP 請求解析、Chunked 編碼與畸形 Header 處理（防範 HTTP Request Smuggling）。
  * **`pydantic` / `fastapi`：** 複雜資料模型校驗引擎，測試深層遞迴與極限型態轉換。
  * **`pypdf` / `openpyxl` / `python-docx`：** 主流文件解析底層，對畸形檔案結構防禦脆弱。
* **使用的 Fuzz 工具：** **Google Atheris**（Coverage-guided Python 模糊測試）、**Hypothesis**（屬性導向測試）。
* **技術亮點：** 測試門檻較 C/C++ 親和，但生態圈龐大，發現的 DoS（Denial of Service）或未處理例外（Unhandled Exceptions）能直接向上游發起 PR。

---

### 方案四：多格式多媒體轉換樞紐（以 Microsoft `MarkItDown` 為核心切入）
* **分析：** 如果仍考慮 MarkItDown，可以將格局做大——不單只測 MarkItDown 的薄外殼，而是**以 MarkItDown 為樞紐，對其串接的整個開源解析器生態系進行鏈路 Fuzzing**：
  * 對 MarkItDown 的 Office 模組 Fuzzing $\rightarrow$ 直攻底層 `openpyxl`, `python-docx`, `python-pptx`。
  * 對 MarkItDown 的 PDF 模組 Fuzzing $\rightarrow$ 直攻 `pypdf`。
  * 對 MarkItDown 的壓縮模組 Fuzzing $\rightarrow$ 測試 Zip Bomb、目錄遍歷（Path Traversal）、遞迴解壓縮資源耗盡。

---

## 4. 落地落實：測試策略（Test Strategy Document）

報告中佔比 20% 的關鍵項目是**測試策略的嚴謹度**，必須展現等價劃分與邊界值分析：

### A. 等價劃分（Equivalence Partitioning, EP）
將模糊測試的輸入空間科學化劃分為：
1. **有效等價類（Valid Equivalence Classes）：**
   * 符合目標規範的最小合法檔案（如標準單段落 DOCX、符合 RFC 7932 的壓縮流）。
   * 包含標準擴充特性的合法輸入（如包含註解、中繼資料、多資料表的檔案）。
2. **邊界等價類（Boundary Equivalence Classes）：**
   * 長度為 0 的空內容區塊、達到欄位上限（$2^{31}-1$ 或 $2^{64}-1$）的長度聲明。
   * 特殊編碼（UTF-8、畸形 surrogate pairs、Null byte 截斷字串）。
3. **無效等價類（Invalid / Malformed Equivalence Classes）：**
   * 破壞的 Magic Number（檔案頭損壞）。
   * 長度欄位不一致（宣告 10,000 位元組但實際僅給 10 位元組）。
   * 遞迴/循環結構（XML 實體自我膨脹、ZIP 巢狀引用）。

### B. 邊界值分析（Boundary Value Analysis, BVA）
* **尺寸邊界：** 0-byte, 1-byte, 4095-bytes, 4096-bytes (Page boundary), 65535-bytes, 以及大於 100MB 檔案。
* **結構邊界：** 0 層巢狀結構、1 層巢狀結構、高達 10,000 層的深層巢狀標籤（`<tag><tag>...</tag></tag>`）。
* **數值邊界：** 最小/最大整數（$-2^{31}$, $2^{31}-1$, $0$, $-1$, $0\text{x}7\text{FFFFFFF}$, $0\text{xFFFFFFFF}$）。

---

## 5. AI-Assisted 雙向增強模組（選用主題發揮到極致）

為爭取專案亮點，將 LLM 深度整合至測試週期的兩端：

### 1. 前端：LLM 語法結構感知種子生成（Smart Seed Synthesizer）
* **痛點：** 純隨機突變（Random Mutation）極難通過如 CRC 校驗碼、Magic Header 或 XML 語法驗證，導致 Fuzzer 一直在進入點打轉。
* **解決方案：** 利用 LLM 提供規格定義，批次生成符合語法結構但專攻極限邊界的「高品質初始種子（Corpus）」，讓 Fuzzer 能夠一開局就探索深層業務邏輯。

### 2. 後端：LLM 自動化崩潰分類與補丁生成（Crash Triage & Auto-Patch Agent）
* **痛點：** Fuzzing 跑了數十萬次測試後，可能產生數百個 Crash，人工除錯耗時費力。
* **解決方案：** 撰寫自動化分析腳本，一旦捕捉 Crash：
  1. 擷取 Call Stack、引發異常的輸入資料片段及相關原始碼行數。
  2. 自動提示 LLM 分析：「此漏洞的潛在 CWE 類型是什麼？是否為記憶體洩漏/未處理例外/拒絕服務？如何修復？」
  3. 自動生成 GitHub Issue Markdown 草稿與初步修復 Pull Request 程式碼。

---

## 6. 時程規劃與里程碑（對應課程 Timeline）

| 週次 | 里程碑目標 | 組員 A（Fuzzing 核心） | 組員 B（AI & Pipeline） |
| :--- | :--- | :--- | :--- |
| **第 9 週** | **提交 1 頁 PDF 專案計畫書** | 確認目標開源專案與 Fuzzing 框架選型（AFL++ / Atheris / 差分）。 | 完成系統架構規劃、測試策略文件大綱、建立 GitHub 組織與 Repo。 |
| **第 10-11 週** | **Harness 開發與種子工程** | 撰寫目標 API 的 Fuzzing Harness，配置 ASan/UBSan。 | 開發 LLM 種子產生器，生成包含 BVA 邊界的種子庫（Seed Corpus）。 |
| **第 12-13 週** | **Fuzzing 戰役與 AI 整合** | 啟動高併發 Fuzzing 執行，記錄分支覆蓋率變化與崩潰數據。 | 實作 Crash Triage Agent，自動化堆疊過濾、去重複與根本原因分析。 |
| **第 14-15 週** | **漏洞重現、修復與 PR 貢獻** | 最小化測試用例（Shrinking），定位根本原因，撰寫修復補丁。 | 向官方開源專案發起 GitHub Issue / PR，追蹤 Review 進度，爭取 CVE。 |
| **第 16 週** | **期末報告與現場 Demo 成果** | 彙整覆蓋率對比圖表、技術實作與除錯日誌。 | 整合 GitHub 管理軌跡、測試策略章節、簡報與現場 Demo 演示。 |

---

## 7. 總結與建議

這份架構在規模上完全足夠兩位同學深度投入：
1. **進可攻：** 衝刺真實 CVE、GitHub PR 被官方 Merge（鎖定 **+5%~10% 加分**）。
2. **退可守：** 就算官方尚未 Merge，我們所建立的 **Harness 程式碼庫、覆蓋率成長圖表、等價劃分與邊界值測試策略、AI Crash Triage 自動化工具** 已經完全滿足 100% 的常規給分標準。

你可以立即根據團隊興趣，決定採用**方案一（C/C++ 記憶體安全）**、**方案二（差分測試雙核心）**、**方案三（Python/Go Web 基礎架構）** 或 **方案四（MarkItDown 多格式鏈路）**！
