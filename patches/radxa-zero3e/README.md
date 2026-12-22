# ZERO 3E SDK 补丁

在 ZenithTerminal 中维护 SDK 修改，在外部 SDK 中构建。先执行检查和应用：

```bash
cd /home/ww/codings/ZenithTerminal
SDK=/home/ww/codings/sdks/radxa-rk356x-linux6.1-rkr4
./tools/zero3e-sdk check "$SDK"
./tools/zero3e-sdk apply "$SDK"
./tools/zero3e-sdk status "$SDK"
```

`series.tsv` 固定每个 SDK 子仓库的基线提交和补丁目录；目录内按文件名排序。
工具先检查所有子仓库，再应用补丁。补丁保留为 SDK 工作区修改，不创建提交、
不切分支、不改真实 Git index。重复应用完整补丁集会跳过；基线不符、补丁路径
有其他修改、只应用了一部分补丁或存在同名未跟踪文件时会停止。
其他路径的本地修改不被覆盖，也不自动收进补丁。

从已经应用旧补丁的 SDK 升级时，先核对已有补丁及涉及文件的本地修改，只按序补上
缺少的增量。下面适用于上一版 HDMI 固件（已应用 buildroot 0001–0002、
device-rockchip 0001–0004、kernel-6.1 0001、u-boot 0001）；干净检出直接用上面的入口。

```bash
(
  set -e
  P="$PWD/patches/radxa-zero3e"
  for pair in 'buildroot buildroot/0003' 'device/rockchip device-rockchip/0005' 'kernel-6.1 kernel-6.1/0002'; do
    read -r repo prefix <<< "$pair"
    git -C "$SDK/$repo" apply --check "$P"/"$prefix"-*.patch
    git -C "$SDK/$repo" apply "$P"/"$prefix"-*.patch
  done
  ./tools/zero3e-sdk check "$SDK"
)
```

更早的 SDK 若仅应用 buildroot 0001 或 device-rockchip 0001–0003，先分别核对并补上
`buildroot/0002-install-main-client.patch` 或 `device-rockchip/0004-select-zero3e-slim-kernel-fragment.patch`。

## 当前补丁

- `buildroot/0001-*`：新增 `rockchip_rk3566_zenith_defconfig`、静态网络与
  Dropbear 配置，以及仅对该 defconfig 生效的后处理；原厂 rootfs 和 recovery
  配置不变。
- `buildroot/0002-*`：只给上述主 rootfs 添加安装钩子；由 `tools/zero3e-build` 交叉编译并提供安装文件。
- `buildroot/0003-*`：加入 can-utils 和 `/usr/bin/zenith_ctrl_cli`。主系统在 HDMI 客户端之前
  运行 `S19can0`，使用 iproute2 设置 1 Mbps、100 ms 总线关闭重启延迟和 64 帧发送队列。
  未插 HAT 或配置失败时只报警，继续启动。
- `device-rockchip/0001-*`：新增 ZERO 3E Zenith 板级配置，选择上述 rootfs，
  固化主机名，关闭 Wi-Fi/蓝牙、USB gadget、输入事件及 async-commit 用户空间服务。
- `device-rockchip/0002-*`：修复构建 hook 的失败返回码和 init 阶段错误传播。
  原代码在 `if ! command; then` 中读取 `$?`，实际读到的是取反后的 0。
- `u-boot/0001-*`：允许通过 `RK_BUILD_JOBS` 限定并发；未设置时保留原行为。
- `device-rockchip/0003-*`：让内核、主 rootfs 和 recovery 构建使用相同的
  `RK_BUILD_JOBS` 并发限制；未设置时保留厂商默认行为。
- `device-rockchip/0004-*`：只为 ZERO 3E Zenith 板级配置设置 `RK_KERNEL_CFG_FRAGMENTS`。
- `device-rockchip/0005-*`：让 Zenith 板级配置选用 `rk3566-radxa-zero-3e-zenith.dts`。
- `kernel-6.1/0001-*`：新增这个配置片段，关闭 Wi-Fi、蓝牙、CAN、TV/DVB、广播/SDR 和
  SATA/NVMe；保留 HDMI、USB 主机/键鼠、MPP 和 recovery 所需的 USB 功能。
- `kernel-6.1/0002-*`：在裁剪配置上恢复所需的 SocketCAN、SPI 和 MCP251x 驱动，
  启用全动态时钟；新增 Zenith 设备树和 DTB 构建目标，原厂 3E DTS 保持不变。

### Zero3EHat V1.0 接线与启动参数

内核通过 `microchip,mcp25625` 匹配 U1。SPI3 的默认和高速状态都选 M1：
19/MOSI = GPIO4_C3，21/MISO = GPIO4_C5，23/SCLK = GPIO4_C2，24/CS0 = GPIO4_C6。
22/INT = GPIO3_C1，由设备树指定低电平触发；这五个引脚在原厂 3E 的启用节点中无冲突。
晶振为 16 MHz，SPI 上限为 10 MHz。RESET 已上拉、STBY 已接地，两路供电常开，
无需复位 GPIO 或可控 regulator。SoC 的 `can0:` 标签已由禁用的片内控制器占用；
HAT 节点为 `hat_can: can@0`，Linux 给首个注册的 CAN 网络接口命名为 `can0`。

`rk3568-linux.dtsi` 提供串口和根分区参数。Zenith DTS 原样保留这些参数，在末尾增加
`isolcpus=3 nohz_full=3 rcu_nocbs=3`，为 200 Hz 控制线程留出 CPU 3。
厂商 `mk-fitimage.sh` 将所选 DTB 嵌入 boot FIT；Rockchip U-Boot 的
`board_fdt_chosen_bootargs()` 将该 DTB 的参数与环境、分区等参数合并，再写回
`/chosen/bootargs`。上板后用 `cat /proc/cmdline`、`cat /sys/devices/system/cpu/isolated`
和 `ip -details link show can0` 核对实际启动状态。
[固定基线补丁、DTB、交叉构建与离线测试记录](../../doc/evidence/zero3e-phase3-validation-2026-12-10.txt)。

Radxa 源码覆盖清单继续由
`sdk/radxa-zero3e/local-manifest.xml` 管理，内核补丁基线与固定源码清单一致。

## 将后续 SDK 修改带回仓库

在 SDK 中修改并验证后，用 `export` 导出**明确指定的路径**。它从固定基线生成
完整差异，包含所选目录内的新文件，不改 SDK 的真实 index，也不覆盖已有输出文件：

```bash
./tools/zero3e-sdk export "$SDK" --project buildroot \
  --path configs/rockchip_rk3566_zenith_defconfig \
  --path board/rockchip/zenith-install-client.sh \
  --path board/rockchip/zenith-zero3e \
  --path board/rockchip/common/overlays/90-zenith-zero3e \
  --output /tmp/zero3e-buildroot-replacement.patch
```

这是该子仓库相对于基线的**替换补丁**，不要直接作为第二个增量补丁叠加。
审查后替换该目录的旧补丁集，再运行 `check`；现有 SDK 若正好等于新补丁的最终
状态会识别为 `applied`。如果要分多个增量补丁，按修改顺序从独立开发分支导出
`git format-patch`，在基线 SDK 上验证完整序列后更新目录。

不要把 SDK 的输出目录、下载缓存、个人 SSH 密钥或整套 SDK 源码加入本仓库。
恢复原厂版本时先保存自己的修改，再对**具体补丁和路径**执行逆向应用；工具不提供
整树 reset/clean。补丁集变更后，不用旧补丁逆向恢复新 SDK。

## 检查补丁工具

```bash
python3 -m unittest discover -s tests -p test_zero3e_sdk.py
```

覆盖有依赖的连续补丁、重复应用识别、部分应用、同名新文件冲突、暂存区冲突、
基线不符、其他路径修改保留及新文件导出。
