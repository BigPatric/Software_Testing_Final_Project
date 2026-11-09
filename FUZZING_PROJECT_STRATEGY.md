# 現代化模糊測試（Fuzzing）與 AI 輔助漏洞挖掘 – cJSON 為例

## 目標概述
本專案聚焦於 **cJSON**（一個輕量級且廣泛使用的 C 語言 JSON 解析函式庫）作為測試對象，旨在透過 **Coverage‑Guided Fuzzing** 結合 **AI/LLM 輔助種子生成與崩潰分析**，發掘潛在的記憶體安全缺陷（如 Buffer Overflow、Use‑After‑Free、Out‑of‑Bounds Read/Write）並將成果回饋至上游專案。

## 為何選擇 cJSON
- **廣泛嵌入**：IoT、雲端服務與嵌入式系統普遍使用。
- **簡潔 API**：易於寫 Harness，支援多種輸入類型（字串、檔案、stream）。
- **安全影響大**：JSON 解析器常是攻擊面入口，漏洞可直接導致遠端代碼執行。

## 技術堆疊
| 項目 | 工具/技術 | 說明 |
|------|-----------|------|
| Fuzzer | **AFL++**、**LibFuzzer**（clang‑san） | Coverage‑guided，支援持續變異與最小化。
| Sanitizer | **AddressSanitizer (ASan)**、**UndefinedBehaviorSanitizer (UBSan)** | 捕捉記憶體錯誤、未定義行為。
| CI/CD | **GitHub Actions** | 自動化持續模糊測試、覆蓋率報告、Crash 收集。
| AI 輔助 | **OpenAI/Gemini LLM**（透過自建 Prompt） | 智慧種子生成、Crash Triage 與補丁草案。

## 等價劃分 (Equivalence Partitioning, EP)
1. **有效等價類**
   - 正常 JSON：單一鍵值對、嵌套物件、陣列。
   - 大型有效 JSON：深度嵌套 (≤10 層) 且字串長度 ≤ 1 MiB。
2. **邊界等價類**
   - 空字串、僅空白字元、單一 `{}`、`[]`。
   - 最大深度、最大鍵長、最大字串長度 (2^31‑1)。
3. **無效等價類**
   - 缺少結尾 `}`、非法 escape、重複鍵、錯誤的 UTF‑8 編碼。

## 邊界值分析 (Boundary Value Analysis, BVA)
- **大小**：0 B、1 B、4095 B、4096 B（頁面邊界）、65535 B、100 MiB+。
- **結構深度**：0、1、10、100（測試 parser 的遞迴保護）。
- **數值**：`INT_MAX`、`INT_MIN`、`size_t` 上限，測試整數解析與 overflow。

## 工作流程 (Workflow)
### 1. 前置作業
1. **Fork & Clone** cJSON 官方 repo。
2. **建立 CI**：在 `.github/workflows/fuzz.yml` 中加入 AFL++/LibFuzzer 构建腳本。
3. **安裝依賴**：`clang`, `llvm`, `cmake`, `libasan`。

### 2. Harness 開發
- 撰寫 `cjson_fuzz.c`，使用 libFuzzer API (`LLVMFuzzerTestOneInput`).
- 包裝 `cJSON_Parse`、`cJSON_Print`、`cJSON_Delete`，在每次呼叫前後啟用 sanitizers。
- 針對 **API 入口**（`cJSON_Parse`、`cJSON_Create*`、`cJSON_AddItemTo*`）各自建立獨立 harness 以增強分支覆蓋。

### 3. 程式碼插桩 & Sanitizer 配置
```bash
mkdir build && cd build
cmake -DCMAKE_C_COMPILER=clang -DCMAKE_C_FLAGS="-fsanitize=address,undefined -g -O1 -fno-omit-frame-pointer" ..
make
```
- 啟用 **Coverage**：`-fsanitize=address,undefined -fsanitize-coverage=trace-pc-guard,trace-cmp`。
- 產生 **Coverage Report** (`llvm-cov export`) 供後續分析。

### 4. Seed Corpus 建置
- 手工收集 20‑30 份合法 JSON（從開源專案、測試案例抽取）。
- 使用 **LLM** 產生變種：提供 EP/BVA 規格給模型，生成符合規範且具挑戰性的 JSON（如極長字串、深度嵌套、特殊 Unicode）。
- 合併至 `corpus/`，使用 `zip` 包裝給 AFL++ (`afl-cmin`、`afl-tmin` 進一步精簡)。

### 5. CI‑Driven Fuzzing
```yaml
name: Fuzz cJSON
on:
  push:
    branches: [ main ]
  schedule:
    - cron: '0 0 * * *'   # 每日午夜執行
jobs:
  fuzz:
    runs-on: ubuntu-latest
    steps:
      - uses: actions/checkout@v3
      - name: Install deps
        run: sudo apt-get update && sudo apt-get install -y clang llvm libssl-dev
      - name: Build with sanitizers
        run: |
          mkdir build && cd build
          cmake -DCMAKE_C_COMPILER=clang -DCMAKE_C_FLAGS="-fsanitize=address,undefined,coverage -g -O1" ..
          make
      - name: Run libFuzzer
        run: ./build/fuzz_cjson corpus/*
        timeout-minutes: 120
      - name: Upload crashes
        if: failure()
        uses: actions/upload-artifact@v3
        with:
          name: crashes
          path: build/crash-*
```
- **每日** 自動跑 2 小時，收集 crash，產生 **Coverage Badge**。

### 6. Crash 收集與 AI Triage
1. 使用 `gdb`/`lldb` 取得 stack trace、觸發的輸入檔案。
2. 送給 LLM（Prompt 範例）:
   ```text
   這是一個 cJSON Crash，請分析可能的 CWE 編號、根因說明，並提供一個最小可重現的程式碼片段以及修補建議。
   ```
3. LLM 回傳 **Issue Markdown** 與 **Patch PR**（`git apply` 可直接檢測）。
4. 建立 GitHub Issue 並附上 crash 與分析結果，供維護者審核。

### 7. 結果彙整與報告
- **Coverage 曲線**（`llvm-cov report`）展示 fuzz 前後分支覆蓋提升。
- **Crash 統計**：類型、CWE、重現率。
- **AI 產出**：自動生成的修補程式碼、漏洞說明。
- 最終 **PDF 報告** 包含技術細節、CI 設定、成果圖表。

## 時程規劃（參考 Gantt）
| 週次 | 任務 | 產出 |
|------|------|------|
| 1‑2 | 環境建置、repo fork、CI 初稿 | GitHub Actions workflow、Dockerfile（optional） |
| 3‑4 | Harness 撰寫 & 初步測試 | `cjson_fuzz.c`、本地 AFL++ runs |
| 5‑6 | Seed Corpus 建置 + LLM 種子生成 | 1 GB 正/負樣本集合 |
| 7‑8 | CI 完整跑測、Coverage 收集 | Coverage badge、每日報告 |
| 9‑10| Crash 收集、LLM Triage 自動化 | Issue & Patch PR 草案 |
| 11‑12| 結果彙整、報告撰寫、最終 PR 合併 | PDF 報告、GitHub Release |

> **重點**：全程以 **cJSON** 為核心，所有測試、種子、分析均聚焦於其 API；其他候選專案僅作為參考對照。

---