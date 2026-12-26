// 日志、配置文件注释的英文和日文。代码里照常写中文：Log("中文 %d", n) 会自动按界面语言换，
// 拼接用的片段写 Tr("中文")。新写一句就在这里加一行：X(中, 英, 日)，占位符（%d、%s…）的顺序三种语言要一样。
// tests/lang_test.cpp 会检查有没有漏翻的。
X("Wwise 还没初始化",
  "Wwise is not initialized yet",
  "Wwise が未初期化")
X("拿不到 Wwise 的锁",
  "could not acquire the Wwise lock",
  "Wwise のロックを取得できません")
X("：",
  ": ",
  "：")
X("；",
  "; ",
  "；")
X("已开启",
  "enabled",
  "有効")
X("sWwiseLib 虚表读不了",
  "sWwiseLib vtable is unreadable",
  "sWwiseLib の仮想関数テーブルを読み取れません")
X("sWwiseLib 虚表和预期不符（PostEvent 格是 %llx）",
  "sWwiseLib vtable differs from expected (PostEvent slot is %llx)",
  "sWwiseLib の仮想関数テーブルが想定と異なります（PostEvent は %llx）")
X("计数桩内存申请失败",
  "failed to allocate memory for the counting stubs",
  "カウント用スタブのメモリ確保に失敗")
X("改虚表失败",
  "failed to patch the vtable",
  "仮想関数テーブルの書き換えに失敗")
X("音效诊断：sWwiseLib 挂了 %d 个接口%s%s，读卸音效库%s",
  "Audio diagnostics: hooked %d sWwiseLib functions%s%s, sound bank load/unload: %s",
  "音声診断：sWwiseLib の関数 %d 個をフック%s%s、サウンドバンクの読込・解放：%s")
X("，这几格和预期不符只计数：",
  ", unexpected slots (counted only): ",
  "、想定と異なるため回数のみ記録：")
X("直接调 Wwise",
  "calls Wwise directly",
  "Wwise を直接呼び出し")
X("走游戏的包装（拿不到错误码）",
  "uses the game wrapper (no error codes)",
  "ゲーム側の関数を使用（エラーコード取得不可）")
X("rWwiseBank 虚表和预期不符",
  "rWwiseBank vtable differs from expected",
  "rWwiseBank の仮想関数テーブルが想定と異なります")
X("记录文件打不开",
  "cannot open the record file",
  "記録ファイルを開けません")
X("音效诊断：记录写到 audiodiag\\%s",
  "Audio diagnostics: recording to audiodiag\\%s",
  "音声診断：audiodiag\\%s に記録")
X("Wwise 接口：",
  "Wwise interface: ",
  "Wwise インターフェース：")
X("音效库资源：",
  "Sound bank resource: ",
  "サウンドバンク：")
X("电平计：",
  "Level meter: ",
  "レベルメーター：")
X("已开启，少了：",
  "enabled, missing: ",
  "有効、未取得：")
X("; Better-IN-Q 配置。面板里改的设置会自动存回这里；手改的话下次进游戏生效。\r\n\r\n",
  "; Better-IN-Q settings. Changes made in the panel are saved here. Manual edits take effect on the next game launch.\r\n\r\n",
  "; Better-IN-Q の設定。パネルでの変更は自動でここに保存されます。手動で編集した場合は次回のゲーム起動時に反映されます。\r\n\r\n")
X("重开时接的任务 ID，0 = 用上一次的任务，-1 = 无（不重开，原地套用）",
  "Quest ID to accept on restart. 0 = last quest, -1 = none (no restart, apply gear in place)",
  "リスタート時に受注するクエスト ID。0 = 直前のクエスト、-1 = なし（リスタートせずその場で適用）")
X("1 = 重置后回据点再接（慢，完全走正规流程）",
  "1 = return to base after the reset, then accept (slower, uses the normal flow)",
  "1 = リセット後に拠点へ戻ってから受注（遅いが通常の手順どおり）")
X("1 = 只接任务，不出发",
  "1 = accept the quest only, do not depart",
  "1 = 受注のみ、出発しない")
X("1 = 普通地图用翼龙起始",
  "1 = start by Wingdrake on normal maps",
  "1 = 通常マップを翼竜で開始")
X("重开时套用的全套（下面 [Set.名字]），空 = 不套",
  "Set applied on restart ([Set.name] below). Empty = none",
  "リスタート時に適用するセット（下の [Set.名前]）。空 = なし")
X("每次进任务都吃的猫饭（下面 [Food.编号]），0 = 不管",
  "Meal eaten on every quest ([Food.number] below). 0 = off",
  "毎回食べるネコ飯（下の [Food.番号]）。0 = 使用しない")
X("缩短转场黑屏",
  "Shorter black screens",
  "暗転を短縮")
X("面板不透明度 30~100",
  "Panel opacity, 30 to 100",
  "パネルの不透明度 30～100")
X("界面语言 Language / 言語: zh = 中文, en = English, ja = 日本語",
  "Interface language 界面语言 / 言語: zh = 中文, en = English, ja = 日本語",
  "表示言語 界面语言 / Language: zh = 中文, en = English, ja = 日本語")
X("面板里手柄按键的叫法：xbox 或 ps",
  "Gamepad button names in the panel: xbox or ps",
  "パネルに表示するボタン名：xbox または ps")
X("猫饭在面板里的顺序",
  "Order of the meals in the panel",
  "パネルでのネコ飯の並び順")
X("1 = 把游戏读的音效文件写进日志（排查用）",
  "1 = write the audio files read by the game to the log (troubleshooting)",
  "1 = ゲームが読み込む音声ファイルをログに記録（調査用）")
X("0 = 关掉黑龙开局脱衣装的修复（排查用）",
  "0 = turn off the fix for the mantle lost at the start of Fatalis (troubleshooting)",
  "0 = 黒龍戦の開始時に装衣が脱げる問題の修正を無効化（調査用）")
X("1 = 记录音效诊断（排查用）",
  "1 = record audio diagnostics (troubleshooting)",
  "1 = 音声診断を記録（調査用）")
X("; 手柄：A B X Y LB RB LT RT LS RS Up Down Left Right View Menu\r\n",
  "; Gamepad: A B X Y LB RB LT RT LS RS Up Down Left Right View Menu\r\n",
  "; コントローラー：A B X Y LB RB LT RT LS RS Up Down Left Right View Menu\r\n")
X("; 键盘：Ctrl Shift Alt F1~F12 A~Z 0~9 Num0~Num9 Num/ Num* Num- Num+ Num.（小键盘） Insert Delete Home End PageUp PageDown\r\n",
  "; Keyboard: Ctrl Shift Alt F1~F12 A~Z 0~9 Num0~Num9 Num/ Num* Num- Num+ Num. (numpad) Insert Delete Home End PageUp PageDown\r\n",
  "; キーボード：Ctrl Shift Alt F1~F12 A~Z 0~9 Num0~Num9 Num/ Num* Num- Num+ Num.（テンキー） Insert Delete Home End PageUp PageDown\r\n")
X("; 多个组合用 | 隔开\r\n",
  "; Separate multiple combinations with |\r\n",
  "; 複数の組み合わせは | で区切る\r\n")
X("重开",
  "Restart",
  "リスタート")
X("只重置回据点（不接任务）",
  "Reset to base only (does not accept a quest)",
  "拠点へのリセットのみ（受注しない）")
X("打开/关闭面板",
  "Open / close the panel",
  "パネルを開く / 閉じる")
X("音效诊断：标记音效异常的时刻",
  "Audio diagnostics: mark the moment something sounds wrong",
  "音声診断：異常を感じた時点を記録")
X("\r\n; 全套：Equip/Item 写游戏里的套装名字，或游戏列表里看到的编号\r\n",
  "\r\n; Sets: for Equip/Item, use the in-game loadout name or the number shown in the in-game list\r\n",
  "\r\n; セット：Equip/Item にはゲーム内のマイセット名、またはゲーム内の一覧に表示される番号を書く\r\n")
X(";[Set.示例]\r\n;Equip=1\r\n;Item=1\r\n;LinkRadial=0\r\n;Food=1\r\n;Quest=66845\r\n",
  ";[Set.Example]\r\n;Equip=1\r\n;Item=1\r\n;LinkRadial=0\r\n;Food=1\r\n;Quest=66845\r\n",
  ";[Set.例]\r\n;Equip=1\r\n;Item=1\r\n;LinkRadial=0\r\n;Food=1\r\n;Quest=66845\r\n")
X("套道具时联动快捷栏",
  "Link the radial menu when applying items",
  "アイテム適用時にショートカットを連動")
X("0 = 用上面的 QuestID，-1 = 无（原地套用）",
  "0 = use QuestID above, -1 = none (apply in place)",
  "0 = 上の QuestID を使用、-1 = なし（その場で適用）")
X("; 猫饭：HP 0~5（+0~+50） Stamina 0~2（+0/+25/+50） Attack/Defense/ElemRes 0~3（无/小/中/大） Skills 三个技能编号，-1 = 无\r\n",
  "; Meals: HP 0~5 (+0~+50), Stamina 0~2 (+0/+25/+50), Attack/Defense/ElemRes 0~3 (none/S/M/L), Skills = three skill numbers, -1 = none\r\n",
  "; ネコ飯：HP 0~5（+0~+50） Stamina 0~2（+0/+25/+50） Attack/Defense/ElemRes 0~3（なし/小/中/大） Skills はスキル番号3つ、-1 = なし\r\n")
X("配置文件读取失败，可能被其他程序占用",
  "cannot read the config file, another program may be using it",
  "設定ファイルを読み込めません。他のプログラムが使用中の可能性があります")
X("配置文件读取失败，且无法创建",
  "cannot read or create the config file",
  "設定ファイルの読み込みと作成に失敗しました")
X("user32 尚未加载",
  "user32 is not loaded yet",
  "user32 が未読み込み")
X("user32 中未找到光标函数",
  "cursor functions not found in user32",
  "user32 にカーソル関数が見つかりません")
X("光标：已替换 %s处的 %s",
  "Cursor: replaced in %s: %s",
  "カーソル：%sの %s を置換")
X("，",
  ", ",
  "、")
X(" 处",
  " places",
  " か所")
X("（GetCursorPos 未替换，面板打开时视角可能随鼠标转动）",
  " (GetCursorPos not replaced, the camera may follow the mouse while the panel is open)",
  "（GetCursorPos は未置換。パネル表示中にマウスで視点が動く可能性あり）")
X("打开",
  "open",
  "オープン")
X("查属性",
  "attributes",
  "属性取得")
X("查找",
  "find",
  "検索")
X("kernel32 未加载",
  "kernel32 is not loaded",
  "kernel32 が未読み込み")
X("文件：已替换 %s处的 %s",
  "Files: replaced in %s: %s",
  "ファイル：%sの %s を置換")
X("文件：%02u:%02u:%02u.%03u %s%s ",
  "Files: %02u:%02u:%02u.%03u %s%s ",
  "ファイル：%02u:%02u:%02u.%03u %s%s ")
X(" 不存在",
  " (missing)",
  " 存在しない")
X("文件：本秒其他 nativePC 查询 ",
  "Files: other nativePC lookups this second: ",
  "ファイル：この1秒間のその他の nativePC 参照 ")
X(" 次",
  " times",
  " 回")
X("读不了",
  "unreadable",
  "読み取り不可")
X("内存或跳板不够",
  "out of memory or trampoline space",
  "メモリまたはトランポリン領域が不足")
X("字节不符 ",
  "bytes do not match: ",
  "バイト列が不一致 ")
X("串在 ",
  "chained ahead of ",
  "連結：")
X("挂不上，已被改 ",
  "cannot hook, already modified by ",
  "フック不可、変更元：")
X("不明模块",
  "unknown module",
  "不明なモジュール")
X(" 前面 ",
  ", bytes ",
  " の前、バイト列 ")
X("（有）",
  " (yes)",
  "（あり）")
X("（无）",
  " (no)",
  "（なし）")
X("模块 %zu 个（K32Enum %d、快照 %d），导出 InputHookFor 的 %d 个：",
  "%zu modules (K32Enum %d, snapshot %d), %d exporting InputHookFor: ",
  "モジュール %zu 個（K32Enum %d、スナップショット %d）、InputHookFor をエクスポート %d 個：")
X("（位于其他插件之后）",
  " (after another plugin)",
  "（他のプラグインの後段）")
X("(无法读取)",
  "(unreadable)",
  "（読み取り不可）")
X("补丁：%s 未修改，当前值与原值不符（%s）",
  "Patch: %s not applied, current value differs from the original (%s)",
  "パッチ：%s は未適用、現在の値が元の値と異なります（%s）")
X(" 未修改（已被修改或版本不同）\n",
  " not applied (already modified or different game version)\n",
  " 未適用（変更済み、またはゲームのバージョン違い）\n")
X("补丁：%s 已应用",
  "Patch: %s applied",
  "パッチ：%s を適用")
X("游戏代码段读取失败",
  "failed to read the game code section",
  "ゲームのコード領域の読み取りに失敗")
X("启动：代码段就绪，等待 %llu ms",
  "Startup: code section ready after %llu ms",
  "起動：コード領域の準備完了、待機 %llu ms")
X("可执行内存申请失败",
  "failed to allocate executable memory",
  "実行可能メモリの確保に失敗")
X("挂钩：跳板内存 %p，距模块过远，经 .text 尾部中转（剩余 %zu 字节）",
  "Hooks: trampoline memory %p is too far from the module, relayed through the end of .text (%zu bytes left)",
  "フック：トランポリン領域 %p がモジュールから遠いため .text 末尾を経由（残り %zu バイト）")
X("挂钩：跳板内存 %p",
  "Hooks: trampoline memory %p",
  "フック：トランポリン領域 %p")
X("挂钩：%s 安装成功",
  "Hooks: %s installed",
  "フック：%s を設置")
X("挂钩：%s 安装失败：%s",
  "Hooks: %s failed: %s",
  "フック：%s の設置に失敗：%s")
X("挂钩：ApplyResetAndEquip 特征码 %zu 处%s",
  "Hooks: ApplyResetAndEquip signature found at %zu places%s",
  "フック：ApplyResetAndEquip のシグネチャ %zu か所%s")
X("（应为 1 处）",
  " (expected 1)",
  "（本来は 1 か所）")
X("挂钩：QuestLoad 特征码 %zu 处",
  "Hooks: QuestLoad signature found at %zu places",
  "フック：QuestLoad のシグネチャ %zu か所")
X("挂钩：%s 处字节不匹配：%s",
  "Hooks: bytes at %s do not match: %s",
  "フック：%s のバイト列が不一致：%s")
X("挂钩失败",
  "hook failed",
  "フック失敗")
X("·重开相关代码不匹配，可能是游戏版本不同或已被其他模组修改（同时开着 IN-Q.exe 也会这样）\n",
  "- Restart code does not match. The game version may differ or another mod changed it (running IN-Q.exe at the same time also causes this)\n",
  "・リスタート関連のコードが一致しません。ゲームのバージョン違い、または他の MOD による変更の可能性があります（IN-Q.exe を同時に起動している場合も同様）\n")
X("  ApplyResetAndEquip 特征码找到 ",
  "  ApplyResetAndEquip signature matches: ",
  "  ApplyResetAndEquip のシグネチャ ")
X(" 处\n",
  "\n",
  " か所\n")
X("  QuestLoad 特征码找到 ",
  "  QuestLoad signature matches: ",
  "  QuestLoad のシグネチャ ")
X(" 已被修改\n",
  " already modified\n",
  " は変更済み\n")
X("挂钩：MantleLoad 安装成功，衣装修复开启",
  "Hooks: MantleLoad installed, mantle fix on",
  "フック：MantleLoad を設置、装衣の修正はオン")
X("挂钩：MantleLoad 安装成功，衣装修复关闭（MantleFix=0，仅记录）",
  "Hooks: MantleLoad installed, mantle fix off (MantleFix=0, logging only)",
  "フック：MantleLoad を設置、装衣の修正はオフ（MantleFix=0、記録のみ）")
X("·衣装修复安装失败\n",
  "- Mantle fix failed to install\n",
  "・装衣の修正の設置に失敗\n")
X("·衣装修复未安装，该处已被其他模组修改（如 MantleRemover）\n",
  "- Mantle fix not installed, another mod already changed this code (such as MantleRemover)\n",
  "・装衣の修正は未設置。他の MOD（MantleRemover など）が同じ箇所を変更済み\n")
X("转场黑屏1",
  "black screen 1",
  "暗転1")
X("转场黑屏2",
  "black screen 2",
  "暗転2")
X("快速重置",
  "quick reset",
  "高速リセット")
X("开",
  "on",
  "オン")
X("关",
  "off",
  "オフ")
X("只接任务",
  "accept only",
  "受注のみ")
X("回据点再接",
  "return to base, then accept",
  "拠点に戻ってから受注")
X("直接重开",
  "restart directly",
  "直接リスタート")
X("%s：内存 %llu MB，句柄 %lu，窗口对象 %lu（峰值 %lu），GDI %lu；已重开 %d 次，%s",
  "%s: memory %llu MB, handles %lu, window objects %lu (peak %lu), GDI %lu; restarts %d, %s",
  "%s：メモリ %llu MB、ハンドル %lu、ウィンドウオブジェクト %lu（最大 %lu）、GDI %lu；リスタート %d 回、%s")
X("玩家数据读取失败",
  "failed to read player data",
  "プレイヤーデータの読み取りに失敗")
X("体力 %.0f/%.0f%s，动作 %u",
  "health %.0f/%.0f%s, action %u",
  "体力 %.0f/%.0f%s、アクション %u")
X("，倒地",
  ", fainted",
  "、力尽きた状態")
X("只重置回据点",
  "reset only",
  "リセットのみ")
X("重开：第 %d 次，距上次读盘 %lld 秒，场景 %d，柜台 %d，%s，%s",
  "Restart: #%d, %lld s since the last load, scene %d, counter %d, %s, %s",
  "リスタート：%d 回目、前回のロードから %lld 秒、シーン %d、受付 %d、%s、%s")
X("线程快照失败（err=%lu，本进程 %d 条，OpenThread err=%lu）",
  "thread snapshot failed (err=%lu, %d threads in this process, OpenThread err=%lu)",
  "スレッドのスナップショットに失敗（err=%lu、本プロセス %d 個、OpenThread err=%lu）")
X("，改用 NtGetNextThread，获取 %zu 条（状态 0x%08lx）",
  ", switched to NtGetNextThread, got %zu (status 0x%08lx)",
  "、NtGetNextThread に切替、%zu 個取得（ステータス 0x%08lx）")
X("线程：%s",
  "Threads: %s",
  "スレッド：%s")
X("、",
  ", ",
  "、")
X("线程：读盘后 %llu~%llu 秒，%zu 条线程共用 CPU %llu ms；场景 %d，已重开 %d 次，内存 %llu MB，句柄 %lu；占用最高：%s",
  "Threads: %llu to %llu s after loading, %zu threads used %llu ms of CPU; scene %d, restarts %d, memory %llu MB, handles %lu; highest: %s",
  "スレッド：ロード後 %llu～%llu 秒、%zu 個で CPU %llu ms；シーン %d、リスタート %d 回、メモリ %llu MB、ハンドル %lu；上位：%s")
X("触发点（%s）：命中 %lld 次，正常条件 %lld 次，备用条件 %lld 次，最近 rax %llx rbx %llx，正常条件%s；接任务点 %lld 次；场景 %d，柜台 %d",
  "Trigger point (%s): hits %lld, normal condition %lld, fallback condition %lld, last rax %llx rbx %llx, normal condition %s; accept point %lld; scene %d, counter %d",
  "トリガー（%s）：通過 %lld 回、通常条件 %lld 回、予備条件 %lld 回、直近 rax %llx rbx %llx、通常条件%s；受注箇所 %lld 回；シーン %d、受付 %d")
X("距上次 ",
  "last met ",
  "は前回から ")
X(" 秒",
  " s ago",
  " 秒")
X("从未出现",
  "never met",
  "は未成立")
X("启用备用条件",
  "fallback condition enabled",
  "予備条件を有効化")
X("衣装：调用 %lld 次（新增 %lld，跳过 %lld），调用方 %s，对象 %llx，rsi %llx，%s；场景 %d，重开步骤 %d",
  "Mantle: calls %lld (new %lld, skipped %lld), caller %s, object %llx, rsi %llx, %s; scene %d, restart step %d",
  "装衣：呼び出し %lld 回（新規 %lld、スキップ %lld）、呼び出し元 %s、オブジェクト %llx、rsi %llx、%s；シーン %d、リスタート手順 %d")
X("已执行（修复关）",
  "executed (fix off)",
  "実行（修正オフ）")
X("已执行",
  "executed",
  "実行")
X("已跳过",
  "skipped",
  "スキップ")
X("读取失败",
  "read failed",
  "読み取り失敗")
X("体力%d 耐力%d 攻击%d 防御%d 耐性%d 技能 %s/%s/%s",
  "health %d stamina %d attack %d defense %d resistance %d skills %s/%s/%s",
  "体力%d スタミナ%d 攻撃%d 防御%d 耐性%d スキル %s/%s/%s")
X("进入场景：场景 %d，任务 %lld，地图 %d，装备套装 %d，道具套装 %d，猫饭 %s，衣装修复%s",
  "Entered scene: scene %d, quest %lld, map %d, equipment loadout %d, item loadout %d, meal %s, mantle fix %s",
  "シーン開始：シーン %d、クエスト %lld、マップ %d、装備マイセット %d、アイテムマイセット %d、ネコ飯 %s、装衣の修正%s")
X("装备套装「%s」：第 %d 格",
  "Equipment loadout \"%s\": slot %d",
  "装備マイセット「%s」：%d 番目")
X("装备套装「%s」：位置不匹配，偏移 %+lld（第 %lld 格 %+lld）",
  "Equipment loadout \"%s\": position mismatch, offset %+lld (slot %lld %+lld)",
  "装備マイセット「%s」：位置が不一致、オフセット %+lld（%lld 番目 %+lld）")
X("装备套装「%s」：未找到",
  "Equipment loadout \"%s\": not found",
  "装備マイセット「%s」：見つかりません")
X("道具套装：顺序表无效，按默认顺序",
  "Item loadouts: order table is invalid, using the default order",
  "アイテムマイセット：順序表が無効なため既定の順序を使用")
X("道具套装「%s」：存放第 %d 格，显示第 %d 号",
  "Item loadout \"%s\": stored in slot %d, shown as number %d",
  "アイテムマイセット「%s」：保存位置 %d、表示番号 %d")
X("道具套装「%s」：未找到",
  "Item loadout \"%s\": not found",
  "アイテムマイセット「%s」：見つかりません")
X("状态：场景 %d，柜台 %d，读盘 %d，重开步骤 %d",
  "State: scene %d, counter %d, loading %d, restart step %d",
  "状態：シーン %d、受付 %d、ロード %d、リスタート手順 %d")
X("游戏：换装备套装 %ld 次",
  "Game: equipment loadout changed %ld times",
  "ゲーム：装備マイセット変更 %ld 回")
X("游戏：重置 %ld 次（菜单光标在第 %ld 项）",
  "Game: reset %ld times (menu cursor on item %ld)",
  "ゲーム：リセット %ld 回（メニューのカーソルは %ld 番目）")
X("游戏：接任务 %ld 次",
  "Game: quest accepted %ld times",
  "ゲーム：受注 %ld 回")
X("游戏：出发 %ld 次",
  "Game: departed %ld times",
  "ゲーム：出発 %ld 回")
X("玩家：体力上限 %.0f，当前 %.0f",
  "Player: max health %.0f, current %.0f",
  "プレイヤー：体力上限 %.0f、現在 %.0f")
X("猫饭：本机玩家在名册第 %d 格",
  "Meal: this player is in roster slot %d",
  "ネコ飯：自分は名簿の %d 番目")
X("猫饭：体力%d 耐力%d 攻击%d 防御%d 耐性%d 技能 %d,%d,%d（%s，重开步骤 %d）",
  "Meal: health %d stamina %d attack %d defense %d resistance %d skills %d,%d,%d (%s, restart step %d)",
  "ネコ飯：体力%d スタミナ%d 攻撃%d 防御%d 耐性%d スキル %d,%d,%d（%s、リスタート手順 %d）")
X("读盘中",
  "loading",
  "ロード中")
X("非读盘",
  "not loading",
  "ロード外")
X("猫饭：已记录当前猫饭",
  "Meal: current meal recorded",
  "ネコ飯：現在のネコ飯を記録")
X("猫饭：检测到游戏内用餐，以此为准",
  "Meal: eaten in game, takes priority",
  "ネコ飯：ゲーム内での食事を検出、こちらを優先")
X("猫饭：正常读盘，写入已应用的 %d 号",
  "Meal: normal loading, writing applied meal %d",
  "ネコ飯：通常のロード、適用中の %d 番を書き込み")
X("猫饭：正常读盘，保留现有猫饭，未写入 %d 号",
  "Meal: normal loading, current meal kept, meal %d not written",
  "ネコ飯：通常のロード、現在のネコ飯を維持し %d 番は書き込まない")
X("猫饭：读盘后位于据点，已恢复为读盘前的状态",
  "Meal: at base after loading, restored to the state before loading",
  "ネコ飯：ロード後は拠点のため、ロード前の状態に復元")
X("猫饭：已应用 %d 号",
  "Meal: meal %d applied",
  "ネコ飯：%d 番を適用")
X("猫饭：原地写入 %d 号",
  "Meal: wrote meal %d in place",
  "ネコ飯：%d 番をその場で書き込み")
X("重开：开始记录手柄与状态（%llu 秒）",
  "Restart: recording gamepad input and state (%llu s)",
  "リスタート：コントローラー入力と状態の記録を開始（%llu 秒）")
X("猫饭：当前猫饭未记录，跳过写入",
  "Meal: current meal not recorded, skipped",
  "ネコ飯：現在のネコ飯が未記録のため書き込みを省略")
X("音效：近身听声修复开启",
  "Audio: close-range hearing fix on",
  "音声：近距離聴取の修正はオン")
X("音效：近身听声开关的代码不匹配，修复未启用",
  "Audio: code of the close-range hearing switch does not match, fix not enabled",
  "音声：近距離聴取スイッチのコードが一致しないため修正は無効")
X("音效：近身听声停在关闭，读盘时已恢复",
  "Audio: close-range hearing was stuck off, restored while loading",
  "音声：近距離聴取がオフのままだったため、ロード中に復元")
X("音效：近身听声关闭超过 30 秒，已恢复",
  "Audio: close-range hearing was off for more than 30 s, restored",
  "音声：近距離聴取のオフが 30 秒を超えたため復元")
X("音效：近身听声 %d",
  "Audio: close-range hearing %d",
  "音声：近距離聴取 %d")
X("道具套装：联动快捷栏还原为 %d（还原前 %d）",
  "Item loadouts: radial menu link restored to %d (was %d)",
  "アイテムマイセット：ショートカット連動を %d に復元（復元前 %d）")
X("猫饭：接任务失败，原地写入 %d 号",
  "Meal: could not accept the quest, wrote meal %d in place",
  "ネコ飯：受注に失敗、%d 番をその場で書き込み")
X("道具套装：已套用第 %d 号（联动快捷栏 %d，原值 %d）",
  "Item loadouts: applied number %d (radial menu link %d, original %d)",
  "アイテムマイセット：%d 番を適用（ショートカット連動 %d、元の値 %d）")
X("道具套装：套用时重开步骤 %d，场景 %d",
  "Item loadouts: restart step %d, scene %d",
  "アイテムマイセット：リスタート手順 %d、シーン %d")
X("道具套装：进入任务后核对，套装共 %d 种道具，道具袋中有 %d 种，数量一致 %d 种",
  "Item loadouts: check after entering the quest: %d kinds in the loadout, %d in the pouch, %d with matching amounts",
  "アイテムマイセット：クエスト開始後の確認、マイセット %d 種、ポーチ内 %d 種、個数一致 %d 種")
X("读盘完",
  "After loading",
  "ロード完了")
X("首次读盘",
  "first load",
  "初回ロード")
X("猫饭：加载期间被清零 %d 次，已重写",
  "Meal: cleared %d times while loading, rewritten",
  "ネコ飯：ロード中に %d 回消去されたため再書き込み")
X("重开：步骤 %d 超时（%llu 秒），已复位",
  "Restart: step %d timed out (%llu s), reset",
  "リスタート：手順 %d がタイムアウト（%llu 秒）、初期化")
X("重开卡住",
  "restart stuck",
  "リスタート停止")
X("游戏尚未加载 dinput8",
  "the game has not loaded dinput8 yet",
  "ゲームが dinput8 を未読み込み")
X("dinput8 中未找到 DirectInput8Create",
  "DirectInput8Create not found in dinput8",
  "dinput8 に DirectInput8Create が見つかりません")
X("DirectInput 设备创建失败",
  "failed to create a DirectInput device",
  "DirectInput デバイスの作成に失敗")
X("DirectInput 已替换 ",
  "DirectInput replaced at ",
  "DirectInput を置換 ")
X("键鼠：%s",
  "Keyboard/mouse: %s",
  "キーボード・マウス：%s")
X("DirectInput 已替换",
  "DirectInput replaced",
  "DirectInput を置換済み")
X("；user32 尚未加载",
  "; user32 is not loaded yet",
  "；user32 が未読み込み")
X("；user32 中未找到按键查询函数",
  "; key state functions not found in user32",
  "；user32 にキー状態の関数が見つかりません")
X("键鼠：已替换 %s处的 %s",
  "Keyboard/mouse: replaced in %s: %s",
  "キーボード・マウス：%sの %s を置換")
X("键鼠：面板打开期间拦截 DirectInput 状态 %ld 次，事件 %ld 批",
  "Keyboard/mouse: blocked while the panel was open: %ld DirectInput states, %ld event batches",
  "キーボード・マウス：パネル表示中に DirectInput の状態 %ld 回、イベント %ld 件を遮断")
X("聊天框：%s",
  "Chat: %s",
  "チャット：%s")
X("面板：ImGui 断言失败，已跳过 %s:%d %s",
  "Panel: ImGui assertion failed, skipped %s:%d %s",
  "パネル：ImGui のアサート失敗を無視 %s:%d %s")
X("快捷键 %s：%s（%zu 组）%s%s",
  "Hotkey %s: %s (%zu combinations)%s%s",
  "ショートカットキー %s：%s（%zu 組）%s%s")
X("未设置",
  "not set",
  "未設定")
X("，无法识别：",
  ", not recognized: ",
  "、認識できない指定：")
X("快捷键 %s：组合键已按下，但同时按着 %s，未触发",
  "Hotkey %s: combination pressed together with %s, not triggered",
  "ショートカットキー %s：%s も同時に押されていたため実行せず")
X("%s：%s",
  "%s: %s",
  "%s：%s")
X("Better-IN-Q %s 启动",
  "Better-IN-Q %s started",
  "Better-IN-Q %s 起動")
X("配置：%s",
  "Config: %s",
  "設定：%s")
X("配置：QuestID=%d Reset=%d AcceptOnly=%d Wyvern=%d ActiveSet=%s Food=%d，全套 %zu 个，猫饭 %zu 个",
  "Config: QuestID=%d Reset=%d AcceptOnly=%d Wyvern=%d ActiveSet=%s Food=%d, %zu sets, %zu meals",
  "設定：QuestID=%d Reset=%d AcceptOnly=%d Wyvern=%d ActiveSet=%s Food=%d、セット %zu 個、ネコ飯 %zu 個")
X("手柄：XInput 未加载，手柄快捷键不可用",
  "Gamepad: XInput is not loaded, gamepad hotkeys are unavailable",
  "コントローラー：XInput が未読み込みのため、ショートカットキーは使用不可")
X("安装问题：\n%s",
  "Installation problems:\n%s",
  "設置時の問題：\n%s")
X("面板：%s",
  "Panel: %s",
  "パネル：%s")
X("手柄",
  "Gamepad",
  "コントローラー")
X("光标",
  "Cursor",
  "カーソル")
X("键鼠",
  "Keyboard/mouse",
  "キーボード・マウス")
X("文件",
  "Files",
  "ファイル")
X("音效诊断",
  "Audio diagnostics",
  "音声診断")
X("文件：已启用音效文件读取记录",
  "Files: logging of audio file reads is on",
  "ファイル：音声ファイルの読み込み記録を有効化")
X("按键：检测到 %s 按下（键盘上通常没有此键，可能由其他软件发送）",
  "Keys: %s was pressed (most keyboards do not have this key, another program may have sent it)",
  "キー：%s の入力を検出（通常のキーボードにはないキーのため、他のソフトが送信した可能性あり）")
X("音效诊断：标记 %d",
  "Audio diagnostics: mark %d",
  "音声診断：マーク %d")
X("快捷键：重开",
  "Hotkey: restart",
  "ショートカットキー：リスタート")
X("快捷键：只重置回据点",
  "Hotkey: reset only",
  "ショートカットキー：リセットのみ")
X("面板：重开",
  "Panel: restart",
  "パネル：リスタート")
X("面板：原地换上",
  "Panel: apply now",
  "パネル：今すぐ適用")
X("配置：启动时配置文件读取失败，本次不保存",
  "Config: the config file could not be read at startup, not saving this session",
  "設定：起動時に設定ファイルを読み込めなかったため、今回は保存しません")
X("配置：保存失败",
  "Config: save failed",
  "設定：保存に失敗")
X("IMM32 共 %lu 个，起始 %lu，每页 %lu，选中 %lu",
  "IMM32 total %lu, start %lu, per page %lu, selected %lu",
  "IMM32 全 %lu 個、先頭 %lu、1ページ %lu、選択 %lu")
X("TSF 共 %u 个，第 %u/%u 页，范围 %u~%u，选中 %u",
  "TSF total %u, page %u/%u, range %u~%u, selected %u",
  "TSF 全 %u 個、%u/%u ページ、範囲 %u~%u、選択 %u")
X("无",
  "none",
  "なし")
X("输入法：输入时长 %llu 秒，组字 %d，上屏 %d，WM_IME_CHAR %d，WM_CHAR %d，候选打开 %d；拼音 %d 次，候选 TSF %d 次 / IMM32 %d 次，每页最多 %d 个（%s）；键盘布局 %08llX（%s），TSF %s",
  "IME: typing time %llu s, compositions %d, commits %d, WM_IME_CHAR %d, WM_CHAR %d, candidate windows %d; composition text %d, candidates TSF %d / IMM32 %d, up to %d per page (%s); keyboard layout %08llX (%s), TSF %s",
  "IME：入力時間 %llu 秒、変換 %d、確定 %d、WM_IME_CHAR %d、WM_CHAR %d、候補表示 %d；読み %d 回、候補 TSF %d 回 / IMM32 %d 回、1ページ最大 %d 個（%s）；キーボード配列 %08llX（%s）、TSF %s")
X("无 IMM32 输入法文件",
  "no IMM32 IME file",
  "IMM32 の IME ファイルなし")
X("已接入",
  "connected",
  "接続済み")
X("接入失败",
  "connection failed",
  "接続失敗")
X("不可用",
  "unavailable",
  "使用不可")
X("面板：%s，本次运行停用",
  "Panel: %s, disabled for this session",
  "パネル：%s、今回の起動中は無効")
X("面板：已获取 D3D12 命令队列 %p",
  "Panel: got the D3D12 command queue %p",
  "パネル：D3D12 コマンドキューを取得 %p")
X("面板：ExecuteCommandLists 挂钩%s",
  "Panel: ExecuteCommandLists hook %s",
  "パネル：ExecuteCommandLists のフック%s")
X("成功",
  "succeeded",
  "成功")
X("失败",
  "failed",
  "失敗")
X("缓冲区格式已变更（可能启用了 HDR）",
  "the buffer format changed (HDR may have been turned on)",
  "バッファ形式が変更されました（HDR が有効になった可能性）")
X("面板：D3D12 初始化失败，面板不可用",
  "Panel: D3D12 initialization failed, the panel is unavailable",
  "パネル：D3D12 の初期化に失敗、パネルは使用不可")
X("面板：跳过非 D3D11/12 交换链（%ux%u）",
  "Panel: skipped a swap chain that is not D3D11/12 (%ux%u)",
  "パネル：D3D11/12 以外のスワップチェーンを除外（%ux%u）")
X("面板：ImGui 后端初始化失败",
  "Panel: ImGui backend initialization failed",
  "パネル：ImGui バックエンドの初期化に失敗")
X("面板：就绪，%s，窗口 %ldx%ld，缓冲 %ux%u×%u，格式 %d",
  "Panel: ready, %s, window %ldx%ld, buffer %ux%u×%u, format %d",
  "パネル：準備完了、%s、ウィンドウ %ldx%ld、バッファ %ux%u×%u、形式 %d")
X("面板：Present 重入（原函数 %p），钩子已被 Steam 覆盖层重复挂钩，即将栈溢出",
  "Panel: Present re-entered (original %p). The Steam overlay hooked it twice and the stack is about to overflow",
  "パネル：Present が再入（元の関数 %p）。Steam オーバーレイが二重にフックしており、スタックオーバーフロー直前")
X("面板：未获取到 D3D12 命令队列，面板不可用",
  "Panel: no D3D12 command queue obtained, the panel is unavailable",
  "パネル：D3D12 コマンドキューを取得できず、パネルは使用不可")
X("面板：未找到可用交换链，面板不可用",
  "Panel: no usable swap chain found, the panel is unavailable",
  "パネル：使用できるスワップチェーンがなく、パネルは使用不可")
X("面板：已关闭，Present 已还原",
  "Panel: closed, Present restored",
  "パネル：閉じました、Present を復元")
X("面板：已关闭，Present 已被其他模组接管，保留在调用链中",
  "Panel: closed, Present is now owned by another mod, staying in the call chain",
  "パネル：閉じました、Present は他の MOD が使用中のため呼び出し経路に残留")
X("窗口对象 %lu（峰值 %lu），GDI %lu（峰值 %lu）",
  "window objects %lu (peak %lu), GDI %lu (peak %lu)",
  "ウィンドウオブジェクト %lu（最大 %lu）、GDI %lu（最大 %lu）")
X("，本进程窗口 %d 个",
  ", %d windows in this process",
  "、本プロセスのウィンドウ %d 個")
X("临时窗口创建失败（测试，",
  "failed to create the temporary window (test, ",
  "一時ウィンドウの作成に失敗（テスト、")
X("）",
  ")",
  "）")
X("，窗口 ",
  ", window ",
  "、ウィンドウ ")
X("临时窗口创建失败 err=%lu，RegisterClass err=%lu",
  "failed to create the temporary window err=%lu, RegisterClass err=%lu",
  "一時ウィンドウの作成に失敗 err=%lu、RegisterClass err=%lu")
X("（",
  " (",
  "（")
X("，设备与交换链 ",
  ", device and swap chain ",
  "、デバイスとスワップチェーン ")
X("临时交换链创建失败 WARP hr=0x%08lx，显卡 hr=0x%08lx",
  "failed to create the temporary swap chain, WARP hr=0x%08lx, GPU hr=0x%08lx",
  "一時スワップチェーンの作成に失敗 WARP hr=0x%08lx、GPU hr=0x%08lx")
X("无窗口交换链创建失败（测试）",
  "failed to create the windowless swap chain (test)",
  "ウィンドウなしスワップチェーンの作成に失敗（テスト）")
X("面板：WARP 设备创建%s（%llu ms）",
  "Panel: WARP device creation %s (%llu ms)",
  "パネル：WARP デバイスの作成%s（%llu ms）")
X("完成",
  "completed",
  "完了")
X("创建设备",
  "create device",
  "デバイス作成")
X("获取工厂",
  "get factory",
  "ファクトリー取得")
X("创建交换链",
  "create swap chain",
  "スワップチェーン作成")
X("无窗口交换链创建失败（%s）hr=0x%08lx",
  "failed to create the windowless swap chain (%s) hr=0x%08lx",
  "ウィンドウなしスワップチェーンの作成に失敗（%s）hr=0x%08lx")
X("，来自其他插件",
  ", from another plugin",
  "、他のプラグインから取得")
X("其他插件正在创建临时交换链，等待超时（3 秒）",
  "another plugin is creating a temporary swap chain, timed out (3 s)",
  "他のプラグインが一時スワップチェーンを作成中、待機がタイムアウト（3 秒）")
X("，无窗口方式 ",
  ", windowless ",
  "、ウィンドウなし方式 ")
X("面板：%s，改用临时窗口",
  "Panel: %s, using a temporary window instead",
  "パネル：%s、一時ウィンドウに切替")
X("面板：Present 已挂钩（游戏调用处）",
  "Panel: Present hooked (at the game's call sites)",
  "パネル：Present をフック（ゲームの呼び出し箇所）")
X("面板：Present 调用处 %llx 挂钩失败：%s",
  "Panel: failed to hook the Present call site %llx: %s",
  "パネル：Present の呼び出し箇所 %llx のフックに失敗：%s")
X("面板：Present 调用处 %llx %s",
  "Panel: Present call site %llx %s",
  "パネル：Present の呼び出し箇所 %llx %s")
X("面板：Present 将在首次打开时挂钩",
  "Panel: Present will be hooked when the panel is first opened",
  "パネル：Present は初回表示時にフック")
X("面板：开始获取虚表",
  "Panel: getting the vtable",
  "パネル：仮想関数テーブルの取得を開始")
X("面板：虚表获取成功，耗时 %llu ms%s",
  "Panel: got the vtable in %llu ms%s",
  "パネル：仮想関数テーブルを取得、所要 %llu ms%s")
X("面板：%s；耗时 %llu ms%s；累计失败 %d 次，本次运行停用",
  "Panel: %s; took %llu ms%s; failed %d times, disabled for this session",
  "パネル：%s；所要 %llu ms%s；累計 %d 回失敗、今回の起動中は無効")
X("面板：%s；耗时 %llu ms%s；第 %d 次失败，下次打开时重试",
  "Panel: %s; took %llu ms%s; failure %d, will retry when opened again",
  "パネル：%s；所要 %llu ms%s；%d 回目の失敗、次に開くときに再試行")
X("面板：虚表修改失败，面板不可用",
  "Panel: failed to patch the vtable, the panel is unavailable",
  "パネル：仮想関数テーブルの書き換えに失敗、パネルは使用不可")
X("面板：ResizeBuffers1 挂钩失败（不影响 D3D11）",
  "Panel: failed to hook ResizeBuffers1 (does not affect D3D11)",
  "パネル：ResizeBuffers1 のフックに失敗（D3D11 には影響なし）")
X("面板：Present 已挂钩（原函数 %p）",
  "Panel: Present hooked (original %p)",
  "パネル：Present をフック（元の関数 %p）")
X("面板：渲染超时（8 秒），已关闭。Present 调用 %d 次；初始化：成功 %d，非游戏交换链 %d，等待 D3D12 队列 %d，前台非游戏窗口 %d（前台 %s，交换链 %s）；交换链不匹配 %d 次",
  "Panel: rendering timed out (8 s), closed. Present calls %d; init: succeeded %d, not the game swap chain %d, waiting for the D3D12 queue %d, another window in front %d (foreground %s, swap chain %s); swap chain mismatches %d",
  "パネル：描画がタイムアウト（8 秒）、閉じました。Present 呼び出し %d 回；初期化：成功 %d、ゲーム以外のスワップチェーン %d、D3D12 キュー待ち %d、前面が別ウィンドウ %d（前面 %s、スワップチェーン %s）；スワップチェーン不一致 %d 回")
X("手柄：已替换 %s处的 %s",
  "Gamepad: replaced in %s: %s",
  "コントローラー：%sの %s を置換")
X("游戏尚未加载 XInput",
  "the game has not loaded XInput yet",
  "ゲームが XInput を未読み込み")
X("游戏模块中未找到 XInputGetState 指针；",
  "no XInputGetState pointer found in the game module; ",
  "ゲームのモジュールに XInputGetState のポインターが見つかりません；")
X("已替换 ",
  "replaced at ",
  "置換 ")
X("手柄 %lu：5 秒读取 %u 次",
  "Gamepad %lu: read %u times in 5 s",
  "コントローラー %lu：5 秒間に %u 回読み取り")
X("手柄 %lu：未连接（%lu）",
  "Gamepad %lu: not connected (%lu)",
  "コントローラー %lu：未接続（%lu）")
X("手柄 %lu：%s",
  "Gamepad %lu: %s",
  "コントローラー %lu：%s")
X("手柄 %lu：按下 %s，游戏收到 %s",
  "Gamepad %lu: pressed %s, the game received %s",
  "コントローラー %lu：入力 %s、ゲームが受け取った入力 %s")
X("更新：%s失败（错误 %lu）",
  "Update: %s failed (error %lu)",
  "更新：%sに失敗（エラー %lu）")
X("解析地址",
  "parsing the address",
  "アドレスの解析")
X("初始化网络",
  "network initialization",
  "ネットワークの初期化")
X("连接",
  "connecting",
  "接続")
X("建立请求",
  "creating the request",
  "リクエストの作成")
X("连接 GitHub ",
  "connecting to GitHub",
  "GitHub への接続")
X("更新：GitHub 返回 %lu",
  "Update: GitHub returned %lu",
  "更新：GitHub の応答 %lu")
X("下载",
  "download",
  "ダウンロード")
X("更新：文件超过大小上限",
  "Update: the file exceeds the size limit",
  "更新：ファイルがサイズ上限を超過")
X("更新：下载中断（%zu / %lu 字节）",
  "Update: download interrupted (%zu / %lu bytes)",
  "更新：ダウンロードが中断（%zu / %lu バイト）")
X("更新：开始检查，当前版本 %s",
  "Update: checking, current version %s",
  "更新：確認を開始、現在のバージョン %s")
X("更新：未能从 GitHub 的回复中找到发布包",
  "Update: no release package found in the reply from GitHub",
  "更新：GitHub の応答に配布ファイルが見つかりません")
X("更新：已是最新版（GitHub 上是 %s）",
  "Update: already up to date (%s on GitHub)",
  "更新：最新版です（GitHub は %s）")
X("更新：下载 %s",
  "Update: downloading %s",
  "更新：ダウンロード %s")
X("更新：SHA-256 不一致，应为 %s，实为 %s",
  "Update: SHA-256 mismatch, expected %s, got %s",
  "更新：SHA-256 が不一致、期待値 %s、実際 %s")
X("更新：发布包中没有可用的插件文件",
  "Update: the package has no usable plugin file",
  "更新：配布ファイルに使用可能なプラグインがありません")
X("更新：说明文件未能更新",
  "Update: the readme files could not be updated",
  "更新：説明ファイルを更新できませんでした")
X("更新：已更新到 %s，重启游戏后生效",
  "Update: updated to %s, takes effect after restarting the game",
  "更新：%s に更新しました。ゲームの再起動後に反映")
X("更新：写入新文件失败（错误 %lu）",
  "Update: failed to write the new file (error %lu)",
  "更新：新しいファイルの書き込みに失敗（エラー %lu）")
X("更新：移开旧文件失败（错误 %lu）",
  "Update: failed to move the old file (error %lu)",
  "更新：古いファイルの移動に失敗（エラー %lu）")
X("更新：放置新文件失败（错误 %lu），已还原旧文件",
  "Update: failed to place the new file (error %lu), old file restored",
  "更新：新しいファイルの配置に失敗（エラー %lu）、古いファイルを復元")
X("更新：还原旧文件失败，旧文件在 BetterINQ\\update.old",
  "Update: failed to restore the old file, it is at BetterINQ\\update.old",
  "更新：古いファイルの復元に失敗。古いファイルは BetterINQ\\update.old にあります")
X("上",
  "Up",
  "上")
X("下",
  "Down",
  "下")
X("左",
  "Left",
  "左")
X("右",
  "Right",
  "右")
X("声音",
  "voice",
  "ボイス")
X("每帧",
  "frame",
  "フレーム")
X("总线入",
  "bus in",
  "バス入力")
X("总线出",
  "bus out",
  "バス出力")
X("设备",
  "device",
  "デバイス")
X("指令入队",
  "command queued",
  "コマンド登録")
X("指令执行",
  "command executed",
  "コマンド実行")
X("播放结束",
  "playback ended",
  "再生終了")
X("Better-IN-Q：这是测试版，测完请装回正式版",
  "Better-IN-Q: This is a test build. Please reinstall the release version after testing",
  "Better-IN-Q：これはテスト版です。テスト後は正式版を入れ直してください")
X("配置：界面语言 %s",
  "Config: interface language %s",
  "設定：表示言語 %s")
