# 在 Zero 3E 的 HDMI 上看录像和模拟器 HUD

测试程序 `zenith_board_video` 独占板端 Rockchip 显示设备，监听所有 IPv4 接口的 UDP 3334。它与板上原有的 `ZenithTerminal` 分开部署，无需刷机。用开发网线直连（电脑 192.168.77.1，板子 192.168.77.3），显示器接板子并支持 1920×1080。

## 模拟器联调：先开板端，再开电脑

板端只需一个接收进程。若旧的录像测试正在占用 HDMI，先结束该进程，再从电脑启动带 HUD 的模式：

```sh
ssh root@192.168.77.3 '/userdata/zenith-video-test/zenith_board_video --hud 192.168.77.1'
```

板端以蓝方 3 号席位（103）向电脑 TCP 3333 订阅 BUAA 遥测，同时监听本机 UDP 3334。电脑在仓库根目录启动 Raylib 训练场：

```sh
cmake --build --preset native --target zenith_simulator
./build/native/bin/zenith_simulator --mqtt-bind 192.168.77.1 --video-target 192.168.77.3 --fps 30
```

加 `--wait-video` 可先看裁判数据，再在**模拟器窗口**按 **V** 开图传。**P** 在比赛中暂停或恢复计时，**V** 切换视频，**M** 切换 MQTT。两个地址分别是电脑的监听地址和板子的收流地址；不传参数时模拟器仍只在本机联调。

**板上操作：** 启动前插入 USB 键鼠。比赛中按住 **Tab** 看血量，松开收起；**B** 切换补给面板，也可用鼠标点开和关闭。此模式只读，不向模拟器发送驾驶或业务命令。不带 `--hud` 则保持原有的纯录像接收模式。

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

1. 若板上接收程序已在运行，直接到第 2 步。否则从电脑启动：

   ```sh
   ssh root@192.168.77.3 /userdata/zenith-video-test/zenith_board_video
   ```

   显示器中央出现「未收到图传」。启动失败时，先用板上 `modetest -M rockchip -c -p` 查看 HDMI 连接、模式和 plane；不要与另一个正在使用显示器的程序同时运行。

2. 在电脑的仓库根目录运行：

   ```sh
   ./build/native/bin/zenith_video_replay --file assets/video/demo-1080p60.mp4 \
     --host 192.168.77.3 --port 3334 --loops 1
   ```

   录像自动出画。20 秒后发送器退出；板端保留末帧，约半秒后右上角显示「图传中断」。再运行同一发送命令，画面自动恢复，标识消失。需要连续播放时用 `--loops 0`，按 Ctrl+C 停止发送。结束接收可向该程序发送 SIGTERM，释放 UDP 和 HDMI。

## 构建与单独部署

在应用仓库根目录，用**与板上固件对应**的 Buildroot host 目录交叉编译。固件提供 libdrm 和 librockchip_mpp，不部署桌面 FFmpeg、VAAPI 或窗口系统。

```sh
SDK=/home/ww/codings/sdks/radxa-rk356x-linux6.1-rkr4
cmake --preset rk3566-clang -B build/zero3e-zenith-clang \
  -DZT_RK_SDK_ROOT="$SDK/buildroot/output/rockchip_rk3566_zenith/host" \
  -DZT_ENABLE_DRM=ON -DZT_ENABLE_PREVIEW=OFF -DZT_VIDEO_BACKEND=mpp
cmake --build build/zero3e-zenith-clang --target zenith_board_video
ssh root@192.168.77.3 'mkdir -p /userdata/zenith-video-test && cd /userdata/zenith-video-test &&
  cat > zenith_board_video.new && chmod 755 zenith_board_video.new && mv zenith_board_video.new zenith_board_video' \
  < build/zero3e-zenith-clang/bin/zenith_board_video
```

## 实板结果 · 2026-11-19

- HDMI-A-1 实际运行在 1920×1080p60。先用板上 `mpi_dec_test` 对仓库的 HEVC 裸流解出 3 帧，输出 9,331,200 字节 NV12。
- 正式测试路径：BUAA UDP 重组 → MPP HEVC → 按实际 stride 拷贝线性 NV12 → DRM 双缓冲。Esmart0 扫描视频，Smart0 在上层显示透明 ARGB 提示；真实缓冲的 atomic TEST_ONLY 和提交均通过。此测试入口针对 **1080p、8-bit、BT.709 limited** 录像。
- 接收器先启动，同一进程经历两次独立发送。每轮发 1,200 帧，实际提交的不同解码帧分别为 748 和 733（约 37 帧/秒）。60 Hz 是 HDMI 输出模式；显示端只取最新解码帧。现场已看到录像及右上角的中断标识。
- 下图按板端 VOP 当前扫描的 NV12 和 ARGB 图层合成。左上等待、右上播放、左下断流留帧、右下重新推流。

![板端扫描图层：等待、播放、中断和恢复](evidence/zero3e-hdmi-replay.jpg)
