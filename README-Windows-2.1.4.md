# Enable Viacam (eviacam) 2.1.4 — Windows x64 社区构建（r2：原生分辨率追踪）

本包是开源项目 [Enable Viacam (cmauri/eviacam)](https://github.com/cmauri/eviacam) **v2.1.4** 源码的 Windows 64 位构建，面向 [issue #45](https://github.com/cmauri/eviacam/issues/45)。在 r1「支持 1920×1080@60 采集」的基础上，**r2 让动作识别（人脸检测 + 光流追踪）直接处理摄像头原生分辨率的帧**，只在处理耗时持续超出帧预算时逐级降低追踪分辨率。

- 上游版本：v2.1.4（commit `8c57f5298ee64894fee1f3645cc9eebc3c337d42`）
- 许可证：GNU GPL v3（见 `doc/license.txt` / `COPYING`）
- 修改后的源码：<https://github.com/LMKcn/eviacam>（分支 `eviacam-2.1.4-win64`）

## 一、怎么用

发布页提供两个成品，任选其一：

- **`eViacam-2.1.4-win64-1080p60-r2-Setup.exe`（推荐）**：双击安装，不需要管理员权限（装到当前用户目录），自动创建开始菜单和桌面快捷方式，可在“设置 → 应用”里卸载。
- **`eViacam-2.1.4-win64-1080p60-r2.zip`（免安装）**：把整个压缩包解压到任意文件夹（建议放 `D:\eViacam` 这类简单路径），双击其中的 `eViacam.exe`。

使用步骤：

1. 启动 `eViacam.exe`。不需要另外安装运行库（VC++ 运行库已随包提供）。
2. 画面出来后，用鼠标把蓝色跟踪框拖到脸上，然后从菜单 **File → Enable tracking** 开启控制。
3. 界面语言、热键、点击方式等在原版 `Configuration`（配置）里设置，与 2.1.0 一致；中文系统下自动显示中文界面。

> 如果电脑里还装着旧版 2.1.0 或 r1，请先退出旧版再启动本版；旧版保存在注册表 `HKCU\Software\eviacam\settings` 的配置会被本版沿用。
>
> 本软件没有购买代码签名证书，Windows 可能弹出“Windows 已保护你的电脑”（SmartScreen）。点 **“更多信息” → “仍要运行”** 即可。

## 二、r2 改了什么（相对 r1 的核心更新）

r1 只解决了“摄像头能以 1080p60 出图”，但画面进程序后仍被压回 320×240 再识别，高清细节白采了。r2 改为：

1. **原生分辨率直接进追踪管线**：采集线程把摄像头输出的 1920×1080 / 1280×720 / 640×480 等原始帧**不缩放**地送入人脸检测与光流追踪；只把界面小预览单独缩到 320×240，主窗口不会变成大窗，绘制开销不随分辨率增长。
2. **灵敏度与原版一致**：位移量按原版 320×240 基准归一化（`320/W`、`240/H`），同一物理头部动作在 1080p、720p、480p 追踪下得到的指针速度不变；人脸检测的最小脸尺寸也按画面高度等比缩放（`65/240`）。
3. **处理不过来时才逐级降分辨率**：采集线程逐帧测量“识别 + 鼠标输出 + 预览”的耗时（EMA 平滑）。当耗时连续 1.2 秒超过预算，就把**追踪分辨率**沿阶梯降一级，**摄像头采集模式和帧率保持不变**：
   - 1080 行起步：`1080 → 900 → 720 → 600 → 480 → 360 → 300 → 240`
   - 720 行起步：`720 → 600 → 480 → 400 → 320 → 240`
   - 480 行起步：`480 → 400 → 320 → 268 → 240`
   - 预算默认 = 采集帧间隔 × 85%（按打开摄像头时实测的帧率算；例如 60fps 约 14.2 ms，30fps 约 28.3 ms，10fps 约 85 ms）。降到 240 行后不再降；不会自动升回，避免来回抖动。
   - 切换追踪分辨率时会清空旧特征点、作废旧尺寸下的人脸检测结果并重新检测。
4. **可观测日志**：`%TEMP%\eviacam-camera.log` 里每约 2 秒有一行 `[tracker] tracking WxH (native ...): avg X ms/frame, Y frames/s, budget Z ms [native|reduced]`，发生降级时另有一行 `processing ... exceeds budget ... -> tracking resolution ... to ... (camera capture unchanged)`。反馈问题时请把该文件贴到 issue。
5. **配置项更完整**：新增 `budget_ms=`（手动指定每帧耗时预算，便于低延迟取向或测试降级链路）和 `adaptive=off`（始终原生分辨率追踪，不降级）；`mode=` 显式指定的模式即使实测帧率低于请求值（≥5fps）也会被采用（例如 USB 2.0 直通或老摄像头只给 720p@10，可写 `mode=1280x720@60` 强制以设备实际帧率原生追踪）；自动模式仍要求分辨率与帧率都达标。

采集部分（r1 起就有）：用 OpenCV 4.10 的 C++ `VideoCapture` 重写 Windows 采集（DirectShow 优先，Media Foundation 兜底）；自动模式依次尝试
`1920×1080@60 → 1920×1080@30 → 1280×720@60 → 1280×720@30 → 640×480@60 → 640×480@30 → 320×240@30`，每个模式先试 MJPG 再试 YUY2，两步都读帧并实测帧率，只有分辨率与帧率都达标才采用；全部失败则退回摄像头默认模式。

主窗口状态栏显示的 **FPS 是实时处理帧率**。如果摄像头以 1080p60 出图且电脑跟得上，这里应显示约 **58–60**；如果只有 ~30，请先看 `%TEMP%\eviacam-camera.log` 的 `selected:` 行确认摄像头实际给的是哪个模式。

## 三、摄像头模式配置（可选）

在 `eViacam.exe` 同目录新建文本文件 `eviacam-camera.txt`（UTF-8 或 ANSI 均可，一行一项，`#` 开头为注释）：

```ini
# 强制请求摄像头模式；不写这一行则自动协商
mode=1920x1080@60
# 压缩格式：MJPG / YUY2 / YUYV / NV12 / auto；不写=自动（先 MJPG 再 YUY2）
fourcc=auto
# 后端：dshow / msmf / auto；不写=auto（先 DirectShow 再 Media Foundation）
backend=auto
# 摄像头预览小窗口的尺寸，默认 320x240（不是追踪分辨率）
output=320x240
# 自适应追踪分辨率：on（默认，原生分辨率起步、过载逐级降）/ off（始终原生分辨率追踪）
adaptive=on
# 每帧处理耗时预算（毫秒）；不写或注释掉 = 自动（采集帧间隔的 85%）
# 想更激进地保住帧率可调小，例如 budget_ms=10；仅建议排障时设得极小
# budget_ms=20
```

也可以用环境变量临时覆盖：`EVIACAM_CAMERA_MODE`、`EVIACAM_CAMERA_FOURCC`、`EVIACAM_CAMERA_BACKEND`、`EVIACAM_CAMERA_OUTPUT`、`EVIACAM_CAMERA_ADAPTIVE`、`EVIACAM_CAMERA_BUDGET_MS`。

排查建议：

- 状态栏仍是 30fps：先试 `backend=msmf`；再试 `fourcc=YUY2`；最后把 `mode` 改成 `1280x720@60` 或 `640x480@60`（很多摄像头只在 720p 或 480p 下才给 60fps）。
- 想确认实际选中了什么模式：打开 `%TEMP%\eviacam-camera.log`（开始菜单地址栏输入 `%TEMP%` 回车），`selected:` 记录了后端、实际分辨率、实测帧率和 fourcc；`[tracker]` 行记录了追踪实际用的分辨率、每帧耗时与是否发生过降级。
- 如果第一次启动时摄像头画面全黑，稍等一两秒或重新插拔摄像头 USB；也可把 `backend` 换成另一个值再试。

## 四、已验证与未验证（如实说明）

**已在 Windows 11 x64 虚拟机（win11test，4 vCPU / 8 GB，主机 Integrated Camera 经 VMware USB 直通，USB 2.0 链路）上用真实摄像头实测：**

- 自动协商：该直通链路上 1080p/720p 请求只能拿到 1280×720@10.1fps，被自动模式拒绝；最终选中 `DSHOW 640x480 MJPG @ 30fps`（实测 29.7–30.0 fps）。启动协商约 8–10 秒。
- 原生 640×480 追踪：`avg 0.52–1.35 ms/frame`，持续 `30.0–30.5 frames/s`，预算约 28.6–30.6 ms，全程 `[native]`，没有触发降级；进程 CPU 开追踪后约为单核的 5–10%。
- 原生 1280×720 追踪：用 `mode=1280x720@60` 强制（设备实测给 10.1 fps，被采用），`[tracker] tracking 1280x720 (native 1280x720, adaptive on): avg 1.46–2.60 ms/frame, 10.0–10.5 frames/s, budget 84.03 ms [native]`，同样没有降级。
- 降级链路：用 `budget_ms=0.2`（故意极小的测试预算）实测 `640x480 → 534x400 → 428x320 → 358x268 → 320x240` 约 7 秒内逐级降完，每一步都写入日志，期间采集帧率保持约 30 fps；到 240 行后停在 `[reduced]`，未振荡也未继续降。
- 界面预览保持 320×240，主窗口大小正常；免安装目录直接运行正常。

**未验证 / 已知边界：**

- **没有真实的 1920×1080@60 物理摄像头可测**（虚拟机直通链路只给到 720p@10 / 480p@30）。因此“1080p60 能选中并稳定 60fps”“1080p 原生追踪的耗时与降级触发点”未经真机确认；按 720p 原生约 2 ms/帧估算，1080p 原生预计仍在数毫秒量级，但**请以您真机状态栏 FPS 与 `%TEMP%\eviacam-camera.log` 为准**并反馈。
- 测试中，虚拟机摄像头画面下 OpenCV 上游的 Haar 自动人脸检测（`haarcascade_frontalface_default.xml`）没有命中（原版即如此，与缩放无关）；光流特征点追踪在默认跟踪框上正常运行（20/20 特征点有效）。真机上的自动人脸定位与鼠标控制手感需您实测确认；如自动定位不灵，用鼠标把蓝框拖到脸上即可。
- 适用系统：Windows 10 / 11 x64（在 Win11 上测试；OpenCV 4.10 / wxWidgets 3.2 均官方支持 Win10）。
- 程序未签名，SmartScreen 提示属正常。

## 五、目录内容

```
eViacam.exe                     主程序
*.dll                           wxWidgets / OpenCV / VC++ 运行库
haarcascade_frontalface_default.xml   人脸检测模型（OpenCV 自带）
resources/                      点击栏图标与 xrc 界面资源
zh_CN/LC_MESSAGES/eviacam.mo    简体中文界面语言包（系统为中文时自动使用）
help/                           帮助文档
*.png, click.wav, click2.wav    关于框、向导与提示音资源
doc/                            许可证、NEWS 等
eviacam-camera.txt.example      可选配置示例（默认不生效，改名为 eviacam-camera.txt 后生效）
README-Windows-2.1.4.md         本说明
```

## 六、给开发者的构建说明

见 `BUILD-WINDOWS.md`。简而言之：

```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

依赖：Visual Studio 2022 Build Tools（MSVC v143 + Windows SDK）、wxWidgets 3.2.12 官方 `vc14x_x64` 预编译包、OpenCV 4.10.0 官方 Windows 预编译包。环境变量 `WXWIN`、`CVPATH` 或 CMake 缓存变量 `-DWXWIN=... -DCVPATH=...` 指向对应目录。改动头文件后请先删除 `build` 目录再全量编译（增量构建在本工程下可能漏编依赖头文件的 .cpp）。
