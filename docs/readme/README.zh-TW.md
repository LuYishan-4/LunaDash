<div align="center">

<a href="https://luyishan-4.github.io/LunaDash/"><img src="../brand/banner.svg" alt="LunaDash" width="880"></a>

### 一個桌面環境。

整合日常所需，也讓你依照習慣調整的 Wayland 桌面。<br>
**我們的目標：兼顧開箱即用與客製化，從第一次登入就開始好好使用。**

<p>
  <a href="#linux-distributions"><img src="https://img.shields.io/badge/status-development_preview-d3bfe6?style=flat-square" alt="Development preview"></a>
  <a href="https://github.com/LuYishan-4/LunaDash/actions/workflows/dev-ci.yml?query=branch%3Adev"><img src="https://github.com/LuYishan-4/LunaDash/actions/workflows/dev-ci.yml/badge.svg?branch=dev" alt="Build on dev"></a>
  <a href="https://github.com/LuYishan-4/LunaDash/pulls"><img src="https://img.shields.io/github/issues-pr/LuYishan-4/LunaDash?style=flat-square&amp;label=pull%20requests&amp;color=9ccbfb" alt="Open pull requests"></a>
  <a href="https://github.com/LuYishan-4/LunaDash/issues"><img src="https://img.shields.io/github/issues/LuYishan-4/LunaDash?style=flat-square&amp;color=d3bfe6" alt="Open issues"></a>
  <a href="../../LICENSE"><img src="https://img.shields.io/badge/license-GPL--3.0--only-9ccbfb?style=flat-square" alt="GPL-3.0-only license"></a>
</p>

<a id="linux-distributions"></a>

[![Arch Linux](https://img.shields.io/badge/Arch_Linux-1793d1?logo=arch-linux&logoColor=white&style=flat-square)](https://archlinux.org)
[![NixOS](https://img.shields.io/badge/NixOS-5277c3?logo=nixos&logoColor=white&style=flat-square)](../zh/NIXOS.md)
[![Fedora](https://img.shields.io/badge/Fedora-51A2DA?logo=fedora&logoColor=white&style=flat-square)](https://fedoraproject.org)
[![Ubuntu](https://img.shields.io/badge/Ubuntu_Rolling-E95420?logo=ubuntu&logoColor=white&style=flat-square)](https://ubuntu.com)

</div>

[English](../../README.md) · [繁體中文](README.zh-TW.md) · [简体中文](README.zh-CN.md) · [日本語](README.ja.md)

## LunaDash

**1.0.1a**

- **日常功能一次備齊。** 面板、以清單列出應用程式與說明的啟動器、儀表板、通知、設定與檔案工具都包含在桌面中。
- **配合你的工作方式。** 限制在單一畫面內的平鋪布局，每組最多 8 個視窗；支援 Alt 拖曳；工作區隨視窗自動增減並以滑動切換，Alt+Tab 切換框列出所有視窗，工作列可切換所有工作區的視窗。
- **把預設變成自己的風格。** 在設定中調整桌布、色彩、間距、快捷鍵和預設應用程式，並決定在桌面按右鍵時的選單：內建項目可依喜好排序與隱藏，也能加入自訂指令（不透過 shell 執行）。
- **需要時再深入。** 自訂 Slint 殼層，或透過本機控制介面安排工作流程。

使用 **C++20 · C11 · KrakenWX · OpenGL · Slint** 開發（殼層執行於 SlintLu）。目前是持續開發中的預覽版本，以 Arch Linux 為主要開發平台。

<a id="gallery"></a>

## 畫面預覽

<table>
  <tr>
    <td width="50%" align="center"><a href="../image/LunaDash-20260920-024312-792.png"><img src="../image/LunaDash-20260920-024312-792.png" alt="儀表板整合時鐘、系統狀態與常用控制。" width="440"></a></td>
    <td width="50%" align="center"><a href="../image/LunaDash-20260920-024259-008.png"><img src="../image/LunaDash-20260920-024259-008.png" alt="在外觀設定中選擇桌布與強調色。" width="440"></a></td>
  </tr>
  <tr>
    <td width="50%" align="center"><a href="../image/LunaDash-20260920-024708-948.png"><img src="../image/LunaDash-20260920-024708-948.png" alt="在平鋪布局中使用終端機、Discord 和 Zed。" width="440"></a></td>
    <td width="50%" align="center"><a href="../image/LunaDash-20260920-024455-959.png"><img src="../image/LunaDash-20260920-024455-959.png" alt="日曆面板也能使用自訂圖片。" width="440"></a></td>
  </tr>
</table>

<sub>實際桌面截圖，拍攝於 2026 年 9 月 20 日。點選圖片查看原圖；配置與外觀皆可調整。</sub>

<a id="install"></a>

## 安裝

Arch Linux 可直接使用引導安裝程式。它會把原始碼下載到 `~/.cache/lunadash`（連不上
GitHub 時改用鏡像），依系統語系顯示繁體中文或英文，只詢問常用軟體、系統語系，以及沒有
登入管理器時是否啟用 SDDM。之後執行 `lunadash update` 即可從最新原始碼重新建置。執行下載
的程式碼前請先檢查腳本，詳見[引導安裝](../zh/GUIDED_INSTALL.md)。

```bash
curl -fsSL --connect-timeout 10 https://raw.githubusercontent.com/LuYishan-4/LunaDash/dev/install.sh | bash
```

開發、測試或其他發行版請取得開發分支後，執行工作階段安裝程式：

```sh
git clone --branch dev https://github.com/LuYishan-4/LunaDash.git
cd LunaDash
./scripts/install-session.sh
```

安裝程式會處理發行版依賴、編譯 LunaDash 並安裝登入工作階段。完成後登出，在登入管理員中選擇 **LunaDash**。首次啟動會顯示 1.0.1a Welcome 卡片、系統資訊與快捷操作。可在設定中心調整桌面外觀；內建桌面介面目前僅提供英文。

可先執行 `./scripts/install-session.sh --dry-run` 預覽安裝步驟。桌面殼層執行於 SlintLu，安裝程式會依 `subprojects/slintlu.wrap` 釘選的版本從原始碼建置（與 Slint 相同，需要 Rust 1.92+）。選項與復原方式請見[安裝指南](../zh/LOGIN_SESSION.md)，手動編譯請見[建置與原始碼地圖](../zh/TESTING_AND_FILES.md)。

## 常用快捷鍵

| 快捷鍵 | 功能 |
| --- | --- |
| `Super` + `Return` / `E` / `D` | 終端機／檔案／啟動器 |
| `Super` + `T` | 開啟 Kitty（預設終端機） |
| `Super` + `H` / `L` | 聚焦左／右方視窗 |
| `Super` + `K` / `J` | 聚焦上／下方視窗 |
| `Super` + `F` | 放大單一視窗／還原工作區內全部平鋪視窗 |
| `Alt` + `Tab` | 十格工作區縮圖；放開 Alt 切換 |
| `Alt` + drag | 移動或交換位置；加 Shift 調整大小 |
| `Super` + `Shift` + `S` | 選取截圖範圍 |
| `Super` + `1`–`9` / `0` | 切換工作區 |

`Super` 即 Meta 鍵。可在 **設定 → 鍵盤快捷鍵** 中更改綁定。分組、調整大小與控制指令請見[設定文件](../zh/SETTINGS.md)。

<a id="documentation"></a>

## 文件

| 開始使用 | 個人化 |
| --- | --- |
| [安裝與執行](../zh/LOGIN_SESSION.md) | [外觀與組態](../zh/CONFIGURATION.md) |
| [建置與原始碼地圖](../zh/TESTING_AND_FILES.md) | [設定與快捷鍵](../zh/SETTINGS.md) |
| [顯示器、DDC/CI 與啟動](../zh/DISPLAY_AND_STARTUP.md) |  |
| [範圍截圖](../zh/SCREEN_CAPTURE.md) | [預設應用程式與檔案](../zh/DEFAULT_APPS_AND_FILES.md) |
| [原始碼架構](../zh/ARCHITECTURE.md) | [外掛介面](../zh/PLUGINS.md) |

<a id="contribute"></a>

## 參與貢獻

一起讓預設體驗更好用，也讓客製化更容易。歡迎回報問題、提出設計建議，以及貢獻文件與程式碼。

PR 請以 **`dev`** 為目標分支。主旨要清楚描述改動，說明使用者可見的結果、實際執行的檢查，以及影響的是預設行為還是選用的客製化功能。同步更新相關 **`docs/` 文件與網站內容**。

**PR 不得新增、修改、刪除或重新命名 `.github/workflows/` 下的檔案。** 不要把網站部署時產生的 release 頁面和索引 commit 到 LunaDash-docs；發布影響寫在 LunaDash PR 說明中，網站發布紀錄由 GitHub Release 自動產生。詳見[貢獻指南](../../CONTRIBUTING.md)與 [PR 範本](../../.github/pull_request_template.md)。

---

<p align="center"><img src="../brand/icon.svg" alt="" width="32"><br><strong>LunaDash</strong> · 目前該專案還不成熟歡迎回報或發PR。<br><a href="../../LICENSE">GPL-3.0-only</a></p>

### 打造自己的桌面功能

[Plugin SDK 2](../zh/PLUGINS.md) 為合成器提供 C／C++ hook，可依類別設定並即時替換或並用。從[功能介面參考](../zh/PLUGIN_TARGETS.md)或預設停用的[堆疊視窗範例](../../examples/plugins/stacking-windows/README.md)開始。

## NixOS 與 CI

NixOS 請使用 [flake 與系統模組](../zh/NIXOS.md)，設定 `programs.lunadash.enable = true`；安裝、更新與回復由 NixOS 系統世代管理。

`dev` 依變更選擇共用測試集，`main` 執行完整檢查；同一 repository 的 `dev` → `main` 升版 PR 可攜帶已審查的 workflow 變更。詳見 [CI 說明](../zh/CI.md)。
