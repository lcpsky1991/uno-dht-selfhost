# 硬件开发 · DHT 温湿度采集与自托管

基于 Arduino UNO R3 + DHT11 的温湿度采集系统，从传感器到自建服务器全链路 DIY，不依赖任何 IoT 云平台。

主线是一条完整数据链路：**DHT11 → UNO R3 → 串口 → 树莓派级 ARM 小主机（玩客云）→ SQLite + Web 面板**。
仓库同时收录了同一目标的其他几条技术路线（ESP-01S 直连、涂鸦 WBR3），用于对比取舍。

## 四条数据链路

| 方案 | 目录 | 说明 |
|---|---|---|
| **UNO USB → 玩客云**（当前主线） | `UNO_Serial_Upload/` | UNO 直接插小主机 USB 口，systemd 服务常驻采集，无需电脑 |
| UNO USB → 电脑 → HTTP | `UNO_Serial_Upload/upload_bridge.py` | UNO 插在电脑上，脚本转发到服务器；出差/调试时用 |
| UNO + ESP-01S 直连 | `DHT11_HTTP_ESP8266/` | ESP-01S 跑 AT 固件，透明传输 HTTP，不经过中间主机 |
| UNO + 涂鸦 WBR3 | `TuyaWBR3_DHT/` | 走涂鸦云。**WBR3 通用固件不开放自定义服务器**，仅作记录 |

## 目录结构

```
UNO_Serial_Upload/          固件 v2.0 + 桥接 + 服务器端
├── UNO_Serial_Upload.ino       固件源码（单总线手写时序，零第三方库）
├── UNO_Serial_Upload.v2.0.hex  编译产物，可直接烧录
├── upload_bridge.py            PC 侧串口 → HTTP 转发
├── test_server.py              接收端接口自测
└── wankeyun/                   小主机部署包
    ├── dht_server.py           接收服务 + Web 面板 + SQLite
    ├── dht_bridge.py           串口采集服务
    ├── dht-server.service      systemd 单元
    ├── dht-bridge.service      systemd 单元
    └── install.sh              一键部署（幂等）
DHT11_HTTP_ESP8266/         ESP-01S 直连方案
TuyaWBR3_DHT/               涂鸦 WBR3 方案（含协议文档、SDK 参考）
DS18B20/                    DS18B20 单总线温度采集示例
LCD1602/                    LCD1602 显示字符示例
images/                     实物接线照片
*.md                        技术文档与踩坑记录
```

## 串口协议

固件 v2.0 起，数值统一放大 10 倍，为 0.1 精度预留：

```
DATA2,<seq>,<temp_x10>,<hum_x10>,<sum>

例：DATA2,1,230,210,185   → 23.0℃ / 21.0%RH
    sum = (seq + temp_x10 + hum_x10) & 0xFF
```

- 9600 8N1，默认 60 秒一条
- 读取失败只输出 `#ERR,<code>`，**绝不上报无效读数**
- 错误码：`1` 起始信号失败 / `2` 响应超时 / `3` 数据位超时 / `4` 校验和错 / `5` 全零帧 / `6` 超量程
- 桥接同时兼容旧格式 `DATA,<seq>,<t>,<h>,<sum>`，回退固件不影响链路

DHT11 与 DHT22 位时序一致，只需改一个宏：

```c
#define DHT_MODEL_DHT22 0   // 换成 1 即为 DHT22，协议与桥接无需改动
```

## 快速开始

### 部署接收端（Armbian / Debian 系 ARM 小主机）

```bash
scp -r wankeyun/ root@<host>:/opt/dht11/
ssh root@<host> "bash /opt/dht11/install.sh"
# 浏览器打开 http://<host>:8080/ 看实时面板
```

`install.sh` 幂等，只写 `/opt/dht11` 和两个 `dht-*.service`，不动系统其他服务。

### 编译并烧录固件

```bash
arduino-builder -compile -fqbn arduino:avr:uno UNO_Serial_Upload.ino
avrdude -p atmega328p -c arduino -P COM5 -b 115200 -D \
        -U flash:w:UNO_Serial_Upload.v2.0.hex:i
```

也可直接用 Arduino IDE 打开 `.ino`，或用归档好的 `.v2.0.hex` 免编译烧录。

### PC 侧桥接（可选）

```bash
python upload_bridge.py --list      # 确认 Arduino 在哪个 COM
python upload_bridge.py --dry-run   # 只打印，验证串口链路
python upload_bridge.py             # 正式上报
```

## 硬件

| 部件 | 型号 | 备注 |
|---|---|---|
| 主控 | Arduino UNO R3 (ATmega328P) | 5V 逻辑，单硬件串口 |
| 传感器 | DHT11（KY-015 模块） | 3 针，板载上拉，D2 单总线 |
| 小主机 | 玩客云 WS1608 | Amlogic S805，armv7，1GB 内存，跑 Armbian |
| 无线方案 | ESP-01S（AT 固件） | 备选直连路线 |

## 已知限制

**DHT11 的湿度量程是 20–90%RH**。房间湿度若长期低于 20%，读数会落在量程外，输出 0%、2% 这类无意义值——这不是空气干燥到那个程度，而是传感器算不出来。

温度侧没有这个问题（量程 0–50℃），但分辨率只有 1℃，相邻两次读数的差别常常不可见。

要 0.1℃ 精度和 0–100%RH 覆盖，换 DHT22 即可，只改一个宏；固件、桥接、服务端均无需改动。

## 文档

- `arduino实验.md` — 早期实验记录
- `硬件开发知识点汇总.md` — 单总线、I2C、串口等基础笔记
- `玩客云WS1608拆机刷Linux.md` — 旧设备改造为 ARM 服务器的完整流程
- `刷机现场操作卡.md` — 刷机步骤速查

## License

代码部分 MIT。`37款传感器套件资料/`、厂商 SDK 与协议文档版权归原厂，未纳入仓库。
