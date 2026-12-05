# 玩客云 WS1608（S1608）拆机 + 刷 Linux 实操手册

> 整理日期：2026-11-13
> 适用机型：迅雷玩客云三代 WS1608（主板丝印常写 S1608），Amlogic S805 方案
> **本机主板：V1.3 新版**（SD 卡槽处印 V1.3），主流程按 V1.3 执行；V1.0 内容仅作对照
> 目标：拆机 → 短接进线刷模式 → 把 Armbian / Ubuntu 直接写入 eMMC → 完成基础配置
> 现场执行：配合《刷机现场操作卡.md》（分阶段打勾、每步判据与回报格式）

### 2026-11-13 实操结果（本机 V1.3）

- **线刷已成功**：USB Burning Tool v2.1.6.8 日志 `22:07:28 [0x00000000]烧录成功`，
  boot / resource / rootfs / bootloader 四个分区均 `Get verify status success`；`22:09:30 User click stop button`，烧录线程已关闭。
  固件：`Armbian-unofficial_26.8.14_Onecloud_bookworm_current_6.12.115_minimal.burn.img`（Debian 12 bookworm，内核 6.12.115）。
- **刷完后的关键动作**：先断电 → **必须拔掉双公头 USB 线**（USB 口 5V 会让板子留在线刷模式）→ 装回 → 只插网线 + 12V 电源。
- **首次启动与登录成功**：上电后约 1 分钟自动发现 `10.168.1.104`（MAC `5A:FA:E7:E2:25:23`），
  SSH banner `OpenSSH_9.2p1 Debian-2+deb12u10`；初始密码实测 `root / 1234`。
  本机建立了局域网基线（10.168.1.0/24，8 台在线、0 台开 22 端口），`H:\onecloud\wait_boot.py` 自动发现并写入 `onecloud_ip.txt`。
- **验收**：`Linux onecloud 6.12.115-current-meson armv7l`、Debian 12 bookworm、rootfs 已扩容 6.9G、
  内存 983Mi、温度约 39℃、SSH active/enabled。
- **已远程初始化**：时区 `Asia/Shanghai`；apt 换清华 Debian/Armbian 源（原文件备份为 `.bak`），`apt-get update` 成功；
  root 默认密码一度改为随机强密码，随后**用户自行改回 `root / 1234`，并新建普通用户 `onecloud / 123456`**（uid 1000，sudo + docker 组）。
  两组凭据均已实测可登录；免密密钥登录（root）仍有效。最新凭据存 `H:\onecloud\onecloud_credentials.txt`。
- 详细步骤、命令与排障见《刷机现场操作卡.md》阶段 D；自动化脚本在 `H:\onecloud\`（`discover.py` / `wait_boot.py` / `ssh_probe.py` / `ssh_setup.py`）。

---

## 开工前必读

- 刷机会**清空原厂系统及链克相关数据**，不可恢复。
- 短接时镊子误碰 eMMC 引脚、刷写过程中断电或松动 USB 线，都可能变砖。
- **动手前必须先确认主板版本**：V1.0 与 V1.3 的短接点位置不同，短错点轻则识别不到，重则损坏硬件。
- 网上有些教程把玩客云写成 RTD1295、MaskROM、解锁 Bootloader、带 SATA 接口，那是别的机器或 AI 拼凑的错误内容，**不要照做**。玩客云是 Amlogic S805（meson8b），只有「短接 + 晶晨 USB Burning Tool 线刷」这一条路。

---

## 一、硬件规格与能力边界

| 项目 | 参数 |
|------|------|
| SoC | Amlogic S805，4× Cortex-A5 @ 1.5GHz，Mali-450 GPU，架构 **armv7（32 位）** |
| 内存 / 存储 | 1GB DDR3（实测可用约 780MB）/ 8GB eMMC |
| 网络 | Realtek 千兆网卡（常见 RTL8211F），无 WiFi（主板留有未焊接的 WiFi 位，可引出 GPIO） |
| 接口 | 2× USB 2.0、HDMI 1.4b、SD 卡槽、RJ45、TTL 调试焊盘 |
| 供电 / 功耗 | 12V / 1.5A（用原装或足安培电源）；待机约 1W，Linux 运行 1~2W，挂 2.5 寸硬盘约 4W |
| 状态 | 官方 2024 年 2 月停服，原厂系统已无实用价值 |

**适合**：轻量 Linux 服务器、旁路由 / OpenWrt、下载机、轻 NAS、相册备份、HomeAssistant、青龙面板。
**不适合**：多容器重负载、高速 NAS（1GB 内存 + USB 2.0 是硬瓶颈）、需要 arm64 镜像的软件（架构是 armv7，很多镜像不提供对应版本）。

---

## 二、第一步：确认主板版本（决定短接点）

拆出主板后看 **SD 卡槽位置**：

| 版本 | 识别特征 | 短接点位置 |
|------|----------|------------|
| **V1.0 / V1.1 老板** | SD 卡槽处**无** V1.3 标识，机身背面有 MAC 贴纸 | 主板**背面**，白色线框 / 闪电图标附近的两颗方形焊盘（有的描述为「靠近 HDMI 的电阻对地」） |
| **V1.3 新版** | SD 卡槽处印有 **V1.3** 字样 | 主板**正面**，RX 标记附近的未焊接点位；也可按 eMMC 芯片旁一列焊点的**第 4、5 个**定位，或以状态指示灯为参照找两个触点 |

短接点务必对照实拍图确认后再下镊子（参考链接见文末）。

> 补充（免拆刷机的前提）：**原厂系统从未刷过的机器，首次通常必须拆机短接**；刷过一次第三方系统后，以后重刷一般按住机身 Reset 键再上电即可进线刷模式，不必再拆机。Reset 小孔在 RJ45 网口旁，用卡针顶住约 5 秒。首次可先试一次免拆，工具没出现「连接成功」就直接拆机短接，不要反复折腾。

---

## 三、准备清单

### 3.1 硬件

- USB-A **公对公**数据线一根，**必须 USB 2.0**（USB 3.0 口/线常识别失败；可用旧移动硬盘线或 A-C 线 + A-C 转接头组合）
- 十字螺丝刀、塑料撬片 / 废银行卡、镊子（短接用）、吹风机
- 网线一根、原装 12V 电源、Windows PC（优先 Intel 平台 + 主板后置 USB 2.0 口，AMD 平台易识别失败）
- 可选：U 盘 / TF 卡（走备用流程时做启动盘）、散热片或小风扇

### 3.2 软件

| 工具 | 版本 / 说明 |
|------|-------------|
| Amlogic **USB Burning Tool** | **v2.1.6.8** 为社区最稳妥版本（也有人用 v2.1.3）。**不要用 v2.2.x**，刷 Armbian 会报「等待命令结果超时」 |
| SSH / SFTP 工具 | FinalShell、MobaXterm、NxShell 或系统自带 ssh |
| balenaEtcher | 仅备用流程（写 U 盘启动盘）需要 |
| 固件 | 文件名带 **`burn`** 的 `.img` 才是**直刷 eMMC 包**；`.xz` 需先解压。不带 burn 的是 U 盘启动包，两者不要混用 |

### 3.3 固件来源（社区维护，下载后核对 sha256）

| 项目 | 地址 | 说明 |
|------|------|------|
| hzyitc/armbian-onecloud | `https://github.com/hzyitc/armbian-onecloud/releases` | 老牌项目，基于官方 Armbian 源码，jammy(22.04) / bullseye(11)，默认 `root / 1234` |
| rmoyulong/OneCloud_armbian | `https://github.com/rmoyulong/OneCloud_armbian/releases` | 持续更新（2026-10-31 有新版）：Armbian 26.8.14 bookworm、内核 6.12.115，含 minimal 与完整版 `.burn.img.xz` |
| CasaOS_Onecloud 安装说明 | `https://github.com/muzihuaner/Casaos_Onecloud/blob/main/INSTALL.md` | 明确说明「后缀带 Burn 的才是直刷包」及工具版本要求 |
| 海纳思 HiNas | `https://bbs.histb.com/d/977-wan-ke-yun-ws1608-shua-hai-na-si-xi-tong-ubuntu-hinas-ke-yi-jian-shua-ru-emmc` | Ubuntu armhf，底包 + U 盘启动方案 |
| OpenWrt | OpenWrt 官方 / openwrt.ai 的 `meson8b` target | 可直刷，或在 Docker 里以 macvlan 跑旁路由 |

> 选择建议：新手优先选 **带 burn 后缀的直刷包**，一次刷完，步骤最少；老板子或直刷反复失败时再走「底包 + U 盘」老流程。

### 3.4 本机已就位的文件（2026-11-13 实操）

| 文件 | 位置 | 说明 |
|------|------|------|
| USB Burning Tool v2.1.6.8 | `C:\Program Files (x86)\Amlogic\USB_Burning_Tool\` | 已用 `/VERYSILENT` 静默安装，版本确认 2.1.6.8；安装包在 `firmware/tools/` |
| WorldCup / libusb 驱动 | 随工具安装，已在驱动库 `worldcup_device.inf` | 备用包：`firmware/tools/Amlogic_Driver/installer_x64.exe` |
| Armbian 直刷镜像 | `H:\onecloud\...minimal.burn.img` | 已下载、sha256 校验 MATCH、解压为 1,143,010,096 字节；**纯英文路径**避免导入失败 |
| 自动化脚本 | `H:\硬件开发\firmware\win_ctl.py`、`win_import.py`、`H:\onecloud\monitor.py` | 窗口控件探测 / 菜单与导入 / 状态监控（纯标准库 ctypes） |
| 压缩包与 release 元数据 | `H:\硬件开发\firmware\` | 原始 `.xz`、`_release.json`、两个工具 ZIP |

本次选定固件：rmoyulong/OneCloud_armbian 的 **2026.10.31** release，
`Armbian-unofficial_26.8.14_Onecloud_bookworm_current_6.12.115_minimal.burn.img.xz`
（Armbian 26.8.14 bookworm minimal，内核 6.12.115，asset id `695886623`，353,580,124 字节，
sha256 `f80325c17d421b76ac166376b12bfca44ff394524180c12dfaa5df17b30c4e48`）。

> 下载通道备忘：本机直连 `github.com/.../releases/download/` 返回 502，常见 ghproxy 镜像 403/404；
> 可用的是 **GitHub API 资源端点**：`https://api.github.com/repos/rmoyulong/OneCloud_armbian/releases/assets/<id>`，
> 带 `Accept: application/octet-stream` 会 302 到 `release-assets.githubusercontent.com`，可正常取流且支持断点续传。

---

## 四、拆机：怎么把主板取出来

### 4.1 外壳是三层结构

| 层 | 固定方式 | 拆法 |
|----|----------|------|
| ① 外层塑料盖板（**带接口那一面**） | 双面胶粘 | 吹风机加热，从缝隙转圈撬开 |
| ② 内层塑料背板 | **6 颗十字螺丝** + 卡扣 | 卸完螺丝，再从 SD 卡位置掀开 |
| ③ 主板 PCB | **无螺丝、无排线，卡在金属壳导槽/卡槽里** | 捏 SD 槽旁 PCB 空白位，向上拔出 |

> 有些教程写「背面」，指的是带接口的这一面；不要去撬光面金属底壳。

### 4.2 分步操作

1. **断电拔线**，带接口的那一面朝上放稳。
2. **加热**：吹风机热风约 60℃，沿接口面塑料盖板四周吹 **20~60 秒**，软化背面双面胶。手背试着微烫即可，别对着一点长时间烤。
3. **找撬点**：接口面板上 **SD 卡槽缝隙最宽**（其次电源口 / 读卡器缝隙），插入塑料撬片、废银行卡或一字批，**沿四周慢慢转圈撬**，让胶逐段脱开。盖板仅 3~4mm 厚但弹性较大，不易撬坏；撬不动多半是胶没热透，再吹一轮，别单点猛掰。
4. **揭下外层盖板**，胶面朝上放好，装回时还要用。
5. **卸第二层**：露出内层塑料背板，拧下 **6 颗十字螺丝**并收好（螺丝孔较深，别让螺丝掉进壳里）；拧完后**继续从 SD 卡位置**把背板掀开，该层带卡扣，别硬扯。
6. **抽主板（关键）**：主板没有螺丝固定、也没有排线，是**卡在金属外壳两侧导槽**里的。捏住 **SD 卡槽旁边那块没有元件的 PCB 空白位**（社区公认最安全的受力点），沿垂直板面方向、略带向外角度均匀用力拔出；卡得紧可左右轻微晃动让导槽松脱。
   - 不要抓 eMMC、芯片、USB/HDMI 接口或电容发力，也不要用螺丝刀撬板边，以免撬裂 PCB 或撬掉贴片元件。
   - 特别紧时先回头确认 6 颗螺丝是否卸完、背板卡扣是否全松开，别硬拽。
7. **拍照放平**：拍正反面照片（判版本、记短接点），放到绝缘 / 防静电面上，再进入短接环节。
8. **装回**（刷完机后）：主板沿导槽推到底 → 背板 + 6 颗螺丝 → 盖板胶失效就补一点双面胶。

### 4.3 拆机常见失手点

| 现象 | 原因 / 处理 |
|------|-------------|
| 外层盖板撬不开 | 胶没热透或撬错面；回到 SD 卡槽缝隙重新加热、转圈撬 |
| 盖板开裂 / 壳体划伤 | 金属一字批集中一点猛撬；换塑料撬片 |
| 主板拔不出来 | 螺丝没卸完、背板卡扣未松，或受力点落在元件区 |
| 螺丝掉进壳里 | 上电前务必取出，避免短路 |
| 静电 / 手滑 | 先摸金属放静电，捏 PCB 空白边，垫布操作 |

> 补充判据：**短接成功的明显标志是主板指示灯不亮**；工具识别不到设备时可据此区分「短接没生效」与「USB 线 / 接口问题」。

### 4.4 本机（V1.3）专用执行卡

> 本机已确认是 V1.3 新版主板，以下为唯一执行路线；V1.0 的背面焊盘、「底包 + U 盘」过渡流程都用不上。

| 环节 | V1.3 做法 |
|------|-----------|
| 短接点 | 主板**正面**，SD 卡槽 / eMMC 旁一列焊点**从上往下第 4、5 个**（相邻两点）。「RX 附近未焊接点位」「左 4 右 5 针脚」指同一片区域，以状态指示灯为参照并对照实拍图确认 |
| 固件 | 直接刷 `xxx.burn.img` 直刷包，**无需安卓底包**；推荐 rmoyulong 最新 bookworm（内核 6.12）或 hzyitc 稳定版，`.xz` 先解压并核对 sha256 |
| 免拆 | 先试卡针顶住 RJ45 旁 Reset 小孔 + 上电约 5 秒；出现「连接成功」就直接刷，无反应立即拆机短接（原厂未刷过的首次大概率必须拆） |
| 工具与接线 | USB Burning Tool **v2.1.6.8**；双公头 USB 2.0 线；玩客云端插靠 HDMI 的 USB 口，PC 端用台式机后置 USB 2.0 |
| 短接动作 | 镊子 / 回形针同时压住第 4、5 点，保持到上电；工具出现进度（约 3%）即可松手 |
| 成功判据 | **主板指示灯不亮** + 工具识别到设备 |
| 收尾 | 100% 后先点【停止】→ 断电 → 拔线 → 装回 → 插网线找 `onecloud` |
| 失败回退 | 换 USB 口 / 线 / 驱动 → 确认工具版本 → 重新短接多试几次；V1.3 一般无需第六节老流程 |

实操小技巧：

- 一手短接一手插电不便，可用带开关的插座或智能插座定时上电。
- 优先台式机，有笔记本在短接上电瞬间自动断电的案例。
- 刷过一次第三方系统后，以后重刷均可按住 Reset 免拆。

### 4.5 本机实拍图核对（2026-11-13）

已把拆出的主板拍照存档，并与社区 V1.3 短接点实拍图比对：

| 文件 | 内容 |
|------|------|
| `images/玩客云WS1608_V1.3_主板实拍.jpg` | 本机主板正面原图 |
| `images/玩客云V1.3_短接点参考图.jpg` | 社区 V1.3 短接点放大图（红框标注） |
| `images/玩客云V1.3_短接点对照图.png` | 两者并排 + ①②③ 标注与文字说明 |

**从实拍图确认的信息**

- SD 卡座圆弧上印 **V1.3** → 新版板确认。PCB 上的 `WS805-309AA-YL` 与 `V1.2` 是布线 / 子版本丝印，与 V1.3 判定不冲突。
- 主要芯片：Amlogic S805、Samsung eMMC `KLM8G1GEME`（8GB）、两颗 MIRA 内存芯片、右下 `Q7Z1A60Z`（网络相关）。
- **TTL 串口焊盘**：eMMC 下方 `VCC / GND / TX / RX` 四个金色圆孔，115200 8N1，可焊排针接 CH340G 看启动日志，是线刷反复失败时的救砖 / 诊断手段。
- **刷机 USB 口**：HDMI 正下方两个 USB 口中**靠 HDMI 的上层那个**；黄色 RJ45 网口在更下方。

**短接点定位（对照社区参考图）**

- 在 `VCC / GND / TX / RX` 四孔**正上方那一排小焊盘**中，靠 `RX` 一侧（右侧）数**第 4、5 个**相邻焊点，镊子同时压住。
- 参考图另有「也可以短接右上 4 和右下 5」字样，属于另一组点位说法；对照时以红框位置和四个金色圆孔为锚点。
- 下镊子前再核对一次：只碰焊盘，不要碰到 eMMC 芯片引脚。短错点一般只表现为工具识别不到设备，断电重来即可，不要硬怼。

> 点位为依据社区实拍图比对的结论，个别批次可能有差异；若反复识别不到，先换 USB 口 / 线 / 驱动与工具版本，也可用万用表测对地电阻辅助确认。

---

## 五、线刷主流程：直刷包（推荐）

**接线**：PC 主板后置 USB 2.0 口 ← 双公头 USB 线 → 玩客云**靠近 HDMI 的那个 USB 口**。此时**不要通电**。

**工具设置**：以管理员身份运行 USB Burning Tool，【文件】→【导入烧录包】选解压好的 `xxx.burn.img`，等校验完成。勾选项以固件发布页说明为准：
- 刷 `xxx.burn.img` 直刷包（本次路线）：**保持默认「普通擦除 / Normal erase」，不要勾「擦除 bootloader」，不要勾「覆盖密钥 / Overwrite key」**；
- 刷安卓 / 底包时通常勾选「擦除 flash」+「擦除 bootloader」；
- **二次线刷 Armbian 系统包时务必取消勾选「擦除 bootloader」**，否则可能起不来。

**操作时序（顺序错了就识别不到设备）**：

| 顺序 | 动作 | 要点 |
|------|------|------|
| 1 | 导入镜像，点【开始】（按钮变【停止】） | 让工具先进入等待设备状态 |
| 2 | 镊子短接对应版本的两点，**保持不松手** | 接触要稳，可夹一小段导线辅助 |
| 3 | 插入 12V 电源上电 | 用带开关的插座更好控制 |
| 4 | 电脑出现「叮咚」设备提示音、工具显示已连接 / 进度条开始走 | 此时即可**松开镊子** |
| 5 | 等待 3~5 分钟烧录完成 | 期间不要移动设备、不要碰线 |
| 6 | 立刻点【停止】→ 断电 → 拔 USB 线 | **不点停止会二次刷写** |

**收尾**：拔掉刷机线，插网线，重新上电。

---

## 六、备用流程：底包 + U 盘启动（老版直刷失败时）

1. 按第五节方式线刷 **S805 安卓 / 底包**（如 `S805-xxx.img` 或 `hinas_s805_eMMC.burn.img`），勾选「擦除 flash」+「擦除 bootloader」，成功后点停止、断电。
2. 用 balenaEtcher 把**不带 burn 后缀**的 Armbian / HiNas 镜像写入 U 盘（或 TF 卡）。
3. 启动盘插**靠近网口**的 USB 口，接网线，上电。
4. 观察指示灯：红 / 绿 → 蓝 → 蓝紫闪烁表示正在写入 eMMC → **长时间常亮蓝色**即写入完成。
5. 拔掉 U 盘、断电重启，到路由器后台找新设备的 IP。
6. 恩山论坛另有一种「两次线刷」做法：先刷 S805 底包，再按住 Reset 上电刷 `Armbian_xxx.burn.img`，第二次**取消勾选擦除 bootloader**。

---

## 七、首次启动与初始化

1. 上电后等 1~2 分钟，在路由器后台找主机名 `onecloud`（或 `hinas` / `aml`）的设备，也可用 Advanced IP Scanner 扫。
2. SSH 登录：

```bash
ssh root@192.168.50.170
```

常见初始密码 `1234`（较新的镜像首次登录会直接要求设置 root 密码）；提示创建普通用户时按 `Ctrl + C` 跳过，选 shell 时选 bash。

3. 基础配置：

```bash
cp /usr/share/zoneinfo/Asia/Shanghai /etc/localtime
date -R
apt update && apt upgrade -y
```

4. 换国内源：Debian 12 (bookworm) 用 deb822 格式 `/etc/apt/sources.list.d/debian.sources`；老 bullseye 才改 `/etc/apt/sources.list`。清华源示例（按实际发行版代号替换）：

```
Types: deb
URIs: https://mirrors.tuna.tsinghua.edu.cn/debian
Suites: bookworm bookworm-updates
Components: main contrib non-free non-free-firmware
Signed-By: /usr/share/keyrings/debian-archive-keyring.gpg

Types: deb
URIs: https://mirrors.tuna.tsinghua.edu.cn/debian-security
Suites: bookworm-security
Components: main contrib non-free non-free-firmware
Signed-By: /usr/share/keyrings/debian-archive-keyring.gpg
```

5. 固定 IP：改 `/etc/network/interfaces`（及 `interfaces.default`）或在路由器按 MAC 绑定，二选一即可。
6. 挂载硬盘：优先格式化为 ext4（ntfs-3g 在 armv7 上易掉盘且慢）：

```bash
lsblk
mkfs.ext4 /dev/sda1
mkdir -p /mnt/disk
blkid /dev/sda1
nano /etc/fstab
# 追加：UUID=xxxx /mnt/disk ext4 defaults 0 0
mount -a      # 必须先验证通过，再 reboot
```

---

## 八、后续玩法

```bash
curl -fsSL https://get.casaos.io | sudo bash     # CasaOS，Web 面板，默认 80 端口
apt install docker.io                            # 或只装 Docker
```

- **轻 NAS / 下载机**：AList、Aria2-Pro + AriaNg、Samba、微力同步、易有云。
- **旁路由**：Docker macvlan 跑 OpenWrt（`ip link set eth0 promisc on` → 建 macvlan 网络 → 导入 meson8b rootfs → `docker run --privileged ... /sbin/init`）；注意部分固件会导致宿主机异常，先做好重刷准备。
- **其他**：HomeAssistant、青龙面板、1Panel、ZeroTier、内网穿透。CasaOS 可添加 armv7 专用应用源 `https://play.cuse.eu/Cp0204-AppStore-Play-arm.zip`。
- Docker 数据目录可软链到外置硬盘，减轻 8GB eMMC 压力：`ln -s /mnt/disk/docker /var/lib/docker`。

---

## 九、避坑速查表

| 现象 | 原因 / 处理 |
|------|-------------|
| 工具一直识别不到设备 | 换主板后置 USB 2.0 口、换线、重装驱动、换 Intel 平台 PC；确认短接保持到上电之后；确认线插在靠 HDMI 的 USB 口 |
| 卡 97% / 「等待命令结果超时」 | 换回 USB Burning Tool v2.1.6.8；或打恩山论坛的超时补丁 |
| 刷完自动又刷一遍 | 成功后没点【停止】就断电 |
| 老板子（V1.0）直刷失败 | 改走第六节「底包 + U 盘」流程 |
| 刷完黑灯、不获取 IP | 检查是否误勾「擦除 bootloader」、镜像是否带 burn 后缀、电源是否稳定；重新短接线刷 |
| 运行一段时间高温死机 | 老机器 eMMC 坏块 / 散热差，加散热片、换稳定电源，必要时重刷 |
| 应用装不上 | armv7 架构限制，找 armv7/armhf 专用镜像；1GB 内存别堆容器 |
| 外接硬盘频繁掉盘 | 改 ext4，避免 ntfs-3g；USB 2.0 供电不足时用带独立供电的硬盘盒 |
| 启动日志出现 `FAT-fs (mmcblk1p1): Volume was not properly unmounted` | 上次直接拔电源；`umount /boot && mount /boot` 清脏位，以后先 `poweroff`，详见 10.1 |
| `fsck.vfat` 报 `Seek to ... Invalid argument` | 镜像 FAT 头声明 512MB 而实际分区 256MB，非损坏；**不要跑 `fsck -a`**，详见 10.1 |

---

## 十、长期稳定运行建议

- 供电是第一位的：劣质 12V 适配器是绝大多数「莫名重启 / 掉盘 / eMMC 报错」的根源。
- 散热：金属外壳被动散热尚可，长期挂硬盘建议贴散热片或加 5V 小风扇。
- 备份：刷机成功后先备份 `/etc` 关键配置与已装软件清单，方便变砖后快速恢复；设备便宜，备一台整机比维修划算。
- 重刷不用再拆机：按住 Reset 键上电即可进线刷模式。

### 10.1 本机装壳后的健康基线（2026-11-13 22:36 实测）

装回外壳、断电重启（`uptime -s` = 22:30:31，属计划内操作）后复查：

| 项 | 结果 | 判读 |
|----|------|------|
| 温度 | 38.4 ~ 40.0℃（三次采样） | 与裸板时基本一致，装壳被动散热没问题；高负载时再观察 |
| eMMC 寿命 | `life_time 0x01 0x01`、`pre_eol_info 0x01` | **最健康档**（寿命消耗 0~10%，未到预警），这块 8GB eMMC 状态很好 |
| 服务 | `systemctl --failed` 为空，ssh active | 启动完整 |
| 资源 | rootfs 可用 5.7G、内存可用约 888Mi | 余量充足 |
| 内核日志 | `remoteproc zephyr.elf -2`、`gx-sound-card -22`、`lima no regulator` | 均为**玩客云没有对应硬件**导致的无害探测失败，minimal 系统用不到，可忽略 |
| `sshd kex_exchange_identification: Connection closed` | 端口探测只连不握手留下的记录，无害 |

**`/boot` 的 FAT 脏位与 fsck 越界**（重要）：

- 直接拔电源会让 `/dev/mmcblk1p1`（FAT 格式 `/boot`）留下 `Volume was not properly unmounted` 警告。
  处理方式不是跑 fsck，而是 `umount /boot && mount /boot`（正常卸载会写回 clean 标志），或下次正常关机。
- 该镜像的 FAT 引导头声明约 **512MB**，而实际分区只有 **256MB**（`524288` 扇区 / 268,435,456 字节），
  因此 `fsck.vfat -n /dev/mmcblk1p1` 会报 `Seek to 536868352:Invalid argument` 并返回 1。
  **这是元数据几何不匹配，不是数据损坏**——`uImage` / `uInitrd` / `armbianEnv.txt` 均完好、系统正常启动。
  ⚠️ 不要对 `/boot` 跑 `fsck -a`，它可能按错误几何改动引导区。
- **关机规范**：先 `poweroff`（可远程 `ssh onecloud "poweroff"`），等指示灯灭 / 网口灯灭再拔 12V 电源；
  避免 ext4 日志未落盘和 FAT 脏位反复出现。

**登录方式**：本机已配免密，`ssh onecloud` 直接进；密码登录仍可用（凭据见 `H:\onecloud\onecloud_credentials.txt`）。

### 10.2 存储扩容（2026-11-13 实测硬件约束）

**先认清上限**：内置 8GB eMMC 是 BGA 焊死的，**不能更换、不能加 mSATA / NVMe / SATA**。
本机实测接口：

| 接口 | 实测 | 结论 |
|------|------|------|
| eMMC `mmcblk1` | 7.3G，rootfs 6.9G（可用 5.7G） | 系统盘够用，别动它 |
| 2× USB | `dwc2` 两条总线，均 **480M = USB 2.0 High-Speed** | 本机 dd 实测（128MB O_DIRECT）**写 17.2 / 读 20.1 MB/s**；理论约 25~35 MB/s，买 USB3.0 高速盘也跑不满 |
| 千兆网口 `eth0` | `ethtool` = **1000 Mbps** | 网络挂载 60~100 MB/s，比 USB2.0 快 3~5 倍 |
| SD 卡槽 | `mmc0` host **已注册**（`c1108c20.mmc` / SDIO）；DTB `status=okay`、`bus-width=4`、`cap-sd-highspeed`、`cd-gpios`，dmesg 有 `Got CD GPIO` | **修正旧结论**：控制器是启用的，只是没插卡所以无 `mmc0:xxxx` 卡设备；插卡后应出现 `/dev/mmcblk0`。4-bit 50MHz 上限 25 MB/s，**无 UHS** |

**三条可行路径（按推荐度）**

1. **USB 2.0 外接 SSD / U 盘（最通用）**：直接插上分区挂载，数据放外置盘。
2. **千兆网 NFS/SMB（最快、零硬件成本）**：若家里有常开的 NAS 或主力机共享目录，实测带宽通常 60~100 MB/s，比 USB2.0 快 2~3 倍。
3. **SD 卡**：控制器已启用，插卡后应出现 `/dev/mmcblk0`（⚠️ 与系统盘 `/dev/mmcblk1` 只差末位数字，格式化前务必核对）；但需再拆一次外壳，速度不比 U 盘快，且别放高频写入数据。详见本节末尾的 SD / U 盘对比。

⚠️ **供电是最大的坑**：本机 dmesg 明确 `dwc2 ... supply vusb_d not found, using dummy regulator`，
即 USB 口**没有电源管理/限流能力**。2.5 寸机械硬盘启动电流大，直插极易掉盘、重启、eMMC 报错。
优先用**低功耗 SSD + USB 转接盒**或普通 U 盘；一定要用机械盘就配**带独立供电的硬盘盒 / powered USB Hub**。

**USB 外接盘落地命令模板**（以 `/dev/sda` 为例，操作前务必用 `lsblk` 确认设备名，格式化会清空该盘）：

```bash
lsblk -o NAME,SIZE,TYPE,FSTYPE,MOUNTPOINTS     # 只读识别，确认新盘是 sda 还是别的
parted -s /dev/sda mklabel gpt mkpart primary ext4 0% 100%
mkfs.ext4 -F -L onecloud-data /dev/sda1        # 一定用 ext4，别用 NTFS/exFAT
blkid /dev/sda1                                 # 取 UUID
mkdir -p /mnt/disk && mount /dev/sda1 /mnt/disk
# 写 fstab 必须用 UUID + nofail，否则盘没插好会卡在开机（无显示输出很难救）
echo 'UUID=<上面查到的UUID> /mnt/disk ext4 defaults,noatime,nofail,x-systemd.device-timeout=5 0 2' >> /etc/fstab
mount -a && df -h /mnt/disk                    # 先验证，确认无误再 reboot
```

**网络挂载模板**（把 `_netdev,nofail` 带上）：

```bash
apt install -y nfs-common                       # SMB 则装 cifs-utils
mkdir -p /mnt/nas && mount -t nfs 192.168.1.x:/volume1/data /mnt/nas
# fstab: 192.168.1.x:/volume1/data /mnt/nas nfs defaults,_netdev,nofail,x-systemd.device-timeout=10 0 0
```

**把写入压力从 eMMC 挪走**（延长寿命，比单纯扩容更值）：
Docker 改 `/etc/docker/daemon.json` 的 `"data-root": "/mnt/disk/docker"` 或软链 `/var/lib/docker`；
下载目录、`/var/log`、下载机缓存都指到外置盘。

**不建议做的事**：把 rootfs 整体迁到 U 盘启动（U-Boot 改启动参数复杂、易变砖，8G eMMC 做系统盘完全够）；
用 NTFS/exFAT（`ntfs-3g` 在 armv7 + 1GB 内存上 CPU 占用高）；fstab 里写 `/dev/sda1`（设备名会飘）或漏 `nofail`。

**本机实际挂载（2026-11-13 23:54）**：用户插入一块 64GB U 盘（`VendorCo ProductCode` / `346d:5678` / serial `2110871267325149065`），接在 bus 2 port 1（USB2.0 480M，bMaxPower 100mA）。盘内有约 59G 数据、954 文件且带 FAT 脏位，按「保留数据」方案**未格式化、未删改任何文件**，直接把 FAT32 挂到 `/mnt/disk`：
```
UUID=6D52-85D9  /mnt/disk  vfat  defaults,noatime,nofail,x-systemd.device-timeout=5,uid=1000,gid=1000,umask=022,utf8=1  0  0
```
- `uid/gid=1000`：普通用户 `onecloud` 可读写；`utf8=1`：中文目录名显示正常（实测「斑马S3全套」等正常）。
- 末两列 `0 0`：**开机不自动 fsck**。该盘有 dirty bit / boot sector 与备份差 1 字节，避免 systemd 的 fsck 自动修复改动数据。
- `nofail` + 5 秒超时：U 盘拔掉或没插好也不会卡开机。原 fstab 已备份 `/etc/fstab.bak.pre-usb`，`findmnt --verify` 返回 `Success, no errors or warnings detected`。
- ⚠️ **挂载后仅剩 95M 可用（100% 满）**，等于只把数据接入了机器、没扩出可用空间。要真正扩容需清理文件、备份后格式化为 ext4，或换一块空盘。
- 该型号串是公版未定制描述，量产盘与虚标容量盘均如此；若要长期存重要数据，建议先清空后用 f3 / h2testw 验证真实容量。

只读检测与配置脚本：`H:\onecloud\usb_detect.py`、`usb_inspect.py`、`mount_usb.py`。

**2026-11-13 23:57 已按用户要求卸载**：`sync` → `umount /mnt/disk` 成功（卸载前无进程占用），`mount` / `df` 均无残留，`mnt-disk.mount` 变为 inactive，`/dev/sda1` 设备仍在但无挂载点 → **现在可以安全拔盘**。fstab 第 4 行**保留**：重新插上这块盘并重启（或手动 `mount /mnt/disk`）会自动挂回；若要彻底取消自动挂载，需注释或删除该行。正常卸载顺带清掉了 FAT 脏位（`fsck.vfat -n` 不再报 dirty bit）。

⚠️ 但只读 fsck 仍提示 `斑马S3全套/【完结】斑马思维S3/第06周` 下有大量坏目录项（60/65）与非法短文件名。这可能是中文 Windows 写入的短名与 `codepage=437` 不匹配导致的误报，也可能是真实的目录项损坏；`-n` 模式**未做任何修改**。建议把盘接到 Windows 上先备份重要数据，再跑 `chkdsk X: /f` 修复，**不要在玩客云上执行 `fsck -a`**。脚本 `H:\onecloud\umount_usb.py`。

**2026-11-14 00:29 重新载入（盘已被清空）**：用户拔盘后重新插入，dmesg 显示 `usb 2-1` 重新枚举为 device 3；UUID `6D52-85D9`、FAT32、分区几何（PARTUUID `6d5285d9-01`）**全部未变**，`mount /mnt/disk` 按原 fstab 挂回，`mnt-disk.mount` 为 active。**但盘内容已变**：顶层只剩 `System Volume Information`，`df -h /mnt/disk` 显示 59G 中仅用 256K / **可用 59G（1%）** —— 用户在别处把原先的 59G 数据清空了，之前「盘已满、没扩出空间」的问题随之解决。

- 现在 FAT32 直接可用（rw、uid/gid=1000、中文正常），但有单文件 4GB 上限、无 Linux 权限控制，长期当数据盘建议格成 **ext4**（需先 umount，`mkfs.ext4`，再把 fstab 第三列改 `ext4` 并换成新 UUID）——**格式化为破坏性操作，等用户明确确认后执行**。
- `fsck.vfat -n` 又报 dirty bit（疑似清空后未安全弹出），下次正常 `umount` 会自动清除；boot sector 与备份差异、卷标无效仍在，均无实质影响。
- 此时 `fsck.vfat -n` 不再出现「斑马S3全套」等大量坏目录项提示，因为那些数据已不在盘上。

**2026-11-14 00:33 已按用户明确确认格式化为 ext4（正式扩容完成）**：执行脚本 `H:\onecloud\format_ext4.py`，格式化前做了四重只读断言（`/sys/block/sda` 走 `usb2/2-1` 总线、容量 62,914,560,000 字节 = 58.59 GiB、原 UUID `6D52-85D9` 且为 vfat、eMMC 在另一条 `mmc1` 路径），任一不符即中止，**确保绝不会误格 eMMC**。保留原 MBR 分区表与 `/dev/sda1`（PARTUUID `6d5285d9-01` 不变），只重建文件系统：

```bash
sync && umount /mnt/disk
mkfs.ext4 -F -m 0 -L onecloud-data /dev/sda1   # -m 0 取消 5% root 保留（省回约 2.9G）
```

新的 fstab 行（原 vfat 行已替换，旧文件备份 `/etc/fstab.bak.pre-ext4`）：
```
UUID=90e85f6c-2743-4bc1-9fc4-7cc5ee44eba8  /mnt/disk  ext4  defaults,noatime,nofail,x-systemd.device-timeout=5  0  2
```
- 卷标 `onecloud-data`，新 UUID `90e85f6c-2743-4bc1-9fc4-7cc5ee44eba8`，4K 块、384 万 inode、256MB journal。
- 去掉了 vfat 专属的 `uid/gid/umask/utf8`；改为 `chown onecloud:onecloud /mnt/disk` 让普通用户可写（ext4 支持真实属主与权限）。实测 root 与 `onecloud` 用户写入均成功。
- 末列 `0 2`：开机自动 `fsck`（ext4 有日志，安全）；`nofail` + 5 秒超时保证拔盘仍能开机。
- `systemctl daemon-reload && mount -a` 返回 0；`mnt-disk.mount` 为 `active / generated`，`What=/dev/disk/by-uuid/90e85f6c-…` 已指向新 UUID；`findmnt --verify` = `Success, no errors or warnings detected`；`e2fsck -n` = `clean, 11/3842048 files`。
- 最终 `df -h /mnt/disk`：**58G 总量 / 已用 24K / 可用 58G（1%）**，至此才算真正扩出可用空间。
- FAT 脏位、boot sector 差异、坏目录项提示随格式化全部消失。

⚠️ **ext4 的代价**：Windows 不能直接读取，需第三方 ext4 驱动或格式化回去；以后若要把盘接回电脑拷文件会麻烦。长期使用请勿带电热插拔，先 `ssh onecloud "sync; umount /mnt/disk"` 再拔。

**SD 卡与 U 盘的效果区别（2026-11-14 00:43 实测复核，并修正前述"控制器未枚举"判断）**

结论先说：**换了不会更快**，两者都属于「约 20 MB/s 这一档」；差别在接口拓扑、供电、可维护性和启动用途。

| 维度 | SD 卡 | U 盘（本机已装） |
|------|-------|------------------|
| 总线 | `mmc@8c20` SDIO，4-bit、`cap-sd-highspeed`（50MHz → **25 MB/s 封顶**），**无 UHS 属性** | `dwc2` USB2.0 480Mbps → usb-storage → SCSI 层 |
| 速度 | 实际约 15~22 MB/s；U3 / V30 卡也跑不出高速 | **写 17.2 / 读 20.1 MB/s**（128MB dd O_DIRECT 实测） |
| 随机小 IO | 通常更弱（为顺序大文件优化） | 一般、略好；都不适合数据库 / Docker data-root 高频写 |
| CPU 开销 | MMC 控制器 DMA，路径短，开销低 | 多一层 USB 协议栈与中断，在 Cortex-A5 上更吃 CPU |
| 供电 | 板载 `vmmc-supply`，稳定 | USB 口 `vusb_d dummy regulator` 无电源管理；低功耗 U 盘 100mA 无碍，机械盘会掉盘 |
| 接口占用 | **不占 USB 口**（两个都很宝贵） | 占 1 个 USB 口 |
| 插拔 | **已装回外壳 → 插卡要再拆一次机**（加热盖板 + 6 颗螺丝），之后每次插拔都得开壳；但有 `cd-gpios` 支持卡检测 | 即插即用，`umount` 后热插拔 |
| 启动 / 救砖 | 独立 MMC host，U-Boot 可从 SD 启动，是变砖后的卡刷后路 | 只能当数据盘，线刷仍需双公头 USB |
| 设备名 | `/dev/mmcblk0` ⚠️ 与系统盘 `/dev/mmcblk1` 只差一位，极易格错 | `/dev/sda` / `sda1` |
| 寿命 | 都无 TRIM、磨损均衡靠主控，SD 卡主控通常更弱 | 同类；长期 7×24 写入都不如 SSD |

**选用建议**

- 已装好外壳、U 盘也格式化成 ext4 跑通了 → **继续用 U 盘**，没必要为 SD 卡再拆机，速度不会提升。
- SD 卡值得用的场景只有两个：① 两个 USB 口都要留给别的设备；② 做一张救砖 / 备用启动卡。
- 真要提速，换介质没用——瓶颈是 USB2.0 与 4-bit SD 总线本身。走千兆网 NFS/SMB（60~100 MB/s），或换有 USB3.0 / SATA 的机器。
- 两者都建议 ext4；插 SD 卡后先只读 `lsblk` 确认设备名，**绝不能格式化 `mmcblk1`**。

设备树证据：`dtc -I dtb -O dts /boot/dtb/meson8b-onecloud.dtb` 中 `mmc@8c20` 节点（含 `slot@1`、`cd-gpios = <0x0f 0x35 0x01>`），dmesg `[4.355357] platform c1108c20.mmc:slot@1: Got CD GPIO`；对照 `mmc@8e00` 是 eMMC（8-bit、200MHz、HS200、non-removable）。检测与测速脚本 `H:\onecloud\sd_vs_usb_probe.py`。

---

### 10.3 内存能否扩容（2026-11-13 实测 + 资料核对）

**结论：物理上不可扩，实际能做的是「让 1GB 更好用」。**

硬件事实：板载 **2 颗 MIRA / Deutron（力晶制造）`P3P4GF4BLF-GGN`**，4Gbit = 512MB、`256M×16bit`、**96-ball FBGA**、DDR3L 1.35V，两颗组成 1GB / 32bit 总线。BGA 直接焊在 PCB 上，**无内存插槽、无 SO-DIMM、无预留空焊位**。

内核实测（本机）：
```
Memory: 927848K/1048576K available   # 物理就是 1GiB
MemTotal 983Mi / 已用 100Mi / 可用 883Mi
cma: Reserved 64 MiB；highmem 196608K
/proc/cmdline 无 mem= 限制            # 不是软件屏蔽，是硬件容量
```
现有优化已由 Armbian 默认配好：`zram0` 491.7Mi（lzo-rle 压缩交换，priority 5，swappiness 100）、`zram1` 50Mi 挂 `/var/log`（zstd），服务 `armbian-zram-config` / `armbian-ramlog` 均 active。minimal 系统下内存很宽裕。

**为什么不建议换颗粒**：S805 的 32bit DDR3 控制器板级设计上限约 1~2GB，理论上可换 2×1GB（8Gbit×16）颗粒，但要同时满足：pin-to-pin 兼容的颗粒（难找且需确认 S805 寻址支持）、BGA96 热风拆焊 + 植球、以及**最致命的**——晶晨闭源 BL2/U-Boot 里的 DRAM 训练与容量参数是写死的，社区 Armbian 用原厂 bootloader 二进制，无源码可改，焊上也多半仍识别 1GB 或干脆不启动；32 位内核下 2GB 还会加剧 highmem/lowmem 压力。加上要再拆一次外壳、失败即变砖，成本远超这台二手机器本身。**社区没有玩客云 1GB→2GB 的可靠成功案例**；恩山流传的拆焊帖是 ChainedBox / 我家云 / 粒子云的换 eMMC + 重焊折腾记录，作者自述「工具配件的钱够再买一台」。

> ⚠️ 避坑：网上《玩客云内存升级全攻略》类文章是内容农场拼凑的（把 12V 电源写成 5V/2A、虚构「S805 与 S812 两种主控版本」「10 位极客实测数据」），别照做。

**实际可做的四条（按性价比排序）**

| 做法 | 优点 | 缺点 |
|---|---|---|
| ① 保持现状（推荐） | 零风险；883Mi 可用足够跑轻 NAS / 下载机 / 单容器 | 跑不了 CasaOS 全家桶、Java / Node 重服务 |
| ② 微调 zram | 换 zstd 压缩率更高，或适度增大容量防 OOM | zram 占的是**物理内存**，调太大反而挤占可用内存；Cortex-A5 压缩算力弱，现有 491.7Mi 已是合理折中 |
| ③ 外置盘加 swap 文件 | OOM 兜底，避免直接被杀进程 | USB2.0 / eMMC 慢，**只防崩溃不提速**，还增加盘磨损；须设低优先级让 zram 先用 |
| ④ 减负 / 换机 | 容器限内存、缓存日志挪外置盘；实在要 2~4GB 就换 S905X / N1 等几十到百元板子，比改这台划算 | 换机要重新迁移服务 |

另有两个比容量更常见的瓶颈：**armv7 32 位**（单进程地址空间有限，很多镜像无 armv7 版，刷不了 64 位系统）和 **Cortex-A5 顺序执行核心**（四核但单核性能弱，内存再大也提升不了 CPU 密集型任务）。

---

## 十一、参考链接

| 内容 | 链接 |
|------|------|
| 硬件规格、用途与风险说明 | `https://www.xgiu.com/onecloud_armbian` |
| 拆机过程、1.0 / 1.3 短接点辨识（含图） | `https://cloud.tencent.com.cn/developer/article/2485538` |
| 短接点放大图、Reset 免拆说明 | `https://xwenw.com/2918.html` |
| 拆机短接 + Armbian 直刷 + CasaOS（含图） | `https://www.cpolar.com/blog/teach-you-how-to-save-the-dust-eating-player-cloud-with-armbian-casaos-and-xiaoya-alist-you-can-get-a-home-cloud-for-just-a-few-dozen-yuan` |
| 刷 Armbian 后的换源、固定 IP、挂载、Docker/OpenWrt | `https://www.dn580.com/hlw/1719329455a1285340.html` |
| WS1608 线刷 Ubuntu 22.04（两次线刷、取消擦除 bootloader） | `https://www.right.com.cn/forum/thread-8437381-1-1.html` |
| 直刷包规则与工具版本要求 | `https://github.com/muzihuaner/Casaos_Onecloud/blob/main/INSTALL.md` |
| 最新 Armbian 直刷镜像 | `https://github.com/rmoyulong/OneCloud_armbian/releases` |
| V1.3 第 4/5 电阻引脚、先试 Reset 免拆 | `https://xwenw.com/249409.html` |
| 短接实操技巧（智能插座定时上电、台式机更稳） | `https://blog.csdn.net/weixin_44237492/article/details/128799989` |

---

*本文档由公开社区资料整理，仅供个人设备折腾学习使用；操作前请自行核对固件发布页的最新说明与校验值。*
