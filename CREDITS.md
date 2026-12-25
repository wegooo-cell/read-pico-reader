# 特别鸣谢 / Credits

**KiikoRead** 的成长离不开社区开发者、开源奠基者与基础设施伙伴的长期支持。谨以此页向所有为 KiikoRead 贡献代码、灵感与服务的开发者致谢（同时也可在官网 [kiikoread.com/credits](https://kiikoread.com/credits) 查看）。

---

## 核心致谢 · Core Contributors & Infrastructure

### Moku Yui（[@MokuMMk](https://github.com/MokuMMk)）
- **合并贡献**：主仓 `read-pico-reader` **88 个 PR** + `Metalio-S31-kiikoread` **5 个 PR**，以及持续的关键特性与底层提交
- **主要工作**：
  - 建立 Pico（ESP32-S3）与 Metalio 4.7（ESP32-S31）双板统一代码层与构建架构
  - 统一全套 Lucide 界面图标；实现竖排阅读、EPUB 内嵌字体、行内插图、WebP / 渐进 JPEG / GIF 首帧解码、跨文件脚注与弹出浮卡、插图双指/双击缩放平移
  - 实现蓝牙翻页器（含月星通与标准 HID 手柄支持）、ESP-NOW 双机设置与进度同步、XTH 云壁纸
  - 深度打磨 S31 充电 IC 优化与快充、低残影与 DC 平衡恢复、电量平滑算法、触摸加密采样、Pico 独立网页刷机与分区守卫
  - 接入 Metalio S31 维护模式 **GitHub OTA + Algorithnm OTA** 双来源升级与慢速链路优化

### Algorithnm
- **服务支持**：为 **Metalio S31** 免费提供稳定可靠的自建在线 OTA 服务
- **主要工作**：提供独立固件托管与 `/firmware/latest` 公网分发节点，现已正式接入 Metalio S31 维护模式「Algorithnm OTA」，显著改善国内环境下的在线更新体验

### 早期上游框架奠基作者：Zhang Rui（[@evnydd0f](https://github.com/evnydd0f)）与 [@UNSaWEN](https://github.com/UNSaWEN)
- **开源奠基**：为早期 `Read_Pico` 项目奠定了工程框架、电子书阅读器与 Wi-Fi 传书基础实现、分区方案及初始开发文档，是 KiikoRead 得以持续演进的重要基石

---

## 性能优化与体验贡献 · Performance & Experience

### Bryan Zhang（[@zhubeilife](https://github.com/zhubeilife)）
- **合并贡献**：**13 个 PR**（`#97`, `#100`, `#102`, `#103`, `#113`–`#117`, `#121`, `#123`, `#124`, `#132`）
- **主要工作**：
  - 贡献 Pico 快速灰阶翻页模式、可复现的逐阶段翻页计时基准
  - 实现进度离路径异步保存与原位覆写，以及向后翻页、插图→正文跨页、章末下一章的双向预读缓存
  - 大书库封面加载提速、阅读排版独立上下页边距、压缩图标释放固件空间、灰度 SD JPEG 与设置头像修复，以及主机回归测试维护

---

## 社区开发者贡献 · Community Contributors

### damo（[@ismoss](https://github.com/ismoss)）
- **合并贡献**：**4 个 PR**（`#46`–`#49`）
- **主要工作**：新增锁屏密码「解锁宽限期」（短时间反复唤醒免输密码）、密码提示改纯白底防误刷、设置开关纯黑白消除滚动黑闪、设置主页提示行按墨迹中心对齐

### hiki（[@mrrobot97](https://github.com/mrrobot97)）
- **合并贡献**：**3 个 PR**（`#72`, `#75`, `#79`）
- **主要工作**：修复阅读工具栏悬浮与 Pico 深睡单击唤醒、修复沉浸阅读翻页进度条闪黑、减少锁屏与解锁闪屏及等待耗时

### [@cj3513](https://github.com/cj3513)
- **合并贡献**：**1 个 PR**（`#21`）
- **主要工作**：优化主页水波纹刷新调度（16 带紧凑调度），加快主页切换速度

---

## 第三方开源组件与上游声明

KiikoRead 同时基于 MindReset 官方示例固件以及 Lucide、epdiy、libwebp、JPEGDEC、lowzag、pypinyin、Noto Sans SC、ESP Web Tools 等优秀开源项目构建，完整许可与第三方声明请见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) 与 [LICENSE](LICENSE)。

> *In English:* Special thanks to **Moku Yui (`@MokuMMk`)**, **Algorithnm** (free Metalio S31 online OTA service), early upstream founders **Zhang Rui (`@evnydd0f`)** and **`@UNSaWEN`**, **Bryan Zhang (`@zhubeilife`)**, **damo (`@ismoss`)**, **hiki (`@mrrobot97`)**, and **`@cj3513`** for their code, architecture, performance work, and infrastructure support.
