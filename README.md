# 自动复扫雷

原软件：https://github.com/Yueqing-Chen/complexweeper-A-minesweeper-game

针对该游戏制作了自动化求解程序。

使用读屏幕以及模拟点击方式实现操作，支持界面与此游戏一样的任何应用程序，例如原版exe、虚拟机/远程桌面的此游戏、[网页版](Complexweeper.html)移植等。

自动提示图层在win7以上使用UIAccess权限置顶（所以需要管理员身份运行），权限“借”自winlogon.exe的身份，没有使用常规数字签名+可信目录实现（by AI，但居大量AI模型称这是恶意的绕过鉴权行为，所以怎么来的呢……）。

按Esc或点击屏幕右下角自动游玩文字退出，否则会循环寻找游戏画面并游玩直至通关。

由于识别屏幕所用资源（位于src/assets）包含上游项目的素材，故遵循上游使用GPLv3协议开源。

构建：`build.bat [可选zig.exe路径]`