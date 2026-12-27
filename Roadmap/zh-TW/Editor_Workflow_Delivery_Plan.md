# Editor 腳本工作流程與 Sprite 整合交付計畫

### Owning paragraph presentation 整合：當前原生驗收待完成

Main935／936新增擁有paragraph編輯顯示快照及CPU indexed selection／glyph／preedit／caret packet，保留實際native cluster幾何、bidi空隙與host surface／texture權限。上游6d58541a／手動47454913365獨立通過306項必要Linux執行（每種link mode各110 client／43 headless），無必要案例略過或失敗。四份原始報告核對十項實際三來源／private ICU／無反向相依／stripping graph與十個presentation輸入雜湊。兩組啟用client通過十項model／七項limit，涵蓋獨立native Latin／RTL量測與public indexed CPU取樣／tint／source-over像素、繪製次序／scissor、來源不變、preedit與擁有權／拒絕案例。Doc936的9f087233／手動47455966089通過38項唯讀guard及306個原始案例；28個Git輸入、附件中繼資料與功能／文件受測及合併tree一致。實際GPU／display／mobile／OS IME、影像附件檢視及完整M9仍未完成。

自身43個optional預期常數型別及四個分開宣告容量直接繼承，沒有新增C++修改；對最新main的完整正規化核對保留數值、斷言、輸入、字串、class export、double exit上限1024、API及演算法。已凍結98b26c5a／完整47453242934保留已核對302項Cloud、三平台mimalloc、兩組Windows編譯步驟成功及Windows Vulkan實際編譯控制／原生導覽。Main更新後停止其PR推進，未執行過時來源的五項交付audit或更動來源。所有原始失敗保持分離且仍為失敗，包括原因未分類、原始2秒界限不變的29c macOS shader版本探測。

在 PR858 的這次紀錄中，整合來源當時仍須完整26／23／3、Windows七案例pair／Mac shader實際成功、依序五項各55個guard原始收集、最終25項文件／當前head唯讀檢查、必要審查與最新main／head的交付檢查。實體／影像／native2x／clean-host／project-switch／完整parent、流程6/9、Editor0/8及TwoD9/11均未改動；保留其他人的認領。

### 當前 state／layer 整合：原生驗收待完成（2026-12-05）

最新 main933／934保留已交付的typed state、masked layer clock、global transition／normalized exit及grapheme-safe paragraph／range IME編輯。已獨立核對paragraph來源1df33e3c的Linux302項執行及38項唯讀文件guard，包含十個輸入雜湊、兩組實際11項model／8項limit報告與四組十項graph／兩個來源／private ICU／無反向相依／stripping證據。上游參考證據不代表此Editor來源或實體／OS IME／完整M8／M9驗收通過。

自身預防性可攜性修改只對12個authored-player、24個state／policy及7個layer的optional uint64預期常數明定型別，將四個匯出容量64／64／256／8分開宣告。保留原數值、斷言、輸入、字串、class export、新policy上限1024及演算法。不宣稱曾觀察到原始authored／state／layer Windows編譯失敗；當前來源Windows及完整原生驗證仍待完成。

前一來源6dc／完整47435060074已完成26個工作：23成功、3個確切選用selector略過；main更新後未推進過時來源或執行其五項audit。原始29c／完整47440352441的macOS工作145416457815在build.shader_compile_workers失敗（526＝524通過＋一項原始font略過＋一項失敗）。原始slangc -v版本探測於shader編譯前回報通用bounded-process錯誤，未保留返回碼及輸出，原因仍未分類。原始2秒／輸出界限、輸入及腳本不變，未重跑或取消；兩份原始附件身分及digest均保留。後續Windows通過不代表該完整producer合格。精確原始紀錄見機器可讀checkpoint。

當時完整26／23／3、依序五項各55個guard收集、最終25項文件／唯讀檢查、審查及PR858交付均未完成。保留先前來源歷史、其他認領、流程6/9、Editor0/8及TwoD9/11。實際影像檢視、實體／nativeOS2x／clean-host／project-switch／完整parent仍未完成。

### Authored character 整合：原生驗收待完成

Main925／926新增由gameplay明確選擇的CPU clip owner，擁有不可變catalog、獨立可變clock／history，並以交易方式發布pose／root／events與實際motor。上游來源`026e1a3f`／手動47436143846的四份原始記錄獨立核對通過286項必要執行（每種link mode各100個client／43個headless）。兩組啟用的Linux client回報12項player與10項容量／擁有權控制，包含獨立quintic／完整TRS palette、motor／wall／yaw／events／holds／seek／reset、動態修正中的palette／motor／quota重試及1,024 tick解析replay。四組都通過八項graph／stripping設定、九個Animation／兩個bridge來源及無Runtime反向相依控制；九個原始輸入雜湊與Git一致。Doc926的00993ec1／手動47437463824通過38項唯讀guard及四份原始registry／286案例；已核對附件中繼資料與功能／文件受測及合併tree一致性。此處未檢視個別JUnit／SDK／binary／附件位元組。實體／非Linux／效能、自動state／graph／marker／additive／retarget／GPU／cook及完整M8仍未完成。

自身可攜性調整只為新authored-player測試的12個optional uint64預期常數明定型別，保留所有原數值、斷言、輸入、字串及production位元組；依據原始9c9的unsigned optional MSVC警告案例，不宣稱已觀察到authored-player的Windows失敗。當前來源Windows編譯仍待實際驗證。已凍結6dc／完整47435060074保留已核對282項Cloud、Windows控制及三組mimalloc，main更新後停止其PR推進。當時完整26／23／3、五項各55個guard收集與最終25項文件／唯讀檢查／審查／PR858交付均未完成。原始失敗、其他認領及流程6/9、Editor0/8、TwoD9/11均不變。

### GPU additive pose 整合：原生驗收待完成

Main923／924新增單層明確遮罩、相對參考姿勢的GPU additive路徑，保留原有nlerp位元組、可選模組邊界及資源／fence擁有權。上游來源`b1230c0a`／手動47430757783的十份原始記錄獨立核對通過282項一般及130項專項案例。四組Vulkan／lavapipe與DX12／WARP回報58案例五階段CPU姿勢／palette／normal／vertex oracle及18項原始輸入guard；原始driver另於回報成功前強制核對118份command的owned退役證據。兩組macOS僅編譯C++／ObjC++及離線Metal shader。27個選定輸入雜湊與Git checkout位元組一致，包含確定性的Windows CRLF。三項對應文件head的唯讀收集各通過38個guard，涵蓋十個原始工作／412次執行；附件ID、大小及雜湊與API中繼資料一致。此處未檢視個別JUnit／SDK／shader／binary／附件位元組。實體／Metal裝置／效能、多層additive、production state／event／history／cook／draw及完整M8／GFX仍未完成。

前版來源`84c5ebc7`維持原生工作數為零且沒有dispatch journal：最新main檢查在送出Build前停止，另保留乾淨checkout。已凍結的原生來源4e4d／c413保持原樣。當時完整26／23／3、五項各55個guard收集及最終25項文件／唯讀檢查／審查／PR858交付均未完成。原始失敗、其他認領及流程6/9、Editor0/8、TwoD9/11均不變。

### Additive local pose 整合：原生驗收待完成

已合入main921／922的Foundation-only擁有式AdditivePoseMixer，由caller提供frame、編寫順序與mask；原有API、NPS1位元組與穩定C ABI保持不變。上游來源、profile腳本及280項recipe輸入保留。來源504f588e／手動47423679904的四份原始記錄獨立核對通過280項執行（每種link mode各97個client／43個headless）；兩組啟用的Linux client回報獨立1,024案例matrix／Rodrigues oracle與實際360 tick角色／motor／rollback證據，四組都通過九來源／八設定Foundation及stripping控制。八個輸入雜湊與Git一致；headless移除additive程式碼，不據此驗收其他平台／GPU／裝置／效能／完整M8。未獨立檢視JUnit／SDK／binary／附件位元組；上游Doc922的53abeca2／手動47425766254已獨立核對38項唯讀guard及280項原始案例；保留原始記錄雜湊與audit上傳中繼資料，未檢視audit附件位元組。

前版c413／完整47419723616維持已啟動、凍結來源，276項cloud、Windows控制／原生tour及三組mimalloc已核對；main更新後其推進停止，不能據此驗收新來源。兩輪既有原生工作保持原樣、最多兩輪限制維持。當前來源完整26／23／3、五項各55個guard收集與最終25項文件／唯讀檢查／審查／交付待完成。原始失敗、其他認領及流程6/9、Editor0/8、TwoD9/11均不變。

### Deferred RenderGraph 整合：原生驗收待完成

已合入main919／920的明確move-only ExecuteDeferred完成／暫存資源owner，保留一般Execute同步行為。上游程式、手動workflow與276項recipe輸入保持完整。來源0669544a／手動47415352226的十份原始記錄獨立核對通過276項一般及116項專項執行：四組Vulkan／DX12軟體原生profile各驗證72份graphics list／144次draw／24,576個比較位元組與完整Compute／WAW／Indirect CPU oracle；兩組macOS profile編譯實際ObjC++並離線驗證Metal。17個輸入雜湊依Git checkout核對，包含原始Windows CRLF；三份對應文件head的唯讀檢查中繼紀錄成功。未獨立檢視JUnit／SDK／shader／binary／附件位元組；實體／Metal裝置／一般原生queue-family／timeline／aliasing／效能及完整圖形父項仍未完成。

前版4e4d／完整47414427266已啟動並凍結獨立來源，270項cloud、Windows控制／原生tour及Linux／Mac mimalloc已通過；main更新後來源檢查停止其推進，不能據此驗收新來源。當前來源完整26／23／3、五項各55個guard收集與最終25項文件／唯讀檢查／審查／交付待完成。原始失敗、其他認領及流程6/9、Editor0/8、TwoD9/11均不變。

### Owning submission 整合：原生驗收待完成

已合入main917／918的預設關閉擁有式原生提交路徑，保留新增RHI／GPU來源、原有同步預設及270項一般recipe。上游93fdb93c／手動47409071444的十份原始記錄獨立核對通過270項一般及90項專項執行。四組Linux／Windows軟體原生profile各驗證96份command list與擁有式skinning／pose／同步CPU oracle及退役控制；兩組macOS profile編譯實際ObjC++並離線驗證Metal。Git來源雜湊依原始Windows CRLF checkout位元組核對，未接受任意digest。三份對應文件head的唯讀檢查中繼紀錄成功。未獨立檢視JUnit／SDK／shader／binary／附件位元組；Metal實體裝置／實體／一般graph／queue-family／timeline／aliasing及完整圖形父項仍未完成。

前版603b在main更新前未啟動原生工作（API0／無journal），原始程式與證據檢查點保留。已凍結0697／完整47397878940獨立執行，目前cloud260、三組mimalloc、macOS desktop516、ASan352／TSan335與雲端Windows控制／原生tour通過，不能據此驗收新來源。當前來源完整26／23／3、五項各55個guard收集與最終文件／審查／交付待完成。原始失敗、其他認領與流程6/9、Editor0/8、TwoD9/11均不變。

### 最新 Clip Event 整合：原生驗收待完成

已合入main915／916並保留其原生輸入：編寫的選取區間Clip Event封包及268項recipe保持不變。上游來源19de0903／手動47396559981的四組原始profile通過（每種link mode各91個client／43個headless）；已核對原始記錄、來源、recipe、案例、上傳中繼資料及文件檢查47400015300，未獨立檢視附件內marker／SDK位元組。前版0697／完整47397878940的cloud260、三組mimalloc345／334／325項及雲端Windows觀察控制／原生tour已通過，不能據此驗收新來源。

原始8e7 Windows mimalloc工作145260817918仍保留失敗（334項：323通過／八項跳過／三項失敗）。唯讀reader47401419272通過64個guard，核對原始worker結束碼1／預期0、空stderr與stdout503-unavailable，清理後仍保留相同last-completed觀察。另有HLOD coordinator-unavailable與SignedLiveOps crypto_rejected原始記錄；transport／server根因與原始85fa／920原因仍未分類。未重跑或取消原生工作。新來源完整CI、五項收集與交付待完成；圖片／原生OS2x／實體／完整父項及里程碑不變。

### Windows 狀態匯出失敗觀察 — 待驗證

原始來源`1f57f188`／手動Build47378290770／工作145199554921未在原本五秒內取得新的Runtime匯出：showcase-lab.json不存在。失敗清理前的程序／請求狀態未保留，根因仍未分類。新增僅限失敗時的有界限觀察與既有手動Windows控制案例；原始輸入、斷言、時限與清理不變。首個8e7雲端觀察控制拒絕空值被當成仍存活狀態；現改為要求Boolean／Int32型別，保留原控制並增加空狀態／exit案例。當前來源的雲端控制／完整CI與交付待完成；原始失敗及實體／圖片／完整父項驗收保持未完成。[證據](../../Tools/Build/evidence/EditorWorkflow/Windows-Showcase-State-2026-12-04.md)。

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


目前暫存整合包含原生Recast cook PR887／888／mainac8a20bc。原始來源3a52d93d與
手動Cloud47317612351通過70+70+31+31=202項Linux限定案例；來源／recipe／必要集合、
零跳過及上傳metadata吻合；功能／文件squash tree與當前文件audit47318890607一致。
只涵蓋有界限、預設關閉的Recast→NXNM cook、實際SDK／agent／幾何／Core／streamed
query案例及相依／裁切設定圖。Editor最新組合仍須自己的完整手動CI、原始收據及當前
head審查。Root CMake組合保留原始worker／關閉註冊及逾時；上游加入40模組圖與手動
Cloud SDK設定。Retarget來源2ca的原始完整47317021592繼續保留，194項cloud已核對；
main前進後，舊promoter已在任何PR push前停止。舊失敗、圖片／原生OS2x／實體／完整
父項仍未驗收。


目前暫存整合包含translation-retargeting PR885／886／main2dba707f。原始來源d2ed047e
與手動Cloud47311977574通過68+68+29+29=194項Linux限定案例；來源／recipe／集合、
零跳過及上傳metadata吻合；功能／文件squash tree與當前文件唯讀audit47313162183一致。
只驗收該來源有界限的明確translation retarget與實際壓縮姿態／motor／碰撞／hold／replay
範圍。Editor新組合仍須完整手動CI、原始收據及當前head審查。舊traversal來源3f9de7f7
原生執行為零：main在等待名額期間先前進，promotion待命程序已停止且未改動PR。
保留兩個原始完整執行及所有舊失敗原因；圖片／原生OS2x／實體／非Linux／完整父項
維持未驗收。


目前暫存整合包含traversal-policy PR883／884／mainf73479bb。原始來源8d6dd242與手動
Cloud47308755697通過67+67+29+29=192項Linux限定案例；來源／recipe／必要集合、零跳過
及上傳metadata吻合，功能squash tree一致。只涵蓋每次查詢所擁有的能力／成本、不可變
Core請求快照與Runtime具policy檢查的路徑消費；功能／文件squash tree與當前文件audit47310160867一致。Editor新
組合仍須完整手動CI、原始收據及當前head審查。舊off-mesh候選bfc0fcf4原生執行為零：
等待名額期間main先前進，未送出Build。保留兩個原始完整執行及所有失敗歷史；不推論
圖片／原生OS2x／實體／非Linux動作執行或完整父項驗收。


目前暫存整合包含PR881／882／main e3472193。原始來源7a43a067通過
66+66+28+28=188項Linux限定案例；來源／recipe／集合、上傳metadata、功能／文件
squash tree及當前文件audit47306057643吻合，只驗收具型別NavMesh表面／動作交接與
Runtime駐留檢查。Editor新組合仍須完整手動CI、原始收據及當前head審查。保留GPU／
funnel與AAC原始完整執行及各自來源；AAC的184項cloud已通過。不推論實體、非Linux／
動作執行、圖片檢視、原生OS2x或完整父項驗收；下列較早整合段落保留歷史來源狀態。



最新暫存整合包含PR871／872／main470b0734及可選RuntimeTextLayout。其他貢獻者的原始
來源23af／run47280017991通過51+51+24+24=150項Linux限定測試，已核對完整recipe／集合、
零跳過、上傳metadata、功能／文件squash tree及當前文件來源audit47281041776；只證明CPU
段落功能。舊來源4aad的完整Build47269206108及五項依序唯讀檢查已成功；當時整合程式
仍須自己的完整手動Build、原始收據檢視及當前來源審查後才能交付PR858。原生OS2x、
圖片檢視、實體／乾淨主機、project-switch及完整父項仍未驗收，保留所有原始失敗。


最新暫存來源也包含PR873／874／main2f43b438及可選AudioPlayback，並修改Runtime共用
音訊事件邏輯。來源debff的四份原始記錄核對59+59+25+25=168項Linux限定測試；保留
安裝階段取消及原始沿用成功工作的實際身分。這不驗收Editor整合來源。來源07828的
150項cloud與三個mimalloc profile通過，原始完整run47283384670持續保留；最新168項
整合的完整CI／收據／審查／交付仍待驗證。實體聲音、驅動、DSP、圖片／裝置／完整
父項及所有原始失敗仍未驗收。


後續暫存整合包含PR875／876／mainf3890c69：可選GpuSkinning及共用RHI／shader修改。
來源2110的十個原始工作核對174項一般案例加28項限定案例，包含四個Vulkan／DX12軟體
執行profile及兩個macOS離線Metal編譯profile；recipe／集合／上傳metadata及Windows
CRLF檢出雜湊吻合，三項當前文件來源唯讀檢查成功。原始失敗／取消維持各自來源範圍。
這不驗收Editor新組合、Metal裝置或實體／完整父項；最新一般recipe為61+61+26+26=174，
當前來源完整CI／收據／審查仍待完成。


GPU候選使用釋出名額前，PR877／878將main更新為c741d2d8，加入保留表面高度的NavMesh
funnel及改變Runtime路徑consumer；來源／base檢查在任何GPU候選Build POST前停下。
來源287b的四份原始記錄核對62+62+27+27=178項Linux案例，recipe／集合／零跳過與上傳
metadata均吻合；功能／文件tree及當前文件audit47297942254一致。這僅支持該Linux
表面／Runtime範圍；最新整合來源仍須完整CI／原始收據／審查，實體／非Linux／完整
父項及所有原始失敗維持未驗收。


最新暫存組合包含AAC PR879／880／main9e7b0a35。來源b7c54844的四份原始記錄核對
65+65+27+27=184項Linux限定案例，recipe／集合／零跳過及上傳metadata吻合；功能／
文件tree與當前文件audit47302165412一致，原始失敗47300088019保留。只驗收該來源
有界限的AAC／worker／HTTP／PCM範圍；最新組合完整CI／收據／審查及實體／非Linux／
完整父項仍待完成。原始078與F16完整執行各23工作成功／一項選擇器跳過；4a7b的178項
cloud實際通過、完整原生仍執行，不能替代新的184項整合來源。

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

### 原生關閉完整來源已驗證；最新 main 整合待驗收（2026-12-04）

✅ Source3ab3 完整手動 Build47240155497 共23工作成功／一項預期選用跳過；五個實際唯讀
查驗各通過55項檢查。完整清單為 Linux616＝615通過／字型跳過、Editor303/303、
Windows525＝524通過／字型跳過、macOS494＝493通過／字型跳過，全部23筆 Linux
程序範圍紀錄乾淨。兩份附件各核對原有8份JSON／35張圖片位元組雜湊／SDK33／reimport70，
另加兩份關閉JSON收據。真實擁有的 Zig 在關閉前仍存活；原生關閉76.33／66.65毫秒，
不先按F5、沒有晚到接納、23份製作檔案符合預期，且沒有監督器強制清理。Cloud88項／零跳過、
ASan／TSan 與三平台 mimalloc 完整清單通過。[精確對應來源紀錄](../../Tools/Build/evidence/EditorWorkflow/Native-Compiler-Close-2026-12-04.md)
保留兩個初次零工作即被佇列取消的唯讀查驗，以及依序第2次執行成功的紀錄。

最終 base 檢查發現其他認領者 PR859／860 已交付新 main52713653；source3ab3 未被合併。
當時的新整合版本須通過自身的完整手動 CI 與附件查驗後才能交付 PR858。原始失敗／其他
認領、畫面／原生OS2x／實體／乾淨主機及完整 ED-WF 父項維持未驗收；流程6/9、Editor0/8、
TwoD9/11 不變。

### Linux 收據 reader 已交付與原生關閉後續（2026-12-04）

✅ 已驗證 source8c291 經 PR853 以相同樹交付為089846f4。完整手動 Build47213065641
共23工作成功／一項預期選用跳過；當前附件 audits47229184884／47229331359 及 log audit
47229438324 各通過38項解析檢查。兩份 Linux 附件各核對8份JSON／35張圖片位元組雜湊、
SDK33／reimport70 與原有四個乾淨程序範圍；完整清單為 Linux614＝613通過／字型跳過、
Editor301/301、Windows525＝524通過／字型跳過、macOS494＝493通過／字型跳過，
全部21個 Linux 程序範圍乾淨。Cloud88項／零跳過、ASan／TSan 與三平台 mimalloc 通過。
原始09febe／c1失敗，以及尚未證實的畫面／原生OS2x／實體／乾淨主機／完整父項維持原狀。
詳見[依序證據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-05-08-09-Hosted-2026-12-03.md)。

✅ Source199d9fe 通過獨立的「編譯器仍存活時原生關閉」驗收：手動 run47238333063
共2/2通過、零跳過，原生案例34.35秒。唯讀 audit47239677960 通過55項檢查，實際核對
原始17,348位元組附件／兩份JSON雜湊：真實擁有的 Zig／source1完整祖先、不先按F5、
native-close約131.56毫秒後以0退出、admission／製作資料不變且程序範圍乾淨。最終來源
完整 CI 與 PR858 交付當時尚未完成。專案切換及完整父項維持未驗收。原有SDK33 Stop後再關閉
標準不變。
詳見[範圍紀錄](../../Tools/Build/evidence/EditorWorkflow/Native-Compiler-Close-2026-12-04.md)。

### 最新已交付原生來源與待驗證 reader 整合（2026-12-03）

✅ Sourcee01 的完整 Build47185374084 與唯讀 log audit47205324628 成功；自身 PR856 已以
相同已驗證樹合併為dc80。完整清單為 Linux614＝613通過／字型跳過、Editor301/301、
Windows525＝524通過／字型跳過、macOS494＝493通過／字型跳過；十／十一個 Linux
程序範圍都乾淨。四個 cloud profile 共88項／零跳過、ASan／TSan 與三平台 mimalloc 通過。
僅驗收這些對應來源範圍；PR853 的新 reader 整合當時尚待自身來源的 CI、附件核對與交付。
原始09febe／c1失敗、7e附件觀察、其他認領、原生2x／畫面／實體與完整 ED-WF 父項維持
各自範圍。詳見[依序證據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-05-08-09-Hosted-2026-12-03.md)。

### 已驗證的診斷來源與待驗證 main 整合（2026-12-03）

✅ Source2ab2 的完整 Build47159508141 成功：23個工作通過、一個預期選用跳過。唯讀
log audit47183756548 核對 Linux613（612通過／字型跳過）、Editor301/301，以及十／十一個
乾淨程序範圍；Windows524（523通過／字型跳過）包含原有 ray 案例與每個新探針30列
實際輸入相符。macOS493、四個 cloud profile 共86項／零跳過、ASan／TSan 與三平台
mimalloc 都通過。以上只適用 mainf91c 上的2ab2；後續 mainbd69 合入 PR855／857 的
Runtime 導航與88項 cloud recipe，整合後來源當時仍須重新通過手動 CI 才能驗收。根因、
圖片／原生2x／實體／完整 ED-WF 父項與里程碑計數維持未完成／不變。
詳見[來源綁定證據](../../Tools/Build/evidence/Renderer-Ray-Input-Readback-2026-12-03.md)。

### 最終 source09febe 關卡與原生 ray 診斷（2026-12-03）

✅ 唯讀 audit47150631218 已核對原始 source09febe 完整原生日誌清單：Linux desktop
613項中612通過／一項字型跳過、獨立 Editor301/301，以及十／十一個乾淨程序範圍。
原始完整 Build47127026154 仍**失敗**：Windows522項中520通過／一項字型跳過／一項
ray失敗；21個工作通過、一個選用工作跳過，Windows與彙總失敗。PR853 的09febe來源仍不具合併資格。✅ 獨立診斷 source4ece7e11 的手動 run47158565788 通過六個案例，
每種 barrier 模式30列實際原生輸入讀回皆相符；最終來源完整 CI 仍待完成，這不構成
根因修復。詳見
[來源綁定紀錄](../../Tools/Build/evidence/Renderer-Ray-Input-Readback-2026-12-03.md)。
不推定此來源的封存狀態／圖片已檢視、原生2x、實體／乾淨主機或完整
ED-WF-05 → ED-WF-08 → ED-WF-09 父項已驗收；**6/9**、**0/8**、**9/11** 維持不變。
### 原始 source7e 附件收據（2026-12-03）

✅ 原始7e完整來源收據已由reader4fac的47123039273／47123616509核對：SDK33次替換／
34筆即時觀察／七種拒絕／過期結果丟棄／Stop，以及重新匯入32輪／70次發布／Build／
重新開啟與五階段來源狀態。每份附件核對八份唯一JSON及35張截圖位元組雜湊；畫面／
原生2x／實體及完整父項仍分開維持。詳見[完整來源觀察](../../Tools/Build/evidence/EditorWorkflow/SDK33-Reimport70-Artifact-Receipts-2026-12-03.md)。

✅ 原始source7e Linux附件的位元組／收據檢視已由reader8d在47108621065及47108804080通過。
每份附件核對四份乾淨的來源程序收據、交錯5次替換／13次發布、穩定counter／handle及11張
截圖的位元組雜湊。初始c1收集器維持失敗；畫面／原生2x／實體及完整父項仍分開維持。
詳見[原始附件收據](../../Tools/Build/evidence/EditorWorkflow/Linux-Artifact-Receipts-2026-12-03.md)。

### ✅ 對應來源 Editor 與診斷範圍已完成（2026-12-03）

原始 sourceb17 的 Build47066131504 最終仍為**失敗**，保留 Linux desktop 的 product
斷言3.67秒及彙總失敗。獨立 Editor 工作144113815809 為 **301/301**，零跳過／失敗：
SDK重載1623.10秒、重新匯入386.39秒、交錯322.15秒、GUI來源流程207.55秒、原生
Atlas／Clip42.44秒、控制93.22秒及提示1.49秒；11個程序範圍收據皆為0/0/0/0。
這不取代原始整輪失敗結論。

✅ Source7e85dbcc 的 diagnostics47079432532 成功：Linux七個Editor案例與原始product
案例4.20秒，以及Windows2/2。提示18組實際幾何觀察0.84秒、控制71.27秒。Product
實際印出resize generation1、entity_x0.7且符合SAVE、900個呈現frame、最終800×600與
一次SAVE／OPEN。Build47079959707 的選定cloud profiles通過86項必要測試、零跳過，
continuous24h／fullV2仍為false。同一7e的唯讀audit47083043732通過十項測試，綁定已完成
b17紀錄與雜湊，未重跑原生測試。✅ 完整source7e Build47079959707成功：23個工作、一個預期可選跳過。
原生2x、畫面檢視、實體主機、完整ED-WF父項及里程碑計數仍未驗收。
詳見[依序對應來源證據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-05-08-09-Hosted-2026-12-03.md)。

### 自身 PR851 sourceb17：完整 Linux 驗證失敗（2026-12-03）

手動 Build47066131504 的 Linux desktop 完成613項：611通過、一項字型跳過，
一項 `twod.cooked_product_native` 在3.67秒失敗。resize／movement 合取斷言未印出數值，
成因仍不明。✅ SDK重載975.56秒、重新匯入270.56秒、交錯203.92秒、GUI來源流程154.08秒、
原生Atlas／Clip34.69秒及提示UI0.78秒分開通過。唯讀 audit47078254013 保留精確來源／
工作／雜湊，未重跑原生測試。PR851 在這次失敗後仍為草稿，當時無法合併。已補入實際報告診斷與
product產物保留，待對應來源手動驗證；斷言、900 frames、等待及90秒限制維持不變。
完整ED-WF／平台／畫面關卡與里程碑計數仍未完成。
詳見[對應來源紀錄](../../Tools/Build/evidence/EditorWorkflow/ED-WF-05-08-09-Hosted-2026-12-03.md)。

✅ 分開完成的範圍：source18857030 手動 diagnostics47059113015 通過 Linux7/7、Windows2/2，
包含18組窄版 Sprite 提示幾何觀察。整合 main6401 的 Build47047103906 現已成功，包含
Linux611／一項字型跳過／612、Editor300/300、macOS491／一項字型跳過／492及
Windows520／一項字型跳過／521。兩個 Linux 工作皆通過 SDK33次／七次拒絕／Stop、
重新匯入70次、交錯5／13與 GUI 儲存／唯讀／Build／刪除來源後搬移 Player；修正後唯讀
audit47064388741 記錄精確來源／時間／雜湊。對應結果與剩餘最終自身提交完整／畫面／
原生2x關卡記錄於下列收據；ED-WF 父項驗收與里程碑計數不變。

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
Monolithic Shipping 與實際最佳化 Shipping consumers 通過；精確提交的手動驗證及交付仍待完成。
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

[English](../en/Editor_Workflow_Delivery_Plan.md) · [Epic #741](https://github.com/jimlee1972/Nexora/issues/741)

更新：2026-11-19。基線：`8c4aa989ee7443cc0b2129d54f0f0f77c73d2b49`。
最初文件發布基底：`67db45d23e631b0e05b42c23716245a34ae996d5`。
ED-WF-04 整合基底：main `a21c1ca2293e4200de8dcaa4b892ffef34687c9c`，包含外觀更新。
驗收快照：**6/9 工單（66.7%）**；ED-WF-01 已由 [PR #751](https://github.com/jimlee1972/Nexora/pull/751)、ED-WF-02 由 [PR #754](https://github.com/jimlee1972/Nexora/pull/754)、ED-WF-03 由 [PR #756](https://github.com/jimlee1972/Nexora/pull/756)、ED-WF-04 由 [PR #758](https://github.com/jimlee1972/Nexora/pull/758) 合併，ED-WF-06 由 [PR #772](https://github.com/jimlee1972/Nexora/pull/772) 及其前置切片完成驗收。
ED-WF-07 由[整合製作驗收](../../Tools/Build/evidence/EditorWorkflow/ED-WF-07.md)完成驗收。
下方歷史支援紀錄保留交付當時的進度數字。
後續已驗收項目、交付的提交 SHA 與驗收證據記於 Epic。完整圖形化 Editor 驗收維持 **0/8**；
本計畫不自動驗收實體裝置或乾淨主機 gates。

## ✅ Editor 來源製作整合驗收（2026-11-19）

同一個真實原生專案串接 Build 登錄場景的開啟／Inspector 指派、精確 Undo／Redo／儲存重開、
Atlas／Clip 編輯、四次設定式 Play 與六次 Content Reimport，包含損壞／缺檔的上一代保留。
同一份 GUI 儲存場景與資產 Build 後，刪除來源、搬移到 Unicode 路徑的 Player 原生像素符合
獨立預期。最後凍結來源通過完整 Linux **560/560**，零失敗／略過／重跑，**5913.08 秒**；
整合案例 **191.49 秒**、實際 SDK 重載 **1684.38 秒**（33 次替換／7 次拒絕）、來源重匯入
**383.03 秒**（70 次發布）。詳見[驗收矩陣與收據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-07.md)。
審查交付後 workflow 為 **6/9（66.7%）**；圖形 Editor **0/8**、TwoD **9/11**、ED-WF-05／08／09
及實體／乾淨主機 gate 仍分開驗收。例行 CI 維持手動執行。

## ✅ 主 Game 交錯更新支援驗證

同一段設定式 Game 在真實 SDK 編譯期間發布 Atlas／Sprite來源，上一代持續 Update，並保留
計數器與場景／entity／pool身分。最終原生案例通過 **305.98秒**：五次替換／十三次發布、
失敗保留／候選拒絕、有效回復及全部五階段場景／動畫。同一輪完整 Linux 通過 **562/562，
7170.52秒**，零失敗／略過／重跑，包含33次實際 SDK替換及70次發布。
詳見[限定證據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-08-Interleaved-Linux.md)。
僅驗收此支援切片：workflow **6/9**、完整 Editor **0/8**、TwoD **9/11**、ED-WF-08／parent8.3、
獨立8.2／ED-WF-05及實體／乾淨主機gate仍分開處理。

## 現有基礎與缺口

Editor 已透過共用 producer 提供腳本勾選、manifest、Build 與 Cancel。Runtime 已擁有 V3
模組世代及可選 save/load callbacks；計畫基線的型別化 Zig game adapter 尚未發布遷移 callbacks。
ED-WF-04 ✅ 已由 PR #758 驗收，提供有界型別化狀態、實際註冊工作 barrier 及嚴格重載交易。
macOS panic 隱含 TLS 與已棄用 section API 的失敗均已修復並重新驗證，保留原卸載斷言。
Sprite source 已有不可變 metadata、C++ 來源感知擷取及 NX2S schema 3 場景持久化。
以上屬於基礎，不代表下列完整工作流程已驗收；現有 CLI 與 `.bat` 開發流程持續可用。

共用 CMake/Zig SDK 負責產生入口及 ABI 接線。Authored 專案只維護場景、資產、腳本、
manifest 與設定，不要求使用者維護第二份 SDK 或建置管線。
SortingGroup、九宮格／Tiled、遮罩及進階動畫狀態機不在本批範圍。

## 工單

| ID | GitHub | 相依 | 必須通過的驗收 | 狀態 |
| --- | --- | --- | --- | --- |
| ED-WF-01 | [#742](https://github.com/jimlee1972/Nexora/issues/742) | 無 | 發布雙語計畫、能力基線、工單圖及驗證／證據對應 | ✅ PR #751 |
| ED-WF-02 | [#743](https://github.com/jimlee1972/Nexora/issues/743) | 01 | 保存腳本 Build 設定，真實 GUI Build／Build & Run、取消、進度與診斷 | ✅ PR #754 |
| ED-WF-03 | [#744](https://github.com/jimlee1972/Nexora/issues/744) | 01 | 無原始碼的 Runtime 成品；開發紀錄與發布 inventory 留在成品外 | ✅ PR #756 |
| ED-WF-04 | [#745](https://github.com/jimlee1972/Nexora/issues/745) | 01 | Runtime／Zig 交易式遷移；替換失敗保留舊模組及 World | ✅ PR #758 |
| ED-WF-05 | [#746](https://github.com/jimlee1972/Nexora/issues/746) | 02、04 | 背景編譯來源並保留狀態熱重載，不需 Stop／Play | 施工中；未驗收；[雲端紀錄](../../Tools/Build/evidence/EditorWorkflow/ED-WF-05.md) |
| ED-WF-06 | [#747](https://github.com/jimlee1972/Nexora/issues/747) | 01 | 相容的 C／Zig 來源 API 與 cooked Player 相依閉包 | ✅ PR #767、#769、#770、#772；[驗收](../../Tools/Build/evidence/EditorWorkflow/ED-WF-06.md) |
| ED-WF-07 | [#748](https://github.com/jimlee1972/Nexora/issues/748) | 06 | 真實 Editor 來源索引／Inspector／Undo／儲存重開／Play／Build／重匯入 | ✅ [整合驗收](../../Tools/Build/evidence/EditorWorkflow/ED-WF-07.md) |
| ED-WF-08 | [#749](https://github.com/jimlee1972/Nexora/issues/749) | 04、06、07 | 替換後保留來源動畫錨點、存活 pool 實例與有效 handle | 未驗收；[雲端紀錄](../../Tools/Build/evidence/EditorWorkflow/ED-WF-08.md) |
| ED-WF-09 | [#750](https://github.com/jimlee1972/Nexora/issues/750) | 02、03、05、07、08 | 整合原生驗收及實際解壓驗證的 Windows Editor ZIP | 未驗收；[雲端紀錄](../../Tools/Build/evidence/EditorWorkflow/ED-WF-09.md) |

✅ 獨立的 ED-WF-06 註冊表切片（`nexora-whr.6.1`）新增獨立版本的 C／Zig Sprite source
註冊表，以及具備 Atlas 相依驗證與有界退休機制的不可變 C++ resolver。
[Linux 證據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-06-SourceRegistry-Linux-2026-11-12.md)
記錄實際執行的註冊表 gate 與限制。

✅ 來源 API 切片（`nexora-whr.6.2`）新增檢查 size／version 的 C／Zig 來源 Sprite／pool
descriptor、相容的 optional 表協商，以及標準 Player 註冊與擷取。真正由 SDK 編譯的 Zig
模組在匯出、搬移並刪除來源後執行；原生像素驗證負縮放 pool 幾何及來源／Atlas 替換。
詳見 [API／Player 證據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-06-SourceAPI-Linux-2026-11-12.md)。
Editor 來源流程及來源動畫重載仍待完成。完整 [ED-WF-06 驗收](../../Tools/Build/evidence/EditorWorkflow/ED-WF-06.md)
合併下方 catalog 及原生重排 gate；完整 Editor 里程碑仍為 **0/8**。

✅ 獨立 catalog 切片（`nexora-whr.6.3`）新增 cooked Sprite source 目錄種類 4、Player
預載／延後准入與標準來源匯出。既有 opaque 種類 3、C／Zig 表格版面、明確先載入 Atlas 的
順序及不可變 ownership 保持一致。[Linux 證據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-06-SpriteCatalog-Linux-2026-11-12.md)
記錄實際搬移成品的准入與損壞／相依閉包拒絕。真正由 SDK 建置的 Zig 檔案目錄遊戲接上
PR #769 已驗收的來源 API，驗證搬移、刪除作者端來源及替換後的場景／pool 原生像素。
Editor 製作仍屬 ED-WF-07；下方完整 ED-WF-06 驗收將流程進度提高為 **5/9**，
圖形化 Editor 仍為 **0/8**。

各工單於 `Tools/Build/evidence/EditorWorkflow/ED-WF-XX.md` 記錄精確指令、結果及限制。
現有 [ED-WF-01 基線](../../Tools/Build/evidence/EditorWorkflow/ED-WF-01.md) 區分規劃、
實作與已驗收交付；後續證據檔存在後才加入連結。
[ED-WF-05 技術基線](../../Tools/Build/evidence/EditorWorkflow/ED-WF-05.md)記錄已核對的 SDK
生命週期、編譯器所有權及資源隔離缺口。首批 SDK 生命週期正在施工，已有 Windows 限縮證據；
編譯協調、Editor 資源隔離與完整驗收仍待完成，不改變已驗收數。
PR #762 首版 Linux CI 在 runner 改為 Ubuntu 26／GNU 15.2 後未通過：既有 Runtime、Prefab、
場景 session／儲存及反射／比較 GUI fixture 觸發懸空指標警告。修正改用持有資料的具名 fixture，
保留全部斷言、payload 及警告設定。僅於失敗後蒐集完整編譯診斷，保留原 gate 失敗狀態；
仍須重新通過修正版本的完整 Cloud／CI。Editor 資源隔離及整合驗收仍待完成。
後續原生建置已清除這些編譯失敗，但 `201d73e1` 的 hosted display gate 仍未驗收
（231/247 通過、16 失敗）：注入 F5 時同時帶入 Alt，Play 未啟動。
[原生輸入修正](../../Tools/Build/evidence/EditorWorkflow/ED-WF-05-Input-CI-Failure.md)
改用已驗證的 X11 實體功能鍵代碼，保留全部 Runtime／畫面／期限斷言；仍須重跑修正版原生與
完整 gate，不增加已驗收數。
PR #762 已合併為 `f7537be874d8`，tree 與 `d093841b` 相同。
[Cloud 收據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-05-Cloud-d093841b.json)記錄496/496
及五個 gate 均 exit0；[CI 清單](../../Tools/Build/evidence/EditorWorkflow/ED-WF-05-CI-d093841b.json)
記錄41項成功檢查／三個 workflow。此基礎修正不代表 ED-WF-05 已驗收，完成度維持4/9。
[ED-WF-02 證據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-02.md)及[雲端收據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-02-Cloud.json)記錄已驗收的 PR #754：42 項 CI 成功、雲端 490/490 與 Shipping 建置通過，保留初次環境／本機畫面擷取失敗。Beads 已安全採用既有歷史並恢復同步；Epic `nexora-whr` 與 `.1`～`.9` 對應連結的 GitHub 工單。
已驗收的 [ED-WF-03 證據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-03.md)、[雲端收據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-03-Cloud.json)及[CI 清單](../../Tools/Build/evidence/EditorWorkflow/ED-WF-03-CI.json)記錄 PR #756：原生 GUI／核心通過、雲端 490/490 與 Shipping、42 項 CI 全數通過，且合併 tree 相同。ED-WF-04 已由 PR #758 驗收。
已驗收的 [ED-WF-04 證據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-04.md)、
[Cloud 收據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-04-Cloud.json)與
[CI 清單](../../Tools/Build/evidence/EditorWorkflow/ED-WF-04-CI.json)記錄 Cloud 495/495、Shipping、
Windows／macOS 原生證據、42 項 CI 全數成功及合併 tree 相同。真實 Zig 保留 32 次成功切換及
224 次預期拒絕。Editor 協調、來源製作／動畫及最後交付仍屬 ED-WF-05、ED-WF-07、ED-WF-08 與 ED-WF-09。
完成度為具備驗收證據且已核對交付提交 SHA 的子工單數除以九；已驗收列使用 `✅`，
待辦及 blocked 項目維持未標記。

## 實作契約

- Build 沿用共用 producer／publisher 與可信 SDK 工具。保存相容的 mode／manifest 設定，
  舊設定維持 SceneOnly。Save／Discard／Cancel 仍明確處理；取消、過期 capture 或工具失敗
  不得覆蓋前次成功成品。
- `Build.commands`、`Build.sources`、`Build.tools` 與工具用 inventory 移至引擎使用者資料區，
  不寫入唯讀 authored 專案或 Runtime 交付目錄；向呼叫端提供 owning build receipt。
  保留驗證後替換、異物／alias 防護及回滾；舊 inventory 成品須先驗證再遷移。
  真正執行需要的 metadata 與授權仍保留。
- 沿用 V3 `save_state`／`load_state`，SDK 加入成對型別化 `saveState`／`loadState`。
  狀態使用有界、版本化資料，不保存原生指標；缺少安全遷移能力時繼續舊世代並回報需重新啟動，
  不得偷偷重設遊戲。
- 保存狀態及切換前，停止新 dispatch 並等待已登記 job／callback 的實際完成。
  候選 host／World／資源副作用須隔離，拒絕候選時回滾；退休舊模組不得刪除已移交的
  Play-owned 狀態。最終 Stop 仍排空並銷毀整個 session；callback／函式指標不得超過模組世代壽命。
- 沿用 watcher 去抖，背景編譯時舊遊戲繼續執行。使用獨立 DLL 世代副本，只接受目前
  project／source／Play 世代；連續修改、Stop、關閉及切換專案均須取消／排空工作。
  Shipping 不帶編譯器或自動腳本重載路徑。
- 保留舊 C／Zig descriptor layout，以能力及 size 檢查擴充來源 API；保留無來源格式與
  NX2S schema 3。Editor／Player 使用相同不可變 Sprite／Atlas 閉包，不依賴 authored
  來源路徑或目前工作目錄；重匯入／重打包發布新世代，已保留畫面仍持有舊資源。
- 完成來源動畫與 pool 發布，不移動 Pivot／World 排序錨點，也不使同一 session 的存活 handle
  失效；跨 session 的過期 handle 仍須拒絕。

## 驗證與交付

真實 GUI Build 覆蓋中文／空白路徑、保存設定、未儲存場景選擇、取消、編譯失敗、過期來源及
重複發布。重開並搬移無來源成品，以一般程序旗標、無參數啟動，要求只有一個可回應遊戲視窗，
沒有 console 或子 launcher，並正常關閉。不能用隱藏 console 的測試代替 GUI 入口。

以真實 Zig library 連續重載至少 32 次，驗證 counter／entity／scene／animation／pool 狀態、
ABI／遷移／啟動失敗、進行中 jobs／callbacks、取消及舊程式碼退休。Sprite 驗證包含裁切、
Pivot、Flip、負縮放、重打包、缺少／損壞閉包、舊 C／Zig consumer 及 feature-OFF。
比較真正原生 Editor Play 與搬移後 Player 像素；helper／CPU 測試不能代替這些路徑。

使用者要求完整驗證時，才透過 GitHub Actions 對指定提交 SHA 手動執行驗證。
以下為 Linux 驗證步驟，應保留實際退出碼及測試清單。

```sh
cmake --preset linux-development
cmake --build --preset linux-development
ctest --preset linux-development
```

涉及 ABI、連結或生命週期的變更，手動驗證另包含 `cmake --preset linux-shipping` 及
`cmake --build --preset linux-shipping`。Windows／macOS 原生證據與 Linux 分開，
不可取得的實體乾淨主機／裝置驗收維持 open；失敗及條件 skip 不得被無條件綠燈摘要取代。

每批從遠端最新 `main` 開始，保留其他工作。檢查差異並執行適用的靜態檢查後，以英文
Conventional Commit 訊息提交，推送至獲授權的分支並核對遠端提交 SHA。交付無須建立 PR
或自動合併。遵守分支保護及必要檢查。依證據更新 Epic、子工單及雙語 roadmap，
另行記錄待執行的手動驗證。
GitHub README 維持讀者導向，整體 milestone 未變時不加入逐工單歷史。

依 Beads skill 使用固定 CLI 與外部任務路徑。同步失敗則保留資料並記錄精確阻礙，不初始化、
替換或 force 共享歷史；GitHub 工單維持可見，不能將失敗同步回報為成功。

## ✅ Editor Sprite 來源索引與 Play 快照（2026-11-12）

獨立的 ED-WF-07 基礎（`nexora-whr.7.1`）在專案索引與同步／背景重匯入中接納不可變
`.nx2sprite` 資料，保留穩定 sidecar／importer 身分，並擷取精確來源／Atlas 的 cooked／專案
相依閉包。主 Editor Play 透過既有幾何實作解析場景與 pool 的來源參照。真實合成 Editor 像素
驗證 Pivot 替換、負縮放與來源擁有者釋放後的舊快照；詳見[雲端證據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-07-SourceSnapshots-Linux-2026-11-12.md)。
獨立的 catalog／封裝切片（`nexora-whr.6.3`）已於 PR #770 合併。Inspector 來源指定、製作場景
儲存重開、Build 與即時動畫／重載仍待完成。本 supporting 切片不驗收 ED-WF-07；
流程 **5/9**、Editor **0/8**、2D **9/11** 維持不變。

## ✅ 無遊戲模組的主場景 Sprite Play（2026-11-13）

獨立的 `nexora-whr.7.6` 消費端只凍結主場景實際參照的來源 UUID 與 Atlas 閉包，不載入
遊戲程式庫，即可在真正隔離的 Play clone 綁定自有預覽。既有 2D Game 選取、Pause／Step／
Resume 與 Stop 保留不可變來源幾何，並在 World 釋放前退休註冊；無來源的 3D Play 不受
無關且不可用的 2D 資產影響。真實 Editor 原生驗收重複 32 次場次，紅藍遮罩精確一致，
製作畫面／來源位元組未變；CPU 案例另驗證無 callback 擁有權、拒絕與來源／專案釋放後重播。
詳見[契約](../../Apps/Editor/README.md#module-free-main-scene-sprite-play)與
[證據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-07-ModuleFreePlay-Linux-2026-11-13.md)。
已設定套件的 Play／Build、Scene View 與動畫／重載仍未完成，已合併的 Inspector 指定能力
持續保留；不代表 ED-WF-07 驗收。工作流 **5/9**、圖形 Editor **0/8**、2D **9/11** 與實機 gate 不變。

## ✅ 主 Editor module Play 的製作來源參照（2026-11-13）

獨立的 ED-WF-07 host 切片（`nexora-whr.7.4`）將主場景來源 UUID 參照與精確 Runtime／opaque
擷取、專案資產閉包一起凍結，在 module `Create` 前於真正隔離 Play 場景綁定預設來源 Sprite，
啟動前重查製作內容，並在 callback 前拒絕缺失／不支援／過期綁定。既有 gameplay 自建來源與
負縮放 pool 仍受支援；legacy／製作參照／legacy 的混合原生快照驗證 Pivot 重匯入與舊擁有者
保留。詳見[契約](../../Apps/Editor/README.md#authored-source-references-in-module-backed-play)
與[證據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-07-PlayReferences-Linux-2026-11-13.md)。
Scene View、已設定套件的 Play／Build 及動畫／重載仍待完成；獨立合併的
ND2D／Studio 交付已保留。此基礎不驗收 ED-WF-07；流程 **5/9**、Editor **0/8**、2D **9/11** 不變。

## ✅ 主 Editor Sprite 來源參照模型（2026-11-13）

獨立的 ED-WF-07 模型切片（`nexora-whr.7.3`）新增擁有來源／Atlas 的目錄，以及主 Editor
場景包裝中的版本化 UUID 參照。完整選取的指定／清除共用一次 metadata Undo／Redo，保留
無關／不支援的元件，並可隨場景儲存／重開。精確比對專案世代與 Content 修訂，拒絕來源或
Atlas 重匯入前的過期操作；保留的快照持續擁有舊不可變資產。Region 索引避免為每個來源重複
完整驗證 Atlas。詳見[契約](../../Engine/Editor/README.md#main-editor-sprite-source-reference-transactions)
與 [Linux 證據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-07-SourceReferences-Linux-2026-11-13.md)。
主 Scene View／已設定套件 Play 轉換與 Build 匯出仍未完成；另一個已認領的 authored
ND2D／Studio 切片不在本次範圍。此基礎不驗收 ED-WF-07；流程 **5/9**、Editor **0/8**、
2D **9/11** 維持不變。

## ✅ ED-WF-06 來源 API 與 Player 驗收

ED-WF-06 的原生驗證（`nexora-whr.6.4`）透過搬移後的 catalog 遊戲，以非對稱原生像素
實測 SDK／C ABI 的來源 Flip 與 Atlas 重排。只替換 Atlas 後，場景及負縮放 pool 的 handle、
作者端 transform 與來源身分維持不變。Development 及嚴格 Shipping 原生驗證已通過；
[證據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-06-NativeSource-Linux-2026-11-12.md)
保留初次案例／設定失敗。完整回歸 486/486 通過，沒有失敗或跳過；全部 41 項指定版本最新 hosted 檢查通過，PR #772 已合併。
完整[驗收](../../Tools/Build/evidence/EditorWorkflow/ED-WF-06.md)記錄相容消費端、不可變 cooked
閉包、feature-OFF 建置及原生重排。流程為 **5/9（55.6%）**；Editor **0/8**、2D **9/11**
及實機／乾淨主機 gate 維持不變。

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

## ✅ Studio source 文件持久化（2026-11-13）

配套子項 `nexora-whr.7.2` 加入不可變 source 所有權、ND2D schema-2 持久化，以及來源感知的
Undo／重開／獨立 Play；無來源文件維持 schema 1。Studio 匯入／指派／預覽來源 UUID，Player
在模組 callback 前驗證內嵌 Atlas／source 閉包。實際搬移並刪除來源的套件及原生像素覆蓋
持久化 Pivot／trim 與負縮放。初始測試模組與建置排程失敗，和通過結果分別保留於
[雲端證據](../../Tools/Build/evidence/EditorWorkflow/ED-WF-07-AuthoredSources-Linux-2026-11-13.md)。
獨立 Flip／repack 子項 `nexora-whr.6.4` 已於上節驗收。主 Editor 製作畫面／已設定套件 Play／Build
轉換與來源動畫／熱重載仍未完成。ED-WF-07 尚未驗收；工作流 **5/9**、圖形 Editor
**0/8** 與 2D **9/11** 維持不變。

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

當時依 PR 審查意見補強最大 Clip 閉包成本、無關損壞來源下的可用選項，以及 ID 排序／歷史後的
切片選取；詳見[review 紀錄](../../Tools/Build/evidence/EditorWorkflow/ED-WF-AtlasClip-Review-Linux-2026-11-16.md)。


## 2D 進階整合（2026-12-02）

[六項功能交付](Advanced_Sprite_Plan.md) 取代較早的 Sprite／遮罩／動畫、主 Tilemap 與剛體
延後範圍。場景持久化、Inspector 與 C／Zig 實體／pool 服務已實作；聚焦 Linux 契約、軟體
Vulkan 原生像素及 Shipping 建置通過。✅ 六項實作已有 Linux 驗收，包含完整 gate 失敗項目
的成功重跑及 32 次原生 source 替換；當時該版本的手動 CI 於
[PR #841](https://github.com/jimlee1972/Nexora/pull/841) 追蹤。既有 ED-WF
所有權、TwoD 9/11、Editor 0/8 與實體 M6／M7／HD2D 驗收不變。

✅ Source7e Windows Editor ZIP47086192366成功。唯讀961 audit47091479909核對實際ZIP／
側檔與27550個inventory雜湊；原始JSON確認32次替換、四類拒絕、有效恢復40、穩定handle／
遞增counter與0個受控剩餘程序。範圍為configured3D Play；畫面／原生2x／實體及完整父項仍分開維持。

✅ 精確7e的獨立Editor144161396604完成301/301，零跳過／失敗：SDK1269.98秒、重新匯入323.21秒、交錯250.38秒、GUI174.71秒及原生Atlas／Clip37.81秒。11個程序收據皆為0/0/0/0；同來源唯讀audit47094896932通過十項測試並保留原始日誌雜湊，分開的完整Linux desktop／彙總關卡仍依對應來源核對。

✅ Source7e未篩選Linux desktop144161396487為612通過、一項字型跳過／613，零失敗／未執行；cooked-product通過4.35秒。同來源audit47096730595保留完整清單與原始雜湊，10個desktop程序收據皆為0/0/0/0；原始e1／b17成因仍未判定。

✅ 自身[PR851](https://github.com/jimlee1972/Nexora/pull/851)已squash合併為`e747081f81983e6ed290d415627f61fa0026dfc1`，交付tree與已驗證7e完全一致；原生執行紀錄保留原始7e來源。自動合併前30個當前提交檢查及最新審查／base／head關卡通過，未重複詢問確認。

Windows 設定輸入送達補強（`nexora-6t0.4.11`）：保留原始 source685／Build47532353391 因腳本路徑前綴重複而失敗的 Save 結果。三次選取點擊現在逐次確認所屬 Editor frame 的焦點、游標、按下與放開；九項純 Python 測試通過。精確 Unicode 草稿／存檔斷言及原生期限保留。當前來源原生驗收與原始原因仍未證實，不新增里程碑完成標記。詳見[來源證據](../../Tools/Build/evidence/EditorWorkflow/CI-WindowsBuildEvidence-Linux-2026-11-15.md#owned-text-delivery-follow-up-2026-12-06)。

當前整合來源 `dd15b952`／[Build47547600820](https://github.com/jimlee1972/Nexora/actions/runs/47547600820) 保留 macOS、Windows delta DTLS 與 Windows 獨立 wire 程序的實際失敗。Fixture 補強 `nexora-6t0.4.12`／`.13` 分別保留單一自有編碼輸入以重試入列，並讓 Windows 程序使用二進位標準串流；兩項原生驗證仍待完成，原始原因維持未分類。詳見[修正範圍與原始結果](../../Tests/Network/delta-native-follow-up-2026-12-06.md)。本次修改不新增 ED-WF-05／08／09 或 PR988 完整交付的完成標記。

靜態整合補強（`nexora-6t0.4.14`）：兩個較新的 SnapshotStream／EntityView wire 程序 fixture，在既有原始協定模式明確設定 Windows 二進位 stdin／stdout；獨立位元組與錯誤輸入 oracle、model／limits 模式及期限保留。這兩個程序串流雜湊與八項可攜性、兩項 delta fixture 雜湊分開追蹤，原生驗收仍待完成。詳見[原生執行前檢查點](../../Tests/Network/delta-native-follow-up-2026-12-06.md)。

Runtime 編譯補強（`nexora-6t0.4.15`／`.16`）：原始7db／manual47654247818 在macOS的optional事件noexcept trait及Windows旗標打包C4805／C2220失敗。五個noexcept守門與六個自有值發布點改用已證明不拋例外的事件移動操作；無號運算元保留四個原始旗標位元組。既有staging／rollback、測試、界限、期限、警告政策與舊失敗範圍保留。兩個runtime來源雜湊與八項可攜性、兩項delta及兩項程序fixture雜湊分開追蹤，原生驗收仍待完成。詳見[原生執行前檢查點](../../Tests/Network/delta-native-follow-up-2026-12-06.md)。

✅ 限定runtime編譯驗收（`nexora-6t0.4.15`／`.16`）：sourcec0803d2a／manual47657169029在Linux／macOS／Windows六組連結profile編譯兩個修正後的Network來源，並通過432項限定Core／transport執行（每組22案例＋50次原期限UDP重複），無限定跳過或失敗。當前主線完整Editor、完整事件模型與最終文件驗收仍待完成，原始7db失敗保持失敗。詳見[限定來源檢查點](../../Tests/Network/delta-native-follow-up-2026-12-06.md)。
