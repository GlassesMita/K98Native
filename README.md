# K98 Native

让凌豹 K98 有线键盘的 101 个灯位跟随 Wallpaper Engine 的场景和视频壁纸变化。Wallpaper Engine 直接加载一个 x64 DLL，通过 USB HID 更新灯光。无需运行独立桥接程序、iCUE 或 .NET。

A native Wallpaper Engine plugin for the wired Lingbao K98. It samples scene and video wallpapers and updates 101 RGB keys over USB.

[下载 v3.0.1 安装包](https://github.com/GlassesMita/K98Native/releases/download/v3.0.1/K98Native-3.0.1-win-x64.zip) · [所有版本](https://github.com/GlassesMita/K98Native/releases) · [反馈问题](https://github.com/GlassesMita/K98Native/issues)

## 兼容范围

| 项目 | 已验证范围 |
| --- | --- |
| 系统 | Windows 11 x64 |
| Wallpaper Engine | 2.9.50，`wallpaper64.exe` 文件版本 2.9.0.50 |
| 键盘 | 凌豹 K98 有线版，USB VID/PID `258A:010C`，型号响应 `03 00 00 00 02 12` |
| 壁纸 | 场景和视频。暂不支持 Web 和应用类壁纸 |

这是第三方插件，使用 Wallpaper Engine 私有接口。它会检查宿主构建信息，不匹配时拒绝初始化。Wallpaper Engine 更新后可能需要重新适配。插件在宿主进程内运行，插件故障也可能影响壁纸程序。蓝牙、2.4 GHz 和其他键盘型号不在本版本支持范围内。

## 安装

1. 将键盘切到 USB 有线模式。退出凌豹灯控软件、旧版 K98Bridge 和其他控制同一键盘的程序。
2. 从系统托盘退出 Wallpaper Engine，解压上方的安装包。
3. 在 Steam 库中找到 Wallpaper Engine，通过「管理 → 浏览本地文件」打开安装目录。将压缩包里的 `plugins` 文件夹合并到此目录，保留原有文件。
4. 确认文件位置如下，启动 Wallpaper Engine，在「设置 → 插件」中检查 K98Native 是否启用，选择场景或视频壁纸。

```text
wallpaper_engine/
├── wallpaper64.exe
└── plugins/
    └── K98Native/
        └── K98Native64.dll
```

下载单个 DLL 时，也可以手动创建上述目录并放入文件。插件与原装 iCUE & Chroma SDK 模块独立，原装文件可以保留。

**卸载**时从托盘退出 Wallpaper Engine，移走 `plugins\K98Native\K98Native64.dll`，重新启动即可。若启动异常，也可以在 Wallpaper Engine 关闭时按此方法移走插件。

## 工作方式

- 宿主提供 80 × 10 的 RGB 颜色帧。插件按每个键的中心位置取样，USB 写入由独立线程完成。多个显示器同时播放时优先使用首个活跃来源，该来源超过 500 毫秒没有新帧时，其他活跃来源可接管。
- 内部处理目标为 60 FPS。动态灯效在空闲时约每秒写入 15 次，键鼠活动期间或颜色不变时约每秒 10 次。实际频率取决于壁纸和 USB 设备。
- 切换壁纸时最多保留旧颜色 1.5 秒。新来源开始后的前 1.2 秒内跳过开场全黑帧，遇到有效颜色立即结束保护。正常播放期间对全黑帧保留 120 毫秒缓冲。有意设计的黑场可能延后显示。
- 插件核对设备接口、报告长度和型号后才发送临时灯光。它不写入固件或板载预设。输入活动判断使用 Windows 最近输入时间戳，不采集键名和输入文字。

## 排查

日志位于 `%LOCALAPPDATA%\K98Native\native.log`。状态变更时和运行期间约每 30 秒记录一次统计，达到 1 MiB 后停止追加。

| 状态 | 说明 |
| --- | --- |
| `state=1` | 等待颜色帧。检查壁纸类型及播放状态 |
| `state=2` | USB 写入成功。`rx` 是接收帧计数，`tx` 是成功写入计数，`usbLit` 是最近一帧的非黑灯位数 |
| `state=3 / 4 / 5` | 未找到设备、找到多个匹配设备或型号不符 |
| `state=6` | 检测到 `OemDrv.exe` 或 `K98Bridge.exe`。退出冲突程序后等待重新检测 |
| `state=7` | 设备通信异常。检查连接和日志中的 `err` |

没有日志时，先核对插件目录、x64 宿主和版本。反馈问题时可以提供版本、连接方式和几行统计，避免上传个人配置、转储或壁纸文件。

## 构建与测试

需要 Windows x64、PowerShell 和 Visual Studio 的 MSVC x64 工具。在仓库根目录执行以下命令。

```powershell
.\build.ps1 -Test
```

生成文件位于 `dist\K98Native64.dll`。离线测试使用模拟宿主和模拟设备，覆盖 101 个灯位、颜色顺序、发送节流、黑帧处理、壁纸订阅和释放。编译和测试不要求连接键盘。

发布页提供 `SHA256SUMS.txt`。可用以下命令计算下载文件的校验值进行比对。

```powershell
Get-FileHash .\K98Native-3.0.1-win-x64.zip -Algorithm SHA256
```
