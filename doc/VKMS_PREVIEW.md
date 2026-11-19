# 本机运行双 plane 与 writeback 预览

桌面客户端将 NV12 图传和 SDL 透明 HUD 分别提交到两个 DRM plane，由 VKMS 合成后显示在窗口中。

## 1. 构建

在仓库根目录执行：

```bash
git lfs pull --include='assets/fonts/*'
cmake --preset native -DZT_ENABLE_DRM=ON -DZT_ENABLE_PREVIEW=ON
cmake --build --preset native
ctest --preset native
```

本机需要 Python 3、libdrm、Wayland/X11、xkbcommon、EGL/OpenGL 开发文件，以及可用的桌面会话。
SDL 仅为 preview 开启 Wayland/X11 和 OpenGL；没有开启 SDL KMSDRM 或 Vulkan。
默认由 SDL 选择窗口后端和 renderer，启动日志打印实际选择；
`SDL_VIDEO_DRIVER=x11` / `SDL_RENDER_DRIVER=software` 可用于对照。
`zenith_ui` 仍只使用软件 renderer 画到显示模块提供的内存，不创建窗口。

正式应用 CMake target 为 `zenith_terminal`；输出仍叫 `ZenithTerminal`，
桌面 `native` 预设默认启用 DRM、SDL 预览与 VAAPI，无参数运行打开连接设置；填 127.0.0.1 并点「进入训练」后才开始监听 UDP 3334。
离线自检请显式使用 `--self-check`。

## 2. 将 VKMS 从桌面暂时释放

先运行 `zenith_drm_probe --driver vkms` 确认卡号。此机当前为 `/dev/dri/card0`，
对应 sysfs 路径 `/sys/devices/faux/vkms/drm/card0`。卡号可能随启动顺序改变；
可以用 `readlink -f /sys/class/drm/cardN` 查路径，不要对 AMD 真实显卡执行下面的操作。

本机是 KDE Wayland。KWin 即使关闭 Virtual-1 也仍持有 DRM master。
本轮通过用户执行一次合成的 udev remove 事件，让 KWin/logind 释放 VKMS，
保留内核虚拟设备和原有用户访问权限。这是当前桌面会话的临时交接，不是卸载模块，
也没有安装永久 udev 规则。其他桌面环境需要按其设备管理方式交接。

在终端执行，**释放前先保留下面的恢复命令**：

```bash
kscreen-doctor -j > /tmp/zenith-displays-before.json
kscreen-doctor output.Virtual-1.disable
sudo udevadm trigger --action=remove /sys/devices/faux/vkms/drm/card0
```

客户端以普通用户运行，通过 `drmIsMaster()` 确认独占控制权。仍被桌面占用时
明确报错退出，不尝试夺取控制权、不自动提权、不终止桌面进程。
客户端只在已独占的 VKMS 卡上复用遗留的显示状态。

## 3. 启动接收窗口

```bash
./build/native/bin/ZenithTerminal
```

首帧到达后按解码尺寸配置显示模式。待确认的硬件组合是线性 NV12 primary、
ARGB8888 overlay 和 XR24 writeback；窗口显示的是 writeback 结果。
可以用[模拟器](../README.md#用可交互的-3d-场景调图传)驾驶或用[录像](VIDEO_PLAYBACK.md)测试 HUD。

可选硬件生命周期回归（会修改指定虚拟卡的 KMS 状态，不纳入普通 CTest）：

```bash
./build/native/app/src/display/drm/zenith_drm_lifecycle_test /dev/dri/card0 --take-over
```

## 4. 退出与交回桌面

正常结束、Escape/关闭窗口、SIGINT/SIGTERM 或应用异常时，先等待未完成的
writeback，再同步禁用本次使用的 CRTC/plane，最后释放 FB、映射、GEM 和 fd。
TEST_ONLY 不改变初始显示状态。若内核 fence 超时，程序报告并保留资源等待
完成，不提前回收仍在使用的写回缓冲。

最后关闭 DRM fd 后，内核 fbdev 可能重新点亮自己的默认模式；这不代表客户端
仍持有 master。客户端下次打开时会复用已释放的虚拟卡。

**先结束客户端，再交回桌面：**

```bash
sudo udevadm trigger --action=add /sys/devices/faux/vkms/drm/card0
kscreen-doctor output.Virtual-1.enable
```

需要恢复位置时按之前保存的布局设置。本机原位置是：

```bash
kscreen-doctor output.Virtual-1.position.2720,0
```

上一轮 600 帧测试的交接已经恢复：Virtual-1、HDMI-A-1、DP-1 的模式、位置、缩放、旋转和
优先级均与测试前一致。原始布局记录在 `build/native/vkms-session/`。

## 5. RK3566 保持同一套显示代码

```bash
cmake --preset rk3566-clang -DZT_ENABLE_DRM=ON -DZT_ENABLE_PREVIEW=OFF
cmake --build --preset rk3566-clang
SDK_HOST=/home/ww/codings/sdks/radxa-rk356x-linux6.1-rkr4/buildroot/output/rockchip_rk3566/host
python3 tools/check-rk-elf.py build/rk3566-clang/bin/ZenithTerminal --sdk-root "$SDK_HOST"
```

板端构建同一份 DRM atomic、缓冲管理、SDL 离屏 UI 和应用代码；不构建桌面
preview，也不链接 X11。构建已启用 SDL 的 libudev 支持；板端 MPP 尚未实现。

## 实现位置与验收

- `src/display/drm/atomic_display.cpp`：唯一 DRM 状态与资源所有者，线性 dumb FB、
  路由选择、TEST_ONLY、atomic 提交、writeback fence、双缓冲与退出清理。
- `src/ui/ui.cpp`：SDL 离屏 UI，按真实 pitch 写入外部 ARGB 缓冲并预乘 alpha。
- `src/preview/preview.cpp`：纯 writeback 图像窗口；独立 `zenith_preview` 库。
- `src/app/desktop_receiver.cpp`：等待首帧、显示视频和 HUD、分派输入。
- `tests/ui_tests.cpp`：透明像素/预乘值和 pitch padding；纳入 `zenith_tests`。

2026-11-12 验收：

- 本机真实 framebuffer TEST_ONLY 成功。
- 桌面窗口预览连续运行 **600 帧**，每帧三组 alpha 样本均通过。
- 实际 writeback 图像及实际桌面窗口截图均已查看，UI 文字、透明面板和动态图案正常。
- SIGINT 中断与截图写入失败均能退出；失败后重新打开 VKMS 可取得 master。
- 桌面收回 VKMS 后，客户端正确拒绝运行，不改变桌面显示。
- 本机 CTest 通过；AArch64 交叉构建和 ELF 检查通过，无 RPATH/RUNPATH。
- ARM QEMU 下的原 smoke、DRM/UI 单元测试及 demo 帮助入口通过。
- 1280×720 的短程无窗口测试测得约 **4.49 FPS**；目前可验证布局与合成正确性，
  后续单一累计补丁已将实际窗口提高到约 59.15 FPS（1200 帧运行）；
  见下方性能记录。以上均为桌面软件测试性能，不是板端硬件显示性能。

证据：`build/native/atomic-test-only.log`、`writeback-preview.log`、
`preview-sigint.log`、`preview-failure-cleanup.log`、`preview-owner-denied.log`
（以上均位于 `build/native/`），以及 `build/rk3566-clang/preview-*.log`。
图像存于 `doc/evidence/vkms-writeback-2026-11-12.png` 和
`doc/evidence/vkms-preview-window-2026-11-12.png`。

参考：[KMS atomic/writeback 与混合属性](https://docs.kernel.org/gpu/drm-kms.html)、
[VKMS 配置](https://docs.kernel.org/gpu/vkms.html)、
[KWin DRM 设备事件处理](https://github.com/KDE/kwin/blob/master/src/backends/drm/drm_backend.cpp)。

历史性能数据和测量方法见[性能记录](VKMS_PERFORMANCE.md)。
