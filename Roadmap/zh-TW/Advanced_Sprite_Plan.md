# Sprite 進階功能交付

2026-12-02 使用者要求。Beads Epic `nexora-06x` 為持久任務來源。本工作獨立於另一個對話
正在驗證的 ED-WF-05／08／09。既有 TwoD 9/11、Editor 0/8、M6／M7 及實體主機判定不變。

| 工單 | 交付與驗收 | 狀態 |
| --- | --- | --- |
| `nexora-06x.1` | 明確巢狀 SortingGroup 擷取、回呼前有界圖驗證、穩定跨 Atlas 透明排序及群組 Y 錨點；CPU、GPU packet 與原生像素證據 | Linux 擷取 gate 通過；交付 PR 待完成 |
| `nexora-06x.5` | SortingGroup 場景／pool 掛接、製作持久化及獨立協商的 C／Zig 能力，接入實際 Editor／Player | 待辦；擷取本身不代表完整功能完成 |
| `nexora-06x.2` | 依來源 Border／PPU 實作真正 Sprite 九宮格及 Tiled，含目標尺寸、邊緣部分 tile 與有界展開；驗證 Pivot／翻轉／負縮放／重打包／emission 與原生像素 | C++ 核心 Linux gate 通過；過濾取樣／gameplay／製作整合待辦 |
| `nexora-06x.3` | 具明確範圍的 Sprite 遮罩／接收者、巢狀／重疊透明合成，以及三後端／HUD／HD2D 狀態一致性 | 待辦 |
| `nexora-06x.4` | 有界且確定性的動畫參數／trigger、優先轉換、退出條件、事件語意及版本化狀態；接入實際來源 Clip／pool／gameplay | 待辦 |

每批執行完整 Linux Development configure／build／CTest；公開或連結變更另驗 Shipping。
原生證據必須指明真正後端與裝置；Linux 軟體 Vulkan 不代表 Windows／DX12／Metal 或實體
效能驗收。保留失敗與前提不足的略過，維持舊 API／格式相容及上一代有效狀態，並同步英繁
文件。例行 CI 維持手動執行。

第一批 [SortingGroup 契約](../../Engine/TwoD/SortingGroups.md) 提供逐幀 C++ 擷取，不修改
ED-WF 所有權、gameplay table 或持久化 schema。通過不代表完整 SortingGroup 整合或其餘
Sprite 進階功能完成。既有 UI 九宮格與 Tilemap 為獨立能力，不能代替 Sprite 九宮格／Tiled
驗收；矩形裁切不等於 alpha Sprite 遮罩；動畫狀態轉換不宣稱骨架混合。

Linux 驗證：[296/296、Shipping 與原生證據](../../Engine/TwoD/evidence/SortingGroups-Linux-2026-12-02/acceptance.md)。

獨立子工單 `nexora-06x.2.1` 實作[逐幀來源繪製](../../Engine/TwoD/SpriteDrawing.md)。
Tiled 明確使用 nearest；過濾取樣會先拒絕，待原生取樣工作完成。核心通過不關閉父工單 `.2`，
也不驗收 C／Zig／Editor／持久化接入。

✅ C++ 核心子工單 `nexora-06x.2.1`：[297/297、Shipping 與原生像素證據](../../Engine/TwoD/evidence/SpriteDrawing-Linux-2026-12-02/acceptance.md)。九宮格／Tiled 父功能仍未完成；交付 PR／CI 待完成。
