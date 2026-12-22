# ZenithTerminal

面向 Radxa ZERO 3E 的 RoboMaster 2027 自定义终端。
当前支持本机/RK3566 双平台构建、DRM 能力探测，以及本机 VKMS 双 plane
合成与 writeback 桌面预览，以及 HEVC 文件/UDP 回放和 VAAPI 硬解。原有线程、protobuf、SDL3、Paho smoke 继续保留。

```bash
git submodule update --init --recursive
git lfs pull --include='assets/fonts/*'
cmake --preset native
cmake --build --preset native
ctest --preset native
```

- [SDK 接入与双平台构建](doc/SDK_INTEGRATION.md)
- [Radxa SDK 源码准备及固定版本](doc/SDK_SETUP.md)
- [ZERO 3E 固件：交叉编译、开机 HDMI 连接页与串口/SSH](doc/ZERO3E_BRINGUP.md)
- [Zero 3E 实板图传：电脑发录像，MPP 解码，HDMI 显示](doc/ZERO3E_VIDEO.md)
- [Linux SD 制卡：生成整盘镜像、检查与确认后写卡](doc/ZERO3E_SD_CARD.md)
- [开发计划：VKMS 双 plane 桌面预览](doc/DEVELOPMENT_PLAN.md)

## 连接赛事、模拟器或录像

```bash
./build/native/bin/ZenithTerminal
```

桌面和 Zero 3E 都无参数启动，在同一张页面选择：

- **赛事只读**（默认）：服务器 IP 预填 **192.168.12.1**，现场本机网卡在系统中配为 **192.168.12.2**。选红 3、红 4、蓝 3 或蓝 4，点「只读连接」。即使对端是模拟器，此模式也不发送操作。
- **模拟器训练**：在同一个 IP 框填电脑地址（桌面本机 **127.0.0.1**；开发网线 **192.168.77.1**），选席位后点「进入训练」。当前训练场上报蓝 3（103）；可以选其它席位查看，身份不符时 HUD 提示，只读。板端或网线训练只控制虚拟相机；赛前配置和兑换留在桌面本机训练。
- **仅看图传**：只填本机 UDP 接收端口，点「开始接收」。不需要服务器、席位或 MQTT。

默认 MQTT **3333**、本机 UDP **3334**；赛事和训练可展开「编辑端口」。确认后才在所有本机 IPv4 接口监听图传。席位号用作 MQTT clientID，HUD 的己方身份以裁判回报为准。**F1** 结束当前会话并返回设置，保留输入和已选席位。

没有首帧时显示「未收到图传」并持续等待；收到裁判数据就更新 HUD，无需等待视频首帧。
只断 MQTT 时保留旧读数并标为过期；只断视频时保留最后一帧，裁判计时与结算继续更新。

桌面预设启用 VAAPI 和 SDL 预览。显示视频需要[已释放的 VKMS 虚拟卡](doc/VKMS_PREVIEW.md)；
接收端只在该虚拟卡上复用遗留的显示状态。离线自检运行同目录的 `zenith_self_check`，无需窗口、broker 或目标板。
目标工具链准备完成后，使用 `rk3566-clang` preset；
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

## 用录制视频调 UI

先在客户端选「仅看图传」并点「开始接收」，再在另一个终端将录像作为普通 UDP 图传发送，不需要模拟器：

```bash
git lfs pull --include='assets/video/*'
./build/native/bin/zenith_video_replay --file assets/video/demo-1080p60.mp4 --loops 0
```

[UDP 回放与视频链路](doc/VIDEO_PLAYBACK.md) · [VKMS 性能记录](doc/VKMS_PERFORMANCE.md)

## 用可交互的 3D 场景调图传

```bash
git submodule update --init --recursive
cmake --preset native
cmake --build --preset native --target zenith_simulator
./build/native/bin/zenith_simulator
```

默认将相机画面以 1920×1080 HEVC 发往本机 UDP 3334。板端在启动页选「赛事只读」旁观，或选「模拟器训练」驾驶虚拟相机。跨网线联调时，用 `--mqtt-bind` 指定电脑有线地址、`--video-target` 指定板子地址，见[实板 HUD 操作与断线实测](doc/ZERO3E_VIDEO.md)。
按 Esc 关闭。目标只按需构建，不进入 RK3566 固件；宿主需要 X11（或 XWayland）、
OpenGL 和带 libx265 的 FFmpeg 开发库（libavcodec、libavformat、libavutil、libswscale）。

相机由本机 MQTT 3333 上的 `KeyboardMouseControl` 驱动：W/S/A/D 平移，鼠标
增量转动视角，松键或断开连接停止移动。驾驶输入只来自客户端，模拟器的监看底栏不进入视频。
先在客户端进入本机训练、再开模拟器；进入比赛阶段后，客户端会提示「点击画面开始驾驶」。

点击视频中央开始，WASD 移动、鼠标转向。按住 **Tab** 看队伍血量；按 **B**
打开补给，点「关闭」、再按 **B** 或按 **Esc** 关闭。面板打开立即停止移动，
鼠标只操作 HUD。关面板后重新按方向键才会移动。驾驶中 **Esc** 释放鼠标；
切出窗口也会停止，返回后点画面恢复。

**蓝方第 2 局**：模拟器通过 BUAA MQTT 下发 103 号步兵的状态，从准备、自检、倒计时
进入比赛片段，在 02:13 暂停 5 秒再恢复；最后双方控制度相同，由主裁判判蓝胜。
在**模拟器窗口**按 **N** 跳到下一阶段（结算时重开），**P** 暂停／恢复，
**M** 断开／重启 MQTT，**V** 停／开图传。
要试「裁判先到、图传后到」，以 `--wait-video` 启动模拟器，再按 **V**。
**操作练习**：在模拟器按 **F2** 重开蓝方第 2 局，留 60 秒做赛前选择。客户端选好两项、
点「提交选择」，在同一面板看裁判回读。模拟器按 **L** 可让下一次回读采用另一底盘。
按 **N** 推进到比赛，**G** 切换己方补给区资格。客户端按 **B** 选数量并确认；
初始 40 金币，可以先试 50 发不足，再试 30 发兑换。模拟器按 **K** 触发战亡，
观察客户端按裁判读条自动复活。详见[桌面 HUD](doc/RMUL_3V3_HUD.md)。

已有 [BUAA 原生工具](3rdparty/README.md#buaa-fork-and-compatibility-tests)时，可在另一个终端
发一组协议消息：向前、停步右转、再转回。用它单独检查后端，不需要启动 VKMS。

```bash
./build/buaa-ffmpeg9/rm_client --subscribe none \
  --publish-scenario tools/simulator/walk-turn.json --publish-interval 500 --duration 2
```

`--fps 30` 可降低编码负载（默认目标 60）；`--frames 120` 发满指定帧数后退出。
`--control-port` 和 `--video-port` 可改本机端口。
