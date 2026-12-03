# Xiaomi Pad 6 (pipa) — Android ACK 6.12 checkpoint

小米平板 6 / SM8250（骁龙 870）的 Android ACK 6.12 适配源码。
这是 **2026-12-03、build #202 的开发存档点**，用于保存进度、审查和后续排查，
不是已经完成全部硬件验证的发行版。后续集中完善后再同步，不按每次试验更新。

## 源码与历史

- 基础：Android `kernel/common` 的 `android16-6.12-lts`，固定上游提交
  `2b5d34ceceb6f9055905f60332e737525ef2bf8d`。
- 本地适配历史截止 `3a452cfdd7ca7a856c7797f2b46de44565a90fae`，之后尚未提交的
  修复以明确的 checkpoint 提交保存，没有伪造每日提交。
- 保留 **202 条内核适配提交**的顺序、说明、作者及时间。
  为避免上传约 135 万条 Linux/ACK 上游提交，上游用完整源码快照作为基础；
  因父提交变化，导出的提交号与原本不同。每条提交的 `Original-source-commit`
  和 [对应表](docs/pipa/history-map.tsv) 用于追溯。
- [存档清单](docs/pipa/checkpoint-20261203.json) 记录原始提交、源码树、配置和产物哈希。

硬件与旧 vendor ABI 参考包括 Xiaomi/E404 pipa 4.19、Qualcomm/CLO 相关驱动、
Sony/OnePlus 等公开 Qualcomm 镜像，以及此前的主线 6.12 试验。
此前的主线试验仅作参考，当前底座是 ACK。各驱动中的原始版权、许可证及来源说明保留。
`drivers/gpu/msm/PIPA-PORT.md`、面板目录的移植笔记是历史记录，不能代替本存档状态。

## 当前状态与未完成事项

目前已能进入 Android，并完成显示、触摸、CPU/GPU 调频、Wi-Fi/蓝牙、基础音频与麦克风、
电池/亮度/传感器、相机/手电筒及编解码等多轮 bring-up 和部分功能测试。
这不代表所有模式、应用或长时间稳定性均已验证。

最近的工作包括 UFS/ICE 恢复、FastRPC 恢复、Millet 通知兼容、睡眠期间保留已连接的 USB，
以及把 PMIC 真实 VBUS 拔插状态传给 USB 控制器。已观察到物理拔线后控制器与系统均变为断开，
重新插线后恢复枚举；短时睡眠及恢复、文件校验通过。

仍需验证或完善：拔线整晚待机耗电与深层低功耗、偶发入睡中止、90/144Hz 切换瞬态显示异常、
手写笔策略、部分相机/视频/音频场景，以及原厂服务和 vendor 兼容细节。
Millet 当前是通知兼容，未宣称完整支持 `freezebinder`。

## 构建

使用 Linux/WSL2 的原生 ext4 文件系统，避免在 Windows/NTFS 上检出和构建内核源码。
**配置入口是 `arch/arm64/configs/pipa_defconfig`**。

```sh
LLVM=/usr/lib/llvm-20/bin/ scripts/pipa/build-checkpoint.sh
# 可选：指定独立驱动仓库中的相机源码
CAMERA_SOURCE_DIR=/path/to/external-drivers/camera LLVM=/usr/lib/llvm-20/bin/ scripts/pipa/build-checkpoint.sh --camera
```

详见 [构建说明](docs/pipa/BUILDING.md)。当前 `pipa_defconfig` 重新生成的 `.config`
与 #202 的有效配置逐字节一致：

```text
pipa_defconfig SHA256
881d27c0d7f39c7623847bef0b8a85ee4b15b52191a98c9cd6ea38146949731d
effective .config SHA256
dd6e690336a1087dbbe6454069e5df2b4453283dcce0b1fe138d174fb598e439
```

## 固件与分区边界

本仓库保存源码，不包含个人设备备份、boot/vendor 镜像、私有固件、调试日志或 GitHub 凭据。
原厂 HyperOS vendor 需要匹配的适配；单独编译本仓库并不自动得到完整可刷 ROM。
用户态 HAL/vendor 的修改不属于这个内核源码存档。
独立相机模块及其 43 条适配历史单独放在
[外置驱动仓库](https://github.com/mengguizzz/xiaomi-pipa-external-drivers-ack6.12.x)，
避免与内核树内驱动混淆；该仓库的 `camera/` 对应本轮 camera0504 源码。

本轮测试使用内嵌匹配 DTB 的 boot 和空 DTBO 配对；原厂 4.19/TWRP 使用另一套 DTBO 配对。
**不要把某个测试的擦除 DTBO 操作当作通用刷机步骤**，也不要混用不匹配的 boot、DTBO、
vendor 或 recovery。本仓库不提供自动刷写脚本。

## 许可证

沿用上游 Linux 内核的 [COPYING](COPYING) 及 [LICENSES](LICENSES)；具体文件遵循其 SPDX
标识和版权声明。仓库初始化时选择的 GPLv3 模板不能替代内核原有许可，因此当前源码树使用
上游许可文件，原初始化记录仍保留在 Git 历史中。
