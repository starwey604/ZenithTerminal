# 定位 NV12 双 plane 预览的耗时

本文记录历史测试及当时的演示参数。当前客户端请[无参数启动](../README.md#启动桌面接收端)。

保持真实 NV12 视频 plane + SDL ARGB UI plane，由 VKMS 合成后 writeback。
当前 1920×1080 实际窗口预览，使用可选的 VKMS 高性能核组设置后，全程约
**59.96 FPS**；7200 个测量帧中 4 帧超过 25 ms，p99 为 18.329 ms。
严格稳 60 尚未通过。全部逐帧 alpha 校验通过，固定帧与原模块一致。
[最新核组 A/B、反向对照与设置方式](VKMS_LONG_FRAMES.md#核组-ab只改-vkms-队列的-cpumask)。

补丁源码、构建与恢复见 [VKMS 补丁说明](../patches/linux-vkms/README.md)。
仓库仅维护一个累计 patch，直接应用到原始基线。

## 2026-11-18：当前内核，1080p HEVC + 步兵 HUD

现有累计补丁原样应用到 [CachyOS 7.3.5-1 的 VKMS 源码](https://github.com/CachyOS/linux/tree/cachyos-7.3.5-1/drivers/gpu/drm/vkms)，
用运行中内核的头文件重编；未替换系统模块文件，也未调整 CPU 亲和性。
对照使用同一客户端、本地循环 HEVC、VAAPI、1080p NV12 + SDL ARGB 双 plane、
VKMS writeback 和 X11/OpenGL 预览，应用侧使用 `--pipeline --uncapped`。

| 模块与界面 | 测量帧 | 墙钟 FPS | SDL UI 均值 | atomic commit 均值 | writeback 等待均值 | 整帧 p99 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 系统原版，赛前 | 29 | 1.56 | 1.46 ms | 312.82 ms | 326.01 ms | 687.35 ms |
| 累计补丁，赛前 | 358 | 59.84 | 1.51 ms | 6.62 ms | 7.42 ms | 21.30 ms |
| 累计补丁，比赛中 | 1,244 | 59.29 | 0.89 ms | 7.18 ms | 7.63 ms | 25.97 ms |

同一赛前画面的 SDL 开销基本不变；差异主要在 atomic commit 和 writeback 的等待区间。
比赛中有 20 帧超过 25 ms，接近 60 FPS，但不是每帧都守住 16.67 ms。
完整优化版预览输出 2,033 帧，使用了 2,033 个不同的解码帧；逐帧抽样色彩与 alpha 校验全部通过。
本机原始 CSV、日志和窗口截图在 `build/perf/hud-1080p-7.3.5/`。

## RM2027 确实是 1080p60 HEVC

[官方通信协议页面](https://bbs.robomaster.com/wiki/20204847/1969151) 中的
《RoboMaster 2027 机甲大师高校系列赛通信协议》V1.0.0（2026-10-29），
PDF 第 47 页第 2 节规定：自定义终端从 UDP 3334 接收 **1920×1080、60 FPS、
HEVC/H.265** 视频，无重传机制。因此正式接入按这个规格，而不是原示例的 720p。
本轮是生成 NV12 测试图的显示性能；HEVC 解码与网络接收还未接入。

## 1080p 算法优化阶段：2026-11-12（核组约束之前）

该阶段最终模块：`build/perf/vkms-1080-publish/vkms.ko`，srcversion
`C8345625018A850F283555A`。AMD Ryzen AI 9 HX 470 / CachyOS `7.3.3-1-cachyos`，
SDL Wayland + OpenGL 只上传已合成的 writeback；UI 本身仍由 SDL 软件绘制。
没有降低分辨率、停掉 CRC reader 功能、预先合成两个源图或丢弃帧。

```bash
./build/native/bin/ZenithTerminal --drm-demo --size 1920x1080 \
  --pipeline --take-over --uncapped --frames 3610 --warmup 10 \
  --profile build/perf/1080.csv
python3 tools/vkms/summarize-profile.py build/perf/1080.csv
```

运行 3610 帧，前 10 帧为预热。余下 3600 帧：

| 指标 | 实测 |
|---|---:|
| 循环均值折算 FPS | 59.44 |
| 全程帧数 / 墙钟时间（含预热） | 3610 / 60.84 s，59.33 FPS |
| 平均循环 | 16.825 ms |
| 中位数 | 16.662 ms |
| p95 / p99 | 17.792 / 25.638 ms |
| 最长循环 | 35.236 ms |
| >25 ms 循环数 | 44 / 3600（1.22%） |

分段均值：填图 1.168 ms、UI 1.290 ms、请求 0.008 ms、blocking commit 7.072 ms、
剩余 writeback 等待 6.439 ms、窗口呈现 0.846 ms。流水线的填图/UI 属于**下一帧**，
与内核当前帧合成重叠；不能把剩余 fence 等待当作内核全部计算时间。

### 哪些改动带来了收益

以下为推进过程，窗口与无窗口分别标注；完整参数与分段数据见
[证据 JSON](evidence/vkms-1080-performance-2026-11-12.json)。

| 1080p 候选 | 预览 | 测量帧数 | 平均 FPS |
|---|---|---:|---:|
| 上轮 720p 累计补丁，直接改为 1080p | 无 | 300 | 29.53 |
| 跳过未启用的色彩流水线 | 无 | 300 | 41.73 |
| 再优化测试源生成与 UI 预乘 | 无 | 300 | 56.85 |
| 分阶段提交、引用计数修复 | 无 | 1200 | 58.56 |
| 融合行读取/混合，软件窗口 | X11 软件 | 1200 | 57.67 |
| OpenGL 只呈现 writeback | X11 OpenGL | 3600 | 59.44 |
| 跳过无消费者的冗余合成 | Wayland OpenGL | 3600 | 59.30 |
| 有序 composer workqueue 使用 WQ_HIGHPRI | Wayland OpenGL | 3600 | 59.59 |
| 最终候选：同时修正 job 发布顺序 | Wayland OpenGL | 3600 | 59.44 |

临时计时模块显示原先空色彩流水线在 1080p 仍耗时约 5.5 ms，NV12 读取约 4.7 ms；
这些是一次诊断采样，不是最终模块的持续监测。最终补丁不含该计时代码。
测试图把不变的颜色换算移出像素循环；UI 在设置画笔颜色时完成预乘，移除整帧遍历。
两项用户态改动均做了原/新整缓冲比较，包含 padding 和不同分辨率。

`--pipeline` 在 blocking commit 返回后，利用已释放的旧槽准备下一帧，再等当前
writeback fence。只有一份在途 writeback；原同步 `present()` 仍可用。
最后的 `WQ_HIGHPRI` 只提高 VKMS 有序工作线程的普通调度优先级；没有实时策略、
CPU 绑定或宿主机全局调度配置改动。该次对照减轻长帧，但不能据此承诺其他机器稳 60。

**当前仍缺严格 60 FPS 的尾延迟验收。** 后续事件跟踪已分开排队与执行：
长帧中的队列等待平均约 0.042 ms，扣除调度离 CPU 与已记录中断后的执行平均
14.76 ms。59 个长帧均与当帧或前帧经过较低最高频率核组相邻。
后续已完成仅影响 VKMS 的执行核组 A/B 与反向对照，显著减少长帧；
当前应继续压低实际合成的尾延迟，而不是继续提高工作队列优先级。
[计时方法、核迁移证据及无跟踪对照](VKMS_LONG_FRAMES.md)。

实机还需验证 MPP 解码和 VOP2 扫描路径。

### 可靠性、像素与双平台验证

- 早期流水线测试触发 writeback fence 超时：旧 job 的异步 cleanup 会清空共享
  `composer_enabled`。通过临时打开 VKMS CRC reader 恢复处理，测试进程完成资源清理。
  累计补丁引入已提交 job/CRC 的引用计数；未提交的取消 job 不释放引用。
  最终检查还修正了 job 发布顺序：先初始化并入队，再在锁内发布 wb_pending；
  worker 在相同锁内取 job 指针，避免看见未准备完成的工作。对应确定性回归覆盖
  解锁后立即执行 worker，以及 vblank 引用获取失败的清理分支。
  [参考提案](https://go.mail-archive.com/dri-devel@lists.freedesktop.org/msg646844.html)。
- 修复后长测无 fence 超时。实测 writeback 结束后 CRC reader 仍继续产生条目
  （300 ms 内 677 → 695）；在 240 帧运行中关闭 CRC reader，writeback 仍完成。
- 1920×1080 第 3 帧，与系统原模块全部 2,073,600 个 RGB 像素及 BMP 文件一致；
  同步与流水线两种入口都通过。1280×720 第 39 帧也与历史原模块基准一致。
- 新增空/有效色彩流水线、ARGB 融合和 composer 并发引用测试，启用 ASan/UBSan。
  先前的数学穷举、读取方向/裁剪/pitch/offset 测试适用于最终未再修改的 NV12 reader。
- 生命周期硬件回归覆盖：扫描槽禁止写入、在途提交保护、finish 状态、同步入口、
  有/无 writeback、shutdown 后重用、在途析构。SIGINT 和截图写入失败均清理退出。
- 本机 CTest 通过；RK3566 重新交叉构建通过，AArch64 ELF 的加载器、SDK 库和
  27 项版本要求匹配，无 RPATH/RUNPATH；QEMU smoke、DRM/UI 单元测试及帮助入口通过。
- X11 后端有一次在 SDL 等待 MapNotify 时卡住，尚未提交 KMS 状态；结束该测试进程。
  当前推荐使用已完成长测的原生 Wayland 后端，保留 X11/软件 renderer 供对照。
- 测试结束恢复系统原模块 `6A20A3C0EC14F8CECBF18F8`，关闭管理员会话；三块输出的
  模式、位置、缩放、旋转、优先级与交接前一致，桌面重新持有 VKMS。

![1080p 实际 writeback 预览窗口](evidence/vkms-1080-window-2026-11-12.png)

[3600 帧完整 CSV（含 10 帧预热）](evidence/vkms-1080-long-2026-11-12.csv)；
原始诊断/构建/运行日志为 `build/perf/1080-*`，交接记录为
`build/native/vkms-session/1080-before.json` 和 `1080-after.json`。

## 复现分段计时

先按 [预览指南](VKMS_PREVIEW.md) 取得 VKMS 控制权，然后在仓库根目录执行：

```bash
mkdir -p build/perf
./build/native/bin/ZenithTerminal --drm-demo --take-over --no-preview \
  --uncapped --frames 110 --warmup 10 --profile build/perf/nv12-wb.csv
python3 tools/vkms/summarize-profile.py build/perf/nv12-wb.csv
```

默认仍为 NV12、启用 writeback、完整 atomic 状态、约 30 FPS 应用限速。
`--uncapped` 仅移除应用 sleep，不移除 VKMS 的刷新节奏。
`--frames 110 --warmup 10` 总共提交 110 帧，CSV 将前 10 帧标为预热，汇总余下 100 帧。
CSV 在正常退出时刷新；异常中止的文件可能不完整。

控制变量每次只改一项，仍使用两个真实 DRM plane：

- `--video-format xrgb`：RGB 视频源，检查跳过 YUV 转换后的差异。图案不完全相同，
  几何、UI、writeback 分辨率和灰度验证区域相同；不是 NV12 功能验收。
- `--no-writeback --no-preview`：只提交扫描状态，不能截图或验证合成像素。
  VKMS 在这个配置下不必每帧执行软件合成，所以高 FPS 不代表合成吞吐。
- `--state delta`：首次完整配置，后续仅更新 plane FB 和 writeback FB/fence。
  默认 `full` 保持原先行为；测试未显示 delta 能解决主要瓶颈。
- 去掉 `--no-preview`：真实桌面窗口预览，单独计入 `preview_ms`。

CSV 列含义：

- `prepared_frame`：本行填图/UI 的帧号；同步为当前帧，流水线通常为下一帧，末帧不准备时为 -1。
- `video_ms` / `ui_ms`：写测试视频 / SDL 离屏绘制。
- `request_ms`：准备 atomic 属性；`commit_ms`：blocking atomic ioctl。
- `writeback_ms`：进入 `finish()` 后的剩余 fence 等待和状态检查。同步模式即 ioctl 返回后；
  流水线模式已先准备下一帧。未启用 writeback 时仅有记时开销。
- `verify_ms`：逐帧三个 alpha 样本；`capture_ms`：可选 BMP 保存。
- `preview_ms`：窗口上传/呈现；`work_ms`：完整循环起点到预览完成。
- `pacing_ms`：末尾日志和限速等待；`total_ms`：完整循环时间。
- `begin_mono_ns` / `fence_mono_ns` / `end_mono_ns`：追加的单调时钟纳秒时间戳，
  用于与内核事件关联；无 writeback 时中间值仅表示 present/finish 返回。

汇总 FPS = 1000 / 平均 `total_ms`，不把每帧 FPS 算术平均。
`total_ms` 保留原定义：循环起点到计时结束，不含随后 CSV 格式化/写出及循环之间的开销。
因此同时记录完整运行的帧数/墙钟时间，不将此折算值视为精确的显示完成间隔。
`commit_ms` 和 `writeback_ms` 是用户态观测区间，不是两项相互独立的内核计算成本。

## 原模块对照：2026-11-12

环境：CachyOS `7.3.3-1-cachyos`，1280×720，双缓冲，关闭窗口和应用限速，
每组 110 帧、排除前 10 帧。下列值为 100 帧平均，单位 ms。

| 配置 | commit | writeback 等待 | 整帧 | FPS |
|---|---:|---:|---:|---:|
| NV12 + writeback / full | 110.325 | 118.898 | 232.145 | 4.31 |
| RGB + writeback / full | 2.886 | 12.302 | 17.149 | 58.31 |
| NV12 / 无 writeback | 13.856 | 接近 0 | 16.655 | 60.04 |
| NV12 + writeback / delta | 108.520 | 117.519 | 228.986 | 4.37 |

NV12 基线的填图约 1.604 ms、UI 约 1.306 ms、准备 atomic 属性约 0.008 ms。
各 writeback 对照均通过每帧 alpha 检查。原始 CSV/log 位于 `build/perf/`：
`baseline`、`rgb-wb-full`、`nv12-no-wb-full`、`nv12-wb-delta`。

源码解释：`vkms_atomic_commit_tail()` 会 `flush_work()` 等待旧状态的 composer
工作。因此软件合成慢也会体现为 blocking atomic ioctl 慢，不能仅根据这两列
把原因归为“atomic 属性太多”或“内存写回带宽”。

检查当前模块反汇编和定点算术源码后发现：YUV→RGB 每像素九次定点乘法中的
有效位查找含逐位循环。第一版补丁用内核 `fls64()` 替换查找，保留颜色计算语义。
实测补丁显著降低 commit 与 writeback 等待时间，验证这段计算是主要瓶颈之一。

## 第一轮位扫描优化对照：2026-11-12

运行中模块 srcversion 为 `BF1CB2E2F6FFF328AE4EE29`，与候选模块一致。
使用与原模块相同的分辨率、双 plane、帧数、预热和限速设置。

| 配置 | commit / ms | writeback 等待 / ms | 整帧 / ms | FPS |
|---|---:|---:|---:|---:|
| NV12 + writeback / full | 18.936 | 26.862 | 48.505 | 20.62 |
| RGB + writeback / full | 2.581 | 12.227 | 16.820 | 59.45 |
| NV12 / 无 writeback | 13.782 | 接近 0 | 16.650 | 60.06 |
| NV12 + writeback / delta | 19.280 | 27.266 | 49.469 | 20.21 |

NV12 整帧从 232.145 降至 48.505 ms；RGB 与无 writeback 对照仍接近 60 FPS。
减少 atomic 属性没有改善主要瓶颈，所以保留默认 full 提交，不把 delta 设为默认优化。
该轮 NV12 合成尚未达到 30/60 FPS，随后在同一个 patch 中加入精确查表和下述优化。

### 完整画面和实际预览

- 真实 framebuffer atomic TEST_ONLY 通过。
- 同一第 39 帧的 `before-frame39.bmp` 与 `after-frame39.bmp` 使用 `cmp` 比较完全一致：
  1280×720，共 921,600 个 RGB 像素，连同 BMP 文件内容全部一致。
- 600 帧实际窗口运行完成，每帧 alpha=0/128/255 校验通过。
  去掉 10 帧预热后 590 帧平均 **20.50 FPS**；窗口上传/呈现平均 **2.054 ms**。
  全部 600 帧运行 29.40 秒，含启动阶段平均 20.41 FPS。
- 已查看真实窗口截图，透明面板、文字、网格、色条和帧号显示正常。
- 程序退出后已恢复系统原模块 `6A20A3C0EC14F8CECBF18F8`，桌面重新持有 VKMS。
  HDMI-A-1、DP-1、Virtual-1 的模式、位置、缩放、旋转、优先级与本轮交接前一致。
  客户端在桌面持有 master 时正确拒绝运行。

![优化模块的真实 writeback 预览](evidence/vkms-fast-preview-2026-11-12.png)

### 构建与证据

- 数学等价性：位扫描边界/100 万个随机值、3,538,944 项颜色乘法、60 万组完整像素，
  UndefinedBehaviorSanitizer 无错误。
- 本机应用 CTest 5 项通过；RK3566 交叉编译通过，AArch64 ELF/动态加载器及
  27 项版本要求检查通过；QEMU 的 smoke 和 DRM/UI 单元测试通过。
- 当前运行平台验证为 x86_64 CachyOS；Intel/ARM64 的源码可移植性依据是 Linux
  `fls64()` 接口，本轮没有在这些机器上实测 VKMS 模块。

[分段均值与帧数记录](evidence/vkms-performance-2026-11-12.json)。原始证据在 `build/perf/`：
`fast-*.csv/log`、`fast-test-only.log`、`pixel-compare.log`、`before-frame39.bmp`、
`after-frame39.bmp`、`math-check.log`、`module-build.log`、`native-tests.log`、
`cross-build.log`、`cross-elf.log`、`cross-qemu.log`、`restored-master-guard.log`。
显示交接前后记录为 `build/native/vkms-session/perf-before.json` 与 `perf-after.json`。

第一轮构建产物 `build/perf/vkms-fast/vkms.ko` 保留作实验记录，不作为当前推荐模块。

## 历史 720p 累计补丁：接近 60 Hz 刷新上限

本轮在同一个 patch 内依次增加精确 NV12 查表、UV 复用、XRGB8888 按行写回和
alpha 端点快速路径。没有改变分辨率、测试图、SDL UI、两 plane、writeback 或同步语义。

中间实验揭示了后续成本：普通查表约 31.12 FPS；复用 UV 并利用矩阵零项后约
39.68 FPS；按行写回后无窗口 59.89 FPS、窗口 58.00 FPS。反汇编确认旧写回循环
每像素经过 `__x86_indirect_thunk_r11`，所以将格式分派移到行级，保留安全机制。
最后增加数学等价的 alpha 端点路径，提升透明 UI 的处理余量。
这些是不同候选的诊断结果，最终验收使用下面同一份模块。

### 720p 阶段候选实测

模块：`build/perf/vkms-60fps/vkms.ko`；加载时核对 srcversion
`DE805DCED822DF126BDD22D`。未更改应用二进制、内核刷新率、调度优先级或 CPU 绑定。

| 配置 | 测量帧数（去预热） | 平均 FPS | 平均整帧 / ms | 中位数 / ms | p95 / ms |
|---|---:|---:|---:|---:|---:|
| NV12 双 plane + writeback，无窗口 | 300 | 58.87 | 16.985 | 16.665 | 17.902 |
| NV12 双 plane + writeback，实际窗口 | 1190 | 59.15 | 16.905 | 16.656 | 18.042 |

实际窗口总共运行 1200 帧、20.31 秒，全部通过逐帧 alpha 样本校验。
去掉前 10 帧预热后的分段平均：填图 1.722 ms、UI 1.372 ms、准备请求 0.007 ms、
commit 5.806 ms、writeback 等待 7.144 ms、窗口呈现 0.847 ms。
1190 个测量帧中 21 帧超过 25 ms，最长约 36.73 ms；同一时段填图、UI 和内核等待
都有波动。平均吞吐已进入约 60 FPS 范围，仍保留桌面软件测试环境的偶发抖动。

### 正确性、恢复和使用

- 默认真实缓冲 TEST_ONLY 成功；NV12 + ARGB + XR24 全链路通过。
- 第 39 帧全部 921,600 个 RGB 像素以及 BMP 文件内容，与最初系统原模块完全一致。
- 已查看当前模块的真实窗口截图，文字、透明叠层、网格、色条显示正常。
- 精确查表穷举六种矩阵全部 100,663,296 个 8 位 YUV 组合，输出相同；
  原有 16 位数学测试、NV12 方向/裁剪/步长、按行写回边界及 alpha 混合测试通过。
- 本轮仅更新内核补丁、独立验证工具和文档，应用源码/二进制未变；前一轮本机
  CTest、RK3566 交叉编译、ELF 检查和 QEMU 用户态验证仍适用。
- 结束后已恢复系统原模块 `6A20A3C0EC14F8CECBF18F8`，关闭管理员会话；
  HDMI-A-1、DP-1、Virtual-1 的模式/位置/缩放/旋转/优先级均恢复，桌面重新持有 master。

![720p 阶段补丁的真实窗口预览](evidence/vkms-60fps-preview-2026-11-12.png)

临时加载当前模块并取得 VKMS 控制权后，用以下命令调试 UI：

```bash
./build/native/bin/ZenithTerminal --drm-demo --take-over --uncapped --frames 0
```

**必须带 `--uncapped` 才能解除默认约 30 FPS 的应用限速。** Escape 或关闭窗口退出。
内核补丁不会改变应用的默认限速设置，也不自动随重启加载。

当前证据：`build/perf/60fps-*.csv/log/bmp`、`60fps-module-build.log`、
`60fps-blend-check.log`，以及最终候选中未再修改的查表/reader/写回实现对应的
`lut-row-check.log`。显示布局为 `build/native/vkms-session/lut-before.json` 和 `lut-after.json`。
[分段均值及长帧统计](evidence/vkms-performance-2026-11-12.json) 同时保存中间候选与最终数据。

本轮曾尝试独立 ftrace instance 做内核细分计时，但该实例的函数过滤/深度配置被拒绝；
已撤销并删除实例，相关试跑不计入性能结论。最终判断依据为应用分段计时、模块反汇编
和真实输出对照。

## 与板端的关系

补丁仅用于 Linux 桌面的 VKMS 软件测试环境。RK3566 正常路径是 MPP 生成 NV12
DMA-BUF，再由 VOP2 做颜色转换和 plane 混合；不需要这份 CPU 转换补丁。
正式板端普通显示不要求 writeback。本示例可用 `--no-writeback --no-preview`
测试仅扫描输出，但板端 plane 格式、分配器和 import 兼容性仍要等实机验证。

参考：[VKMS](https://docs.kernel.org/gpu/vkms.html)、
[本次基线源码](https://github.com/gregkh/linux/tree/v7.3.3/drivers/gpu/drm/vkms)。
