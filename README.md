# ZenithTerminal

面向 Radxa ZERO 3E 的 RoboMaster 2027 自定义终端。
当前支持本机/RK3566 双平台构建、DRM 能力探测，以及本机 VKMS 双 plane
合成与 writeback 桌面预览，以及 HEVC 文件/UDP 回放和 VAAPI 硬解。原有线程、protobuf、SDL3、Paho smoke 继续保留。

```bash
git submodule update --init --recursive
cmake --preset native
cmake --build --preset native
ctest --preset native
```

- [SDK 接入与双平台构建](doc/SDK_INTEGRATION.md)
- [Radxa SDK 源码准备及固定版本](doc/SDK_SETUP.md)
- [ZERO 3E 开发固件：完整构建、静态 IP 与串口/SSH](doc/ZERO3E_BRINGUP.md)
- [Linux SD 制卡：生成整盘镜像、检查与确认后写卡](doc/ZERO3E_SD_CARD.md)
- [开发计划：VKMS 双 plane 桌面预览](doc/DEVELOPMENT_PLAN.md)

程序位于 `build/native/bin/ZenithTerminal`。运行 `--self-check` 无需窗口、
broker 或目标板。目标工具链准备完成后，使用 `rk3566-clang` preset；
SDK 路径通过 `-DZT_RK_SDK_ROOT=...` 指定。

## DRM 能力探测

启用 DRM 时，构建机需有 Python 3 和 Git LFS，用于生成 HUD 的内置像素字形。

```bash
git lfs pull --include='assets/fonts/*'
cmake --preset native -DZT_ENABLE_DRM=ON
cmake --build --preset native
./build/native/bin/zenith_drm_probe --driver vkms
```

依赖、交叉构建与运行结果见 [DRM 探测指南](doc/DRM_PROBE.md)。
模块边界与实施顺序见 [模块划分](doc/MODULES.md)。

## VKMS 双 plane 预览

```bash
cmake --preset native -DZT_ENABLE_DRM=ON -DZT_ENABLE_PREVIEW=ON
cmake --build --preset native
# 先按指南释放 VKMS，再运行：
./build/native/bin/ZenithTerminal --drm-demo --take-over --frames 0
```

[运行、设备交接与恢复指南](doc/VKMS_PREVIEW.md) 包含 TEST_ONLY、截图、
交叉编译和实测结果。默认启动与 `--self-check` 仍只运行原有 smoke。

RM2027 的 1080p 调试使用 `--size 1920x1080 --pipeline --uncapped`；
需要先临时加载下面记录的累计 VKMS 补丁。

[分段计时、对照实验与 VKMS 优化补丁](doc/VKMS_PERFORMANCE.md)。

## 用录制视频调 UI

素材位于 `assets/video/`，用 Git LFS 管理。先取得素材并开启本机视频后端：

```bash
git lfs pull --include='assets/video/*,assets/fonts/*'
cmake --preset native -DZT_ENABLE_DRM=ON -DZT_ENABLE_PREVIEW=ON -DZT_VIDEO_BACKEND=vaapi
cmake --build --preset native
# 临时加载优化模块并释放 VKMS 后：
./build/native/bin/ZenithTerminal --drm-demo \
  --video-file assets/video/demo-1080p60.mp4 --video-loop --pipeline --take-over --frames 0
```

[文件播放、BUAA UDP 回放、交叉构建和验证记录](doc/VIDEO_PLAYBACK.md)。
当前桌面路径明确下载 VAAPI surface 到 CPU NV12，并继续使用真实双 plane；
DMA-BUF 零拷贝和板端 MPP 尚未实现。

## 用可交互的 3D 场景调图传

```bash
git submodule update --init --recursive
cmake --preset native
cmake --build --preset native --target zenith_simulator
./build/native/bin/zenith_simulator
```

桌面窗口显示相机视角；同一画面以 1920×1080 HEVC 发往本机 UDP 3334。
按 Esc 关闭。目标只按需构建，不进入 RK3566 固件；宿主需要 X11（或 XWayland）、
OpenGL 和带 libx265 的 FFmpeg 开发库（libavcodec、libavformat、libavutil、libswscale）。

相机由本机 MQTT 3333 上的 `KeyboardMouseControl` 驱动：W/S/A/D 平移，鼠标
增量转动视角，松键或断开连接停止移动。模拟器窗口不接管键鼠，窗口底栏也不进入视频。
要直接用真实客户端驾驶，先按[预览指南](doc/VKMS_PREVIEW.md)确认 VKMS 可用，
再用启用了 VAAPI 和 SDL 预览的 native 客户端连接：

```bash
./build/native/bin/ZenithTerminal --drm-demo --sim-control --pipeline --take-over
```

点击视频中央开始，WASD 移动、鼠标转向。按住 **Tab** 看队伍血量；按 **B**
打开补给，点「关闭」、再按 **B** 或按 **Esc** 关闭。面板打开立即停止移动，
鼠标只操作 HUD。关面板后重新按方向键才会移动。驾驶中 **Esc** 释放鼠标；
切出窗口也会停止，返回后点画面恢复。自由驾驶不受练习局 30 秒结算影响，
HUD 数值取固定练习快照。录像和 `--hud-demo` 保持原有行为，不发 MQTT。

已有 [BUAA 原生工具](3rdparty/README.md#buaa-fork-and-compatibility-tests)时，可在另一个终端
发一组协议消息：向前、停步右转、再转回。用它单独检查后端，不需要启动 VKMS。

```bash
./build/buaa-ffmpeg9/rm_client --subscribe none \
  --publish-scenario tools/simulator/walk-turn.json --publish-interval 500 --duration 2
```

`--fps 30` 可降低编码负载（默认目标 60）；`--frames 120` 发满指定帧数后退出。
`--control-port` 和 `--video-port` 可改本机端口。
