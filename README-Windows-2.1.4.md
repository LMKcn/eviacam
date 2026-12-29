# Enable Viacam (eviacam) 2.1.4 — Windows x64 社区构建

本包是开源项目 [Enable Viacam (cmauri/eviacam)](https://github.com/cmauri/eviacam) **v2.1.4** 源码的 Windows 64 位构建，并加入了 **1920×1080@60fps 摄像头模式协商**，面向 [issue #45](https://github.com/cmauri/eviacam/issues/45) 的需求。

- 上游版本：v2.1.4（commit `8c57f5298ee64894fee1f3645cc9eebc3c337d42`）
- 许可证：GNU GPL v3（见 `doc/license.txt` / `COPYING`）
- 修改后的源码：<https://github.com/LMKcn/eviacam>（分支 `eviacam-2.1.4-win64`）

## 一、怎么用

发布页提供两个成品，任选其一：

- **`eViacam-2.1.4-win64-1080p60-Setup.exe`（推荐）**：双击安装，不需要管理员权限（装到当前用户目录），自动创建开始菜单和桌面快捷方式，可在“设置 → 应用”里卸载。
- **`eViacam-2.1.4-win64-1080p60.zip`（免安装）**：把整个压缩包解压到任意文件夹（建议放 `D:\eViacam` 这类简单路径），双击其中的 `eViacam.exe`。

使用步骤：

1. 启动 `eViacam.exe`。不需要另外安装运行库（VC++ 运行库已随包提供）。
2. 画面出来后，用鼠标把蓝色跟踪框拖到脸上，然后从菜单 **File → Enable tracking**（开始追踪）开启控制。
3. 界面语言、热键、点击方式等在原版 `Configuration`（配置）里设置，与 2.1.0 一致；中文系统下自动显示中文界面。

> 如果电脑里还装着旧版 2.1.0，请先退出旧版再启动本版；旧版保存在注册表 `HKCU\Software\eviacam\settings` 的配置会被本版沿用。
>
> 本软件没有购买代码签名证书，Windows 可能弹出“Windows 已保护你的电脑”（SmartScreen）。点 **“更多信息” → “仍要运行”** 即可。

## 二、这次改了什么（只为让 1080p60 摄像头真正可用）

原版 2.1.4 Windows 采集路径写死请求 **320×240@30fps**，且使用已被 OpenCV 4 移除的旧 C 接口 `cvCreateCameraCapture`，所以：

- 官方只有源码 tag，没有 2.1.4 的 Windows 成品；
- 即使拿 2.1.4 源码自己编译，现代摄像头（尤其是 1080p60 型号）也未必能在 60fps 模式下被打开。

本构建的改动：

1. **重写 Windows 摄像头采集**（`creavision/crvcamera_cv.cpp`）：改用 OpenCV 4.10 的 C++ `VideoCapture`（DirectShow 为主，Media Foundation 兜底）。
2. **自动协商高帧率采集模式**，依次尝试：
   `1920×1080@60` → `1280×720@60` → `640×480@60` → `1280×720@30` → `640×480@30`；
   每个模式先试 **MJPG** 再试 **YUY2**，两步都读帧并实测帧率，只有分辨率与帧率都达标才采用。
3. **采集在摄像头原生分辨率，追踪在 320×240 进行**：高清帧在程序内部缩小后再交给原版人脸追踪算法，界面大小和 CPU 占用与原版基本一致。
4. 以上任何一步失败都会自动退到摄像头默认模式，保证普通 30fps 摄像头也能照常使用。
5. 首次打开摄像头时可能多花 1–5 秒用于探测模式，属正常现象。

主窗口状态栏显示的 **FPS 是实时处理帧率**：如果摄像头真的以 1080p60 出图并且电脑处理得过来，这里应显示约 **58–60**；如果仍显示 ~30，说明摄像头没有接受 60fps 模式（见下一节排查）。

## 三、摄像头模式配置（可选）

在 `eViacam.exe` 同目录新建文本文件 `eviacam-camera.txt`（UTF-8 或 ANSI 均可，一行一项，`#` 开头为注释）：

```ini
# 强制请求摄像头模式；不写这一行则自动协商
mode=1920x1080@60
# 压缩格式：MJPG / YUY2 / YUYV / NV12 / auto；不写=自动（先 MJPG 再 YUY2）
fourcc=auto
# 后端：dshow / msmf / auto；不写=auto（先 DirectShow 再 Media Foundation）
backend=auto
# 送给追踪算法的画面尺寸，默认 320x240，一般不要改
output=320x240
```

排查建议：

- 状态栏仍是 30fps：先试 `backend=msmf`；再试 `fourcc=YUY2`；最后把 `mode` 改成 `1280x720@60` 或 `640x480@60`（很多摄像头只在 720p 或 480p 下才给 60fps）。
- 想确认实际选中了什么模式：打开 `%TEMP%\eviacam-camera.log`（开始菜单地址栏输入 `%TEMP%` 回车），最后一条 `selected: ...` 记录了后端、实际分辨率、实测帧率和 fourcc。
- 如果第一次启动时摄像头画面全黑，稍等一两秒或重新插拔摄像头 USB；也可把 `backend` 换成另一个值再试。

## 四、已验证与未验证（如实说明）

- 已验证：在 Windows 11 x64 虚拟机（无物理摄像头）上，本包可**正常安装/解压、启动到主界面**；此前构建链为 VS 2022 Build Tools（MSVC 14.44）+ wxWidgets 3.2.12 x64 + OpenCV 4.10.0；在无摄像头时会像原版一样弹出“Not detected any camera. Aborting”。
- **未验证**：开发环境没有 1920×1080@60 的物理摄像头，未能实测 60fps 模式协商与人脸追踪的实际流畅度。代码逻辑、API 调用和失败回退路径已按 OpenCV 4.10 的 DirectShow / MSMF 后端实现，但最终是否能在您的摄像头上跑到 60fps，请以状态栏 FPS 和 `%TEMP%\eviacam-camera.log` 为准。
- 适用系统：Windows 10 / 11 x64（本包依赖 OpenCV 4.10、wxWidgets 3.2，二者官方支持 Windows 10+；未在 32 位系统或 Windows 7/8 上测试）。
- 首次运行如缺 VC++ 运行库 DLL，会提示找不到 `VCRUNTIME140.dll` 等；本包已附带 VC++ 2022 x64 运行库文件（若仍有缺失，请安装微软官方 VC++ 2015–2022 x64 运行库）。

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

依赖：Visual Studio 2022 Build Tools（MSVC v143 + Windows SDK）、wxWidgets 3.2.12 官方 `vc14x_x64` 预编译包、OpenCV 4.10.0 官方 Windows 预编译包。环境变量 `WXWIN`、`CVPATH` 或 CMake 缓存变量 `-DWXWIN=... -DCVPATH=...` 指向对应目录。
