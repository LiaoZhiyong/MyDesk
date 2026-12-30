# MyDesk · 桌面抽屉

轻量的 Windows 桌面应用启动器：**目录即分组，目录中的文件即条目**。

- 技术栈：**C++17 + Qt 5.15.2 Widgets（MSVC 2019 64-bit）+ CMake**
- 单进程原生程序，不使用 QML / WebView / Electron
- 默认配置：`%APPDATA%\MyDesk\config.json`
- 图标缓存：`%LOCALAPPDATA%\MyDesk\icons\`

界面原型见仓库根目录的 `index.html`、`styles.css`、`app.js`，本目录的 `src/` 是依据原型实现的正式 Qt Widgets 版本。

## 功能

- **原生无边框窗口**（默认宽度等于最小宽度 380px、自适应屏幕高度；支持鼠标拖动四边/四角缩放，内置最小尺寸 380 × 480）：保留 `WS_THICKFRAME` 并在 `WM_NCCALCSIZE` 中让客户区铺满窗口，去掉系统标题栏的同时由 **Windows 原生 DWM 绘制窗口阴影**；缩放通过 `WM_NCHITTEST` 命中 5px 不可见边框交由系统原生缩放循环处理，直角边缘、不透明窗口
- **自绘标题栏**：品牌区、设置、置顶、关闭到托盘（系统托盘菜单可退出）；拖动由主窗口统一处理（原生 `SetWindowPos`）
- **窗口吸附（类 IM 体验）**
  - 拖动过程中允许临时拖出屏幕边缘以便跨区移动，松手时回弹到当前工作区内并支持左 / 右 / 下贴边吸附
  - 松手时靠近屏幕左 / 右 / 下边缘自动贴边吸附
  - 拖拽时把光标一路推到顶、抵住物理屏幕最上边界（Windows 光标能到达的最高一行）才触发顶部吸附并自动上滑收纳；仅在屏幕内靠近或贴到顶部边缘不触发收纳（松手回弹为贴顶浮动窗口）。收纳后只在屏幕顶端保留 2px 触发条
  - 鼠标悬停触发条时窗口向下滑出，鼠标离开窗口范围后窗口上滑收纳；吸附期间窗口置顶，取消吸附后恢复原有置顶状态
  - 最小化 / 收起托盘 / 从托盘恢复时会自动取消顶部吸附，避免窗口停留在屏幕外
  - **窗口位置、尺寸与停靠记忆**：退出前尽量保存窗口位置、宽高与目标屏幕；下次启动恢复到原位置或顶部停靠状态（含 2px 收纳条 / 展开状态）。原屏幕拔出或坐标越界时自动回退到当前屏幕工作区内；拖动 / 缩放后 600ms 防抖写入，关闭、收起托盘或托盘退出时立即写入。截图模式不读取也不写入该记忆
- **图标渲染**
  - 应用图标按 **256px** 向系统提取（`IShellItemImageFactory`），再在内存中按实际显示尺寸用 **Lanczos3** 缩放并缓存（低分辨率图标高质量放大，大图标缩小）
  - **所有图标统一显示尺寸**：提取或裁剪透明边距后，按内容包围盒等比缩放到同一内容框（网格 44px / 列表 32px），小的放大、大的缩小；不透明方形图标在统一内容框内保留圆角裁切
  - 裁剪时忽略旧版 Shell 图标在 256px 画布外圈留下的低透明度杂边（alpha ≤ 128 不参与包围盒计算），避免“小图标外套一个大边框”
  - 子目录使用 **Windows 系统默认文件夹图标**（同样按 256px 提取并做统一裁切缩放），提取失败时回退矢量文件夹图标
  - 绘制阶段使用整数像素 1:1 绘制，不再在 96px→34.56px 之类的半像素位置做实时重采样
  - 网格采用随窗口宽度自适应的流式列数：单元格最小宽度 90px，列数与单元格宽度按可用宽度自动重排并保持整数像素定位（默认 380px 窗口为 4 列、单元格宽约 91px、左右各留 8px），宽度增减时图标按新列数换行
  - 滚动条为悬浮式：不占内容宽度，平时隐藏，鼠标移入列表且内容可滚动时显示在右侧边缘（圆角胶囊，可拖动）
  - **不再绘制常驻的图标圆角底框**：铺满式方形图标按内容框圆角裁切直接绘制，透明图标居中直接绘制，文件夹使用系统图标；应用与文件夹图标按轮廓附加柔和的下向投影（离线按缓存位图生成，不逐帧模糊）
  - **无常驻选中背景矩形**：鼠标按下时立即显示淡绿高亮反馈（列表另带左侧直角色条），松手后在约 320ms 内平滑渐隐；网格同样为点击短闪反馈；悬停不显示矩形；内部选中键保留用于键盘导航
  - 磁盘图标缓存键加入 `|256|v2`，旧的 96px 缓存会自动失效
- **字体与文字渲染**
  - **字体引擎按缩放方式自适应**（`theme.h` 的 `applyFontRendering`）：
    - 整数缩放（100% / 200%，Qt DPR 为整数）：GDI 引擎 + `PreferFullHinting` + `PreferAntialias`（`CLEARTYPE_QUALITY`），即 Win32 原生控件的 ClearType 亚像素抗锯齿 + 整像素 hinting；注意必须显式启用 `PreferAntialias` 且不能设置 `NoSubpixelAntialias`，否则 Qt 会退回灰度抗锯齿，小字号中文明显发虚、偏细
    - 非整数缩放（125% / 150%，Qt DPR 非整数）：DirectWrite 引擎 + `PreferVerticalHinting`（`CLEARTYPE_NATURAL`），因缩放变换下 GDI 字体度量与渲染不如 DirectWrite 均匀
  - **显式指定字体回退链**（`QFont::setFamilies`）：`Segoe UI Variable Text → Segoe UI → Microsoft YaHei UI → Microsoft YaHei`，与 HTML 原型 CSS 的 `font-family` 一致；只写 `QFont("Segoe UI")` 时 Qt 5.15 的 Windows 回退实际会选中 **宋体（SimSun）**，宋体小字号笔画细且没有真正粗体（只能合成加粗），这是此前中文“发虚”的主要原因
  - `DemiBold(600)` 映射为真实 `Bold(700)`，标题 / 应用名保持粗体层级；全部使用 Regular 会让小字号中文在 100% 缩放下显得细弱、层级不分
  - 中文最小字号为 12px（常规字重）：网格应用名与空分组按钮此前用 11px 粗体，雅黑在 11px 加粗时笔画粘连、ClearType 彩边明显，改为与底部状态栏一致的 12px 常规后笔画清晰
  - 如需对比旧引擎：启动前设置 `QT_QPA_PLATFORM=windows:fontengine=freetype` 使用 FreeType
  - 次级文字颜色按浅色主题略微加深
- **应用抽屉**
  - 顶部不再分标签页；搜索框通栏显示，底部状态栏右侧提供“添加分组”按钮；列表 / 网格切换按钮位于**每个分组标题栏右侧**（悬停分组标题时显示，点击只切换当前分组，状态写入配置持久记忆），底部状态栏不再放全局视图切换按钮
  - 分组抽屉可折叠、可全部折叠或展开；分组标题悬停后可打开该分组的映射目录，或点击删除按钮移除分组（需确认）
  - 列表模式：图标 + 名称 + “快捷方式 / 网址快捷方式 / 程序 / `<扩展名> 文件`”；子目录显示为文件夹行；默认紧凑行高 42px（大字号按字体度量自动增高）；分组正文采用统一的接近白色底色（`windowBg`，RGB 252/252/250，无渐变）
  - 网格模式：只显示图标与名称（名称预留两行空间，一行放不下自动换行并居中，两行仍放不下才以省略号截断；悬停显示完整名称）
  - 默认双击启动应用（自定义双击间隔：同一行两次点击松开间隔 ≤200ms 即触发，不跟随系统默认约 500ms）、双击文件夹调用系统资源管理器打开；设置中“启动方式”可切换为“单击运行”（单击选中即启动/打开，双击不会重复触发）；`↑` `↓` `←` `→` `Home` `End` `Enter` 键盘操作
- **搜索**：点击顶部搜索框输入关键字，搜索应用、分类、分组名与文件夹名；`Esc` 或向下键进入列表
- **分组排序**：按住分组标题栏（非右侧按钮区域）上下拖动即可调整分组先后顺序；拖动时原分组标题变淡、显示跟随鼠标的浮动标题与目标位置插入指示条，松手后生效；纯点击不拖动仍切换分组展开/折叠，分组顺序保存在配置 `groups` 数组顺序中持久记忆
- **添加分组**：底部状态栏右侧“添加分组”图标 → 填写分组名称并选择映射目录（目录选择使用系统文件夹对话框）；若选择目录时分组名称未填写，自动填入目录名称（提交时名称仍为空且目录有效也会取目录名称），已填写名称则保留不覆盖；校验空名称（目录为空时）、同名分组（含默认名称）、空目录、不存在的目录；点击空白处不会关闭弹窗，需点击“取消”或关闭按钮；提交后弹窗立即关闭，映射目录在后台线程扫描（快捷方式较多时不会阻塞界面），扫描完成后应用与文件夹自动显示
- **拖拽目录添加分组**：从资源管理器拖入一个或多个文件夹到窗口任意位置即可直接创建映射分组（弹窗打开期间忽略拖入）；分组名自动取目录名称（最长 16 字符），与已有分组或其他拖入目录同名时自动追加 ` 2`、` 3` 序号；已映射过的目录（不区分大小写/末尾斜杠）与同批重复目录自动跳过，仅文件或不存在的路径不接受拖入；创建后写入配置、清空搜索并在后台线程异步扫描，底部状态栏短暂显示新增/跳过提示
- **删除分组**：分组标题悬停后显示删除按钮，点击弹出确认层；确认后仅把分组从配置与工作台移出，不改动映射目录及其中文件，并同步更新目录监听与空状态
- **目录映射模型**
  - 每个分组独立映射一个目录，没有根目录
  - 扫描映射目录**第一层**：所有可见文件都会显示（`.lnk` / `.url` 解析目标与图标，`.exe` 作为程序，其余文件按扩展名显示系统关联图标与“`<扩展名> 文件`”，双击按系统默认关联打开）；子目录作为文件夹条目（不内置文件浏览）
  - `QFileSystemWatcher` 监听映射目录（持续变化时按节流间隔合并刷新，后台扫描并丢弃过期代次结果）；目录被删除后临时监听最近已存在父目录，目录恢复后自动重新扫描并接回监听
  - 已有分组不提供修改名称或映射目录的入口（按需求只新增、不修改）
- **Windows 集成**
  - `IShellLinkW` / `IPersistFile` 解析 `.lnk` 目标、参数、工作目录
  - `IShellItemImageFactory` 提取真实应用图标，按“文件路径 + 修改时间 + 大小”缓存在内存和 `%LOCALAPPDATA%\MyDesk\icons`；快捷方式解析结果与图标透明度判定同样有内存缓存，重复扫描时直接复用；缓存会校验快捷方式文件本身及目标/图标源的时间戳，快捷方式被编辑后自动重新提取图标
  - `ShellExecuteW` 启动应用、打开文件夹
  - 系统托盘：单击切换显示/隐藏，右键菜单可显示主窗口、打开配置目录或退出；首次关闭到托盘会有气泡提示；主窗口以 `WS_EX_TOOLWINDOW` 创建，不在任务栏显示图标，仅通过托盘访问
  - 命名互斥量实现单实例：再次启动会把已有窗口带到前台
  - 启动方式：设置页“启动方式”可选“双击运行”（默认）或“单击运行”，保存在配置 `launchMode`（`double` / `single`）中，立即生效；触发应用启动时图标显示沙漏遮罩，`ShellExecute` 成功接受启动命令后延迟 0.6s 移除（启动失败立即清除），期间拦截同一图标的重复触发
- 开机启动：设置页“开机启动”写入 `HKCU\Software\Microsoft\Windows\CurrentVersion\Run`，保留当前 exe 路径与 `--config` 自定义参数，启用前校验注册表实际值
- **版本号、新版本检测与在线升级**：
  - 版本号统一由 `CMakeLists.txt` 的 `project(MyDesk VERSION x.y.z)` 定义，写入生成的 `version.h`、Windows exe 版本资源与 `MyDesk.exe --version`；设置弹窗标题下方显示 `版本 vX.Y.Z`。
  - 启动 3.5 秒后自动检查 GitHub 最新 Release（每 6 小时复查一次，可在设置页“自动检查更新”或配置 `autoCheckUpdate` 关闭），也可从设置页“检查更新”或托盘右键菜单手动检查；命令行 `MyDesk.exe --check-update` 可直接输出检测结果。
  - 网络层使用系统原生 **WinHTTP**（Windows TLS / Schannel 与系统代理），便携包无需额外分发 Qt5Network 或 OpenSSL DLL。版本比较按数字段进行（忽略标签 `v` 前缀）。
  - 发现新版本时设置页显示“立即升级”按钮，托盘菜单项变为“升级到 vX.Y.Z”，并给出底部状态提示/托盘气泡（同一版本每次运行只提示一次）。下载 zip 到临时目录（优先使用 `api.github.com` 资产下载地址跳转 CDN，避免 `github.com` 网页域名解析异常，后备 `browser_download_url`），校验文件大小与 GitHub 提供的 SHA256 `digest`（若有），再启动独立的隐藏 PowerShell 脚本，由主程序保存配置退出、脚本等待进程结束后解压覆盖程序文件并携带原 `--config` 参数重启。升级日志写入 `%TEMP%\MyDesk-update.log`；若目录无写权限或下载失败，可一键打开 Release 页面手动下载。
  - 升级只替换程序目录中的便携文件，不修改 `%APPDATA%\MyDesk\config.json` 或自定义配置文件。Release 附件同时提供完整便携包 `MyDesk-windows-x64.zip`（供首次手动安装）和只含 `MyDesk.exe` 的小包 `MyDesk-exe.zip`（约 200 KB）；在线升级**优先下载 `MyDesk-exe.zip`**，解压后只覆盖 `MyDesk.exe` 不动 Qt DLL，旧 Release 没有小包时自动回退完整包 `MyDesk-windows-x64.zip`（也兼容任意 `.zip` 附件作为后备）。
  - **启动加速与临时优先级提升**：进程入口立即将进程优先级临时提升为 `HIGH_PRIORITY_CLASS`、主线程提升为 `THREAD_PRIORITY_ABOVE_NORMAL`（Windows 登录启动项仍由 Explorer 按自身顺序拉起，应用无法靠 Run 键值改变系统枚举先后，只能从进程调度优先级与自身耗时优化）；窗口先显示、首轮各分组目录在后台并行扫描，托盘延后到事件循环下一轮创建，设置页系统字体列表延迟到首次打开时才枚举。首轮扫描完成（或最长 8 秒兜底）即恢复原进程优先级与主线程普通优先级，驻留后不占用高优先级；本机真实 7 个映射目录实测首窗可见从约 998–1118ms 降到约 527–553ms
- **空状态**：首次运行无分组时的引导、搜索无结果、新建空分组提示与失效映射目录提示

## 构建

环境要求：

- Qt 5.15.2（`D:\Qt\5.15.2\msvc2019_64`）
- Visual Studio 2019 Build Tools（MSVC 14.29）与 Windows SDK
- CMake 3.16+

```powershell
cmake -S . -B build -G "Visual Studio 16 2019" -A x64 -DCMAKE_PREFIX_PATH="D:/Qt/5.15.2/msvc2019_64"
cmake --build build --config Release
```

产物：

- `build\Release\MyDesk.exe`
- `build\Release\MyDeskTests.exe`（后端测试）
- `build\Release\MyDeskUiTests.exe`（界面交互测试）

直接运行构建产物时需要让 Qt 的 `bin` 在 `PATH` 中，或使用下面已部署好的 `dist\`：

```powershell
$env:PATH = "D:\Qt\5.15.2\msvc2019_64\bin;$env:PATH"
.\build\Release\MyDesk.exe
```

## 运行

直接双击以下任一位置：

- `dist\MyDesk.exe`（推荐，独立便携目录）
- 或在 Qt Creator 13 中打开 `CMakeLists.txt`，选择 `Desktop Qt 5.15.2 MSVC2019 64bit` 套件运行

首次正式运行读取 `%APPDATA%\MyDesk\config.json`。当前机器已放入一份指向 `sample-data` 的演示配置，因此直接运行即可看到“工作常用 / 创意设计 / 开发工具 / 沟通协作 / 影音娱乐”五个分组。要回到首次运行空状态，删除该配置文件（或通过托盘右键菜单“打开配置目录”找到它）。若配置文件损坏无法解析，启动时会先将原文件备份为 `config.json.corrupt-<时间戳>.bak` 并在底部状态栏提示；若备份失败则进入只读保护、禁止覆盖原文件。配置保存失败时底部状态栏也会提示。

设置窗口中的“开机启动”会直接读写 `HKCU\Software\Microsoft\Windows\CurrentVersion\Run` 下的 `MyDesk` 值，指向当前正在运行的 `MyDesk.exe`（勾选启用、取消勾选关闭）；勾选状态会核对注册表目标是否就是当前 exe，避免移动目录后误报已启用。使用 `--config` / `MYDESK_CONFIG` 指定非默认配置时，启动项会附带 `--config` 参数。若要启用开机启动，建议从最终固定使用的目录（如 `dist\MyDesk.exe`）运行程序后再勾选。

## 部署（dist）

`dist/` 已按最小集合部署，不包含 SoftKeyboard、图片格式插件、SVG 模块等无关文件：

```
dist/
├─ MyDesk.exe                 （约 400 KB，以实际构建为准）
├─ qt.conf                    Prefix = . / Plugins = .
├─ Qt5Core.dll / Qt5Gui.dll / Qt5Widgets.dll
├─ platforms/qwindows.dll
└─ styles/qwindowsvistastyle.dll
```

不打包 `libEGL.dll` / `libGLESv2.dll`（ANGLE OpenGL 动态加载库）：MyDesk 仅使用 QWidget 光栅绘制与 GDI/DirectWrite 字体渲染，`Qt5Gui.dll` 也不静态链接这两个库；去掉后可省约 3.25 MiB 解压体积和约 1.3 MB ZIP 体积。仅当未来引入 `QOpenGLWidget` / QML / WebEngine 或强制 `QT_OPENGL=angle` 时才需放回。

注意：本机 Qt 5.15.2 下直接运行 `windeployqt` 会补丁 `Qt5Core.dll` 等文件，导致部署版启动报 `0xC0000139`。当前 `dist/` 使用的是**未打补丁的原始 Qt DLL + `qt.conf`**，已验证可脱离 `PATH` 直接运行。重新部署时按同样方式从 `D:\Qt\5.15.2\msvc2019_64\bin` 与 `plugins` 复制文件即可。

目标机器需要 Microsoft Visual C++ 2015–2022 Redistributable (x64)（开发机已安装）。

### 打包发布与在线升级（完整操作手册）

仓库约定：`origin` 为 `https://github.com/LiaoZhiyong/MyDesk.git`，默认分支为 **`master`**（远端另有一个历史遗留的 `main` 分支，不要往 `main` 推）。本机没有安装 `gh`，使用系统 `git`（Git Credential Manager 已缓存 GitHub 登录凭据）+ `curl` + GitHub REST API 完成发布。

1. **递增版本号并同步版本断言**
   - 修改 `CMakeLists.txt` 的 `project(MyDesk VERSION X.Y.Z ...)`（exe 文件版本、设置页版本号、`--version` 都自动取自这里）。
   - 同步修改 `src/tests.cpp` 中 `MYDESK_VERSION == "X.Y.Z"` 断言，以及 `src/ui_tests.cpp` 中 `versionLabel()` 包含 `"X.Y.Z"` 的断言，否则测试会因硬编码旧版本号失败。
   - 提交源码后如需更新线上文档可随代码一起推送，默认分支保持 `master`。

2. **构建、测试、打包**
   - 本机沙箱中 MSBuild 默认文件跟踪器可能报 `TRK0002`，构建需追加 `-- -p:TrackFileAccess=false`：
     ```bash
     cmake --build build --config Release -- -p:TrackFileAccess=false -m:2
     PATH="/d/Qt/5.15.2/msvc2019_64/bin:$PATH" ctest --test-dir build -C Release --output-on-failure
     ```
   - 运行打包脚本（PowerShell）：
     ```powershell
     powershell -ExecutionPolicy Bypass -File scripts\package-release.ps1 -SkipBuild -SkipDist
     ```
     - 不加 `-SkipBuild` 时脚本内部也会用 `-p:TrackFileAccess=false` 构建；`-SkipBuild` 用于刚手动构建完。
     - 加 `-SkipDist` 时完全不改动本地 `dist\`（用户从 `dist\MyDesk.exe` 手动测试在线升级时务必加）。不加时会尝试同步 `dist\MyDesk.exe`，文件被占用也不报错。
     - 脚本在 `build\release-stage\` 临时组包，自动剔除未使用的 ANGLE 库 `libEGL.dll` / `libGLESv2.dll`，保留未补丁 Qt DLL（**绝不要运行 `windeployqt`**），产出两个包：
       - 完整包 `build\release-assets\MyDesk-windows-x64.zip`（约 8.89 MB，供首次手动安装及旧客户端回退）
       - 单 exe 小包 `build\release-assets\MyDesk-exe.zip`（约 222 KB，只含 `MyDesk.exe`；在线升级优先下载它，只替换主程序不动 Qt DLL）

3. **推送提交与标签**
   - 先尝试普通 `git push`；若本机出现 `github.com` 连接超时/重置（DNS 污染到不可用 IP），且报 `Unsupported SSL backend 'openssl'`，原因是系统级 `http.sslbackend=openssl` 而本机 Git 只编译了 `schannel` 后端。使用下面的临时参数（不改全局配置；`20.27.177.113` 若失效，用 `curl -s -o /dev/null -w "%{http_code}" --connect-timeout 6 --resolve github.com:443:<候选IP> https://github.com` 测试返回 200 的其他 GitHub IP 替换）：
     ```bash
     export GCM_INTERACTIVE=always GIT_TERMINAL_PROMPT=0
     git -c http.version=HTTP/1.1 -c http.sslBackend=schannel -c http.curloptResolve="github.com:443:20.27.177.113" push origin master
     git tag -a vX.Y.Z -m "MyDesk vX.Y.Z"
     git -c http.version=HTTP/1.1 -c http.sslBackend=schannel -c http.curloptResolve="github.com:443:20.27.177.113" push origin refs/tags/vX.Y.Z
     ```

4. **创建 GitHub Release 并同时上传两个附件**
   - 调用 `POST https://api.github.com/repos/LiaoZhiyong/MyDesk/releases`（`api.github.com` 一般可直接连通）：`tag_name` 为 `"vX.Y.Z"`、`target_commitish` 为 `"master"`、`draft: false`、`prerelease: false`（在线升级请求的是 `/releases/latest`，只有非草稿、非预发布 Release 才会被返回）。
   - 鉴权 token 从凭据管理器读取、不要打印到日志：在 Bash 中执行 `cred=$(printf "protocol=https\nhost=github.com\n\n" | GCM_INTERACTIVE=never git credential fill)`，提取 `username` / `password` 后用 `curl -u "$user:$pass"`。
   - 附件上传必须用系统 `curl` POST 到 `https://uploads.github.com/repos/LiaoZhiyong/MyDesk/releases/<release_id>/assets?name=<文件名>`（带 `Content-Type: application/zip` 和 `--data-binary "@路径"`）。**不要用 Python `urllib` 上传**：Python OpenSSL 对 `uploads.github.com` 报过证书链校验失败；Python `urllib` 调 `api.github.com` 创建 Release 没问题。
   - 两个附件名必须严格是 `MyDesk-exe.zip` 和 `MyDesk-windows-x64.zip`（客户端按名称匹配小包，再回退完整包）。GitHub 自动生成的 Source code zip 不在 `assets` 列表里，客户端不会误选，但也不要只靠它。
   - 上传后用 `GET .../releases/latest` 验证：`tag_name` 为刚发布的标签、`draft=false`，两个附件 `state` 都是 `uploaded`，大小（`size`）与 `digest`（`sha256:...`）与本地包一致。替换同名旧附件时需先 DELETE 旧 asset id 再上传（删除到上传完成之间该附件短暂不存在，避免频繁覆盖）。

5. **升级衔接注意**
   - 旧客户端内置旧附件选择逻辑，只有运行包含新逻辑的客户端后，后续升级才会优先下载 `MyDesk-exe.zip`。
   - 在线升级只覆盖包内文件、不删除目标目录旧文件，也不触碰 `%APPDATA%\MyDesk\config.json` 或 `--config` 指定的配置。若升级后未自动重启，查看 `%TEMP%\MyDesk-update.log`。

## 实测数据（本机 Release）

| 项目 | 结果 |
|---|---|
| 可执行文件 | 约 400 KB（随代码规模变化，以实际构建为准） |
| 部署目录（未压缩） | 约 23 MiB（随 exe 版本略有变化） |
| 部署目录 zip（最优压缩） | 约 9.97 MiB（10,453,409 字节） |
| 运行内存（含托盘，启动 4 秒后） | 工作集 42.7 MiB / 私有 18.5 MiB |
| 进程数 / 线程数 | 1 / 约 14 |
| 单实例 | 第二次启动约 0.1 秒内退出，原进程保留 |

内存随界面内容与系统环境会有波动；以上是当前演示配置下的实测值。

## 测试

```powershell
# 后端：配置读写、目录扫描、.lnk/.url 解析、图标提取、ShellExecute 启动
$env:PATH = "D:\Qt\5.15.2\msvc2019_64\bin;$env:PATH"
$env:QT_QPA_PLATFORM = "offscreen"
.\build\Release\MyDeskTests.exe

# 界面：真实 MainWindow / AppListView / 添加分组弹窗的鼠标、键盘交互
$env:PATH = "D:\Qt\5.15.2\msvc2019_64\bin;$env:PATH"
Remove-Item Env:\QT_QPA_PLATFORM -ErrorAction SilentlyContinue
.\build\Release\MyDeskUiTests.exe

# 也可通过 CTest 一次运行两组测试（确保 Qt bin 已加入 PATH）
ctest --test-dir build -C Release --output-on-failure
```

最近一次结果：`MyDeskTests` 134 通过 / 0 失败；`MyDeskUiTests` 201 通过 / 0 失败；`ctest` 2/2 通过。测试目标已注册到 CTest（后端 offscreen、界面默认 Windows 平台，测试超时分别 120s / 180s）。

界面交互测试覆盖：

- 列表与网格中的双击启动 / 打开文件夹坐标命中
- 网格流式布局：窗口加宽到 500px 变为 5 列、缩窄到 380px 仍为 4 列（90px 单元格占满宽度），图标换行后命中坐标同步更新
- 分组折叠、打开分组目录、删除分组标题按钮命中
- 搜索计数、`Esc` 清空搜索、无分组空状态绘制
- 分组标题栏右侧视图切换按分组独立切换并写入配置，其余分组不受影响
- 添加分组弹窗的空名称、重名、目录不存在校验与路径规范化；点击空白处不关闭、点击“取消”直接关闭
- 通过搜索框右侧的添加分组图标在真实 `MainWindow` 中添加分组并写入配置文件，新增分组的目录扫描在后台线程完成并刷新列表
- 拖拽目录到窗口或子控件快速创建分组：同名自动加序号、已映射目录与同批重复目录跳过、仅文件/不存在目录拒绝、弹窗打开期间忽略拖入
- 删除确认层的取消 / 确认行为，以及 `MainWindow` 删除分组后配置、视图与映射目录状态
- 原生窗口四边 / 四角缩放命中（`WM_NCHITTEST`）与内置最小尺寸约束（`WM_GETMINMAXINFO` 与 Qt 下限）
- 窗口拖动出工作区后松手回弹、左 / 右下边缘吸附、拖到顶部收纳并保留触发条、悬停触发条下滑展开、离开窗口上滑收纳与重新触发，以及弹窗打开时顶部收纳窗口不误收起
- 损坏配置备份与原文件保护、保存失败提示；启动时持久化置顶原生 `WS_EX_TOPMOST` 生效；最大化客户区保持在显示器工作区内
- 双击手势与按下行绑定、滚动条滑块重叠区不误启动、弹窗按钮双击不穿透到下方列表；网格上下键按列移动、未悬停标题按钮热区不误触、20px 大字号行高与命中区域自适应
- 覆盖层 Tab 焦点闭环与背景控件禁用、关闭后焦点归还列表、覆盖层期间搜索状态同步；确认卡片内部点击不误关；设置页回车切换开机启动复选框
- 无常驻选中高亮：按下时高亮、松手渐隐并在动画结束后恢复底色（列表与网格像素级断言），内部键盘选中键保留
- 窗口位置/尺寸防抖保存与关闭立即落盘、重启恢复位置与尺寸（仅按目标屏幕可用工作区的中心点比例 `centerXRatio/centerYRatio` 与尺寸比例 `widthRatio/heightRatio` 保存与恢复，基于 Qt 逻辑像素自适应分辨率与 DPI 变化；按同名屏幕优先匹配，无比例字段的旧像素配置不再兼容），越界坐标回退、顶部停靠收纳条/展开状态恢复、截图模式不写窗口记忆；首轮目录扫描异步完成信号、设置字体候选仅在首次打开后加载
- 后端失败加载保留原状态、`.url` UTF-16LE/BE / UTF-8 / ANSI 编码、仅 SYSTEM 属性文件过滤、负缓存不固化、回退启动参数与目标目录工作目录
- 开机启动隔离注册表值验证 `--config` 自定义参数与旧 exe 路径识别；目录持续变化时节流刷新、映射目录被移除与重建后自动恢复扫描和监听

## 截图模式（开发 / 取证用）

`MyDesk.exe` 支持一组不显示在界面上的命令行参数，便于离屏或脚本取图：

```powershell
.\dist\MyDesk.exe --config sample-data\config.json --screenshot out.png --height 820
.\dist\MyDesk.exe --config sample-data\config.json --view grid --screenshot grid.png
.\dist\MyDesk.exe --config sample-data\config.json --search "设计" --screenshot search.png
.\dist\MyDesk.exe --config sample-data\config.json --modal --screenshot modal.png
```

| 参数 | 说明 |
|---|---|
| `--config <path>` | 指定配置文件（不使用 `%APPDATA%` 默认路径） |
| `--screenshot <file>` | 渲染客户端窗口到 PNG 后退出（不创建托盘、不占用单实例锁；PNG 不含系统窗口阴影） |
| `--view list\|grid` | 截图时临时切换所有分组视图（不写回配置） |
| `--search <text>` | 截图时预填搜索 |
| `--modal` | 截图时打开“添加分组”弹窗 |
| `--settings` | 截图时打开“设置”弹窗 |
| `--check-update` | 不打开窗口，检查 GitHub 最新 Release 并输出结果后退出（诊断用，也可用 `--version` 查看当前版本号） |
| `--select <name>` | 截图时选中指定名称的应用 |
| `--height <px>` | 截图时覆盖窗口高度 |
| `--no-tray` | 禁用托盘图标 |
| `--allow-multiple` | 调试用：跳过单实例检测，可同时运行多个测试实例 |

`--screenshot` 需要系统桌面会话（使用默认 Windows 平台插件与 GDI ClearType 字体引擎）；`QT_QPA_PLATFORM=offscreen` 下 Qt 读不到系统字体，中文不会显示，仅适合作后端测试。

## 工程结构

```
src/
├─ main.cpp              入口、命令行、单实例互斥量
├─ mainwindow.h/.cpp     主窗口装配、主题、交互、托盘、目录监听、配置保存
├─ chrome.h/.cpp         标题栏、搜索框、底部状态栏
├─ addgroupoverlay.h/.cpp 添加分组弹窗（窗口内覆盖层 + 校验 + 目录选择）
├─ confirmoverlay.h/.cpp 删除分组确认层（窗口内覆盖层 + 危险操作确认）
├─ applistview.h/.cpp    列表/网格自绘视图：分组抽屉、吸顶标题、滚动、键盘与鼠标交互
├─ appstate.h/.cpp       数据模型、JSON 配置、目录扫描、.lnk/.url 解析、图标缓存、ShellExecute
├─ icondraw.h/.cpp       全部界面图标的矢量绘制（无 SVG/图片依赖）
├─ theme.h               浅色颜色表与字体辅助
└─ tests.cpp / ui_tests.cpp 后端与界面自动化测试
sample-data/             真实快捷方式复制的演示分组目录 + config.json
resources/               app.ico / app.rc.in（Windows 图标与版本信息）
index.html/styles.css/app.js  HTML 界面原型
dist/                    可直接运行的部署目录
```

## 配置格式

`%APPDATA%\MyDesk\config.json`：

```json
{
  "version": 1,
  "view": "list",
  "pinned": false,
  "autoCheckUpdate": true,
  "window": {
    "x": 120, "y": 80, "width": 380, "height": 820,
    "dockedTop": false, "dockedCollapsed": false, "screenName": "\\\\.\\DISPLAY1"
  },
  "groups": [
    { "id": "g-work", "name": "工作常用", "path": "D:\\MydeskApps\\工作常用", "expanded": true }
  ]
}
```

- 每个分组的列表 / 网格视图（`groups[].view`）、折叠状态、新增分组都会写回配置；根级 `view` 作为新分组与搜索结果分区的默认视图；扫描到的应用与文件夹不写入配置
- `window` 保存上次窗口的逻辑坐标、尺寸、所在屏幕名与顶部停靠/收纳状态；读取时会按当前已连接显示器和工作区做边界校验，旧配置没有 `window` 字段时按默认居中位置启动
- 收藏与最近使用功能已移除；旧配置里遗留的 `favorites` / `recent` 字段读取时忽略，下次保存会自动清理

## 已知边界

- 仅扫描每个分组映射目录的第一层；更深层目录只显示文件夹条目，双击交给系统资源管理器，不做内嵌浏览
- 显示映射目录下第一层的全部可见文件（含 `.bat` / `.cmd` / `.msi` / 文档等任意类型）；隐藏文件与系统文件不显示；未关联扩展名的文件双击时由 Windows 提示选择打开方式
- 不修改映射目录中的任何文件，不在应用内移动或删除文件
- 按需求，已有分组不提供改名或更换映射目录的入口；删除分组只移出工作台配置，不会删除映射目录及其中文件
- 图标缓存只增不减；目标程序升级导致图标变化时会按修改时间生成新缓存
- `sample-data` 中的 `.lnk` 来自本机开始菜单，演示配置使用绝对路径，移动工作区目录后需要更新演示配置
- Windows 10 下窗口为直角边缘：实测自绘透明圆角窗口会失去原生阴影，而 `SetWindowRgn` 圆角区域同样会让 DWM 阴影消失，因此优先保留原生阴影与不透明窗口的文字清晰度
- 在线升级面向 Windows 便携 zip 目录，替换程序文件依赖系统自带 Windows PowerShell（`Expand-Archive`）；尚未包含全局快捷键、安装程序与代码签名
