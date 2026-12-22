# 在 Zero 3E 的 HDMI 上看录像和模拟器 HUD

板端 `ZenithTerminal` 通过 Rockchip DRM 在 HDMI 上显示连接页。开发网线直连（电脑 192.168.77.1，板子 192.168.77.3），显示器支持 1920×1080；启动前接好 USB 键鼠。测试版单独部署在 `/userdata`，不改系统内的可执行文件，也不需刷机。

## 模拟器联调：先开板端，再开电脑

新固件由启动服务打开连接页，无需 SSH。旧固件如需运行单独部署的测试副本，先确认 HDMI 没有其他进程占用，再从电脑启动：

```sh
ssh root@192.168.77.3 /userdata/zenith-video-test/ZenithTerminal
```

在 HDMI 上选「赛事只读」，输入电脑地址 **192.168.77.1**，选择步兵席位并点「只读连接」。四个席位（红 3、红 4、蓝 3、蓝 4）均可选；当前模拟器场景回报蓝 3。默认 MQTT 3333、本机 UDP 3334，可在「编辑端口」中修改。电脑在仓库根目录启动 Raylib 训练场：

```sh
cmake --build --preset native --target zenith_simulator
./build/native/bin/zenith_simulator --mqtt-bind 192.168.77.1 --video-target 192.168.77.3 --fps 30
```

加 `--wait-video` 可先看裁判数据，再在**模拟器窗口**按 **V** 开图传。**P** 在比赛中暂停或恢复计时，**V** 切换视频，**M** 切换 MQTT。两个地址分别是电脑的监听地址和板子的收流地址；不传参数时模拟器仍只在本机联调。

**板上操作：** 启动前插入 USB 键鼠。比赛中按住 **Tab** 看血量，松开收起；**B** 切换补给面板，也可用鼠标点开和关闭。此模式只读，不向模拟器发送驾驶或业务命令。按 **F1** 回到设置，可换席位、模式或端口。

### 用板上键鼠驾驶 Raylib 相机

按 **F1**，选择「模拟器训练」；同一台电脑、同一对端口无需重填。选择与模拟场景一致的席位，点「进入训练」。HDMI 左上角显示「模拟器训练」。进入比赛阶段、收到训练场标识和 103 号席位遥测并出画后，**左键点击画面中部**：指针隐藏，W/S 前后移动，A/D 左右移动，鼠标转视角。Esc 释放鼠标。相机可以在裁判暂停时练习。

按住 Tab 看血量，按 B 切换补给。打开面板会先清空移动状态；面板里的鼠标、点击和方向键只作用于本地。关面板后返回驾驶，之前按住的方向键须松开再按。训练上行只包含虚拟相机移动和转向，不提交补给或赛前配置。「赛事只读」 即使连的是同一台模拟器，也始终只读。

实板验收（2026-11-19）：板端先开、模拟器后开，通过板上 USB 输入事件接口逐项操作，同时订阅 MQTT 上行并比对电脑端 Raylib 的相机画面。

- W、A、S、D 各自产生按下与松开两次状态更新，四个方向都改变了画面；相对鼠标位移改变了视角。
- 按住 W 时分别打开 Tab 和 B：相机停住。在各面板内移动鼠标、点击并按 D，观察到 **0 条相机消息**，相机画面保持不变。关面板时仍按住的 W 未续走，新按 A 才移动。
- 用同一板端程序改为赛事只读 连接同一模拟器，点击、按 W、移动鼠标、按 B：观察到 **0 条上行**，相机画面不变。

![实板训练：等待捕获、转向、Tab 血量和 B 补给](evidence/zero3e-yard-camera.jpg)

### 连接页与席位切换实测（2026-11-19）

![Zero 3E HDMI：选择模式、服务器、端口与步兵席位](evidence/zero3e-connection-page.jpg)

先开板端，在连接页输入电脑地址，将 MQTT / UDP 改为 **4333 / 4334**，选择蓝 3，确认后再开模拟器。图传与第 2 局遥测均到达。使用板端键鼠事件和 MQTT 观察器，在同一进程按 F1 切换：

- 赛事只读：即使对端是训练场，操作后相机画面不变，四个操作主题均无消息。
- 模拟器训练：选蓝 4 时 MQTT 用 **104** 连接，场景回报 **103**，相机不响应；改选蓝 3 后，WASD 和转向生效。Tab、B 面板内零相机消息。按住 W 返回设置，相机停止；再切赛事只读未恢复移动。
- 仅看图传：单独监听 **UDP 4335**，没有活动 MQTT 连接。两次推送同一录像，先显示「未收到图传」，断流后保持第 89 帧，重发后从第 90 帧继续呈现。

### 两条链路的实板验证（2026-11-19）

| 操作 | HDMI 与板端记录 |
| --- | --- |
| 先开板端，后开模拟器且暂不发视频 | 零视频帧时已显示 103 号、蓝方己方标记、第 2 局和阶段倒计时。开始发视频后自动显示训练场。 |
| 暂停后恢复 | 比赛时间停在 02:01，视频帧计数从 257 增至 371；恢复后倒计时继续。 |
| 只断视频 | 扫描保留末帧，出现「图传中断」；呈现计数停在 486，裁判时间仍从 01:57 走到 01:53。重开视频，从第 487 帧继续。 |
| 只断 MQTT | HUD 显示「裁判遥测过期」，时间保留在 01:50；视频呈现计数从 551 增至 782。重连后裁判时间更新到 01:40。 |

板端按解码帧的色彩元数据设置视频层：录像用 BT.709 limited，训练场用 BT.601 limited。图中为本轮实测的 VOP 视频和 HUD 图层合成。

![遥测先到、暂停、独立断连、恢复与血量面板](evidence/zero3e-hud-links.jpg)

## 录像：播放、停止、恢复

1. 若已进入会话，按 F1 返回设置。仅使用旧固件的测试副本时才需从电脑手动启动：

   ```sh
   ssh root@192.168.77.3 /userdata/zenith-video-test/ZenithTerminal
   ```

   在 HDMI 上选「仅看图传」，确认本机 UDP 端口为 3334，点「开始接收」。显示器中央出现「未收到图传」。启动失败时，先用板上 `modetest -M rockchip -c -p` 查看 HDMI 连接、模式和 plane；不要与另一个正在使用显示器的程序同时运行。

2. 在电脑的仓库根目录运行：

   ```sh
   ./build/native/bin/zenith_video_replay --file assets/video/demo-1080p60.mp4 \
     --host 192.168.77.3 --port 3334 --loops 1
   ```

   录像自动出画。20 秒后发送器退出；板端保留末帧，约半秒后右上角显示「图传中断」。再运行同一发送命令，画面自动恢复，标识消失。需要连续播放时用 `--loops 0`，按 Ctrl+C 停止发送。结束接收可向该程序发送 SIGTERM，释放 UDP 和 HDMI。

## 构建与单独部署

如需在带启动服务的新固件上运行测试副本，先在板端执行 `/etc/init.d/S20zenith-terminal stop` 释放 HDMI；退出测试副本后用 `start` 恢复。

在应用仓库根目录，用**与板上固件对应**的 Buildroot host 目录交叉编译。固件提供 libdrm 和 librockchip_mpp，不部署桌面 FFmpeg、VAAPI 或窗口系统。

```sh
SDK=/home/ww/codings/sdks/radxa-rk356x-linux6.1-rkr4
cmake --preset rk3566-clang -B build/zero3e-zenith-clang \
  -DZT_RK_SDK_ROOT="$SDK/buildroot/output/rockchip_rk3566_zenith/host" \
  -DZT_ENABLE_DRM=ON -DZT_ENABLE_PREVIEW=OFF -DZT_VIDEO_BACKEND=mpp
cmake --build build/zero3e-zenith-clang --target ZenithTerminal
ssh root@192.168.77.3 'mkdir -p /userdata/zenith-video-test && cd /userdata/zenith-video-test &&
  cat > ZenithTerminal.new && chmod 755 ZenithTerminal.new && mv ZenithTerminal.new ZenithTerminal' \
  < build/zero3e-zenith-clang/bin/ZenithTerminal
```

## 实板结果 · 2026-11-19

- HDMI-A-1 实际运行在 1920×1080p60。先用板上 `mpi_dec_test` 对仓库的 HEVC 裸流解出 3 帧，输出 9,331,200 字节 NV12。
- 正式测试路径：BUAA UDP 重组 → MPP HEVC → 按实际 stride 拷贝线性 NV12 → DRM 双缓冲。Esmart0 扫描视频，Smart0 在上层显示透明 ARGB 提示；真实缓冲的 atomic TEST_ONLY 和提交均通过。此测试入口针对 **1080p、8-bit、BT.709 limited** 录像。
- 接收器先启动，同一进程经历两次独立发送。每轮发 1,200 帧，实际提交的不同解码帧分别为 748 和 733（约 37 帧/秒）。60 Hz 是 HDMI 输出模式；显示端只取最新解码帧。现场已看到录像及右上角的中断标识。
- 下图按板端 VOP 当前扫描的 NV12 和 ARGB 图层合成。左上等待、右上播放、左下断流留帧、右下重新推流。

![板端扫描图层：等待、播放、中断和恢复](evidence/zero3e-hdmi-replay.jpg)
