# 在 Zero 3E 的 HDMI 上播放电脑发送的录像

测试程序 `zenith_board_video` 独占板端 Rockchip 显示设备，监听所有 IPv4 接口的 UDP 3334。它与板上原有的 `ZenithTerminal` 分开部署，无需刷机。用开发网线直连（电脑 192.168.77.1，板子 192.168.77.3），显示器接板子并支持 1920×1080。

## 播放、停止、恢复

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
