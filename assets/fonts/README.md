# HUD 像素字体

`fusion-pixel-12px-monospaced-zh_hans.bdf` 来自 TakWolf 的
[Fusion Pixel 2026.11.10](https://github.com/TakWolf/fusion-pixel-font/releases/tag/2026.11.10)，
为 12px 等宽简体中文版本。原始 BDF 由 Git LFS 管理；字体及其字形数据使用
[SIL OFL 1.1](OFL.txt)，各字源的版权和许可保留在 [LICENSES/](LICENSES/)。

构建时，`tools/ui/embed-hud-font.py` 从 BDF 提取 HUD 文案和 ASCII 所需字形。
生成的点阵数据随程序编译，目标机不需要安装字体或携带 BDF。
