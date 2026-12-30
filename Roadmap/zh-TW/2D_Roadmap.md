# Nexora 2D 引擎 Roadmap

Box2D 在獨立世界重播有上限的操作紀錄，重建接觸與休眠狀態。舊版及超出上限的存檔保留邏輯還原。原生連續模擬驗收待辦。

Player 最多動態管理三層稀疏 Mip，預取相鄰圖塊時不擴大 Heap。D3D12 與 Vulkan 依繪製可見性調整稀疏頁面優先序，一般播放每幀可用 GPU 位元圖記錄一筆繪製的多層 Mip 圖塊取樣範圍。啟用 GPU 效能分析時，會嘗試涵蓋 UI 與線性世界繪製的每個稀疏貼圖來源並回報不完整幀數。不支援時保留單圖塊檢查。檢查在基底、自發光與遮罩貼圖間輪替，遮罩只要求第零層。Metal 依已完成的 GPU 圖塊回饋選擇驅逐對象，擴容時在 GPU 內複製保留區域。原生驗收待辦。

[Player 圖集快取](../../Apps/TwoDPlayer/README.md#indexed-streaming) 可在暖機時預載尚未顯示的 Sprite、遮罩與自發光區域，隨鏡頭移動重用稀疏圖塊，並在必要時改用完整貼圖。邏輯用量與實體配置分開回報。原生像素與記憶體壓力驗收待辦。

[主程式 Player 存檔](../../Engine/TwoD/README.md#main-player-checkpoints) 在連續存檔時保留動態 Sprite 狀態，還原時核對實際繪圖綁定。
Linux Vulkan 測試 `twod.player_session_reload` 涵蓋延後取得 API、遮罩畫面回讀、V3 模組替換、物件池把手與錯誤指紋。原生驗收待辦。

### 索引串流待原生驗收

選配 [Player 串流](../../Apps/TwoDPlayer/README.md#indexed-streaming) 新增動畫與 Sprite 自動相依載入、
每幀圖集上傳位元組上限、依最近使用時間淘汰貼圖、上傳統計及 Metal 非同步複製。
DX12／Vulkan 沿用既有命令複製，C 與 Zig 介面表不變。僅做靜態檢查。
資源、專案描述、Sprite 目錄匯出、GPU 畫面、記憶體與顯示記憶體、轉場、復原與幀時間仍待原生驗收。
M6／M7 狀態不變。

### 延後載入並行化待原生驗收

[GameplayAssets](../../Engine/TwoD/GameplayAssets.md) 在既有暫存額度內支援兩路並行讀取與解碼。
同批相依資源可任意順序送出，按圖集、Sprite 來源、動畫、原始資料排序，每次 Tick 最多發布一筆。
Player 每幀最多收回八張內容貼圖，C 與 Zig 介面表不變。
C++20 語法、格式與差異檢查通過。並行與回收案例待手動原生執行，上傳延遲、記憶體峰值與 M6/M7 仍待驗收。

### 單機 2D 整合待原生驗收

Windows 專案驗證與自動化參數會抑制啟動失敗對話框，讓命令列工具取得退出碼。互動啟動仍保留對話框。

[Player](../../Apps/TwoDPlayer/README.md#offline-runtime-checks) 新增逐幀紀錄、DX12 截圖、
鍵盤重播、隔離存檔、寫入互斥、可選語音容錯與中日文多行排版。
[素材工具](../../Tools/TwoD/README.md#atlas-pages-and-runtime-checks) 保留原尺寸分頁。
[延後載入](../../Engine/TwoD/GameplayAssets.md) 將驗證與解碼移到背景執行緒。
目前僅做原始碼靜態檢查，原生建置、目標裝置、跨程序復原、正式遊戲場景與 SDK 發布仍待驗收。

### 匯出導航容量：編譯修正待驗（2026-12-04）

來源8a6e7984／完整47340060855的Windows mimalloc145065621334，在CTest前對同列第二個
constexpr成員MaximumQueries發生MSVC C2487。兩個public size_t容量宣告已拆開，兩個64、
類別匯出及所有budget不變；前一項NodeId預期值修正也仍待Windows實際驗收。新來源完整
原生驗收尚未完成，原始失敗保持保留。[證據與限制](../../Tools/Build/evidence/EditorWorkflow/MSVC-Navigation-Limits-2026-12-04.md)。

### 保留 Windows 編譯失敗；預期值型別修正待驗（2026-12-04）

來源9c9b5b4d／完整47335208585的Windows mimalloc145048993372，在CTest前因optional
unsigned NavNodeId對int預期值1026／1025發生MSVC C4389／C2220。只為相同兩個值明確
指定型別，斷言與警告政策不變；新來源完整原生驗收仍待完成。原始worker失敗與實體／
圖片／完整父項保持獨立。[失敗與修正範圍](../../Tools/Build/evidence/EditorWorkflow/MSVC-NavNode-2026-12-04.md)。
✅ reader來源9c9b5b4d／唯讀47335807170通過64個guard，核對同一原始920附件的
三份報告位元組；不執行原生測試，也不取代失敗producer的驗收。

### 原始 macOS cook 失敗與有界限的唯讀診斷（2026-12-04）

原始來源92016424／完整47321357973的macOS mimalloc145001777669，在未變動的worker
retry-budget斷言發生KeyError `attempt`：317=310通過+6跳過+1失敗。✅ 收集來源86d63339／
唯讀47325975956以既有55加8個診斷guard，核對原始2,941-byte ZIP與三份JSON雜湊。實際
service資料列仍為attempt2／running；原始已完成CLI的狀態未保留，原因仍未分類。這不
驗收失敗producer。有界限的test-only helper現保留一份已遮罩的最後完成觀測，供後續
caller斷言失敗使用；新來源原生驗收仍待完成。原始輸入／斷言／逾時、無關失敗及實體／
圖片／完整父項維持不變。[證據與限制](../../Tools/Production/distributed-cook-failure-inspection.md)。


### 保留整合失敗；完整驗收待完成（2026-12-04）

Source85fa 手動 Build47254790752 有必要的 Windows mimalloc worker 失敗：
313項＝304通過＋8跳過＋1失敗。舊 driver 未保留實際退出碼／輸出，原因維持未判定；
PR858 當時仍為草稿。已實作有大小上限的測試專用失敗紀錄與獨立控制，11項本機純測試通過；
雲端實際程序驗收已於下列來源888159ca通過；最終整合來源完整CI仍待完成。
[原始失敗與診斷範圍](../../Tools/Production/distributed-cook-acceptance.md#preserved-windows-failure-and-diagnostic-retention-2026-12-04)。
先前 source3ab3 成功僅適用該來源；原始失敗與所有完整父項仍未結案。

先前整合包含已交付 PR863／864／main3ec7dba2；已獨立核對其來源27ca的合併樹及
114項 Linux 選定案例，但新組合來源仍須自身完整手動CI／收據／審查。原85fa完整執行
已結束：21工作成功、mimalloc與彙整失敗、一項預期跳過。d655的base檢查在更新PR
或送出Build前即停止。該階段雲端清單為38＋38＋19＋19＝114項；舊88／94／102項證據
不接受此更新清單。

後續PR865／866／main e6bbcc8f也已整合；已從來源b675原始紀錄核對122項Linux案例與
原生合併樹，文件來源另有當前head的唯讀查驗。最新清單為40＋40＋21＋21＝122項。
此送出前檢查點仍待新組合來源完整CI／收據／審查／交付；舊114項證據僅適用原來源。

後續PR867／868／main3c63b923加入可選MotionMatching；來源4318的132項Linux實際證據
僅適用該來源，新組合候選仍須自身完整手動CI（44＋44＋22＋22＝132）、原始收據及審查。
另一隔離候選準備期間，來源4aad的既有完整CI與PR head保持不動；未新增父項驗收。

後續預設OFF的MediaDecoder組合（main0c0207e3）已暫存；既有兩輪完整執行保持原狀。
上游142項CPU證據不接受這個新組合。
[最新暫存來源狀態](../../Tools/Build/evidence/EditorWorkflow/Native-Compiler-Close-2026-12-04.md#later-media-composition-staged-without-another-native-dispatch)
仍保留完整驗證及畫面／裝置／完整父項未驗收的標註。

✅ Windows 測試專用紀錄來源888159ca 通過手動47262131760：原始正向worker案例、
11項純測試與真實401／exit1控制均通過；暫存目錄清除後兩份收據仍可讀取。
附件15807970294／1,187位元組與上傳雜湊已核對。此支援範圍不判定原85fa失敗原因，
也不取代最終整合來源完整CI／交付。詳見
[對應來源證據](../../Tools/Production/distributed-worker-failure-evidence.json)。

### Source3ab3 原生流程與編譯中關閉證據（2026-12-04）

✅ 完整手動 Build47240155497 與五個實際原始位元組／日誌查驗，核對 Linux616、
Editor303/303、SDK33／七次拒絕／reimport70／Build／重開，以及兩份編譯器存活時關閉的
原生收據。兩份 Linux 附件各核對原有8份JSON／35張PNG位元組雜湊，另加2份關閉JSON；
全部23筆程序範圍紀錄乾淨。[對應來源證據](../../Tools/Build/evidence/EditorWorkflow/Native-Compiler-Close-2026-12-04.md)
將此未合併來源與新 main52713653／PR859／860 分開。當時整合提交的 CI 與 PR858 交付尚未完成。
畫面／原生OS2x／實體／乾淨主機／完整ED-WF父項及原始成因維持未驗收。流程6/9、
Editor0/8、TwoD9/11與其他認領不變。

### ED-WF-05 → ED-WF-08 → ED-WF-09：雲端 sourcee1 核對（2026-12-03）

✅ `e1aeace8` 的原始原生 SDK33次／七次拒絕／Stop取消、五階段服務、重新匯入70次、
交錯5／13與 GUI 儲存／唯讀重開／Build／刪除來源後搬移 Player 均通過。獨立 Editor299/299
通過；完整 Linux610仍失敗：608通過、一項字型跳過、一項 cooked-product resize／movement
斷言失敗。[依序證據與收據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-05-08-09-Hosted-2026-12-03.md)保留原始工作結論與分開的唯讀 collector；
下方歷史輪次各自的來源／失敗也保留。完整 ED-WF-05／08／09、平台／實體及當前提交 CI／
交付仍未完成；**6/9**、**0/8**、**9/11**與其他認領不變。

✅ 同份收據現也分開記錄原始已發布 main48c：Editor299/299，Linux610 中609通過、
一項字型跳過、零失敗，包含上述原生流程；但整個 Build 仍有四個 cloud provenance 失敗。
唯讀 audit47033314639 未重跑原生測試，不判定後續 e1 失敗成因，也不驗收較新提交。

### ED-WF-05 → ED-WF-08 → ED-WF-09：後續 source55 雲端結果（2026-12-02）

[最新一輪紀錄](../../Tools/Build/evidence/EditorWorkflow/ED-WF-05-08-09-Cloud-ReloadFailure-2026-12-02.md)維持**未驗收**：Development
configure／build 成功，完整 CTest 為 **570/571、退出碼8、6623.28秒**。原生 SDK 在27次有效替換／
初期六項預期拒絕後，第28次候選超過不變的90秒期限。完整通過的五階段、70次發布、交錯5／13及
GUI Build／搬移範圍，僅在對應來源紀錄標註 ✅。未發布覆蓋與原始失敗／編譯輸入均保留；本次
純文件更新不代表較新乾淨 main 驗收，也不交付該實作。歷史原因及 ED-WF-05／08／09仍未完成；
**6/9**、**0/8**、**9/11**及其他認領不變。組態／平台／實體缺口與 PR821 的獨立證據維持各自範圍。

### ✅ Clip 與相依資產即時更新 — Linux（2026-12-02）

設定式 Play 現可暫存 Clip 內容變更及型別資產相依集合的擴張／縮減，保留目前循環的播放
比例、暫停／速度與 World／API／pool 身分；不重播跳過的事件。原生提交、過期、缺檔或容量
失敗均保留上一代。存活的 gameplay 綁定仍作為相依根。場景 catalog／Build Settings 根及
Editor／TwoD／實體驗收判定不變。Linux 核心 **302/302**、最終圖形主機檢查 **5/5**、
Monolithic Shipping 與實際最佳化 Shipping consumers 通過；精確來源 CI 驗證仍待完成。
詳見[驗收與範圍](../../Engine/TwoD/evidence/LiveClip-Linux-2026-12-02/acceptance.md)及
[所有權契約](../../Engine/TwoD/GameSpriteSession.md#source-and-atlas-reimport)。

### ED-WF-05 → ED-WF-08 → ED-WF-09 雲端驗證（2026-12-02）

[依序驗證紀錄](../../Tools/Build/evidence/EditorWorkflow/ED-WF-05-08-09-Cloud-2026-12-02.md)
僅對實際通過的原生／Build／搬移限定範圍標註 ✅，並記錄精確來源及 Shipping 範圍。
本輪原始完整 Development gate 失敗：**570/571 通過**；Sprite 來源編輯案例在
不變的150秒期限下於150.66秒逾時。原始失敗證據保留；真實編譯中關閉 Editor／切換專案及
其他 GUI 故障／工作案例仍未證實；本輪未跑新的 TwoD-OFF／Full 原生 Shipping 組態。
Windows ZIP、macOS及實體／乾淨主機驗收未在 Linux Cloud 執行。**05／08／09維持未驗收**；
workflow **6/9**、圖形化 Editor **0/8**、TwoD **9/11** 不變。

### ✅ Editor 按鍵修飾狀態保留

同批原生輸入中較晚的修飾鍵轉換，不再改變新按鍵按下時的修飾狀態。原版 Plugin Manager
原生案例通過40.87秒，128種情境回歸通過65.75秒，包含1x／2x、可寫／唯讀、普通按鍵、失焦
及文字輸入保護。十一份最終來源通過完整 Linux **562/562，7170.52秒**，零失敗／略過／重跑，
configure／build亦通過。詳見[輸入證據](../../Tools/Build/evidence/EditorWorkflow/Modifier-Chord-Linux.md)。
先前失敗紀錄保留；原指標／F5失敗成因仍未證實。

本機 crash/game log 持久化與原生 gameplay callback 捕捉見 [Crash Logging Delivery](Crash_Logging_Delivery_Plan.md)。平台與實體主機 gate 仍分開驗收，此 supporting slice 不代表本 roadmap 的整體里程碑完成。


核准的 [Editor 工作流程交付計畫](Editor_Workflow_Delivery_Plan.md)以
[Epic #741](https://github.com/jimlee1972/Nexora/issues/741) 追蹤 Sprite 來源 C／Zig／catalog、
Editor 製作、動畫及 pool 整合。計畫驗收為 **6/9（66.7%）**：ED-WF-01 ✅ PR #751、ED-WF-02 ✅
PR #754、ED-WF-03 ✅ PR #756、ED-WF-04 ✅ PR #758、ED-WF-06 ✅
[驗收](../../Tools/Build/evidence/EditorWorkflow/ED-WF-06.md)、ED-WF-07 ✅
[Editor 製作整合驗收](../../Tools/Build/evidence/EditorWorkflow/ED-WF-07.md)。
不因此提高完整 Editor、實體 M6／M7 或進階 Sprite 繪製的驗收完成度。
下方歷史支援紀錄保留交付當時的進度數字。

同一段設定式 Game 在真實 SDK 編譯期間發布 Atlas／Sprite來源，上一代持續 Update，並保留
計數器與場景／entity／pool身分。最終原生案例通過 **305.98秒**：五次替換／十三次發布、
失敗保留／候選拒絕、有效回復及全部五階段場景／動畫。同一輪完整 Linux 通過 **562/562，
7170.52秒**，零失敗／略過／重跑，包含33次實際 SDK替換及70次發布。
詳見[限定證據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-08-Interleaved-Linux.md)。
僅驗收此支援切片：workflow **6/9**、完整 Editor **0/8**、TwoD **9/11**、ED-WF-08／parent8.3、
獨立8.2／ED-WF-05及實體／乾淨主機gate仍分開處理。


> 版本：v1.7 | 狀態：雲端能力交付已驗收，PC 主機 gate 待完成 | 更新：2026-10-19

> **能力驗收進度：82%**（9/11，四捨五入；P0 6/8）。M0～M5 與 M8～M10 已有
> Portable／Linux 功能證據。M6 改以目前開發機 5,000 物件整合驗收為必要負載，狀態為 NOT RUN；
> 保留的 10,000 物件壓力篩檢 23/24、整合短測 3/4、30 分鐘長測 1/2，歷史判定不變。M6 仍待完成。
> M7 乾淨 Windows
> Runtime／Shipping 維持 **PARTIAL／NOT ACCEPTED**；重建的目前 main VM 封裝已通過 CPU、
> 原生軟體 DX12、Zig Instancing 及人工鍵盤移動。目前實體開發機的 Runtime 範圍已通過，包含
> PS4 USB、硬體 DX12／Vulkan、人工中文 UI／音訊與 100／150／175% DPI；獨立乾淨主機 gate 仍開放。

## 1. 範圍與基線

在 V1 基礎上補齊大量 Sprite、俯視視角、單機 Windows PC 應用需要的引擎能力。
正交相機、Unlit 材質、實例化、VFX Sprite、UI／文字、輸入、音效、非同步資產、序列化與
打包已有規劃或切片。可選 TwoD 模組已提供場景 Sprite 擷取與輕量 2D 查詢，沿用 World、
資產、Core VFS、原生 Presentation 與 EditorImGuiHost。實體 PC 效能及乾淨 Windows
整合維持獨立；不替換 Jolt；Gameplay 規則維持範圍外。

範圍包含可重用的渲染、資產、查詢、Runtime 生命週期、效能分析、打包與製作工具。
Gameplay 規則、戰鬥、刷怪邏輯、成長與遊戲內容不列入本 Roadmap。

## 2. 能力里程碑

P0 建立可用 Runtime 與證據；P1 改善製作效率，Tilemap 為條件式。
每項完整驗收通過前均維持未驗收，通過後才使用 `✅`。

| ID | 優先順序 | 能力 | 必要內容 | 驗收條件 | 目前判斷 |
| --- | --- | --- | --- | --- | --- |
| ✅ 2D-M0 | P0 | 場景 Sprite Renderer | 圖集區域、Pivot、翻轉、顏色／透明度、排序層與穩定 Y 軸排序；沿用 Transform／正交相機 | 原生畫面驗證 UV、Pivot、翻轉、透明度及重疊排序；儲存／重開保留欄位 | ✅ Portable／Linux 能力驗收；證據見下方 |
| ✅ 2D-M1 | P0 | Sprite 逐格動畫 | 逐格時間／播放速度、循環、切換、動畫事件，與骨架動畫分開 | 幀／事件紀錄驗證循環邊界、切換、暫停／恢復與大時間步進，事件不重複 | ✅ Portable／Linux 能力驗收；證據見下方 |
| ✅ 2D-M2 | P0 | 2D 資產管線 | 切圖、可重現 Atlas 打包、匯入／取樣設定、透明邊緣處理與穩定引用 | 相同輸入／設定／工具版本重複產生一致 Atlas 版面、區域及輸出雜湊；匯入／Cook／重新匯入保留引用；原生取樣無邊緣滲色；無效輸入保留已發布資產 | ✅ Portable／Linux 能力驗收；證據見下方 |
| ✅ 2D-M3 | P0 | 輕量 2D 碰撞／查詢 | 圓形／AABB 重疊、分組、範圍查詢、空間索引與高速移動掃掠檢查 | 以獨立暴力比對驗證索引結果，涵蓋邊界、分組、高速移動及插入／移除 | ✅ Portable／Linux 能力驗收；證據見下方 |
| ✅ 2D-M4 | P0 | 大量物件生命週期／更新 | 批量生成／回收、世代識別、配置控制、資料導向更新與固定時間步進 | 反覆操作拒絕過期 handle、安全釋放並記錄配置／幀時間尖峰；不同 frame delta 驗證固定步數、順序、累積餘額及相同模擬時間下的等價狀態 | ✅ Portable／Linux 能力驗收；證據見下方 |
| ✅ 2D-M5 | P0 | 大量 Sprite 渲染 | 經由既有 RHI 整合圖集批次／實例化、可見性剔除、透明排序與 overdraw 控制 | 原生畫面保留跨批次排序；稀疏／重疊負載記錄繪製呼叫數與 CPU／GPU 時間 | ✅ Portable／Linux 能力驗收；證據見下方 |
| 2D-M6 | P0 | 效能分析／壓力驗收 | CPU／GPU 幀時間、記憶體、繪製呼叫、配置尖峰與透明重疊 | 可重現 5,000 物件整合負載在指定 PC 達到預定 30 FPS／幀時間及資源預算；保留 10,000 物件壓力結果與 trace／設定 | 5,000 物件整合 gate NOT RUN；保留歷史 10k 壓力紀錄；M6 NOT ACCEPTED |
| 2D-M7 | P0 | Windows Runtime／Shipping 驗收 | 輸入（含任一實體遊戲控制器）、UI／文字、音效、非同步載入、序列化／存檔、Cooked 資產與獨立打包 | 乾淨 Windows 電腦無 Editor／開發依賴即可執行 Cooked 2D 驗證程式；鍵鼠／實體遊戲控制器、UI／文字呈現、音訊播放、非同步載入完成／失敗、重載、存檔／重開及釋放通過 | VM CPU／軟體 DX12／Zig，加上實體開發機 DX12／Vulkan UI、人工鍵盤／音訊及 100／150／175% DPI 切片通過；PS4 USB／目前實機 Runtime 範圍通過；乾淨主機 gate 仍開放；M7 NOT ACCEPTED |
| ✅ 2D-M8 | P1 | 2D 場景製作工具 | Sprite 放置、Pivot／排序編輯、碰撞視覺化與 Editor 正交預覽 | 編輯／預覽／Undo／Redo／儲存／重開保留場景；隔離 Play 不改製作 World | ✅ Portable／Linux 能力驗收；證據見下方 |
| ✅ 2D-M9 | P1 | Atlas／動畫工具 | 切圖／Atlas 預覽、打包診斷、逐格編輯、播放／事件預覽 | Cooked 輸出與 Runtime 呈現一致；驗證 Undo／Redo、無效資料及重新匯入 | ✅ Portable／Linux 能力驗收；證據見下方 |
| ✅ 2D-M10 | P1，條件式 | Tilemap | 圖層、繪製、碰撞資料、區塊載入／剔除 | 實作繪製、圖層／碰撞資料及區塊載入／剔除，通過 Undo／儲存／重開及區塊邊界渲染／查詢測試；決定延後仍維持未驗收 | ✅ Portable／Linux 能力驗收；證據見下方 |

### M7 實體遊戲控制器驗收

可使用任一實體遊戲控制器完成 M7 輸入驗收，例如 DUALSHOCK、DualSense、Xbox 控制器或
其他搖桿；不限定品牌或 XInput。須由遊戲實際讀取並驗證產品所需的按鈕、搖桿軸／死區、
UI 導覽／確認／取消、插拔重連、鍵鼠切換及失焦重設。保留型號、連線方式、輸入後端與操作結果；
單一裝置通過只證明該型號及連線方式，不表示所有控制器均已相容。

Windows 原生 Adapter 保留 XInput，並新增 DirectInput 搖桿路徑及 DUALSHOCK 4 按鈕／軸對應；
其他型號使用可重綁的控制值，實際相容性以受測型號與連線方式為準。
作業系統辨識到 DUALSHOCK／其他 HID 裝置本身，不等於遊戲已收到輸入。
實作範圍見[輸入契約](../../Engine/Runtime/GameplayInput.md#native-gamepad-adapter-and-evidence)。

Windows裝置探索修正（`nexora-573`，驗證待完成）：穩定輸入幀不再週期性列舉全部DirectInput
控制器；首次探索、PnP介面變更及XInput席位變更才要求owner-thread掃描，保留掃描途中通知，
失敗從完成時間起限速重試。實機消費端API探針的舊掃描8次全部超過33ms（中位290.123ms、
最大437.260ms）；此為同步阻塞證據，不等同正式遊戲效能通過。0.3.1 SDK候選／提升須有真實原生
消費端啟用通知探索的收據。CI、SDK發布、遊戲卡頓及PS4熱插拔補驗仍待完成；M7乾淨主機與正式
效能gate保持原狀。

### M7 Runtime／Shipping 驗收範圍（2026-10-19 修訂）

M7 驗收一個獨立、Cooked 的 2D Shipping 驗證程式，不要求先完成正式遊戲。
必要項目為鍵鼠及任一實體搖桿的動作／死區、UI 導覽／確認／取消、插拔／重連與失焦重設；
中文 UI、實際可聽音訊與可用輸出裝置的恢復；非同步載入成功／失敗、Cooked 損毀拒絕、
重載、引擎存檔服務跨程序還原／隔離／錯誤保護，以及重複啟動／正常退出與資源釋放。
任一實體搖桿通過即可，不限定品牌、XInput 或必須額外購買裝置。

目前單螢幕的 DPI 驗收集合為 **100／150／175%**，沿用已保留的人工顯示／操作證據；
**200% 不列入需求或待辦**。跨螢幕案例僅適用於宣告支援的多螢幕配置，不阻擋本次單螢幕 gate。
音訊驗收以受測輸出配置的可聽播放與可用拔插／切換恢復為準，沿用使用者確認的既有實測，
不要求重做已通過項目。未實際觸發的端點失效／重開只限制可宣稱的相容範圍；
喇叭線拔插不宣稱等同 USB 端點失效，也不額外要求本機未發生的故障作為結案前提。

下列條件移出 M7：最低規格、30 FPS／尖峰、整合 UI／VFX、allocator／VRAM 與長測歸
[M6](#2-能力里程碑)；主 Editor Game View 擷取與 Play／Stop 歸
[Editor Roadmap](Editor_Roadmap.md)；正式遊戲玩法、內容、存檔 schema／遷移歸各遊戲專案。
M7 使用驗證 fixture 的固定 schema 測試引擎存檔契約，不以遊戲內容完成度作為引擎驗收條件。

目前開發機驗收與**獨立乾淨 Windows 主機 gate**分開記錄。後者仍須以相同封裝在沒有
Editor／Zig／Python／MSVC 開發工具的 Windows 主機驗證啟動、相依完整性、基本互動及正常退出；
開發機 PATH 隔離、VM 軟體呈現及 CI 不替代此 gate。乾淨主機未驗收前 M7 維持未完成。

✅ 雲端匯出依賴契約：Windows 二進位若匯入 `vulkan-1.dll`，匯出工具現要求明確提供 `--vulkan-loader`，
將其複製、遞迴檢查相依並納入雜湊清單；不再假設它是 Windows 系統 DLL，缺少時拒絕發布。
雲端模擬匯入回歸不執行 Windows。既有凍結封裝維持不變，新雜湊封裝仍須完成缺少 loader
主機的啟動與乾淨主機驗收。
[雲端驗證證據](../../Tools/Build/evidence/TwoDCloudAcceptancePreparation-Linux-2026-10-20.md)。

✅ 2026-10-19 PS4 USB 實機切片：Sony DUALSHOCK 4（054c:09cc）透過 DirectInput
在 Shipping Player 讀取；DX12／Vulkan 各 120 幀正常退出，初始取得裝置不再誤送半按扳機。
兩輪人工 DX12 共 5,578 幀確認左搖桿、雙扳機、右搖桿 RX／RY -1～1、十字鍵／確認／取消、
失焦、鍵盤切換與 USB 插拔重連。正常退出、跨程序狀態還原與 Shipping 損壞存檔拒絕通過；
本機完整 MSVC Development／Shipping 工具建置與相關回歸 27/27 通過。
使用者再確認「都正常，上次測過了」，既有中文 UI／音訊／支援 DPI 證據沿用，不要求重測。
[原始計數、人工回覆、來源／二進位雜湊與驗收邊界](../../Engine/TwoD/evidence/Windows-PS4-M7-2026-10-19/acceptance.md)
分開保留。此切片不宣稱所有搖桿或未觸發的音訊端點失效／重開皆已驗證。
目前實機可驗證範圍已完成；乾淨主機 gate 仍開放，M7 NOT ACCEPTED、9/11（82%）、P0 6/8 不變。

## Windows M7 Shipping 準備（2026-10-28）

✅ 修復合併後 optional Sprite source 整合問題，目前 main 的 MSVC 雙後端 Monolithic Shipping
Player／工具與獨立 C／Zig fixture 已建置。既有 Sprite source、Runtime 與 legacy ABI consumer
對實際 Shipping libraries 回歸 3/3 通過；全新 Zig／Host 匯出含雜湊清單內的 app-local Vulkan
loader，存檔／損毀拒絕／相依契約通過。同一修復保留無 source 的 Editor 准入；有 source 的
Editor／C／Zig 存取仍不支援，沒有擴張 wire／schema 或功能範圍。

✅ 原生面板探針改為檢查 Player 的 sRGB 輸出；實際 Shipping DX12 取樣與錯色拒絕回歸通過。
來源修復版本的 hosted Linux Development **475 通過／1 略過（共 476）**與完整 Shipping／桌面 CI
矩陣通過；略過項目為缺少選用工具相依的 `twod.portable_font_bake`，不視為該測試已驗收。
這些支援檢查不代表 VM 冷啟動已驗收。

✅ 原 Windows VM 重驗 **兩輪冷啟動／14 個案例**通過：原生軟體 DX12、真實 Zig DLL／Cooked
內容、重開／中文路徑／損毀拒絕、面板呈現後正常關窗、配置平衡與零殘留 Player；
存檔計數跨關機保留 **0→2→4**。

✅ 同一 Host fixture 通過原生鍵盤移動、SAVE／OPEN、launcher 正常退出與獨立程序讀檔；
23 份既有存檔與兩個快照皆未改變。VM 原始設定與正常關機已核對，未安裝系統 Vulkan loader。

獨立乾淨實體主機是另一個尚待完成的 gate；此支援交付不關閉 M7，
**9/11（82%）、P0 6/8** 不變。M6 與 SP／SDK 工作不變。
見[確切命令、封裝／來源雜湊與驗收邊界](../../Engine/TwoD/evidence/Windows-M7-Shipping-VM-2026-10-28/acceptance.md)。

**2026-10-31 更新：** ✅ Shipping 建置版本 `67db45d2`、完整 app-local 相依 inventory、
三個實際 Shipping consumer 測試與開發機原生 DX12 面板檢查通過。
✅ 新封裝在既有乾淨 Windows 快照的完整隔離副本通過**兩輪冷啟動／14 個案例**，
存檔 **0→2→4**、配置平衡、零殘留 Player 與正常關機皆通過。
✅ 同一 Host fixture 通過 launcher 互動、SAVE／OPEN 與獨立程序讀檔；隔離 VM 正常關機，
兩台原 VM 的保存狀態與原始快照均保留。先前 Hypervisor／Guest Control／CIM 失敗紀錄不變。
上述 2026-10-28 原 VM 通過只適用當時的舊封裝。
乾淨 Windows 實機仍為 **NOT RUN**；M7 與 **9/11（82%）、P0 6/8** 不變。
見[新封裝與保留失敗證據](../../Engine/TwoD/evidence/Windows-M7-Shipping-VM-2026-10-31/acceptance.md)。

## 3. 依賴與施工順序

1. 盤點 Runtime、Renderer、資產／Cook、查詢、Editor 與公共 C ABI；新增模組／API 前
   記錄可重用 Contract、缺口及平台證據。
2. 定義 M0／M2 Sprite／Atlas 資料，再完成渲染、匯入／Cook 與 M1 動畫。
   完整製作工具就緒前可用合成 fixture 驗證 Runtime。
3. 完成 M3 查詢與 M4 生命週期／更新整合，不另建 World、Scheduler、Asset Manager 或複製 3D Physics 服務。
4. 將 M5 批次／剔除接入 M0／M2／M4，及早量測；渲染／查詢／更新整合後才驗收 M6。
5. 依其他已驗收 P0 能力完成 M7 Cooked Windows 打包。
6. 沿用 Editor shell、資產及場景 Transaction 完成 M8／M9；地圖流程確定後評估 M10。
   Editor 里程碑驗收維持獨立。

## 4. 整合邊界

- Renderer 擷取 Sprite 資料並管理批次／排序；RHI 保留後端中立資源／命令，不另建私有 UI／VFX 場景渲染分支。
- Runtime 管理 Component 狀態、固定步進及識別；Atlas／Clip 沿用既有匯入／Cook、穩定引用、世代與退役釋放規則。
- 查詢回傳通用重疊／命中資料，由應用解釋；完整 2D 剛體已由可選 Box2D 模組實作；目前驗收見[進階整合交付](Advanced_Sprite_Plan.md)。
- Editor 管理製作 Metadata／Transaction；Shipping 不得依賴其 UI 或工具。
- 後續公共 C++／C ABI、序列化與 Optional Module 變更須審查 Contract；模組相依登錄
  `Config/Modules/modules.json` 並提供 Feature Option。TwoD 以 Feature 控制，依賴 Runtime／Presentation；
  Editor 條件式依賴 TwoD。公共 C++ 新增需重建 Consumer；原 V3 C／Zig 前綴保留，新增可選 2D 擴充。

## 5. 效能與平台證據

M6 最低規格驗收目標為 30 FPS。驗收前，先固定最低 CPU／GPU／RAM、Windows 版本、後端／Driver、解析度、建置與
Frame Pacing；固定可見／更新／碰撞物件數、Atlas／材質數、Sprite 像素覆蓋／重疊、動畫頻率、
VFX／UI 負載與載入變動量。產品最低硬體／負載預算仍為 **TBD**；下方各次同機 fixture 計畫
另行固定其負載與資源門檻。物件數本身不是效能保證。

使用可重現合成物件、動畫、移動查詢形狀、VFX 與 UI，不需遊戲機制。
涵蓋基線、大量物件、透明重疊及配置／載入尖峰；保留暖機／測試時間、平均／p95／p99／
最大幀時間、可取得時的獨立 CPU／GPU 區間、記憶體峰值與遺失樣本。
30 FPS 對應約 33.33 ms 幀預算，先定義允許尖峰再驗收；軟體光柵器只作正確性證據。

2026-10-18 依使用者要求將 M6 必要目標由 60 FPS 調整為 30 FPS。既有 60 FPS／16.67 ms
Screening 紀錄保留其原先預算與判定；此次目標調整本身不代表最低規格實體 PC 驗收通過。

### M6 目前開發機負載修訂（2026-10-19）

依使用者要求，目前開發機必要整合驗收負載改為 **5,000 個一般物件**。
10,000 個物件保留為額外壓力測試；僅在該負載發生的幀時間超標，不單獨阻擋 5,000 物件 gate。
原始結果與尚未解決的正確性、資源或提交／呈現問題均保留；降低目標不表示這些問題已修復。

| 一般物件數 | 用途 | 驗收角色 |
| --- | --- | --- |
| 1,000 | 功能短測 | 快速正確性檢查，不代表 M6 通過 |
| 5,000 | 日常整合效能與持續運行驗證 | 目前開發機 M6 必要負載 |
| 10,000 | 額外壓力與退步比較 | 保留每次結果，不作為必要效能負載 |

目前測試機為 AMD FX-6100、16 GiB RAM、GTX 960 2 GiB、Windows 10 x64 build 19045。
原生 DX12／Vulkan 分開驗證，使用 Monolithic Shipping、640x480 與 VSync；量測前固定精確
Driver、建置與執行檔身分。此為本機 fixture 目標，不宣稱所有正式遊戲的通用最低規格。

每幀仍須完整更新全部 5,000 個物件、計算 Transform 並加入查詢索引，保留移動查詢、動畫、
擷取／剔除／排序、物件池／Atlas／Codec 重載及載入配置工作。額外 256 個透明 VFX、兩個
Sprite Atlas 批次與 120 個實際 GameplayUi Quad／Command 不變；混合及稀疏階段均保留，
不得跳過更新或替換成純渲染測試。

完整／cycle 與各階段 p95／p99 仍須 ≤ 1000/30 ms，最大值 ≤ 2000/30 ms。計畫維持每後端
兩輪各四個暖機幀加 600 個量測幀、每 300 幀重載；再於 1,200 個暖機幀後測量至少 1,800 秒，
每 600 幀重載。沿用[固定計畫](../../Engine/TwoD/evidence/Windows-M6-IntegratedSoak-2026-10-18/plan.json)
的資源取樣峰值／成長門檻、正確性 oracle、完整逐幀／已完成 GPU 樣本核對及釋放檢查。

**5,000 物件實體整合驗收：NOT RUN。** ✅ 雲端 Benchmark／runner 現可明確指定
`--objects 5000`，另保留 1,000 功能短測及預設 10,000 壓測。每個所選物件仍完整更新及查詢，
UI／VFX／重載與原有預算不變；原始六案例保留全部正確性與效能結果，僅所選負載以內案例
參與必要效能判定。雲端可驗證負載及報告契約，實體 PC／30 分鐘 gate 仍待執行。既有 5,000 物件單一案例
篩檢或 10,000 物件整合／長測，不能替代新的整合證據。所有歷史判定保留其原始負載與預算。
只有修訂後全部必要檢查取得通過證據，才將 M6 標記 `✅` 並關閉驗收任務；在此之前
M6 維持 NOT ACCEPTED，9/11（82%）、P0 6/8 不變。

Windows DX12 為主；提供 Windows Vulkan 支援時另記錄，證據不跨後端轉用。
Linux 可驗證 Portable Contract 與 Vulkan 正確性；Windows 實體 PC／乾淨機器證據須由
對應主機提供，缺少 Gate 標為 `NOT RUN`，不可標為 `PASS`。

## 6. 狀態、延後範圍與相關文件

11 個里程碑只在本 Roadmap 等權計算；P0 依實際已驗收數另報 x/8，目前為 6/8，全部取得證據才是 8/8。
延後 Tilemap 保留在分母直到經審查修訂範圍。
完成規劃不改 V1 基礎、Editor 或聚焦 AI 規劃百分比。細部驗收保留在模組／工具文件或證據目錄；
Beads 仍是持久任務追蹤來源。

延後：多人網路、額外平台，以及超出所列 P1 流程的進階製作功能。

## 7. 雲端交付與保留證據

✅ M0／M5：Affine 正交擷取、Pivot／UV／翻轉、Tint／Alpha、穩定 Layer／Order／Y 排序、
相鄰 Atlas 批次、剔除、共用原生 DrawSprites／HUD、最近點／線性取樣、Immutable 常駐與
GPU 安全退役。`twod.native_pixels` 驗證 Linux Vulkan 實際像素，包括跨 Atlas 透明重疊、
Gutter 與 Chunk 邊界。
✅ M1／M2：可重現 PNG 矩形／Grid 切片、Canonical Pack／Import／Cook／Reimport、UUID
參照與 Codec；Loop／Switch／Pause／大步長／事件紀錄及無效發布拒絕。`twod.asset_tool`、
`twod.runtime_contracts` 與 Cooked 原生雲端驗收保留證據。
✅ M3／M4：獨立暴力比對的 Circle／AABB／Mask 查詢與精確 Point／Disc Sweep；原子重建、
世代批次建立／回收、過期／外部 Handle／重入拒絕及 Fixed-step 分割等價。混合負載實際更新、
查詢、動畫、回收與重載。
✅ M8／M9／M10：沿用 Editor World／UndoStack／ImGui Host，提供獨立 2D Document 與
Studio 頁籤、Sprite／Collider／正交預覽、Atlas／Clip 逐格事件控制及分層 Tilemap 繪製。
存檔／重開、Undo／Redo、唯讀／無效編輯拒絕、隔離 Play 及負座標 Chunk 畫面／查詢邊界
通過。完整主 Editor 里程碑驗收與 Project Lease 整合仍獨立追蹤。

M6 雲端切片：✅ CPU／GPU 時間、Load／Reload 尖峰、Process RSS、批次、AABB 覆蓋、
Sparse／Overlap 情境皆可重現。硬體／最低規格／尖峰預算仍為 TBD；軟體 Vulkan 數據不代表
實體 PC 30 FPS gate 通過。
M7 雲端切片：✅ Linux Monolithic Shipping 已用 Cooked Hash、Core 非同步載入、損毀拒絕
及不依賴 Editor／Development Engine Library 的獨立封裝驗證。第 10 節記錄 Windows VM
相依／CPU 部分驗證；原生 DX12 失敗、Vulkan 不可用。鍵鼠／手把、UI／文字、實際音效、
存檔／重開、顯示／DPI 及完整產品關閉仍未驗證。**M7 尚未通過（NOT ACCEPTED）**；
CI 的 Windows 編譯不等於這項驗收。

保留的 [Linux 驗收紀錄](../../Engine/TwoD/evidence/Linux-2026-10-14/acceptance.md) 包含
指令、平台範圍、擷取圖與負載 CSV。參閱 [模組 Contract](../../Engine/TwoD/README.md) 與
[工具](../../Tools/TwoD/README.md)。產生的報告位於 `build/<preset>/artifacts/`。
上述已驗收雲端基線已完成；其餘產品／裝置整合切片與獨立實體目標主機 Gate 仍由 Beads 追蹤。

## 8. Zig 引擎控制擴充（2026-10-14）

✅ C ABI 以附加欄位、能力／大小／版本檢查，讓 Zig 控制 Sprite／Collider／正交相機、
Clip 播放／暫停／推進與有序事件緩衝、快照式重疊／掃掠查詢、Tilemap 繪製／區塊狀態，
以及具世代識別的原子池化批次。Runtime 不依賴 TwoD；未啟用的 Host 不宣告此能力，
既有 V3 Consumer 保留原前綴。
✅ 實際 Zig 0.14 Consumer 透過靜態／動態模組控制既有 World 與 2D 擷取，Reload 遷移
ID／Handle 而不重複建立內容；C／C++／Zig 布局及橋接負面契約通過。Linux／Xvfb／Vulkan
輸入驗收呈現 600 幀，確認標準化 D 鍵經 Zig 移動實體。見
[使用範例](../../Gameplay/Zig/README.md)與[契約](../../Engine/TwoD/README.md)。

本項補上應用 Gameplay 使用的引擎介面，遊戲規則仍不列入；不提高既有 9/11 里程碑
計數，也不代表 M6／M7 實體 Windows 驗收。主 Editor 專案／Play 掛接與正式遊戲內容
屬於另外的整合工作。

✅ 可選 Editor 現提供擁有式 `TwoDPlayContext` 前置項：隔離文件 World／Sprite／碰撞資料、
凍結 Atlas／Clip、複製 Tilemap／區塊，並以新的有限物件池包住標準 2D Bridge。
實際模組 Callback、32 次 Session 生命週期、擁有式繪圖資料與來源／History 保全已有驗證；
Linux 原生像素區分相同 Atlas UUID 下的凍結紅、動畫及保留綠、新 Session 藍。
主專案／Cooked 資產准入與主 host API 掛接見下段；整合 Game 預覽／Reload 仍待完成，里程碑數不變。
[證據](../../Tools/Build/evidence/EditorEDM3-TwoDPlayContext-Linux-2026-10-15.md)。


✅ `TwoDPlayAssets` 現可從明確 Runtime 資產世代凍結有限的 Cooked Atlas／Clip 相依閉包，
驗證相依與 Frame Region，並於替換、世代回收及 Store 銷毀後保留擁有式資料。
成功／失敗皆平衡暫時 Pin 與 Resident 引用。這是整合前置項，不代表專案／來源准入，
也未接上主 Editor Play／Game 預覽；相關整合仍待完成，里程碑計數不變。
[證據](../../Tools/Build/evidence/EditorEDM3-TwoDPlayAssets-Linux-2026-10-15.md)。

✅ 可選專案索引與同步／背景重新匯入現可保留不可變 Atlas／Clip 型別資料；初始內嵌
UUID、既有 Sidecar、容量上限與原子 Clip 相依更新，於無效、過期或取消的發布中保留
原模型及歷史。這是專案資產前置項；主 host API 掛接見下段，有界 Game 預覽見下段，無縫 Reload 仍待完成。
限定專案的 Cook／凍結准入由下述擷取擁有者提供，里程碑計數不變。[證據](../../Tools/Build/evidence/EditorEDM1-TypedTwoDContent-Linux-2026-10-16.md)。

✅ `ProjectTwoDPlayAssets` 可對目前專案選定的 Atlas／Clip 依賴閉包進行 cook 並凍結，
檢查專案 UUID／根目錄、Content 世代／修訂、寫入權限／復原狀態，以及精確來源／sidecar
與依賴的一致性。擁有式觀察值在啟動前重新驗證；專案銷毀後仍可保留凍結資料。
主 Editor host API 掛接見下段；有界 Game 預覽見下段；無縫 reload 仍未完成，ED／2D 里程碑計數不變。
參見[擷取契約](../../Engine/Editor/README.md#project-scoped-cooked-2d-play-capture)與
[驗證紀錄](../../Tools/Build/evidence/EditorEDM3-ProjectTwoDPlayAssets-Linux-2026-10-16.md)。

✅ 主 Editor 的 Play 啟動流程已擷取並重新驗證專案 Atlas／Clip Content，將選用的 2D gameplay
服務掛到實際複製的 World 與所選作用中場景。全新的 Sprite／碰撞中繼資料及有界 instance pool
保留到模組 Stop／Destroy 結束；一般子樹 despawn 會清理每個被刪除的 ID。32 輪 CPU clone
生命週期涵蓋完整模組替換、失敗載入清理及既有 3D host。有界 Game View 2D 繪製見下段；作者端 Sprite
持久化、Tilemap 掛接、無縫 hot reload 與實體驗收仍未完成，ED／2D 里程碑計數不變。
[契約](../../Apps/Editor/README.md#optional-2d-services-in-project-play)。
[證據](../../Tools/Build/evidence/EditorEDM3-MainPlayTwoDServices-Linux-2026-10-16.md)。

✅ 主 Game 面板現可明確選擇 3D／2D，從實際 Play clone、凍結的多 Atlas 與 pool 繪製有界
原生 2D 預覽。標準排序、4096 筆輸入准入、GUI 貼圖世代／預算、DPI／裁切、Scene 並存／
重疊處理與 Stop 保全已有驗證。新 session／Play 擁有者會重設為 3D；原生圖像滿載重送可
包含字型。實際 Linux Editor 通過 32 輪原生循環，涵蓋混色像素、
Pause／Step／輸入、作者端檔案及並存 3D 來源像素不變，Vulkan 驗證錯誤為零。作者端 Sprite
持久化、Tilemap 掛接、無縫 DLL reload 與實體驗收仍未完成；ED／2D 里程碑計數不變。
[契約](../../Apps/Editor/README.md#bounded-2d-game-view)與
[證據](../../Tools/Build/evidence/EditorEDM3-GameTwoDPreview-Linux-2026-10-16.md)。


[保留的 Zig／Linux 驗收](../../Engine/TwoD/evidence/Zig-Linux-2026-10-14/acceptance.md)
記錄完整測試、首次 GUI 失敗／重跑與 Shipping 範圍。

## 9. Zig 控制 GPU Instancing（2026-10-15）

✅ `SpriteFrame::Draw` 現在以 44 bytes 的 Affine／UV／Tint 資料提交至原生
Vulkan／DX12／Metal 的 Instance-rate Vertex Pipeline，由 Vertex ID 產生六個 Quad 頂點。
沿用 Zig V1 的批次建立／讀取／更新／刪除，不改 C ABI。投影、剔除、排序及更新仍在 CPU；
CPU 三角形快照仍供 Editor 預覽及檢查。只有透明排序後相鄰且 Atlas 相容的 Sprite 才共用
Draw；背景／HUD、不可變 Atlas 世代、最近點／線性取樣與 In-flight Buffer 所有權皆保留。
無效／非 Affine Quad 或溢位 Instance 範圍在原生提交前拒絕。

✅ Linux Vulkan 像素驗證涵蓋單次 256 Instances、跨 Atlas 透明排序、HUD、UV 翻轉、
線性取樣與 Tilemap 區塊變更。實際 Zig 輸入／Reload 驗證呈現 600 幀，並檢查原生
Instanced Draw／Instance 數量／上傳 Bytes。使用方法見
[Zig 文件](../../Gameplay/Zig/README.md#gpu-instanced-2d-rendering-from-zig)、
[Presentation Contract](../../Engine/Presentation/README.md) 及
[驗收紀錄](../../Engine/TwoD/evidence/GPU-Instancing-Linux-2026-10-15/acceptance.md)。

這補齊既有 M5 的原生實例化能力，不增加 9/11、P0 6/8。Windows 實體 M6／M7 仍未驗收；
下方較舊 VM 封裝切片不驗證本次 Instancing。Compute 模擬／剔除、Indirect Draw、Script 自有 GPU Buffer 與通用
Mesh／Material Instancing 留待此 2D 切片之後實作。

## 10. Windows VirtualBox 部分驗收（2026-10-15）

✅ 凍結的 Monolithic Shipping 封裝在 Windows 10 VirtualBox guest 核對 EXE／Atlas／Clip
三個雜湊一致。明確安裝 Microsoft 簽章的 VC++ Runtime 14.51.36247.0 後，兩種配置各六組
CPU 負載、Cooked 非同步載入／Reload 與損毀 Atlas 拒絕通過。原始基線因缺少 Runtime DLL，
以 `0xC0000135` 啟動失敗。
[驗收與原始證據](../../Engine/TwoD/evidence/Windows-VirtualBox-2026-10-15/acceptance.md)
保留執行檔來源、精確指令、雜湊、退出碼與限制。

**M7 維持 PARTIAL／NOT ACCEPTED，尚未通過。** 3D 關閉時軟體 DX12 路徑在
`stress draw` 失敗；3D 開啟時 VirtualBox adapter 拒絕建立 DX12 裝置（`0x887A0004`），
程式在 `stress acquire` 失敗。Vulkan loader／ICD 未找到，受測封裝也未啟用 Vulkan。
實際輸入／手把、音效、UI／文字畫面、VM Studio 存檔／重開、顯示／DPI 與成功原生呈現
仍未驗證。凍結執行檔早於最新 Instancing 程式碼，本切片不驗證目前 main。
M6 仍待完成，進度保持 **9/11、P0 6/8（82%）**。

VM 已正常關機並恢復 3D 關閉／64 MiB VRAM，保留已安裝的 Runtime。
Beads 父任務 `nexora-j4q` 保持開啟，執行紀錄為 `nexora-j4q.4`；依使用者要求在此告一段落。

## 11. 本機 Windows 開發 PC 切片（2026-10-14–15）

✅ 實體 AMD FX-6100／GTX 960／Windows 10 主機執行完整 MSVC Development 測試、
原生 DX12 Studio 文件生命週期、600 幀 Monolithic Shipping Zig Consumer，以及隔離的
Cooked Shipping 封裝、非同步載入／雜湊／損毀拒絕。六種混合原生 Shipping 負載保留
CPU／GPU／幀時間分布與 Process 記憶體採樣。
[Windows 證據](../../Engine/TwoD/evidence/Windows-2026-10-14/acceptance.md) 記錄精確指令、
硬體／Driver、量測前固定的 Screening 預算、原始結果及 MSVC Fixture 修正。

M6 維持 **NOT ACCEPTED**：各案例皆超出量測前固定的 Screening 預算；10,000 一般／
稀疏物件的整幀 p95 為 53.68／61.00 ms，GPU p95 小於 0.8 ms。這次 Screening
沒有宣告產品最低硬體，也沒有驗證持續的完整 UI／VFX／配置負載預算。本開發 PC 執行未跑 M7 乾淨主機 gate（上方另一次 VM 切片為部分執行／尚未通過）；實際鍵鼠／手把、
可聽音效、乾淨主機 Redistributable、顯示／DPI 切換及獨立 Windows Vulkan 執行仍待驗證。
Computer Use 初始化失敗，不推定實際輸入或擷取圖驗收通過；Zig 移動使用合成方向輸入。
使用者明確限定本次完成目前主機可驗證部分。進度保持 **9/11、P0 6/8（82%）**；
Beads 父任務 `nexora-j4q` 保持開啟，本切片由 `nexora-j4q.1` 追蹤；
CPU／幀節奏 follow-up 為 `nexora-j4q.2`。

本次實體量測的凍結執行檔早於上方 GPU Instancing 更新，這些結果不驗證目前 main 的渲染效能。


## 12. 重建版本的 Windows VirtualBox M7 切片（2026-10-15–16）

✅ 從 `350c40ee` 重建 Monolithic Shipping，客體核對四個 SHA-256 一致。六組 CPU 負載
（各 48 個量測幀）、六組原生 DX12 負載（各八幀）、Cooked 非同步載入／Reload 與損毀 Atlas
拒絕皆通過。Microsoft Basic Render Driver 軟體路徑完成 120／1,800 幀 Zig GPU Instancing，
另一次客體桌面可見視窗也完成 1,800 幀。舊執行檔的 `stress draw` 失敗在這個封裝未重現，
但不推定已定位或修復其根因。使用者確認 D／W 移動及 Esc 結束正常；獨立報告記錄 353 幀、
48 個移動幀、正值 Entity X、退出碼 0 與配置平衡。本次提早結束而未 Reload，另由合成輸入測試驗證。

✅ 獨立 Monolithic Development Studio 通過合成存檔／重開與另一程序唯讀重開。使用者確認
四分頁／文字／預覽及 Add sprite → Save → Open；新雜湊由獨立重開保持一致。原版按關閉鍵退出碼
為 1，已以兩行工具修正，在原生事件泵送後重查 CloseRequested。重建後由使用者關閉，退出碼 0、
無殘留 Studio 程序且文件不變。`twod.cloud_native` 補上 Linux 原生關閉回歸，交由完整手動 CI 驗證。
這是獨立製作工具證據，不代表完整 M7 通過。

[目前封裝 VM 證據](../../Engine/TwoD/evidence/Windows-VirtualBox-Current-2026-10-16/acceptance.md)
保留精確建置、雜湊、原始結果、畫面及範圍。Guest 保留上次安裝的 VC++ Runtime，PATH 無開發工具。
M7 維持 **PARTIAL／NOT ACCEPTED**：手把、可聽平台音訊、完整產品／UI／文字／存檔／釋放與
顯示／DPI gate 仍待完成。現有 Benchmark／Zig 程式不輸出裝置音訊，Runtime AudioEngine
亦不做裝置 I/O；缺少的整合驗收流程由 `nexora-j4q.7` 追蹤。
M6 實體效能與 9/11、P0 6/8（82%）不變。

- [Roadmap 索引](../ReadMe.md)
- [V1 完整規劃書](跨平台3D_Engine_V1_完整規劃書_v1_2.md)
- [V1 AI 施工規劃](跨平台3D_Engine_V1_AI施工技術與系統規劃_v1_2.md)
- [圖形化 Editor Roadmap](Editor_Roadmap.md)
- [聚焦 Roadmap AI 施工規劃](聚焦_Roadmap_AI施工技術與系統規劃.md)
- [Renderer](../../Engine/Renderer/README.md)、[Runtime](../../Engine/Runtime/README.md)
  與 [Editor Contract](../../Engine/Editor/README.md)
- [英文版](../en/2D_Roadmap.md)

## Zig 執行期服務整合（2026-10-16）

✅ 可選 Zig 服務已串接可重綁的鍵盤／滑鼠／手把動作快照、失焦／斷線重設、指標位置／位移／滾輪、
使用自備 UTF-8 字形圖集的原生 UI packet、PCM／WAV 音樂音效控制、自訂 schema 永久存檔，以及既有
cooked Atlas／Clip 註冊。2D 模組主機接收原生事件、保留可重綁 UI 動作、呈現 UI overlay，並解析
已註冊素材；啟動測試素材不再是唯一載入途徑。ProjectPlayer 可明確載入 V3 遊戲模組以使用既有
StaticView adapter，不會宣告尚未支援的 UI／2D／content 服務。詳見
[Zig 契約](../../Gameplay/Zig/README.md#optional-zig-gameplay-services) 與
[Linux 驗收](../../Tools/Build/evidence/Zig-Gameplay-Services-Linux-2026-10-16.md)。

此功能支援遊戲作者使用 Zig，未新增戰鬥規則或正式美術。M6／M7 與 82% 能力摘要維持不變：
實體 Windows 效能、裝置音訊／手把、字型外觀、完整 2D 專案匯出與乾淨主機產品驗收仍是獨立關卡。

## Windows Gameplay 音訊前置項（2026-10-16）

`GameplayAudio` 除 ALSA／可攜 Host Sink，現另提供同步 Windows 預設裝置 waveOut Adapter。
僅連結 Runtime 的 `NexoraTwoDAudioProbe` 提交低音量測試音、關閉／重新開啟裝置，並將輸出可用性
與人工可聽驗收分開回報；可用於不含 Editor 的 Monolithic Shipping。既有 Zig Host 明確指定的
`--audio` 路徑沿用此 Adapter；模組仍需自行註冊／播放 WAV，不新增遊戲規則。

✅ Linux 完整 Gate（167 通過、三項無關 Vulkan 略過）、實際 ALSA Null／缺少裝置生命週期、
Windows 交叉編譯／連結及獨立 Monolithic Shipping 檢查已通過。
[保留證據](../../Engine/TwoD/evidence/Device-Audio-Linux-2026-10-16/acceptance.md)。Windows 原生播放／可聽音訊、手把、完整產品與顯示／DPI Gate 仍待完成；
M6／M7 與 **9/11（82%）** 不變。參閱[音訊契約](../../Engine/Runtime/GameplayAudio.md)。

## Windows 手把路由前置項（2026-10-16）

原生 Gameplay Adapter 除 Linux Raw Joystick，現另動態輪詢 Windows XInput。每個 Slot 的完整
快照沿用既有動作服務，支援重綁、失焦／斷線釋放與未改變 Packet 的恢復。互動 Zig 2D 移動／暫停
也改用同一動作服務（WASD／Space 或預設左搖桿／A），保留非互動 Fixture 的確定性。
Windows 實體手把／裝置及完整 M7 驗收仍待完成；9/11（82%）不變。

✅ Linux Development 完整 Gate 為 311/311、無略過／失敗；Shipping 與 Windows 交叉編譯通過。
[保留證據](../../Engine/TwoD/evidence/Cooked-Services-Linux-2026-10-16/acceptance.md)。
參閱[輸入契約](../../Engine/Runtime/GameplayInput.md#native-gamepad-adapter-and-evidence)。

## Cooked 服務整合驗證前置項（2026-10-16）

既有真實 Zig 2D Host 新增明確的 `--validation-package` 模式：非同步雜湊／型別／身分／相依
檢查的 Cooked Atlas／Clip、WAV 解碼／輸出、自備可讀 ASCII Fixture 字形、UI SAVE／OPEN、
動作式原生鍵盤／手把路由、跨程序位置存檔／續開、不可變 Cooked／模組 Reload，以及依序停止
Callback／音訊／Storage／Surface。可重現封裝拒絕 Editor 相依；一般使用要求獨立 Monolithic
Shipping 執行檔，Development 測試副本另行標示。

Fixture 驗證引擎服務整合，不新增遊戲規則、正式美術、通用專案匯出或主 Editor 專案 Play。
Linux 軟體 Vulkan 像素／點擊／縮放與 Null 音訊，不代表 Windows 裝置、實體可聽音訊、DPI／
字型外觀或乾淨主機通過。M6／M7 維持未驗收，**9/11（82%）** 不變。

✅ 保留證據包含 311/311 Development、獨立 Shipping、900 幀原生 UI／Sprite、
滑鼠 Save／Open、實際文字像素、縮放及損毀／缺少資料拒絕。
[驗收](../../Engine/TwoD/evidence/Cooked-Services-Linux-2026-10-16/acceptance.md)；參閱[工具契約](../../Tools/TwoD/README.md#integrated-cooked-service-validation)。

✅ Windows 音訊後續改用四個擁有式 PCM Slot，只在重用待完成 Slot 時等待，不再等待剛提交的
區塊。實際可攜佇列驗證複製生命週期、端點、背壓／逾時、不覆寫待處理資料與重設，移除 Host
迴圈明確的逐塊等待回授；實體延遲／FPS／可聽驗收仍未通過。詳見上述證據。

✅ 最終佇列整合 Gate：Linux Development 313/313、無失敗／略過；Shipping／獨立原生封裝
及嚴格 Windows 交叉編譯通過。實體 Gate 與 82% 不變。

✅ Cooked 服務原生輸入確認修正：驗收 driver 現在會先確認 CRC 正確的 SAVE 發布內容已包含
鍵盤造成的正位移，再執行 OPEN 並比對還原位置。連續五次原生驗收通過；刻意讓第一次
D press 未送達時可恢復，所有按鍵皆未送達時仍會失敗。本機啟用 Zig 的完整 gate 為
190/190、無略過。此為驗收 harness 修正，M6／M7 與 9/11（82%）不變。
CI 失敗、驗證範圍與受控實驗見上述 Cooked 服務驗收證據連結。

## 通用 Zig 專案 Player 與 Windows 交付工具（2026-10-16）

✅ `NexoraTwoDPlayer` 與原生 ProjectPlayer 的明確 2D 模式，可載入另外編譯的可信 V3 模組及
專案自己的 Atlas／Clip、WAV、字型圖集，無須固定測試場景或精靈數量。全新目錄匯出、MSVC CRT
複製、啟動器與 hash 清單支援 Shipping 交付。Windows 字型烘焙工具檢查指定真實字型與有界
UTF-8 BMP 語料；缺字會失敗。使用者目錄中的永久存檔仍由模組定義 schema，與熱更新遷移分開。

✅ 主 Editor 使用凍結專案素材，在所選 2D Game View 合成場景／物件池精靈與 gameplay UI，HUD
提交不重複繪製精靈。通過焦點／
擷取規則的動作輸入、原生音訊控制／重試與專案限定存檔保留到 Stop／Destroy；原生紋理由 host
釋放。CPU 與 Linux Vulkan 像素驗證 32 輪 Play；真正 Zig Shipping 匯出及獨立模組的重啟／損壞
測試驗證通用 Player 路徑。參見[驗收紀錄](../../Tools/Build/evidence/Zig-Project-Player-Linux-2026-10-16.md)與
[Windows 實機清單](../../Tools/TwoD/WindowsAcceptance.md)。

正式美術／字型／玩法，以及 Windows 實際聽音、實體遊戲控制器、焦點／DPI、乾淨電腦啟動與最低
硬體驗收，仍需真正專案與目標機。作者端 Sprite 持久化、Editor Tilemap 掛接、無縫 reload
仍未完成。M6／M7 與 **9/11（82%）** 不變；hosted MSVC CI 與軟體 Vulkan 不算實體產品驗收。

## 本機 MSVC Player 驗收切片（2026-10-17）

✅ PR #620 Player 與獨立 Zig 模組已用原生 x64 MSVC Monolithic Shipping 建置。
獨立匯出／Unicode／存檔重啟／損壞拒絕、Windows GDI 字型、實體主機三幀 DX12 面板提交與
Run.cmd 均通過。waveOut 提交 48,001 frames 並重開成功；人工聽音仍為 NOT VERIFIED。
文件已補正 Visual Studio multi-config 輸出路徑。
[驗收與原始證據](../../Engine/TwoD/evidence/Windows-MSVC-PR620-2026-10-17/acceptance.md)
保留範圍、inventory 與指令。VM 個別原生案例與最終雜湊已有觀測，但後續 Guest Control／RPC
失敗令 VM 中止，完整 VM 生命週期未驗收。實體輸入／手把、音訊裝置恢復、中文外觀／DPI、
乾淨實體 PC 與最低硬體效能仍待完成；M6／M7 維持 NOT ACCEPTED，**9/11（82%）、P0 6/8** 不變。

## Windows VM 傳輸恢復切片（2026-10-17）

✅ 驗收工具已對每個 VM 序列化操作，保留 VBoxManage 原始位元組串流，拒絕 NUL／無效 UTF-8
inventory，對全新 staging 做 flush 與雜湊檢查，並記錄真正程序退出碼。原生案例等待 desktop
level 3，再透過 InteractiveToken 工作執行；關閉前確認 fixture 像素已呈現。RAM 回收等待不降低
預留額度，清理失敗回報 unknown，不沿用前輪 poweroff。本機 12 項 Python 回歸與 2/2 CTest 通過。

✅ 完整目前狀態的恢復複本已通過**兩次冷開機、14/14 案例、存檔 visits 0–4、每輪 120 個
Zig 原生幀、零殘留 Player 與兩次正常 poweroff**。
[原始報告與範圍](../../Engine/TwoD/evidence/Windows-VM-Recovery-2026-10-17/acceptance.md)
保留舊 806-NUL inventory 與失敗嘗試。該輪結束時，原 VM 第二次開機的 Windows 登入停滯仍未解決，RAM／
磁碟維持 saved；只移除新複本重複的 RAM 狀態，沒有還原舊 snapshot 或刪除原存檔。此為凍結
`63bb5f7a` 的恢復 VM／軟體正確性切片，不是乾淨／實體 PC 驗收。實體手把／音訊／DPI、
整合產品與最低硬體門檻仍開放；**M6／M7 NOT ACCEPTED、9/11（82%）、P0 6/8** 不變。

✅ 原 VM 恢復後續（`nexora-j4q.7.7`）：使用者重開機恢復桌面後，原 UUID 已通過
**兩次冷開機、14/14 案例、visits 0–4、每輪 120 個 Zig 原生幀、零殘留 Player 與兩次正常關機**。
此為有界的恢復驗證，尚未證明先前「歡迎」停滯的根因。保留檢查、歷史 RAM 狀態限制與凍結
二進位身分見[原 VM 紀錄](../../Engine/TwoD/evidence/Windows-Original-VM-2026-10-17/acceptance.md)。
第三次唯讀冷開機確認 16 個舊存檔雜湊、兩個 snapshot UUID／目前選擇與舊 snapshot RAM 不變，並正常關機。
完整 M6／M7 與 **9/11（82%）、P0 6/8** 維持不變。

## Windows 實體開發機 M6／M7 切片（2026-10-17）

✅ 目前 Shipping Player 透過獨立公開 C ABI 中文主機 fixture，在 GTX 960 以明確指定的
DX12／Vulkan 呈現。人工確認實際聽到 probe、Music／SFX 循環、三個 bus 音量、暫停／繼續／
停止、外接喇叭接回、鍵盤／重綁、SAVE／OPEN、失焦／最小化／縮放，以及 100／150／175%
中文顯示。三輪 DX12 互動生命週期皆正常退出；重測記錄 87 次滾輪事件與四次 UI 取消。
位置與重綁狀態跨獨立 DX12／Vulkan 程序保留。原始計數與人工觀察分開保存在
[驗收紀錄](../../Engine/TwoD/evidence/Windows-Host-M6M7-2026-10-17/acceptance.md)。

本機有 PS4 USB HID，但該輪使用的 XInput 後端未讀到其輸入，實體控制器 gate 仍未驗收。
後續可使用 DUALSHOCK 或其他搖桿依上方條件實測，不要求另備 XInput 裝置。標準縮放選單最高 175%，
當時 200% 與跨螢幕為 NOT RUN；依 2026-10-19 範圍修訂，200% 已移除，跨螢幕不適用於本次單螢幕驗收。喇叭連線恢復未造成 waveOut 失效／重開，不能證明 USB 端點失效／
預設裝置切換恢復。UI-only fixture 與 Sprite 壓力負載、正式遊戲分開；乾淨主機、最低規格／
整合負載／長時間運行、Editor 生命週期與完整裝置 gate 在當時仍開放；目前 M6／Editor／遊戲條件依上方範圍修訂獨立追蹤，不阻擋 M7。
**M6／M7 NOT ACCEPTED、9/11（82%）、P0 6/8** 維持不變。

✅ 真實 Zig Cooked 服務 fixture 另在每個後端通過兩個 120 幀原生程序：各有 34 個可見 Sprite、一次 Cooked 重載、96,000 音訊幀、存檔／續存與平衡釋放。自動 fixture 移動與音訊提交不額外代表人工手把／聽音驗收。

本機兩個硬體後端皆完成六種各 600 幀篩檢，但 12 列皆超出預先宣告的 p95／p99／最大值預算。10k 混合負載 frame p95：DX12 31.97 ms、Vulkan 30.99 ms；10k 稀疏：40.33／49.06 ms。外部程序峰值 working set 為 90.9／148.0 MB，不代表 allocator／VRAM 或最低規格驗收。功能 gate 通過與 M6 效能未驗收分開記錄。

上述負載已使用 GPU Instancing。另一組 60 幀 DX12 診斷指出 CPU 資料提取（10k 混合 p95 16.48 ms）與空間索引重建（10k 稀疏 p95 27.16 ms）的成本；純渲染基準與最佳化仍待完成。主機 fixture 另揭露 headless Linux 執行收到系統手把輸入，現將原生輪詢限於 native 模式，並加入存檔／續存零輸入斷言。Linux headless fixture 音訊於 sanitizer 下使用明確的 ALSA null 設定，與實體輸出分開。失敗證據與診斷限制見同一份驗收紀錄。

## Windows M6 30 FPS 本機重驗（2026-10-18）

✅ 依更新後的 30 FPS 目標，從 `9e3adfdd` 重建 x64 MSVC Monolithic Shipping；
FX-6100／GTX 960 實體主機以 DX12／Vulkan 各完成兩輪、每輪六種各 600 幀混合負載。
四個程序正常退出，硬體識別與原生生命週期檢查通過。量測前固定 p95／p99 ≤ 33.3333 ms、
最大值 ≤ 66.6667 ms；10k 混合與 10k 稀疏在兩個後端的兩輪皆超標。
完整 24 列、原始 CPU／GPU／幀時間、程序記憶體採樣、預先計畫與二進位雜湊見
[本次驗收證據](../../Engine/TwoD/evidence/Windows-M6-30FPS-2026-10-18/acceptance.md)。

此為目前開發機的重驗，未修改引擎或降低原混合負載。舊 60 FPS Screening 保留原判定。
最低產品規格、整合 UI／VFX、配置／VRAM、持續運行與逐幀 trace 仍待完成；
**M6 NOT ACCEPTED、9/11（82%）、P0 6/8** 不變，M7 gate 未於本輪執行。

## 共用 2D 路徑最佳化與同機重驗（2026-10-18）

✅ 共用空間索引改用連續格子參照與可重用暫存快照；Sprite 擷取使用連續 ID 驗證及輕量排序參照，
已排序輸入省下重新排序。逐幀完整重建、查詢／掃掠、透明排序、矩陣快照、擁有式幾何與無效輸入
拒絕保留；公開函式及 C／Zig ABI 不變，私有 C++ 佈局變更需重建消費端。

MSVC Development 全建置、Shipping 基準／資產工具及 20/20 本機相關回歸通過。
FX-6100／GTX 960 保持原六種混合負載與 10k 物件案例，DX12 兩輪各 6/6、6/6，
Vulkan 兩輪各 4/6、5/6 符合原 30 FPS／尖峰預算；四個程序退出碼皆為 0。
24 列的可見／剔除數、批次、覆蓋、查詢命中與採樣數和最佳化前一致，沒有降低負載或放寬門檻。
[原始證據與前後比較](../../Engine/TwoD/evidence/Windows-M6-SharedPath-2026-10-18/acceptance.md)
保留來源 patch／雜湊、CPU／GPU／幀時間與記憶體。完整 Linux／原生像素 gate 另由最終手動 CI 驗證。

這是共用引擎改善與目前開發機篩檢；未完成最低產品規格、整合 UI／VFX、配置／VRAM、
逐幀 trace 與持續運行驗收。**M6 NOT ACCEPTED、9/11（82%）、P0 6/8** 不變。

## Vulkan FIFO 節奏與同機重驗（2026-10-18）

✅ 共用 Vulkan surface 現於 FIFO 影像真正可用後才開始 CPU frame work，使用一個可重用 fence
及每張影像各自持有的呈現 semaphore。Immediate 仍採非同步取得；兩／三個 upload slot 依
descriptor 配置，與影像同步資源分開。Native regression 涵蓋首次 SUBOPTIMAL 恢復、部分配置
失敗清理、零尺寸、資源 drain 及放棄中的 frame。預設影像數、VSync、解析度、benchmark 原始碼
及全部 10,000 物件的更新／查詢／擷取／重載工作均未減少。

FX-6100／GTX 960 實機篩檢通過 **23/24**：Vulkan 兩輪皆為 6/6；每組四個暖身幀
加 600 個量測幀，640x480，沿用 p95／p99 <= 1000/30 ms、最大值 <= 2000/30 ms 門檻。
全部資料列的可見／剔除數、batch、覆蓋率、查詢命中及 GPU sample 與前輪相同。
本機 MSVC Development 完整建置與 Shipping 建置通過；相關測試 31/31，無略過。
[證據](../../Engine/TwoD/evidence/Windows-M6-VulkanPacing-2026-10-18/acceptance.md) 保留完整結果、執行檔／來源雜湊、process memory，以及獨立逐幀／render-only 診斷。
完整 Linux／native pixel 與其他 hosted gate 由最終手動 CI 記錄。

DX12 為 6/6、5/6。第二輪 10k sparse 的 p99 為 21.55 ms，但最大值 72.36 ms，超過原訂
66.67 ms 尖峰上限。此失敗完整保留並持續追蹤；Vulkan 原三組 p99 超標已由本輪篩檢消除。
不宣稱全部 backend 已通過驗收。

本次驗收範圍為目前開發機篩檢；產品最低規格、整合 UI／VFX、allocator／VRAM 及長時間驗收
仍待完成。**M6 NOT ACCEPTED；9/11（82%）、P0 6/8 不變。**

## DX12 VSync admission 與同幀篩檢（2026-10-18）

✅ 共用 DX12 VSync 現以一個 DXGI frame-latency handle 控制 CPU frame work 的開始，
佇列上限與既有二／三個 frame slot 一致。獨立 GPU fence 繼續保護 upload、allocator 與
retirement。Immediate、影像數、縮放／恢復、零尺寸與釋放均有涵蓋。單一排隊幀試驗使
10k p99 退步，因此不採用；失敗的兩輪仍保留於證據。最終策略保留 CPU／GPU 平行處理。

✅ Benchmark 可選 `--frame-trace` 緩衝每幀 CPU／完整區間與八個連續分段，明確標記
暖機幀，幀內不寫檔。額外時鐘成本納入量測；原動畫、移動、完整 query rebuild／sweep、
extraction／排序、instanced draw 與中途 pool／Atlas reload 工作全部保留。聚合 CSV schema
及區間邊界不變。Portable regression 由同一批幀重算 p95／p99／max，並檢查輸出失敗。

實體 FX-6100／GTX 960 篩檢通過 **24/24**：DX12 與 Vulkan 兩輪均各 6/6，維持原
640x480 VSync、600 個量測幀＋四個暖機幀、p95／p99 <= 1000/30 ms、最大值 <= 2000/30 ms。
物件計數、覆蓋率、query、GPU 樣本與原生裝置身分全部符合前次篩檢。本機 MSVC Development
完整建置與正式 Shipping 建置通過；相關 CTest 33/33、無 skip。
[證據](../../Engine/TwoD/evidence/Windows-M6-DX12Pacing-2026-10-18/acceptance.md) 保留所有正式幀、未採用的試驗、精確來源／執行檔身分與原失敗篩檢連結。
最終 head 的完整託管 Linux／Shipping 及其他平台 gate 記錄於
[PR #644](https://github.com/jimlee1972/Nexora/pull/644)。

前次 72.3556 ms DX12 事件未在固定診斷輪次重現，該次事件的唯一同幀原因仍未追出；
目前 Windows 原則阻擋 kernel CPU trace。本次通過不證明該歷史原因已排除。
產品最低規格、整合 UI／VFX、allocator／VRAM 與長時間驗收仍開放。
**M6 NOT ACCEPTED；9/11（82%）、P0 6/8 不變。**

## 整合 10k UI／VFX 與實體 30 分鐘長測（2026-10-18）

✅ 新增可選 benchmark 模式與固定計畫 runner，保留原六組 `Measure` 本體、全部 10,000 個 CPU
更新／查詢形狀與原 30 FPS 門檻。同一原生 pass 新增 256 個動畫透明 VFX、兩組 Sprite Atlas／
batch，以及實際 GameplayUi 面板／按鈕／文字（120 個 UI 四邊形／command）。一般／稀疏布局
交替時，反覆執行完整物件池／不可變 Atlas 回收、codec 重載及觸頁後釋放的 8 MiB 範圍配置。
此可重現 fixture 不推論即時模擬、正式美術、非同步磁碟 I/O 或實體輸入驗收。

✅ 兩個硬體後端皆在 1,200 幀暖機後完成 1,800 秒測量，沒有遺失幀／已完成 GPU 樣本，正常釋放。
正式流程保留 210,785 個原始幀與精確來源／執行檔身分。原負載的非計時輸出與前次篩檢一致；
本機 Development／Shipping 建置及相關 34/34 測試通過，無略過。

嚴格效能仍為 **NOT ACCEPTED**：原篩檢 23/24（DX12 11/12、Vulkan 12/12）、整合短測 3/4、
長測 1/2。DX12 長測共 95,701 個測量幀，cycle p99／最大值 28.4662／62.8658 ms。Vulkan 共
95,772 幀，p99 27.7955 ms，但最大值 **134.9232 ms** 超出原 66.6667 ms 門檻。DX12 原混合
10k 第一輪 p99 為 39.3942 ms；Vulkan 整合第二輪 p95／p99 為 33.5469／49.2560 ms。
保留全部失敗列、測量區間冷幀與尖峰。

Vulkan 第 24,415 幀 CPU 14.9771 ms、Draw 5.6583 ms、EndFrame **113.6250 ms**，當幀沒有
重載或資源取樣。對應提交 24,416 的 GPU 區間為 **0.448736 ms**，於兩幀後觀測到。此資料縮小
到提交／呈現邊界，尚不能識別個別 API 或 OS／Driver 原因。`nexora-j4q.2.6` 追蹤原生 API／
執行緒週期／排程關聯；歷史 DX12 72.3556 ms 原因仍由 `nexora-j4q.2.4` 獨立追查。

✅ 六組整合資源篩檢皆符合固定取樣峰值／成長門檻。兩次長測皆維持兩次原生 buffer 配置、
161 次平衡的範圍配置／釋放，且沒有拒絕貼圖。DX12 private memory 前後五分鐘中位數成長
0.3984 MiB，Vulkan 為 -0.0078 MiB；兩後端 local GPU usage 中位數成長皆為零。幀後 RSS／
commit／WDDM 預算用量及明確載入配置，不代表全引擎 allocator 統計或實體 VRAM residency。

[完整計畫、結果、失敗幀與壓縮原始證據](../../Engine/TwoD/evidence/Windows-M6-IntegratedSoak-2026-10-18/acceptance.md)。
[工具契約](../../Tools/TwoD/README.md#integrated-10k-load-and-sustained-native-validation)。
本次補充前一輪成功的 24/24 紀錄，保留該次歷史判定。**M6 NOT ACCEPTED；9/11（82%）、
P0 6/8 不變。** 產品最低規格與完整 allocator／正式負載／裝置／乾淨主機 gate 仍開放。
依使用者明確要求，驗收工具與保留證據已於 [PR #646](https://github.com/jimlee1972/Nexora/pull/646) 合併；
此舉不代表 M6 通過，也不改寫任何失敗結果。上方修訂後的 5,000 物件 gate 仍為 NOT RUN。

## ALSA 配置生命週期修復（2026-10-20）

✅ `GameplayAudio` 現以自有 ALSA 配置樹／更新紀錄開啟 Linux 輸出，於關閉 PCM 後、卸載
函式庫前釋放兩者，包含開啟失敗路徑。保留系統／使用者／`ALSA_CONFIG_PATH` 選擇，
不替換或釋放其他用戶端的全域配置。實際 Adapter 回歸矩陣涵蓋 Null、缺少裝置、格式錯誤、
配置檔不存在及系統配置，每個程序開啟 65 次，分別單獨執行及與持有 PCM／全域配置參考的
外部用戶端共存；另一個 Nexora 音訊物件亦保持可用。本機 ASan／UBSan／LSan 十組案例
（650 次開啟）全部通過，未加入 suppression；舊實作的洩漏與外部參考失敗見
[保留證據](../../Engine/Runtime/evidence/ALSA-Lifetime-Linux-2026-10-20/acceptance.md)。
Hosted sanitizer CI 保留同一矩陣的 stdout／stderr。靜音／Null 輸出不增加實體可聽音訊或
裝置復原驗收。M6／M7 與 9/11（82%）維持不變。

## SP-01 獨立 Player 顯示整合（2026-10-23）

✅ 可攜實作與回歸檢查：252 項通過、16 項原生前提不足而跳過、0 失敗；Monolithic Shipping consumer 通過。

獨立 2D Player 已加入可選專案視窗設定、尾端擴充且獨立協商的 C／Zig 顯示 table、
每幀一致的像素／logical／DPI 快照、原生視窗模式請求、遊戲指定畫框比例、安全畫框
投影／裁切，以及正確 DPI 的 UI／輸入。舊 services consumer 與專案描述檔保留原有
前綴／預設值。世界鏡頭跨度、HUD 排版與 UI 縮放仍由遊戲決定；本次未接入 Editor Play。

參見[顯示契約](../../Engine/TwoD/GameplayDisplay.md)、
[Linux 證據](../../Tools/Build/evidence/SP01-GameplayDisplay-Linux-2026-10-23.md)與
[Windows 操作程序](../../Tools/TwoD/WindowsDisplayAcceptance.md)。
Windows 實機 DPI／點擊／模式驗收維持 NOT RUN／NOT ACCEPTED；2D M6／M7 與既有里程碑
完成數不變，可攜實作檢查不等同於通過上述驗收。

✅ X11 原生關閉回歸：Xvfb 驗證事件處理前已銷毀視窗的查詢與清理；修正前 DSO 在同一探針失敗。

## SP-02 圖像 UI 與 Zig 組合（2026-10-23）

✅ 已實作圖像／9-slice UI、獨立互動判定、字形 metrics、可回收字型 handle 及快照生命週期
貼圖回收，透過獨立協商的 C／Zig table 提供。原版與 SP-01 services 前綴維持相容。Zig
診斷畫面涵蓋 HUD 槽位、選卡、整備、換行字幕與設定，宿主不承載遊戲規則。

可攜式 NXFONT1 工具嚴格盤點輸入全文字元、來源／字型 hash 與圖集預算。企劃文件覆蓋
不等於最終台詞驗收，診斷圖示不算正式美術。見 [UI 契約](../../Engine/TwoD/GameplayUiDraw.md)
與[雲端證據](../../Tools/Build/evidence/SP02-ImageUi-Cloud-2026-10-23.md)。正式美術、Windows
字型／輸入、實體手把及既有里程碑驗收仍保持未完成。

## SP-03 延後素材載入與常駐生命週期（2026-10-23）

✅ 已實作有界目錄 IO、C／Zig 複製請求狀態、明確資產移除、依相依順序卸載及快照感知的原生貼圖回收。
原版／SP-01／SP-02 services 前綴與舊專案預載預設維持相容。容量可明確設定，不是無條件提高 64 MiB；
轉場、遊戲規則與事件政策仍由 Zig 控制。

可攜驗證涵蓋五張同時常駐的 2048² 圖集（超過 80 MiB）、八輪卸載／重載、舊版本預算背壓及實際程序
RSS／working-set 觀測。獨立 Zig 模組從超過 80 MiB 的封裝啟動，驗證 15 次轉場、1,800 個 pooled instances、
30 個 Animator 事件及毀損檔案拒絕。原生像素測試檢查 2048² GPU 新版本與保留畫面的回收；平台實際執行
證據須與僅編譯區分。見[契約](../../Engine/TwoD/GameplayAssets.md)及
[雲端證據](../../Tools/Build/evidence/SP03-AssetResidency-Cloud-2026-10-23.md)。

正式遊戲素材／全內容、完整拾取／戰鬥轉場及目標實機 RAM／VRAM／幀時間預算尚未驗收。
音訊串流／壓縮、色彩及既有 M6／M7 門檻保持原判定。

## SP-04 明確美術色彩與 2D fallback（2026-10-23）

✅ PNG 可明確選擇 sRGB 匯入，RGB 只解碼一次為既有 linear RGBA8 圖集；保留 straight alpha、
歷史預設、Atlas 格式及 services ABI。衝突 profile／ICC 在發布前拒絕，Zig 原始圖像／tint 工具
共用同一色彩契約。
✅ 原生 2D Player 明確要求 Vulkan／DX12／Metal 硬體 sRGB UI／Sprite 輸出；保留既有混合
3D 表面預設，原生像素測試只接受正確編碼灰階，不將 UNORM 當成通過。
✅ 獨立匯出的 Zig 診斷包含正俯視分層、Y 穿越、前景淡出、烘焙 glow／shadow 關閉及始終保留
的危險外框。這些是工程素材與一般 alpha 圖層，不是動態局部光、遮擋柔影或選擇性 bloom。

見[色彩／fallback 契約](../../Engine/TwoD/ColorAndFallback.md)及
[雲端證據](../../Tools/Build/evidence/SP04-ColorFallback-Cloud-2026-10-23.md)。
正式第一關美術、暗部漸層量化、透明過濾／白邊、可讀性、Windows 目標實機輸出與效能仍待驗收
（`nexora-ofe.1`）。原生測試須實際執行後才能宣稱像素通過，本機編譯不算。既有 M6／M7 gate
與其他 SP 缺口維持原判定。

## SP-05 有界本機語音播放（2026-10-23）

✅ 解碼 PCM 已有 active／live／數量預算，移除或替換後仍被聲音持有的樣本也正確計量。
可選 AudioState 服務提供用量快照與獨立 Voice bus；保留 Audio V1 及原版／SP-01／02／03
services 前綴。
✅ caller-owned Zig 對話控制器沿用 deferred 本機 blob，註冊 WAV 後播放／暫停／跳過／重播，
提供獨立語音音量／靜音與字幕 fallback。Player 的 audio capacity 與素材預算分開，完整語音包
不必啟動預載。
✅ 標準函式庫盤點工具可計算已宣告 WAV 的檔案量／時長、字幕 ID 缺漏與併發 PCM 集合；
metadata／工程語音報告不算正式配音全集完成。

✅ API-M6 已納入 AudioState 的 C／Zig 欄位順序及四個 callback 契約；變異測試拒絕移除／重排。
Zig 會記住載入中提出的暫停，在混音前套用，且重播沿用暫停直到明確恢復。

可攜驗證涵蓋真實 PCM 樣本、故障／重新配置、取消與舊前綴 canary；獨立 Zig 模組／Player
測試超過 96 MiB 離線安裝包、十二句各 87 秒工程語音、16 MiB peak PCM 及最終常駐歸零。
捕捉／null sink 與 RSS 採樣是診斷證據，不等於喇叭可聽或正式 RAM／幀時間驗收。見
[語音契約](../../Engine/Runtime/GameplayVoice.md)及
[雲端證據](../../Tools/Build/evidence/SP05-OfflineVoice-Cloud-2026-10-23.md)。

正式配音／字幕全集、完整離線安裝、最壞併發及 Windows 實機播放／拔除／恢復／長測仍由
`nexora-6d6.1` 追蹤。按句 PCM 路徑沒有實作壓縮解碼、音訊磁碟串流或 realtime mixing。
其他 SP 評估與 M6／M7 驗收維持原狀。

## SP-06 遊戲生命週期、關閉確認與震動（2026-10-23）

✅ 可選 Lifecycle V1 保留所有既有 services 前綴（含 SP-05 的 88 bytes），並檢查 C／Zig
欄位順序與每個 callback 的 API metadata。焦點／最小化／電源／斷線序號保留同批中斷，
固定更新前即可讀取；明確啟用 guard 後，Zig 可取消關閉 token，或實際保存成功後接受。
未啟用的舊模組維持原關閉行為。
✅ Windows 轉譯休眠／恢復及不被 resize 合併掉的最小化／恢復事件。XInput 有時限震動
回報能力與原生錯誤，在 owner tick 到期及失焦／最小化／休眠／關閉／Stop 時要求歸零。
DirectInput／DS4／Linux 震動仍明確不支援。
✅ 實際 Zig V3 診斷保留待選標記，在固定模擬前暫停，處理原子保存失敗重試及重新開啟暫停，
明確確認後三秒準備。可攜測試涵蓋原生輸出失敗重試、token／前綴／執行緒與實際 Storage
舊檔保留；獨立匯出 Player 驗證協商、UI 與資源所有權。

見[生命週期契約](../../Engine/Runtime/GameplayLifecycle.md)及
[雲端證據](../../Tools/Build/evidence/SP06-Lifecycle-Cloud-2026-10-23.md)。
正式遊戲卡片／交易接入及 Windows 實機焦點、最小化、拔插、休眠、震動仍待驗收
（`nexora-4j7.1`）；訊息注入不等於真實休眠或馬達感受。
本輪不代表 SP-06 正式產品驗收、M6／M7 或其餘 SP 缺口已完成。

前景恢復後的新移動輸入會保留；UI 確認仍等待中立狀態重新啟用。

### 具名遊戲執行檔接入（2026-10-24，驗證中）

選用 `NEXORA_2D_GAME_TARGET` 可由引擎的 2D Player 宿主直接建置具名遊戲執行檔。
Windows GUI 入口自行解析同資料夾的專案描述檔，不需要 shell、命令稿或子 Player 程序。
Zig V3 遊戲邏輯仍由遊戲專案擁有並獨立建置。本機 Windows 入口單元／整合測試 2/2 通過；
完整 Linux development／Shipping CI 與乾淨主機驗收仍待執行，此支援項不關閉 M7。
詳見 [Player 建置與啟動契約](../../Apps/TwoDPlayer/README.md#named-standalone-game-executable)。

### 引擎管理 Zig 腳本建置與 ABI 轉接（2026-10-24）

✅ SDK 統一管理 Zig 編譯、V3 匯出與 host 實例配置；遊戲專案只提供設定及 typed Game 腳本，
不再維護底層 build／entry，快取位於專案來源外。命令列 CMake 與未來 Editor 共用入口。
本機 Windows adapter 測試 4/4、遊戲入口及腳本測試 4/4、外部 Unicode 專案建置及來源不變檢查通過；外部遊戲 Shipping 建置封裝、兩次 600 tick 重播、180 DX12 原生幀、零參數啟動及 inventory 已於 Windows 開發主機通過；hosted Linux gate 仍待完成。Editor UI 接入、乾淨主機及產品驗收仍未完成。
詳見 [SDK 契約](../../Tools/Zig/README.md)。

[Windows 範圍證據](../../Tools/Build/evidence/Zig-Script-SDK-Windows-2026-10-24.md)。

### 預編譯 Windows 腳本 SDK

Windows x64 DX12 SDK 封裝通用 Monolithic Shipping 宿主、素材編譯器、Zig bindings／
建置入口、Python PE 相依檢查與固定版 Ninja。消費端只需 CMake／Python／Zig，
不依賴引擎來源或 MSVC／Windows SDK。候選工作流程在無引擎來源的新工作機上，
禁止讀取原生工具鏈檔案後驗證。完整 Build gate 通過後，Release 發佈同一份已測 ZIP。
參閱 [SDK 契約](../../Tools/SDK/README.md)。此開發流程不代表 M6／M7 或正式遊戲、
顯示、控制器、音訊的實機驗收完成。

✅ 可攜 PE 一般／延遲載入相依檢查與 Linux Development／Shipping 回歸已驗證；
見[佐證](../../Tools/Build/evidence/Precompiled-2D-SDK-Linux-2026-10-26.md)。
Windows 消費端／Release 與實機驗收維持獨立 gate。
## Sprite 來源幾何基礎（2026-10-28）

✅ 新增獨立版本的 `SpriteAsset` 來源格式，保存穩定 Sprite／Atlas／region 身分、未裁切畫布、
Trim 矩形、左下原點的像素 Pivot、PPU 與驗證過的 Border metadata。明確的 C++ resolver
產生 Pivot 相對四邊形並接入既有 extraction，不移動世界／Y 排序錨點。
來源幾何／Flip 可與負 World scale 組合；重打包只改 UV，不改來源身分。
既有 instance 保留原本幾何／UV 行為。

✅ PNG 網格匯入可指定原始格索引、邊界與間距。4×4 素材可只保留 12 個有效格；
稀疏選取保留 `first_id + originalCellIndex`，重排選取清單不改 canonical Atlas bytes。
`.nx2sprite` 透過既有 CLI／Importer／Cooker／generation 管線驗證與烘製，並明確宣告 Atlas 相依。

這是第一批來源幾何施工，不代表完整 Sprite 擴充完成。公開 C++ consumer 需要重建；
既有 Atlas／Clip／C/Zig 格式與 straight-alpha 色彩契約不變。
場景來源參照已由下方切片交付；動畫／pool／Editor／Player 的自動來源引用、SortingGroup、Sliced／Tiled 繪製、
遮罩、進階動畫控制與完整平台驗收仍屬後續工作。保存 Border 不代表完成九宮格繪製。
M6／M7 與既有 9／11 評估不變。

[來源幾何契約與範例](../../Engine/TwoD/SpriteAssets.md) ·
[實際 Linux 驗證與限制](../../Engine/TwoD/evidence/SpriteSource-Linux-2026-10-28.md)。

## Sprite 來源場景參照（2026-10-28）

✅ C++ Sprite 現可保存可選來源 UUID，通過場景儲存／重開與隔離 Play。
NX2S schema 3 新增明確的來源存在標記及身分；不含來源的場景保留原本 schema 2 的標準位元組。
暫存驗證會拒絕損壞來源，Restore 失敗時保留現有狀態。

✅ 來源感知的場景／一般擷取每次解析不可變來源與 Atlas 相依，套用裁切／Pivot／翻轉幾何，
保留編輯樣式與 World／Y 排序錨點。共用來源與 Atlas 只解析一次；缺少相依時記為 unavailable，
相依內容無效則拒絕整個畫面。重新打包更新下一幀 UV，已保留畫面繼續持有先前 Atlas 世代。

[契約](../../Engine/TwoD/SpriteAssets.md#source-references-in-scenes-and-extraction) ·
[Linux 驗證](../../Engine/TwoD/evidence/SpriteSourceScenes-Linux-2026-10-28.md)。
C++ 消費端須重建。來源 descriptor、模組內嵌 Player 擷取，以及 Editor 來源索引／不可變 Play
擷取已於下方交付；Inspector 來源指定、檔案 catalog、來源動畫重載及完整原生／平台驗收仍屬後續工作。本次可攜場景切片不關閉 Editor M3-08、
M6／M7，也不改變 9/11（82%）。

## HD-2D 擴充工單

[光源、柔影與選擇性 bloom 計畫](HD2D_Lighting_Plan.md)：Beads `nexora-m6m`，工程 7/7，實機 NOT_RUN；不改變既有 9/11、M6／M7 或 SP 驗收。

✅ HD2D-01：公開 effects 契約／Zig 與原子快照已驗證；原生效果與 SDK 仍待後續工單。詳見上述計畫與證據。

✅ HD2D-02 已驗收：可選 FP16 世界／emission 與 SDR／HUD 合成通過當前提交 41 項檢查及 DX12／Vulkan／Metal 原生像素。[PR #735](https://github.com/jimlee1972/Nexora/pull/735)，squash `ed0e51e4`；工程 2/7，實機 NOT_RUN。

HD2D-03 施工將平面點光源及即時物件識別樣式接入通用 Player。Vulkan 參考值／相容性測試為本地證據；三後端驗收仍待 gate，工程計分依 Beads。

HD2D-04 施工新增原生角度陰影 compute 與 52 畫面獨立 CPU 像素參考值；本地完整 Linux Development／Shipping 通過。Windows／Metal CI 及相依項目驗收待完成。[證據](../../Engine/TwoD/evidence/HD2D-04-Linux-2026-10-31.md)。

HD2D-05 施工加入配對線性 mask、有序 emission 與最多五層選擇性 bloom，包含素材／匯出／回收測試。尚未驗收；[證據](../../Engine/TwoD/evidence/HD2D-05-Linux-2026-10-31.md)。

HD2D-05 補上整條管線關閉後的回收：原繪製路徑逐槽釋放已完成的離屏資源，保護後加 HUD，重新啟用可重建。依連結保留本地／原生 gate 證據；CI 前不計驗收完成。

✅ HD2D-04 經 PR #737／`0845c078` 驗收：DX12／Metal52 畫面 CPU 參考讀回、最終提交完整 CI 與 Linux483 項測試通過。工程4/7；HD2D-05 最終 rebase CI 待驗，實機 PC NOT_RUN。

✅ HD2D-03 已由 PR #736／`40c96072` 驗收，目前提交的原生 DX12／Metal 像素與完整 CI 通過；工程 3/7。HD2D-06 本地 Zig 場景、四尺寸原生 Player、複製式 GPU 診斷及陰影圖讀回通過完整 Development／Shipping；相依／原生 CI 仍為驗收 gate。[證據](../../Engine/TwoD/evidence/HD2D-06-Linux-2026-10-31.md)。

✅ HD2D-05 經 PR #738／`a28f1001` 驗收，實際三後端53 畫面 CPU 像素與最終提交完整 CI 通過；工程5/7。HD2D-06 實際 Zig／原生計時／檢視及限定 Development 的 Mac 匯出仍需最終提交 CI。實機 PC NOT_RUN。

✅ HD2D-06 經 PR #739／`67db45d2` 驗收：41 項檢查、DX12／Vulkan／Metal 實際四尺寸 Zig 與55 畫面 CPU 像素、完整 Windows430／Linux488／Metal405 項通過。工程6/7；SDK 發布／遊戲接入與實機 PC 仍為獨立 gate。

HD2D-07 SDK 發布保留不可移動來源93a8dd51與 main Build／候選包通過證據。首輪僅在巢狀 artifact 收據定位失敗；恢復路徑保留同位元組／原生／離線／完整 CI 門檻，完成度仍6/7。詳見雙語 HD2D 計畫。


✅ HD2D-07 已驗收：不可覆寫 SDK0.2.0／來源93a8dd51、同候選位元組發布41190794168，以及遊戲 PR31／f404f59d。最終be8a5a5b 兩組 Windows 冷建置／拒絕原生工具鏈／離線／inventory／NX00／原生 F9回收／負向失敗檢查通過。Beads07 CLOSED、工程7/7；主工單與實機 HD2D-PC 保持 OPEN／NOT_RUN。SHA／來源、失敗重試與現況見雙語 HD2D 計畫。既有2D9/11／SP／M6／M7／正式遊戲／目標FPS判定不變。

## 2D authored scene 目錄接入（2026-11-03）

引擎實作新增共用 ND2D 文件解碼、World 新 ID 實例化、延後執行的 Scene V1 管理、Player 起始場景／目錄封裝與 2D Studio 場景檔選單。驗證與尚待交付的 SDK／消費端 gate 記於[場景證據](../../Engine/TwoD/evidence/AuthoredScenes-Linux-2026-11-03.md)。此配套接入不變更 M6／M7 或主 3D Editor Sprite 持久化的驗收判定。

## ✅ Gameplay Sprite source 註冊表（2026-11-12）

ED-WF-06 supporting 註冊表切片提供獨立且檢查 size 的 C 表、Zig wire／wrapper，以及持有
不可變來源的 resolver；來源／Atlas 相依閉包、拒絕保護、快照保留與 active／live 預算的
[Linux 證據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-06-SourceRegistry-Linux-2026-11-12.md)
獨立記錄。既有 Gameplay descriptor 與 Content 表不變。Content kind 3 僅在內容註冊表代表
Sprite source；Asset catalog kind 3 維持 opaque bytes。標準 Player 能力曝光、來源 descriptor
與模組內嵌 Player 擷取已於下方交付；Editor 製作及來源動畫重載仍待完成。ED-WF 驗收維持 5/9，
2D 維持 9/11（82%），M6／M7 實機及乾淨主機驗收另計。

## ✅ Gameplay Sprite 來源 API 與 Player 擷取（2026-11-12）

獨立固定 80／160 bytes 的來源 wire 與 optional C／Zig 表保留舊 64／144 bytes descriptor，
並相容所有既有 services／TwoD prefix。場景及 pool 操作保留來源身分，失敗批次以 staging
保持原子性，沿用既有 handle 擁有權。Player 提供來源註冊並擷取不可變來源／Atlas 閉包。
真正由 SDK 建置的 Zig 遊戲驗證搬移、刪除來源後的模組內嵌內容，以及幾何／Atlas 替換的
原生像素；詳見[驗收證據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-06-SourceAPI-Linux-2026-11-12.md)。
Inspector 來源指定、製作場景持久化／Build 擷取及來源動畫重載仍待完成。
ED-WF 驗收維持 5/9、Editor 0/8、2D 9/11；M6／M7 實機驗收判定不變。

✅ 獨立 [Sprite catalog 切片](../../Tools/Build/evidence/EditorWorkflow/ED-WF-06-SpriteCatalog-Linux-2026-11-12.md)
新增目錄種類 4、Player 預載／延後檔案准入，以及檢查明確 Atlas 閉包的標準來源匯出。
搬移成品的 C ABI 測試保留 opaque 種類 3 與無來源參照的消費端行為。真正的 Zig 檔案目錄
遊戲另透過已驗收的來源 API 檢查搬移後的來源 Sprite／pool 原生像素與替換。主 Editor 製作仍屬 ED-WF-07；
下方完整 ED-WF-06 驗收將流程進度提高為 5/9，圖形化 Editor 及 2D 里程碑數字不變。

## ✅ Editor Sprite 來源快照（2026-11-12）

型別化來源索引／重匯入現可保有既有 Sprite metadata，凍結的專案／cooked Play 擷取會驗證
精確 Atlas 相依閉包。主 Editor gameplay 場景／pool 實例可解析這些不可變快照；真實合成
原生像素驗證裁切／Pivot 幾何、負縮放與重匯入後的舊擁有者保留。[證據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-07-SourceSnapshots-Linux-2026-11-12.md)。
主 Scene View、已設定套件 Play／Build、來源動畫／重載與完整 Editor 驗收仍待完成。
ED-WF 維持 5/9、Editor 0/8、2D 9/11；M6／M7 實機 gate 不變。

✅ 無模組主場景消費端（`nexora-whr.7.6`）只擷取實際參照的來源／Atlas 閉包，在真正 Play
clone 擁有自有預覽。32 次真實 Editor 原生場次驗證來源像素、Pause／Step／Resume、精確
重啟遮罩及 Stop 清理，製作畫面／位元組不變；無來源 3D Play 忽略無關的不可用資產。
已設定套件 Play／Build、Scene View 及動畫／重載仍屬後續；已合併的 Inspector 指定能力已保留。
流程 **5/9**、Editor **0/8**、2D **9/11** 與實機 gate 不變。
[契約](../../Apps/Editor/README.md#module-free-main-scene-sprite-play)與
[證據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-07-ModuleFreePlay-Linux-2026-11-13.md)。

✅ 主 module Play 現可在 module Create 前凍結並綁定製作來源 UUID 參照（`nexora-whr.7.4`），
精確重查製作變動並拒絕過期／缺失／不支援綁定。legacy／製作參照／legacy 原生快照在
重匯入與來源／專案釋放後，仍保留來源／Pivot 幾何與負縮放 pool。Scene View、
已設定套件 Play／Build 及動畫／重載仍待完成；進度不變。
[契約與證據](Editor_Workflow_Delivery_Plan.md#-主-editor-module-play-的製作來源參照2026-11-13)。

✅ 2026-11-13 的主 Editor 參照模型基礎（`nexora-whr.7.3`）新增擁有來源／Atlas 的查詢，
以及完整選取 UUID 指定／清除的一次 Undo／Redo 與場景儲存／重開。精確 Content 世代／修訂
拒絕重匯入前的過期操作。本次未新增 Inspector 控件、製作繪製、主 Play 轉換、Build 匯出或
ND2D 目錄；進度數字不變。[契約與證據](Editor_Workflow_Delivery_Plan.md#-主-editor-sprite-來源參照模型2026-11-13)。

## ✅ ED-WF-06 來源 API 與 Player 驗收（2026-11-12）

真正由 SDK 建置的 Zig 檔案目錄案例現可驗證非對稱貼圖的 X／Y／雙軸 Flip、繞 Pivot 的
幾何鏡射及負縮放 pool，接著只替換 Atlas 尺寸與打包區域，保留來源身分和 handle。
Development 與嚴格 Shipping 原生擷取通過；原有內嵌／catalog 模式及 C-only 相容性案例
保持不變。[證據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-06-NativeSource-Linux-2026-11-12.md)
保留初次案例／設定失敗。完整回歸 486/486 通過，沒有失敗或跳過；全部 41 項指定版本最新 hosted 檢查通過，PR #772 已合併。
完整[驗收紀錄](../../Tools/Build/evidence/EditorWorkflow/ED-WF-06.md)整合舊消費端相容性、
不可變 cooked 閉包及 feature-OFF 建置，完成 ED-WF-06。流程驗收為 5/9（55.6%）；
Editor 0/8、2D 9/11 及實機／乾淨主機 gate 維持不變。

## ✅ 主 Editor Sprite 來源 Inspector（2026-11-13）

配套子項 `nexora-whr.7.5` 在實際主 Inspector 提供已匯入來源的選擇與清除。
完整選取共用一次 metadata Undo／Redo，並隨場景包裝存檔／重開；混合、缺失來源／Atlas
與不支援的參照分別呈現，不支援的位元組持續保留。每次操作檢查專案寫入權、停止的 Play、
焦點／復原限制、存活選取與匯入版本。選單自有有界不可變目錄、路徑與節點鍵，過期匯入
或上下文變更會取消操作；控件不執行檔案 IO，也不修改 Runtime Sprite。
實際 1×／2× 控件與 Linux X11 操作驗證批次指派、清除、精確 Undo／Redo、存檔重開及
唯讀專案位元組不變。詳見[執行證據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-07-SourceInspector-Linux-2026-11-13.md)。
模組主 Play 已由獨立的 `nexora-whr.7.4`／PR #776 交付；Scene View、已設定套件 Play、Build、來源動畫／熱重載及
完整 ED-WF-07 仍開放。工作流 **5/9**、圖形 Editor **0/8**、TwoD **9/11** 與實機驗收維持不變。

### ✅ 來源幾何資訊檢視（2026-11-14）

支援工作 `nexora-whr.7.10` 在主 Inspector 新增預設收合的唯讀來源詳細資訊，顯示來源／Atlas UUID、
原始尺寸、左上起算裁切／Atlas 區域、左下起算 Pivot、PPU、邊框及套用實體變換前的來源局部範圍。
共用幾何解析器讀取目前已匯入的不可變資料，不讀寫檔案、不修改編輯資料、不註冊 GPU 紋理。
實際 1×／2× 控制驗證指派與歷史、混合／缺失／不支援參考、重新匯入、唯讀／Play 檢視及內容移除。
Linux X11 驗證非對稱數值、實際呈現畫面、精確 Undo／Redo／儲存／重開及唯讀專案雜湊不變。
完整 Linux **511/511**、Shipping、TwoD-OFF／testing-OFF 與圖形 Monolithic gates 通過；
當時交付仍須確切提交的 hosted CI。見[執行證據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-07-SourceDetails-Linux-2026-11-14.md)。
工作流程 **5/9**、Editor **0/8**、TwoD **9/11** 不變；完整 ED-WF-07／08、正式動畫／重載與實體／
乾淨主機驗收仍開放。獨立 Clip 目錄工作由 PR #786 負責。

### ✅ 主 Editor 既有 Sprite 來源編輯（2026-11-15）

支援工作 `nexora-whr.7.12` 新增持有草稿的 Content **Edit Sprite source** 對話框與序列化
同 UUID／路徑儲存服務。原始尺寸、左上起算 Trim、左下像素 Pivot、PPU、同 Atlas 穩定區域及
合法完整畫布邊框中繼資料沿用共用驗證器。匯入／磁碟／sidecar 基準、標準普通目錄、單一硬連結
檔案、有界大小寫別名、寫入／復原、焦點、停止 Play 與忙碌狀態限制寫入；先準備正常匯入、
Undo／相依擁有者，再於同父目錄原子替換。GUI 不做檔案 IO；已儲存／拒絕／不確定結果保持區別。
Scene／Runtime 位元組、C／Zig 表格與編碼格式不變。

實際 1×／2× 控制、瞬間失焦拒絕與原生 X11 建立／指派／編輯／儲存，驗證穩定 UUID／sidecar、
相機不變下獨立舊區域／共同區域 Scene 像素、即時 Inspector、檔案移動 Undo／舊不可變擁有者、
取消與逐位元相同的唯讀重開。完整 Linux **527/527**、零失敗／略過、**1895.68 秒**，
Shipping Full、實際 TwoD-OFF／testing-OFF Editor／原生 Player、圖形 Monolithic 控制／原生 gates
通過；當時交付仍須確切提交的 hosted CI。[執行證據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-07-SourceEditing-Linux-2026-11-15.md)
保留原始失敗、未完成的檢查輪次及測試資料可攜性修正來源。工作流程 **5/9**、Editor **0/8**、
TwoD **9/11** 與完整 ED-WF-07／08 不變／仍開放；Atlas 切片、Clip 作者流程、切片繪製及
實體／乾淨主機 gates 仍獨立，保留其他擁有者的重載與即時來源／pool 發布工作。

交付前已獨立重驗與最新 main PR #793 的整合版本：完整 Linux **528/528**、零失敗／略過、
**2212.45 秒**，包含實際 configured 來源／Atlas 重匯入與來源編輯；Shipping／OFF／Monolithic
來源與 Play 模型／原生／文件 gates 均在凍結的整合來源通過。原基底 **41/41** hosted 檢查保留為
歷史；當時整合檔案樹仍須新的確切提交 hosted 檢查。保留 PR #793 發布能力；原生重載與完整父里程碑／
實體驗收仍開放。

### ✅ 主 Editor Sprite 來源建立（2026-11-14）

支援工作 `nexora-whr.7.11` 透過實際 Content 右鍵選單與擁有草稿的對話框，從已匯入 Atlas 區域
建立新的標準來源。使用者可設定原始尺寸、左上起算裁切、左下起算像素 Pivot 與 PPU；裁切尺寸
依穩定區域 ID 決定，邊框初始為零。編輯擁有者排他發布新的 UUID／檔案，只匯入該已儲存來源，
保留既有 Content 檢視與歷史。Undo 保留的名稱與大小寫別名在寫入前拒絕；重新命名／移動後已釋放
的路徑會依目前 Content 校正索引並立即匯入。範圍／版本、焦點、寫入權限／復原、停止 Play、忙碌狀態、名稱、
幾何、容量及目的地身分均限制寫入；GUI 繪製不新增檔案 IO。已建立但匯入失敗，以及發布不確定
的結果保持區別。實際 1×／2× 控制與原生 X11 建立／匯入／指派／檢視／儲存／唯讀重開通過，
產生的 UUID／metadata 正確，既有資產不變，唯讀專案所有檔案逐位元相同。
完整 Linux **516/516**、Shipping Full、實際 TwoD-OFF／testing-OFF Editor／原生 Player，
以及圖形 Monolithic 控制／原生 gates 通過；當時交付仍須確切提交的 hosted CI。
見[執行證據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-07-SourceCreation-Linux-2026-11-14.md)。
工作流程 **5/9**、Editor **0/8**、TwoD **9/11** 不變，完整 ED-WF-07／08 仍開放。
既有來源編輯、Atlas 切片、正式動畫／重載與實體驗收仍為獨立工作；保留其他擁有者的 Clip／重載任務。

## ✅ Sprite source 作者文件持久化（2026-11-13）

ED-WF-07 配套子項 `nexora-whr.7.2` 在 ND2D schema 2、TwoDDocument 歷史／重開與獨立 Play
加入自有 source 目錄，並提供 Studio 來源匯入／指派／預覽。無 source 的 schema-1 位元組與
C/Zig 表格維持相容。Player 在 gameplay 前接納內嵌相依閉包；搬移套件刪除作者來源後仍可執行。
原生像素驗證持久化 trim／Pivot 與負縮放幾何，錯誤匯出及衝突來源持續被拒絕。
參照驗證每份文件只完整檢查 Atlas 一次，再共用逐筆 source 的解析器檢查；
回歸案例同時涵蓋 4096 sources 與 1024 Atlas regions。
詳見[雲端證據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-07-AuthoredSources-Linux-2026-11-13.md)。
主 Editor 製作畫面／已設定套件 Play／Build 轉換、來源動畫／熱重載與完整 ED-WF-07 仍未完成。
工作流 **5/9**、圖形 Editor **0/8**、2D **9/11** 及 M6／M7 實機驗收維持不變。

## ✅ 主場景 Sprite 來源 Build 支援（2026-11-13）

支援工作 `nexora-whr.7.7` 擷取已存檔的來源 UUID 參照，擁有去重後的來源／Atlas 相依資料與
精確發佈基準。含來源遊戲使用 capability 3，無來源 capability 2 位元組保持相容；Runtime 不依賴
選用 TwoD 的型別編碼器。標準 Player 驗證型別相依關係，將重映射後的實際 World 變換繪成 2D 覆蓋層。
CPU 案例涵蓋過期、損壞、缺失相依資料、擁有者生命週期與 additive ID 重映射；實際 Build／SDK Zig、
刪除專案、中文路徑搬移及無參數啟動 Player 驗證完整 Sprite 色彩遮罩，底下的原生 3D 像素保持完全相同。
詳見 [Build 證據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-07-SourceBuild-Linux-2026-11-13.md)。
設定式套件 Play 預覽、Scene View、來源動畫／物件池與熱重載仍未完成；保留獨立的無模組 Play 工作。
ED-WF-07 保持開啟。工作流 **5/9**、圖形編輯器 **0/8**、TwoD **9/11** 與實體／乾淨主機驗收不變。

與已獨立交付的無模組 Play（PR #778、main `2e900aa2`）整合後，詳見
[主線整合補充證據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-07-SourceBuild-MainIntegration-Linux-2026-11-13.md)：
完整 **521/521**、零失敗／略過，實際 Development／Shipping 原生像素、Monolithic 與 2D-OFF 組建通過。
原生測試傳輸修正保留相同逾時與全部原有斷言；前輪失敗的完整測試分開保留，父項驗收與里程碑數字不變。

## ✅ 來源動畫 Clip 基礎（2026-11-13）

支援工作 `nexora-whr.8.1` 新增純來源 Clip schema 2，保留舊 Clip 的精確位元組與 C/Zig 表格。
型別匯入／cook／目錄及 Editor 快照驗證完整來源／Atlas 相依；明確 Play／Advance、保留的不可變
Clip 擁有者、ND2D 歷史與 Studio 預覽保留來源身分及樣式。實際 SDK／搬移 Player 的 Development
與 Shipping 像素涵蓋 trim／Pivot、翻轉、負縮放、第二組預載來源／Atlas，以及穩定的來源物件池 handle。
完整 Linux **523/523**、零失敗／略過，Shipping／原生、Monolithic 與 TwoD-OFF 驗證通過。
[執行證據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-08-SourceAnimation-Linux-2026-11-13.md) 分別保留前輪失敗及中斷紀錄。
來源重匯入、32 次實際 Zig 重載／失敗回復、主 Editor 設定式套件 Play 及完整 ED-WF-07／08 仍未完成；
原生 `repacked` 階段只是預載動畫影格的名稱，不代表即時重匯入。工作流 **5/9**、圖形 Editor **0/8**、
TwoD **9/11** 及實體／乾淨主機驗收維持不變。

[編譯器可攜性補充證據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-08-SourceAnimation-Portability-Linux-2026-11-13.md) 記錄修正後完整
**523/523**、零失敗／略過，以及 Development／Shipping 原生、Monolithic 與 TwoD-OFF 驗證。
GNU 15.2 前後對照重現原始 benchmark 暫存值警告，並驗證全部 17 個受影響 C++ 翻譯單元；
測試採明確且有界的整數型別處理 MSVC 警告。警告規則與原生斷言維持不變，初始 `1ec968b6`
的本機成功及 CI 失敗分開保留；完整 ED-WF-07／08 與里程碑數字不變。

`nexora-whr.8.1` 額外原生測試可攜性修正通過523/523及全部12項本機驗證；GCC15.2編譯全部309個
實際TwoD消費端命令版本，包含既有CPU／原生PlayContext測試。[最終原生版本證據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-08-SourceAnimation-NativeContext-Linux-2026-11-13.md)
保留兩份先前已提交紀錄及新增的雲端CI失敗。正式32次來源重載、設定式套件Play及完整ED-WF-07／08
仍未完成；**5/9**、**0/8**、**9/11**維持不變。

## ✅ 獨立來源重載世代基礎（2026-11-13）

支援工作 `nexora-whr.8.2.1` 暫存獨立TwoD World／中繼資料、相機／查詢、動畫時鐘／暫停／樣式、
場景請求／版本及精確物件池handle；配置、准入與重入失敗不改動正式值。實際標準SDK測試通過32次
獨立程式庫替換、128次候選拒絕、舊程式工作租約等待，以及保留錨點的來源UUID重匯入。
完整525/525、Shipping／原生回歸、Monolithic及TwoD-OFF通過；[執行證據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-08-GenerationStaging-Linux-2026-11-13.md)
保留初期失敗與中斷紀錄。這是可重用的獨立TwoD先決基礎；`nexora-whr.8.2` 的正式Player／Editor
服務與原生重載整合仍未完成，完整ED-WF-07／08、**5/9**、**0/8**、**9/11**及實體／乾淨主機驗收不變。

## ✅ 單次UI中的受柵欄保護Scene影像（2026-11-13）

支援工作 `nexora-whr.7.8.1` 提供明確的離屏LDR Scene參照，在單次UI提交內取樣；上傳前拒絕
過期／異表面參照，各視圖資源由完成柵欄保護。實際Linux Development／Shipping各通過12影格、
24次Scene繪製、48個UI命令、兩次縮放及非對稱像素／遮擋檢查；反轉UV的負向對照如預期失敗。
完整527/527、Monolithic與TwoD-OFF通過；[執行證據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-07-SceneUiComposition-Linux-2026-11-13.md)
保留初期失敗並區分本機Linux與託管平台檢查。`nexora-whr.7.8` 的正式設定封裝Editor來源Play
仍有保護且未完成；正式重載、完整ED-WF-07／08、Workflow **5/9**、Editor **0/8**、TwoD **9/11**
及實體／乾淨主機驗收維持不變。

## ✅ Editor Sprite 拒絕 Scene 標記（2026-11-14）

支援工作 `nexora-whr.7.8.1` 在既有索引 Sprite 轉譯器附加 ImGui 幾何前，拒絕所有非零 Scene
參照。同一個實際外部測試對舊函式庫失敗、套用正式檢查後通過；完整／不完整標記均拒絕，普通
提交仍有效。新一輪完整 527/527、Shipping 原生、Monolithic 五項及 TwoD-OFF 通過；
[補充證據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-07-SceneUiComposition-EditorTag-Linux-2026-11-14.md) 保留原始兩份原生證據與實際重現失敗。
這尚未實作有擁有者的 ImGui Scene 綁定或受保護的封裝來源 Play；`nexora-whr.7.8`、正式重載、
完整 ED-WF-07／08、**5/9**、**0/8**、**9/11** 及實體／乾淨主機驗收仍未完成／維持不變。

## ✅ 設定式套件 Sprite Play（2026-11-14）

支援工作 `nexora-whr.7.8` 將已交付的 Build 目錄與受柵欄保護的 Scene 影像整合進實際主 Editor。
Play 前先准入全部套件 Atlas；候選場景的重映射來源與完整 Scene／Sprite／GUI 單次提交成功後，
才發布 World 並執行初始回呼。唯讀原生驗收重複32次操作，檢查完整裁切／Pivot／鏡像遮罩及未變的
底層3D像素，再以實際 SDK Zig 驗證 Additive／Replace／返回、浮動視窗遮擋、縮放與模組 Start 前
拒絕過期來源。保留無來源的直接3D路徑及 TwoD-OFF 明確拒絕。
[契約](../../Apps/Editor/README.md#configured-packaged-sprite-play) 與
[執行紀錄](../../Tools/Build/evidence/EditorWorkflow/ED-WF-07-ConfiguredSpritePlay-Linux-2026-11-14.md)。
前述底層基礎紀錄描述各自交付範圍；設定式 Play 現由本獨立消費端完成。Scene View 製作畫面、
正式來源發布／重載與完整 ED-WF-07／08 仍未完成。Workflow **5/9**、完整圖形 Editor **0/8**、
TwoD **9/11** 及實體／乾淨主機驗收維持不變。

## ✅ 獨立 Player 嚴格重載整合（2026-11-14）

支援子項 `nexora-whr.8.2.2` 已在正式 Player 主機採用隔離 TwoD 世代，包含穩定位址的快取服務
context、唯讀存狀態階段，以及候選／退役世代的外部服務准入。聚焦的正式主機 fixture 通過32次
canonical SDK 替換與128次拒絕；Linux 原生版本在替換、回復與來源重新匯入／重打包過程中，
驗證192次有呈現識別標記的來源／物件池畫面。另一個完整原生 Player 範例行程回歸亦通過。
[所有權契約](../../Apps/TwoDPlayer/README.md#strict-generation-ownership) 區分 fixture 與完整行程範圍。
完整531/531、14本機 gates 與十組實際 GCC15 編譯命令皆通過；當時交付仍須確切提交的雲端 CI。主程式封裝 Editor／Player
來源動畫／物件池服務、專案監看及完整 ED-WF-07／08 仍開放；Workflow **5/9**、Editor **0/8**、TwoD **9/11** 不變。

[完整本機執行證據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-08-PlayerGeneration-Linux-2026-11-14.md) 保留初期失敗及完整範圍。

## ✅ 原生 Scene Sprite 來源預覽（2026-11-14）

支援項目 `nexora-whr.7.9` 在實際原生 3D Scene View，以持有已匯入來源／Atlas 的 cutout
平面顯示 Sprite。Trim／Pivot／PPU、鏡像與完整階層矩陣、來源／mesh 聯集精確邊界、透明度
選取，以及一般變形預覽／Undo／Redo 共用相同來源幾何。單一應用 Scene 紋理 owner 持有精確
不可變 Atlas，於幀之間退役被替換的原生紋理。兩個 fence 保護的 LDR 取樣視圖先於同一次
所屬 GUI 提交；保留無來源繪圖及設定式 Play 的發布保護。Scene／Game 畫布仍須不相交，浮動
輔助視窗依 GUI 順序遮擋。
[契約](../../Apps/Editor/README.md#native-scene-sprite-sources) 與
[執行證據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-07-SceneSpritePreview-Linux-2026-11-14.md)。
此功能沿用線性 PBR 取樣及 alpha cutoff0.5。部分透明混色、像素精確 2D／XY 編輯、主程式封裝來源
動畫／物件池／發布／reload 與完整 ED-WF-07/08 仍未完成。完整 Linux 510/510、Shipping、實際 TwoD-OFF／noTests 與圖形 Monolithic gates 通過；
當時交付仍須確切提交的 hosted CI。工作單
**5/9**、圖形 Editor **0/8**、TwoD **9/11** 及實體／乾淨主機驗收維持不變。

## ✅ 主遊戲明確動畫根資產擷取（2026-11-14）

支援工作 `nexora-whr.8.3.1` 在 Build 設定加入明確且不可變的 Clip 根資產、完整擁有的
Clip／來源／Atlas 擷取，以及獨立的遊戲封裝能力版本 4。沒有根資產的設定與能力版本 2／3
封裝維持既有位元組。型別驗證檢查傳統影格區域與完整來源依賴；保留的 Clip 在產生者與
原始檔移除後仍擁有影格 UUID。完整 Linux **536/536**、零失敗／略過、**2184.80 秒**、13 項本機閘門、
Development／Shipping 原生像素、Monolithic 與 TwoD-OFF 明確拒絕均通過。
[執行證據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-08-GameClipRoots-Linux-2026-11-14.md) 記錄所有權與相容性。
當時交付前仍須精確提交的最新雲端 CI。設定 Editor 來源／動畫／
物件池接合、即時發布與完整 ED-WF-07/08 仍未完成。流程 **5/9**、
Editor **0/8**、TwoD **9/11** 與實體機／乾淨主機驗收維持不變。

## ✅ 圖形化動畫根資產選取（2026-11-14）

支援子任務 `nexora-whr.8.3.2` 透過主編輯器 Build Settings 的 Animation assets 視窗明確加入／移除不可變 Clip 根資產。有界擁有式中繼資料快照與獨立虛擬清單保留失效 UUID，拒絕過期／外來／忙碌／唯讀編輯，維持既有 Build／Run／Stop 位置。實際 1x／2x 控制及原生 X11 儲存／重載／唯讀重開，接上 SceneOnly 與標準 SDK ScriptProject Build；刪除來源並搬移至 Unicode 路徑後，兩種原生模式均驗證 8192 個 Sprite 像素、獨立中央 80x80 的 3D 區域與完整排空。完整 Linux **538/538**、零失敗／跳過、**2273.16 秒**、**13 組本地關卡**、四個實際 GCC15 編譯命令、Shipping 原生、Monolithic 五項 CPU 及實際 TwoD-OFF 拒絕均通過。

[執行證據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-08-BuildClipPicker-Linux-2026-11-14.md) 保留原始失敗與精確範圍；當時交付前仍須通過確切提交的雲端 CI。設定 Editor 動畫／物件池接合、發布／熱重載與完整 ED-WF-07/08 仍未完成；流程 **5/9**、Editor **0/8**、TwoD **9/11** 及實體／乾淨主機驗收維持不變。

## ✅ 主原生 Game Player 來源服務（2026-11-14）

支援子任務 `nexora-whr.8.3.4` 在同一 Runtime World 提供主原生 Player 的 Sprite／碰撞器狀態及既有可選 2D／來源／動畫／物件池 API。候選中繼資料及原生影格先準備，成功後才發布 World；保留的樣式、動畫時鐘與全域物件池控制代碼能跨 Replace／Additive／卸載存活。缺失來源、過期對映、未完成準備及外來執行緒均拒絕。來源空白／StaticView 表與 C／Zig／套件／素材格式保持相容；不新增自動播放／時鐘、Tilemap 或可變內容註冊。

完整 Linux **540/540**、零失敗／跳過、**2671.41 秒**、**14 組本地關卡**及 **13 個實際 GNU15 編譯命令**均通過。Development／Shipping 標準 SDK 主 Build、刪除來源後搬移至 Unicode 路徑及五階段原生輸入，驗證 **65,536** 個獨立 Sprite／物件池像素、第二次穩定擷取、完全相同的中央 80x80 3D 像素、保留的物件池身分及真正 SDK 關閉。Monolithic 圖形化 Editor／Player 與七項 CPU、實際 TwoD-OFF 拒絕也通過。[執行證據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-08-MainGameServices-Linux-2026-11-14.md) 保留範圍與歷史；當時交付前仍須確切提交 CI。設定 Editor 接合、來源監看／發布、完整嚴格熱重載／32 次替換及 ED-WF-07/08 仍未完成；流程 **5/9**、Editor **0/8**、TwoD **9/11** 與實體／乾淨主機驗收維持不變。

## ✅ 主 Game／重載 bridge 整合修復（2026-11-14）

支援子任務 `nexora-whr.8.3.5` 恢復合併後的 World 指標綁定、遺失 bridge 狀態複製／分支、共用私有物件池複製、封裝 Sprite 型別驗證、無模組製作預覽及 Scene／Sprite 合成所有權，同時保留新重載掛鉤與啟動觀察。主 Game／場景服務安全拒絕單場景重載操作，維持既有 World／來源／物件池狀態；既有 bridge／世代分支及主 Editor 重載路徑仍受測試涵蓋。私有衝突選項觀察排除隱藏 sizing frame；保留的原生紀錄證實暫時座標錯誤，輸入界限與結果檢查均不變。新的製作綁定先驗證擷取的 Runtime／來源參照，再於 Create 前填入私有 Sprite 資料；Source 回呼共用世代階段限制，父 API 協商保留呼叫端支援的前綴與尾端。Windows Showcase 匯出也恢復讀取既有快照包裝；實際 PowerShell 讀取器／呼叫端回歸保留新輸入、期限與精確場景證據。

整合後完整 Linux **549/549**、零失敗／跳過、**2280.01 秒**、**15 組本地關卡**、**16 個實際 GNU15 編譯命令**及 **10 項 Monolithic CPU** 均通過。Development／Shipping 標準 SDK、刪除來源並搬移至 Unicode 路徑，各驗證 **65,536** 個獨立 Sprite／物件池像素、不變的 3D、穩定控制代碼及真正關閉；既有靜態 Shipping 動畫與實際 TwoD-OFF 拒絕也通過。[執行與整合歷史](../../Tools/Build/evidence/EditorWorkflow/ED-WF-08-MainGameIntegration-Linux-2026-11-14.md) 區分原始41項檢查成功、外部合入不同來源後的失敗，以及這次整合修復。當時交付前仍須通過確切修復提交 CI。完整主 Game 來源監看／重載及 ED-WF-07/08 仍未完成；流程 **5/9**、Editor **0/8**、TwoD **9/11** 及實體／乾淨主機驗收保持不變。

## ✅ 設定式 Editor 主 Game 來源服務（2026-11-15）

支援子任務 `nexora-whr.8.3.6` 將同一 World 的 `GameSpriteSession` 接入設定式 Editor Play。遊戲修改的來源／動畫／物件池值交由既有 Scene／Sprite 合成器繪製；已存檔的 SDK ScriptProject 與手動函式庫路徑取得受世代限制的父／來源 API。明確的擁有者分支／重新綁定參與封裝 World／Runtime 場景重載；候選修改保持私有，退役回呼在清理完畢前持有隔離的 World／資料。C／Zig 配置、編碼及模組圖保持不變。

重點驗證通過32次成功 CPU 替換、160次注入失敗，以及實際唯讀 Editor 的 SDK 編譯／載入；五個完整來源／物件池遮罩共 **5,184 像素**、穩定物件池控制代碼、獨立比對不變的 3D 與製作檔案及原生關閉均通過。完整 Linux **550/550**、零失敗／跳過、**2289.26 秒**、全部 **14 組本地關卡**、**20 個實際 GNU15 命令**、完整 Shipping 及 TwoD-OFF 均通過。Monolithic 圖形 Editor／Player、**11 項 CPU** 及相同標準 SDK 原生 Editor 驗證也通過。當時交付前須通過中繼資料／文件關卡與不變的自身確切提交 CI；見[執行紀錄](../../Tools/Build/evidence/EditorWorkflow/ED-WF-08-EditorGameServices-Linux-2026-11-15.md)。這是原生初始世代驗收，並非32次原生 Zig 替換或素材監看／重新匯入／發布完成。ED-WF-07/08 仍未完成；流程 **5/9**、圖形 Editor **0/8**、TwoD **9/11** 及實體／乾淨主機驗收維持不變。

最後合併前審查發現 host 刪除只清除資料，遺留動畫／查詢狀態。新增失敗測試重現舊 overlap／sweep 快照；改經 bridge 清理後立即使快照失效、Lifecycle 保持輸出不變，重建後無命中，物件池控制代碼／值與合成仍有效。修正後重新執行完整550項／14關卡／GNU15驗證。原始16afa135雖通過41項檢查，仍先轉草稿保留；依當時政策，合併前須取得修正提交的新 CI 並核對已處理的審查討論。

## ✅ 配置式 Editor Sprite／Atlas 重新匯入（2026-11-15）

支援子項 `nexora-whr.8.3.7` 在完整 GUI 畫面成功後，一起發布 Content 來源／Atlas 與相符的原生
貼圖登記；保留同一個 Play World、場景／實體身分、動畫時鐘、樣式與物件池控制代碼／值。
未改變的 Atlas 共用登記；過期、缺失、損壞、容量不足或原生接納失敗均保留既有持有者。
該初版固定 Clip 位元組及資產身分／型別集合；目前的 Clip／相依資產即時更新已擴充此範圍，詳見上方新交付紀錄。既有無來源／
自訂路徑及 C／Zig、格式、模組圖維持相容，C++ 消費端須重新建置。

修正測試後的完整 Linux **551/551**、零失敗／略過、**2717.30 秒**通過。未變更的實作
保留 `8448806d` 的 **14 項本機關卡**基準，包含完整 Shipping、TwoD-OFF、Monolithic
圖形 Editor／Player 及兩項原生 Editor 案例。**重新建置的 11 項 Monolithic CPU 測試**與
**21 組 GNU 15 編譯／19 個編譯單元**通過，來源範圍分別記錄於下方。真實 Reimport 驗證
**32 輪／70 次發布**、**31,104** 個獨立來源／物件池像素，加上五段場景／動畫流程
（**5,184** 像素）、未改變的3D／作者資料、穩定控制代碼／半幀時鐘、更新後的標準 SDK Build
與保存重開。Development／Shipping SDK Player 各驗證刪除來源後 Unicode 搬移的 **65,536** 像素。
[執行證據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-08-EditorSourceReimport-Linux-2026-11-15.md)
保留原始測試觀測失敗與最終來源的重跑關卡；當時交付前仍須通過同一提交的雲端 CI。主 Editor
實際32 次 SDK Zig 替換仍保留於8.3.8；聯合 ED-WF-07/08、Workflow **5/9**、圖形 Editor **0/8**、
TwoD **9/11** 及實體／乾淨主機關卡均不變。

Windows MSVC 揭露兩個測試檔中的四處隱式數值轉換。第一次修正的完整 Linux 551 項
於 2680.03 秒通過後，才發現 CLI 的同類警告。兩檔均保持原有判定條件；最終完整
551 項、實際 GNU 15 編譯及重新建置的 Monolithic 11 項通過。全部引擎／原生實作
與 17 個實作／建置／測試檔中的 15 個，維持 `8448806d` 的 14 項關卡基準。
機器紀錄分開標示來源範圍；當時仍待最終提交的新 CI 結果。


## ✅ 設定式 Editor 原生 SDK 原始碼重載（2026-11-15）

支援工作 `nexora-whr.8.3.8` 在舊程式碼退役前，加入完整候選綁定與畫面准入。
實體與隱藏 pool 參照都必須能解析；含來源的已儲存 SDK 替換，必須先成功提交所屬
Scene／Sprite／GUI frame，才能發布 World／模組。最後一刻的 scope／artifact 檢查、
原生準備失敗與例外都保留舊世代。冷啟動／無來源路徑維持原有 dispatch 邊界；
排隊場景操作與來源重新匯入維持既有 owner，沿用同一 Runtime World、場景／來源 API 與 codec。

新的真實 SDK fixture 明確編碼 80 bytes 純量狀態，重新取得暫態服務表，確認發布後第一個
Update，並透過正常 watcher／compiler 處理已儲存編輯。驗證獨立來源／pool 與 3D 像素、
場景／實體／pool 識別、半格動畫時鐘、編譯／準備／還原／reloaded／綁定／Capture 回滾、
真正退役 Linux image finalizer、過期結果與 Stop 取消。CPU regression 先重現無法解析的
實體／隱藏 pool 被准入並執行舊清理，再檢查拒絕與原生失敗時的狀態保留。
整合後完整 Linux **554/554**、零失敗／略過、**4678.26 秒**，全部 **14 項本機 gate**、
**21 組實際 GNU15 編譯／19 個 translation unit**、完整 Shipping SDK Player 及真正 TwoD-OFF
拒絕驗證通過。Monolithic graphical Editor／Player、**11 項 CPU** 及三項真正原生 Editor 案例
全部通過，包含 **33 次真正 SDK 替換**、七種失敗拒絕、五個場景／動畫階段、真正 image
finalizer、過期結果與 Stop 取消。來源重新匯入維持獨立 **32 輪／70 次發布** 證據。
Stop driver 順序失敗與早期基底結果分開保留；修正並整合 PR794 後已重跑完整 gate。
詳見 [執行紀錄](../../Tools/Build/evidence/EditorWorkflow/ED-WF-08-EditorNativeReload-Linux-2026-11-15.md)。
當時交付前仍須通過同一不可變 own-head CI 與來源／review guard。
聯合 ED-WF-07/08、Workflow **5/9**、graphical Editor **0/8**、TwoD **9/11** 及實機／
clean-host 驗收維持未完成／不變；獨立持有的 standalone reload 工作不受影響。

## ✅ 主編輯器 Atlas 切片與 Clip 編輯（2026-11-16）

主 Content 已支援 Atlas Grid／個別矩形與 Clip 幀、時間、事件、loop、來源、順序編輯，
使用 owning 草稿、獨立草稿 Undo／Redo 與 immutable 預覽。保留 identity 的 typed 發布檢查
目前基線、Ready 相依閉包及 writer／idle／stopped Play，維持 Scene／Runtime 不變。
實際1x／2x UI 與原生編輯／儲存／唯讀重開／Build／刪除來源後搬移 Player 流程均通過。
Modular 與 Monolithic 各完成33次 canonical SDK 真實替換、7次失敗拒絕，以及32回合／70次
reimport 發布；Shipping Full 編輯資產／SDK 流程與實際 TwoD-OFF Editor／Player 拒絕均通過。
完整 Development 執行與明確的原生重跑分別記錄，不宣稱單輪558項全綠。CI 保留原始原生證據，
當時交付前須通過最終不可變提交的全部適用檢查。
Workflow **5/9**、圖形化 Editor **0/8**、TwoD **9/11**、ED-WF-07／08 及實機／乾淨主機 gate
維持不變／未完成，保留獨立 standalone 重載任務的既有 claim。
詳見[執行證據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-AtlasClip-Linux-2026-11-16.md)
與[來源／驗收 receipt](../../Tools/Build/evidence/EditorWorkflow/ED-WF-AtlasClip-Linux-2026-11-16.json)。

Review followup 補強最大 Clip 閉包成本、無關損壞來源下的可用選項，以及 ID 排序／歷史後的
切片選取；詳見[review 紀錄](../../Tools/Build/evidence/EditorWorkflow/ED-WF-AtlasClip-Review-Linux-2026-11-16.md)。


## 2D 進階整合（2026-12-02）

[六項功能交付](Advanced_Sprite_Plan.md) 取代較早的 Sprite／遮罩／動畫、主 Tilemap 與剛體
延後範圍。場景持久化、Inspector 與 C／Zig 實體／pool 服務已實作；聚焦 Linux 契約、軟體
Vulkan 原生像素及 Shipping 建置通過。✅ 六項實作已有 Linux 驗收，包含完整 gate 失敗項目
的成功重跑及 32 次原生 source 替換；當時該版本的手動 CI 於
[PR #841](https://github.com/jimlee1972/Nexora/pull/841) 追蹤。既有 ED-WF
所有權、TwoD 9/11、Editor 0/8 與實體 M6／M7／HD2D 驗收不變。
