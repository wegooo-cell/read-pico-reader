# S31 双来源 OTA：GitHub OTA 与 Algorithnm OTA

S31 0.5.0 的单阅读器布局由维护程序（`KiikoRead_S31_Rescue`）执行联网升级，与 Pico 一样区分两个独立来源：

- **GitHub OTA**：读取官方 GitHub Pages 清单 `https://wegooo-cell.github.io/read-pico-reader/metalio-s31-050-update.json`，继续使用 `schema=1` 清单、版本号比较、整包 SHA-256 及原有 GitHub 下载流程；安装不会改写 Algorithnm OTA 的时间戳。
- **Algorithnm OTA**：读取自建平台固定公开接口 `http://wall.smn.icu:52166/firmware/latest`，按平台 `publishedAt` 升级/回滚，校验摘要与 S31 镜像后安装并确认时间戳。

维护模式首页同时显示「GitHub OTA」和「Algorithnm OTA」两行（USB 串口快捷键分别为 `G`、`A`）；检查某来源后该行变为「确认 OTA 安装」，再次点击只安装刚检查成功的来源。

Algorithnm OTA 的原接口：

`GET http://wall.smn.icu:52166/firmware/latest`

设备端不携带任何 Agent Key 或管理密钥。接口响应和发布方式见平台的使用说明；平台把三类固件发布为一个全局最新版本。

## 设备流程

1. 维护程序只接受本平台固定来源生成的 `http://wall.smn.icu:52166/firmware/files/<releaseId>/app`，校验 `releaseId`、`version`、14 位 `publishedAt`、`files.app.size` 与 `files.app.sha256`，并拒绝重复键或尾随载荷。
2. 用平台返回的 14 位 `publishedAt` 与 NVS 中已确认的 `stamp` 比较，而不是比较版本号大小。回滚会把旧版本重新发布成更大的时间戳，因此设备也能按平台指示回滚。没有确认记录时先提供一次最新版本用于建立记录。
3. 下载到 TF 卡的临时文件（`/.Metalio-S31-ota-download.bin`）后，先核对 ESP 应用头、`Kiikoread_Metalio_S31` 项目、版本号和整包 SHA-256，再写唯一的 `reader` 分区；失败不会切换到不可用镜像。
4. 安装前在 NVS `ota_state` 命名空间记录 `pending_stamp`、`pending_version`。整包校验、写入阅读器分区和启动槽选择全部成功后，维护程序将时间戳写入已确认的 `stamp` 并清除待确认键；这对尚未包含转正回调的已发布 beta.5 阅读器同样有效。安装失败时清除待确认值且不确认新时间戳。由本源码构建的阅读器还会在硬件、显示与触摸启动成功且运行版本匹配时转正，兼容先写 pending 的流程。
5. 平台直链返回完整 `200` 与 `Content-Length`，不支持 Range。下载中断后从零重新下载（最多 4 次尝试；Algorithnm OTA 总时限 20 分钟，GitHub OTA 保留 10 分钟），最终仍由整包 SHA-256 与 ESP 镜像校验兜底。
6. 下载进度按 1% 更新；维护模式 STA 关联后关闭 802.11 省电以降低小块 HTTP 读取延迟。2026-12-24 本机 S31 实测弱信号约 10–12 KB/s，5.46 MB 主程序需要约 8–9 分钟，因此前几十秒没有完成安装属于慢速下载而非 0% 卡死；旧版每 10% 才刷新一次使该等待不可见。

## 说明与边界

- 2026-12-24 实测补充：Algorithnm 平台接口与本机 PC 下载正常（约 0.5 秒）；S31 到路由器的弱信号链路仅约 10–12 KB/s，关闭省电后仍受无线链路限制。GitHub OTA 直连未作为本轮验收项。

当前接口是用户指定的明文 HTTP 地址。设备固定该源且不跟随重定向；整包 SHA-256 能发现下载损坏，但同一 HTTP 响应中的摘要不能抵御能篡改链路的中间人。部署 HTTPS 后，应把 `S31_OTA_PLATFORM_ORIGIN` 改为对应的 HTTPS 源并重新验证证书与下载。
- 平台只有一个全局最新版本。该端点供 S31 使用时，平台应发布 `Kiikoread_Metalio_S31` 的完整应用镜像；设备若收到其他项目或版本不匹配的镜像会在擦写阅读器分区前拒绝。
- 发布到该平台需要分段烧录包、合并烧录包和主程序包三类固件；它们来自同一次构建。主程序包必须能放入 S31 的 `reader` 槽（最多 `0x760000` 字节）。密钥只在平台的发布侧使用，绝不写入固件或仓库。
- 本集成修改固件源码并增加主机协议回归；真机串口、下载、启动确认与回滚仍需实机验收。

English: S31 0.5.0 updates are installed by the maintenance app from the pinned self-hosted endpoint `http://wall.smn.icu:52166/firmware/latest`; no agent key is embedded. Updates are ordered by the 14-digit `publishedAt`, downloaded from the platform `urls.app`, verified by image header and whole-image SHA-256 before writing the only reader slot, and recorded as confirmed in NVS only after installation succeeds; this interoperates with the published beta.5 reader, which predates the pending-callback. Readers built from this source additionally promote a pending stamp only after a healthy boot with the matching version. The platform file endpoint does not implement Range, so interrupted downloads restart from zero. The user-supplied HTTP origin is plain text; switch the pinned origin to HTTPS and revalidate once the platform offers it. Host regression covers manifest bounds; hardware OTA/rollback acceptance still requires a device.

本地构建说明：同步的 0.5.0-beta.5 公开源码快照缺少私有 `epd_lcd_set_min_phase_us` 实现，`read_pico_epd_timing.c` 提供弱定义回退以恢复可链接性；如果配套私有驱动提供强符号则自动覆盖。维护程序用此公开快照构建并通过完整链接；本次本地刷机组合为“自建平台维护程序 + 已发布的 beta.5 阅读器镜像”。

## 2026-12-24 上游 CloudZao 网络优化核对

查看了 `https://github.com/CloudZao/Metalio-E-INK4-Plus` 至 `8c3359f`（v2.0.94）的相关代码与提交：

- `2c1e5ef`（v2.0.66）：STA 启动/恢复前设置 `WIFI_PS_NONE`，并用 `esp_wifi_set_protocol()` 限定 `11b|11g|11n`，明确关闭 802.11ax；470 另有 TX 功率请求限制，S31 保持原原始上限。
- `4b607a1`（v2.0.89）：调整 S31 WiFi/lwIP 接收缓冲、邮箱、PSRAM 优先、静态 TX 与聚合窗口等为固定值。
- `8c3359f`（v2.0.94）：显式固定 Wi-Fi Remote 静态 RX=16、RX BA=16，避免旧 sdkconfig 保留不同默认值。

已在维护程序中移植 STA 档位：启动前关闭省电并限定 b/g/n（同时保留关联后的省电关闭）。本机日志确认从 `phymode 11ax` 变为 `11bgn`、HT MCS5、RSSI 约 −68 dBm，首次即关联成功。但前 512 KB 下载耗时约 55.8 秒（约 9.4 KB/s），并未恢复吞吐；此前 11ax 关闭省电后约 10.7–11.9 KB/s。当前 `.sdkconfig` 已有 Remote RX/BA=16 等上游调参，其他差异为更大的 host RX 缓冲（64 对 32）、TCP 窗口（65535 对 32768）和邮箱（64 对 32），不是上游缺少这些参数。结论：上游改动值得保留以提升关联稳定性，但在本机这条链路上没有解决约 10 KB/s 的瓶颈；上游文档也强调吞吐取决于实际无线拓扑与距离。

## S31 慢速 Algorithnm OTA 提示

上游 STA 配置移植后实测仍未提升本机吞吐，因此 S31 通过 Algorithnm OTA 下载时，进度页固定显示两行提示：

> 因设备硬件限制，OTA速度不佳，请耐心等待。
> 感谢Algorithnm提供的 OTA 服务。

提示仅在 S31 的 Algorithnm OTA 下载阶段显示，进度条继续按 1% 更新；GitHub OTA 和其他校验/写入提示不显示该文案。维护字库已重新生成并包含全部新增汉字。
