# Ring Mod

Chicken Chukka 制作的吉他环形调制与移频效果器。用 SIDE 在双边带、上移和下移之间过渡，让拨弦力度控制调制，再用 ALT 切到第二种演奏状态。

**AUv2 · Apple Silicon · macOS 12+ · 0.1.16**

[下载 AU 插件](https://github.com/Huangjunhaoo/ring-mod-mac/releases/download/v0.1.16/Ring-Mod-AU-0.1.16-arm64.zip) · [使用手册](Manual-zh.txt) · [版本与校验文件](https://github.com/Huangjunhaoo/ring-mod-mac/releases/tag/v0.1.16)

![Ring Mod 主面板，当前预设 Low Tide](RingMod.png)

## 安装与使用

1. 退出音频宿主，解压下载的插件包。将 `Ring Mod.component` 放入 `~/Library/Audio/Plug-Ins/Components/`。可以在访达按 ⇧⌘G 前往此目录。
2. 重新打开宿主并扫描 Audio Units，在 **Chicken Chukka → Ring Mod** 中加载。此版本为本机签名，未经 Apple 公证。仅包含 AU，需使用支持 AUv2 的宿主。
3. 第一次可试 **PC 002 Low Tide**。弹一个长音，听音高连续下沉。按 ALT 反转方向，再按一次恢复。

支持单声道、单声道转立体声及立体声。初次建立资料库时会写入六个音色，已有预设保留。直接串联在吉他音箱模拟器之前时，建议保留 **ALIGN 关闭**。在另一条轨道并联同一干声时，可打开 ALIGN 和宿主延迟补偿。ALIGN 由每个插件实例独立保存。

## 演奏

| 控制 | 用法 |
| --- | --- |
| FREQ / SIDE | 低频段可做颤音，高频段可做金属音色。SIDE 居中产生双边带，向两侧偏移可突出其中一侧。 |
| GLISS | 做持续上升或下降的移频，可跟随宿主速度，也可用拨弦或 ALT 触发。 |
| ENV | 同时调制 FREQ、SIDE、LPF 和 GLISS RATE，使用 RELEASE 调节回落。 |
| ALT | 用 SET ALT 设置第二种演奏状态。MOM 按住生效，TOGGLE 按一下切换，选择随预设保存。 |
| 波形 | 正弦、三角、方波和锯齿波，展开后可调 CURVE、SYM 和 FOLD。 |

**六个预设**覆盖 Afterglow、Brass Bloom、Low Tide、Nickel Pulse、Wire Spring 和 Still Water。Nickel Pulse 使用 4 Hz 方波，长音上可能听见清晰的切分边缘。想柔和一点，试把 CURVE 从 0% 调到 −25%。

## 从源码构建

在 Apple Silicon Mac 安装 Xcode 或相应的命令行开发工具及 CMake 3.22 或更新版本。在仓库根目录运行以下命令。

```sh
bash au/build.sh
```

脚本核对并展开随附的 JUCE 8.0.6 构建源码，在本地编译 AU 和测试程序，检查签名并运行界面与预设测试。不会自动安装。生成的插件位于 `build-au/RingMod_artefacts/Release/AU/Ring Mod.component`。

如需验证音频处理、参数恢复和电平，运行以下命令。六预设校验以原厂音色为准，自定义同号预设可能导致对照结果不同。

```sh
unit="$PWD/build-au/RingMod_artefacts/Release/AU/Ring Mod.component"
build-au/host "$unit" --mono-stereo
build-au/host "$unit" --align
build-au/host "$unit" --levels
```

## 许可

Copyright © 2026 Chicken Chukka. Ring Mod is free software licensed under the [GNU Affero General Public License, version 3](LICENSE) (AGPL-3.0-only). It is provided without warranty.

`JUCE-8.0.6-build.tar.xz` 包含本版使用的 JUCE 模块、CMake 文件及构建工具源码。JUCE 及其第三方依赖保留各自的[许可声明](JUCE-LICENSE.md)。构建时在本地副本中调整 AU 参数名称的内存管理和旁通时的状态重置，改动见 [au/CMakeLists.txt](au/CMakeLists.txt)。
