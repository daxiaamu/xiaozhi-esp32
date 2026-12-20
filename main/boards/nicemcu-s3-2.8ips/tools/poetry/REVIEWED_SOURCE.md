# 古诗文朗读新版资料来源

本版逐篇导入古文之家的公开人工注音页面，完整保留原文对应的逐字拼音，不通过自动拼音模块推断多音字。每篇 JSON 的 `source_url` 记录对应来源，`pronunciation` 为 `editorial_source`。

- 小学、初中课标篇目：[中小学优秀诗文背诵推荐篇目](https://www.cngwzj.com/tangshi300/3514.html)
- [唐诗三百首拼音版全集](https://www.cngwzj.com/tangshi300/78.html)
- [宋词三百首全集注音版](https://www.cngwzj.com/tangshi300/2137.html)
- [《将进酒》全文逐字注音](https://www.cngwzj.com/pygushi/TangDai/12843/)

网站公开说明其采用教材和古代汉语工具书人工查证注音，所有内容可免费查看、复制、使用和阅读。新版仅使用公共领域古典原文与逐字读音作本地学习资料，未收录网站释义、翻译、图片、付费文档或朗读音频。部分古文读音存在不同教材或字典版本，实际录音仍需抽查听审。

校对流程包括正文与来源目录首句及长度核对、逐字拼音对齐、原有音频差异检测、Ogg Opus 格式及文件完整性校验。未取得完整注音的篇目不得自动加入教学朗读库。

## 从本地资料构建

以下命令在本目录执行。将工作目录放在仓库外，避免把下载的页面和语音文件提交到 Git。

1. 按 [扩展资料说明](SOURCES.md) 运行 `expand_catalog.py` 得到 `OLD_DIR`，用于匹配已有篇目和别名。已有的同音同文录音会复用，首次构建可跳过旧版音频合成。
2. 将上方三个目录页面以 UTF-8 分别保存到 `SOURCE_DIR` 下的 `school.html`、`tang.html`、`song.html`。安装 `requests`，在有权访问和使用相应资料的前提下执行 `python fetch_reviewed.py SOURCE_DIR`。
3. 执行 `python import_reviewed_poems.py SOURCE_DIR OUTPUT_DIR OLD_DIR`，核对 `OUTPUT_DIR/import-failures.json`、导入篇数和字库检查结果。网站内容可能更新，缺少注音或页面结构变化时请先复核。
4. 在 Windows 上运行 `.\synthesize_wav.ps1 -OutputDirectory OUTPUT_DIR`，再执行 `python encode_wav.py OUTPUT_DIR`。将 `OUTPUT_DIR/public` 的内容部署到诗库服务器。
5. 需要小智知识库文档时，执行 `python build_knowledge_document.py OUTPUT_DIR/public OUTPUT_DIR/poetry.md`。
