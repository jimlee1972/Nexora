# Sprite 進階功能與 2D 整合交付

2026-12-02 使用者要求。Beads Epic `nexora-06x` 涵蓋六項完整接入，並包含完整剛體物理，
取代先前延後決定。本工作獨立於另一個對話的 ED-WF-05／08／09 驗證；TwoD 9/11、Editor
0/8 及實體 M6／M7 判定維持其原有範圍。

| 工單 | 已實作範圍 | 驗收 |
| --- | --- | --- |
| `nexora-06x.1`／`.5` | 巢狀 SortingGroup 排序、獨立場景元件、持久化、Inspector、C／Zig 實體／pool 操作、複製／重載／卸載 | ✅ 已實作；Linux 驗收通過；手動 CI 於 PR #841 追蹤 |
| `nexora-06x.2` | Sprite Sliced／Tiled 幾何、nearest／linear 分片取樣、部分 tile、持久化、Inspector、C／Zig | ✅ 已實作；Linux 驗收通過；手動 CI 於 PR #841 追蹤 |
| `nexora-06x.3` | 獨立遮罩／接收者、階層範圍、排除、柔邊／硬邊透明及 HDR 合成、持久化、Inspector、C／Zig pool | ✅ 已實作；Linux 驗收通過；手動 CI 於 PR #841 追蹤 |
| `nexora-06x.4` | 型別化參數／trigger、優先轉換／退出條件、事件、狀態快照、自動固定步進及實體／pool 的 Clip 即時相依更新 | ✅ 已實作；Linux 驗收通過；手動 CI 於 PR #841 追蹤 |
| `nexora-06x.6` | 主專案設定式 Play／Player Tilemap 所有權、cook 相依、Inspector、可變 C／Zig 服務、變換／區塊／碰撞 | ✅ 已實作；Linux 驗收通過；手動 CI 於 PR #841 追蹤 |
| `nexora-06x.7` | Box2D 剛體、形狀／材質／過濾／sensor／CCD／休眠、施力、八種關節、查詢／事件、場景／pool／Tilemap 整合及 C／Zig 防護 | ✅ 已實作；Linux 驗收通過；手動 CI 於 PR #841 追蹤 |

[所有權、格式、限制與控制](../../Engine/TwoD/AdvancedIntegration.md) 說明整合契約；
[Physics2D 契約](../../Engine/Physics2D/README.md) 記錄後端所有權及數值重載限制。
每批必須通過完整 Linux Development configure／build／CTest，連結變更另驗 Shipping。
原生驗收必須指明實際裝置；軟體 Vulkan 不代表實體 GPU 效能、DX12 或 Metal 執行。

保留先前已驗收的 [SortingGroup 擷取證據](../../Engine/TwoD/evidence/SortingGroups-Linux-2026-12-02/acceptance.md)
及 [nearest Sprite 繪製證據](../../Engine/TwoD/evidence/SpriteDrawing-Linux-2026-12-02/acceptance.md)。
本整合取代其較早範圍，不能只靠核心證據關閉六項功能。UI 九宮格不等於 Sprite Sliced／Tiled；
矩形裁切不等於 alpha 遮罩；Sprite 狀態轉換不宣稱骨架混合。交付驗證必須等實際適用
檢查通過；不因此提高無關里程碑完成度。

[Linux 驗收及重跑紀錄](../../Engine/TwoD/evidence/Advanced2D-Linux-2026-12-02/acceptance.md) 涵蓋六項實作。[PR #841](https://github.com/jimlee1972/Nexora/pull/841) 記錄了該版本的手動 CI 與驗收證據。後續版本依受測提交 SHA 記錄結果。編譯與原生驗證只在使用者要求後手動啟動 Actions，適用檢查通過後才能驗收。
