# 模块边界与实施顺序

日常在本机调 UI，板端保持同一套业务与 DRM atomic 提交逻辑。先完成可用的
VKMS 双 plane 预览，再接实际解码、网络和板端硬件；不提前创建空模块。

## 目标与依赖边界

| CMake target | 职责与边界 |
| --- | --- |
| `zenith_core` | 客户端状态、连接状态、命令、遥测与状态转换；不依赖 MQTT/protobuf、MPP、VAAPI、DRM 设备。 |
| `zenith_controller` | 六轴手柄运动学、达妙 MIT 协议、SocketCAN / mock 和 200 Hz 控制线程；UI 仅读取 core 中的控制器快照。 |
| `zenith_backend` | 封装 BUAA API，转换内部模型，适配连接与回调；协议类型不进入 core。完整压缩 Access Unit 直接交给 video，core 只接状态与统计。 |
| `zenith_video` | 压缩输入、解码接口、帧描述与资源生命周期；没有具体解码实现。当前为包含 NV12 拷贝和 HEVC 随机访问识别的静态库。 |
| `zenith_video_file` | 桌面 HEVC MP4 → Annex-B AU，保留并重基循环时间戳；通过 FFmpeg libavformat 实现。 |
| `zenith_video_replay` | 开发用 UDP 回放工具，按 PTS 发送已编码素材，不进入板端正式客户端。 |
| `zenith_decoder_mpp` | MPP 实现，封装 MppFrame 与解码器资源。 |
| `zenith_decoder_vaapi` | 桌面 VAAPI 实现，优先复用 FFmpeg 硬解；AVFrame/VASurfaceID 不进入公共接口。 |
| `zenith_display_drm` | 设备与能力探测、路由、buffer/FB 管理、atomic 提交与同步、可选 writeback；VKMS 与 Rockchip 共用实现。 |
| `zenith_ui` | 接收业务快照与可绘制目标，SDL 离屏绘图；不分配 DRM FB，不执行 commit，不开桌面窗口，不启用 SDL KMSDRM。 |
| `zenith_input` | 必需输入设备到应用事件的映射，按实际需求逐步实现。 |
| `zenith_preview` | 可选桌面库：把已完成的 writeback 图像显示在 SDL 窗口，不重新合成视频与 UI。 |
| `zenith_terminal` | 唯一正式客户端可执行文件，组装模块、事件流与后端。已使用此正式 target，保留 ZenithTerminal 兼容构建目标、输出名称及 smoke。 |
| `zenith_drm_probe` | 独立诊断程序，复用 display 探测 API；默认只查询，不接管显示器。 |
| `zenith_tests` | 初期统一测试可执行文件；CTest 区分无设备单元测试与显式选择设备的集成测试。 |

内部实现先用静态库；不建设动态插件系统。第三方依赖只链接到使用它们的模块。
探测库不依赖 SDL、BUAA 或解码器。UI 与 display 间通过绘制目标传递内存，
由 display 管理可扫描输出缓冲，UI 包装像素地址与 pitch 进行绘制。

## 目标帧契约与当前落地

- 压缩输入明确 Access Unit 边界、编码类型、时间戳；接口定义提交、取帧、排空、重置。
- 解码帧包含尺寸、裁剪、色彩信息、DMA-BUF 对象列表、各图像 plane 的
  object 索引/offset/stride/modifier、时间戳、同步和所有权。
- NV12 的 Y/UV 图像 plane 不等于两个 DRM 硬件 plane。
- 提交成功不代表可回收当前扫描帧；被后续提交替换并确认不再使用后才归还。
  writeback 输出在完成 fence 后读取和复用。
- AMD VAAPI 到 VKMS 的导入与 modifier 兼容性单独验证。必要时显式转换到
  桌面线性缓冲，最终仍由 VKMS 合成，不将该路径性能作为板端零拷贝性能。

当前落地的解码帧为**拥有内存的 CPU NV12**，含色彩和 PTS；DMA-BUF、裁剪、modifier
与显式 fence 描述尚未落地。显示自有缓冲保持原扫描/写回生命周期，详见 [视频调试](VIDEO_PLAYBACK.md)。

## 配置方向

已实现 `ZT_VIDEO_BACKEND=none|vaapi|mpp`、`ZT_ENABLE_DRM`、`ZT_ENABLE_PREVIEW`
和标准 `BUILD_TESTING`；没有另设 `ZT_DECODER` 别名。明确选择后端但缺少依赖时直接报错，
不静默换后端。`ZT_ENABLE_VIDEO_TRANSPORT` 可独立开启无 FFmpeg 的 UDP 适配，
VAAPI 和 MPP 模式自动构建它。

本机视频调试启用 DRM、preview 和 VAAPI；原 smoke 默认不启用视频。
板端独立图传程序使用 mpp + DRM，不构建 preview。本机 SDL 预览需要窗口后端，板端不需要；
两端都不让 SDL KMSDRM 争抢控制权。

## 六轴手柄：独立调试

本机运行 `build/native/bin/zenith_ctrl_cli --iface mock --duration 0.3`；板端使用已配置为
1 Mbps 的 `can0`（Zero3EHat，SPI3 → MCP25625）。默认禁用电机，循环向每台电机发一帧，
等待对应反馈（默认最多 650 µs）才轮到下一台。六台 DM-J4310 默认按电机号 1…6 对应模型
关节下标 **0、2、1、3、4、5**；前三台从面向操作者的 +Z 侧看，由 12 点钟起顺时针编号。

在 CAD 参考姿态下，运行 `--save-zero`，或在调试面板点击「设为电机零点」并在 3 秒内再次点击确认。
控制器向六台电机分别发送达妙 `FF FF FF FF FF FF FF FE`，将当前位置设为电机闪存中的零位。
关节角始终为 `joint_rad = sign * raw_position_rad`；按实物核对各轴 `sign`。设零不写配置文件。

失能时直接发送 `0xFE`，下一轮继续失能。重力补偿时保持所选模式，按轮依次对六台电机
发送失能（`0xFD`）、设零（`0xFE`）、使能（`0xFC`），随后按新角度恢复纯前馈。
CLI 的发送成功提示表示六帧均已发出；电机未回包仍会告警，不代表已确认该电机写入闪存。

配置按显式 `--config`、
`ZT_CONTROLLER_CONFIG`、当前目录的 `controller.json`、`/etc/zenith/controller.json` 查找；
自动查找无文件时使用内置默认值，本机默认路径为 `./controller.json`，板端为 `/etc/zenith/controller.json`。`--iface` 优先于 `ZT_CONTROLLER_IFACE`，其次是文件配置。
台架换线时可在 `motors` 中重映射电机号、收发 CAN ID 和关节下标。每次未在时限内收到对应反馈都会计入
`timeouts`；总线已连接时，在线指示按最后一次反馈的年龄判断（`watchdog_ms`，默认 80 ms）。
配置文件可以只含要覆盖的字段，例如：

```json
{"interface_name":"can0", "gravity_scale":0.2, "cpu_core":3, "rt_priority":60}
```

`--mode gravity` 进入纯前馈重力补偿，位置、速度与两个增益均给零。快照中的
`command_tau_nm` 是编码前请求值；超出 MIT 可表示范围时告警，线上只能表示对应端点。
失联、驱动器错误与奇异裕度告警不切换模式。板端默认绑定 CPU 3，本机默认不绑核；
CPU 隔离由操作系统配置，绑核本身不隔离其他任务。FIFO 调度权限不足时继续运行并告警。

## 推进顺序与验收

1. **探测**：实现 display 的设备、connector/encoder/CRTC/plane、格式/modifier、
   属性查询和 probe。运行本机 VKMS 查询，诊断程序交叉编译为 AArch64。
   能力枚举只提供组合候选，不证明布局可提交；真实 framebuffer 的 TEST_ONLY 留到第 2 步。
2. **双 plane 预览**：生成 NV12 测试图，SDL 绘制透明 ARGB UI，创建真实缓冲，
   完成 atomic TEST_ONLY 和提交，经 VKMS writeback 到桌面预览。
   验收混合、持续换帧、缓冲回收与退出。只加入最小 core 状态。
3. **本地视频**：实现 video 契约与 VAAPI 后端，用本地 HEVC 文件替换测试图；
   验证导出、导入、modifier、同步及必要的显式转换路径。
4. **业务和实机**：在 BUAA fork 中拆分依赖，接 MQTT/UDP、业务 UI、必需输入和断线恢复；
   板到货后接 MPP 与 Rockchip DRM，并做硬件运行和性能验收。

现有双平台 smoke 始终保留。无设备测试默认可运行；硬件测试不自动占用真实显示器。
探测操作与实际 modeset 分开，probe 不提供未经实现的提交选项。

当前第 1、2 步和第 3 步的显式 CPU staging 路径已完成验证；第 4 步已先接 UDP
录制素材回放，并完成 BUAA fork 切换与原编解码器的 FFmpeg 新旧版本兼容修复。
本机已可通过 [3V3 步兵 HUD](RMUL_3V3_HUD.md) 从 BUAA MQTT 接收裁判与机器人状态；本机模拟器发布蓝方第 2 局遥测并接收驾驶输入。
HUD 与练习状态代码同时进入本机和 RK3566 构建。
桌面端已接赛前选择、区内兑换和自动复活读条；板端 MPP 已通过[实板录像回放](ZERO3E_VIDEO.md)，当前使用 CPU 中转。实现与证据见
[视频调试](VIDEO_PLAYBACK.md) 和 [VKMS 预览](VKMS_PREVIEW.md)。
