# LabelQt

LabelQt 是给漫画翻译、校对和嵌字同伴一起用的工具，支持经典 LabelPlus `.txt` 工程。

在对话框旁点一下，写下译文。下一位接手的人点同一个编号，就能找到这句话在画面里的位置。等字嵌好了，还能把原图和成图摆在一起，直接框出需要改的地方。

[下载发行版](https://github.com/Shitful1919810/LabelQt/releases) · [电脑端和移动端手册](manual/) · [从源码构建](readme.txt) · [反馈问题](https://github.com/Shitful1919810/LabelQt/issues)

![电脑端：点击图上的 5 号，右边选中对应译文](manual/assets/main-window.png)

## 从原图到交稿

- **打标翻译**：打开已有 TXT，或选一个装着原图的文件夹新建工程。点气泡放编号，双击编号改字。对白、旁白、拟声词可以分组看。
- **页面管理**：拖动缩略图把封面放回第一张，按页序批量改名，或给缺图的页面重新指定图片。
- **校对译文**：先点“开始校对”，再像平常一样改。可以给一句话或一整页留批注，告诉译者为什么这么改。
- **差异对比**：看这一轮改了什么，也能直接比较两份 TXT。想只看改过的台词，就筛出文本变更，导成 PDF 或 HTML。
- **图校**：原图和嵌完字的成图一起放大。发现漏嵌、错字或压线，框出来发给同伴。收到返稿，只看这次改过的页。

![电脑端图校：左边是原图，右边是嵌好字的成图](manual/assets/review.png)

<details>
<summary>再看看页面管理和校对变更</summary>

![按缩略图调整页序](manual/assets/page-manager.png)
![对照原译稿和校对稿，查看增删和批注](manual/assets/proofread-diff.png)

</details>

## 在手机上接着做

Android 版目前是**技术预览**。把译稿和原图一起打包导入，或直接用一包原图开工。应用改的是本地副本，原来的压缩包不会变。交稿时选“分享 ZIP”，只给同伴看改动就分享 PDF。

<p align="center">
  <img src="manual/assets/phone-editor.png" width="31%" alt="移动端点编号编辑译文">
  <img src="manual/assets/phone-proof.png" width="31%" alt="移动端查看译文变更">
  <img src="manual/assets/phone-marked.png" width="31%" alt="移动端在成图上框出问题">
</p>

页面管理、批量替换、合并和两份独立工程的比对请用电脑端。手机上要换设备接着图校，记得另发图校记录和两套图片。详见 [Android 使用说明](docs/android-user-guide.md)。

截图中的示例漫画是[《天狗の新聞屋さん》](https://www.pixiv.net/artworks/53746064)，由 **ベルの巣** 制作，首发于 2015 年 5 月 10 日。

截图来自 Fedora 45 KDE。移动端展示的是在电脑上运行的实际移动界面，并非 Android 真机截屏。[手册源码与截图](manual/)随仓库提供。

## 开发与贡献

LabelQt 用 C++ 和 Qt 6 编写。Windows、Linux 桌面端与 Android 端共用工程读写和校对逻辑。桌面脚本功能仍在开发，见 [SDK](sdk/README.md)。

- [编译与打包](readme.txt)：Windows / Linux、Debug / Release、RPM、APK，以及两本 Typst 手册。
- [贡献指南](CONTRIBUTING.md) · [架构](docs/architecture.md) · [代码导览](docs/code-walkthrough.md) · [开发工具](docs/devtools.md) · [测试](tests/README.md)

## 致谢与许可

早期操作方式参考了 [LabelMinusinWPF](https://github.com/Yilibala-kid/LabelMinusinWPF)。LabelQt 是独立实现，不包含原 WPF 代码，也不是 LabelPlus 或 LabelMinus 的官方项目。

项目源码采用 [MIT](LICENSE.txt)。Qt 等依赖见 [第三方声明](THIRD_PARTY_NOTICES.md)；截图中的示例漫画和译文不属于软件源码许可范围，见 [素材说明](manual/SCREENSHOTS.md)。
