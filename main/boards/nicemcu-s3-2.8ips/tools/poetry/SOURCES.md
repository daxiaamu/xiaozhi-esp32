# 古诗文扩展资料

- 课标篇目依据教育部《义务教育语文课程标准（2022年版）》附录 1，1–6 年级 75 篇、7–9 年级 60 篇或段（其中《孟子》另提供三个分篇）。https://www.moe.gov.cn/srcsite/A26/s8001/202204/W020220420582344386456.pdf
- 唐诗、宋词原文来自 Chinese Poetry 项目，MIT License。输入文件 `tang.json` 和 `song.json` 分别对应仓库的 `全唐诗/唐诗三百首.json`（blob `c9522d59b11bf3cd600fffba694fd3d3b4714982`）和 `宋词/宋词三百首.json`（blob `7f5bfd0efbb601655b3475468c01ebe91d45c344`）。https://github.com/chinese-poetry/chinese-poetry
- `primary.json` 和 `secondary.json` 来自 abdulle-sabaf/yuwen 的 `src/小学/古诗.json`、`src/中学/古诗.json`。该项目的结构化编排采用 CC BY-SA 4.0。https://github.com/abdulle-sabaf/yuwen
- `junior.json` 来自 tangyuan0821/Junior-Middle-School-poetry 的 `poetry.json`（汤圆，CC BY-SA 4.0）。https://github.com/tangyuan0821/Junior-Middle-School-poetry
- 以上诗词、文言文原文为公共领域古籍文本。扩展诗库的整理、拼音注释、分类数据以 CC BY-SA 4.0 提供，保留来源与许可。https://creativecommons.org/licenses/by-sa/4.0/
- 初版 `poems.json` 保留手工逐字注音。新增作品使用 pypinyin、pypinyin-dict 的上下文词典生成拼音，同时对多音字常见古汉语语境增加人工校正规则。未全部完成逐字人工校审。
- 朗读使用本机 Microsoft Huihui Desktop 语音引擎，基于 SAPI 中文音素制作。https://learn.microsoft.com/en-us/previous-versions/windows/desktop/ee125160(v=vs.85)

## 构建

将上述 JSON 文件按对应名称放入输入目录。安装 `pypinyin`、`pypinyin-dict`、`opencc-python-reimplemented`、`av`，执行：

```sh
python expand_catalog.py INPUT_DIR OUTPUT_DIR
```

Windows 上用 `synthesize_wav.ps1 -OutputDirectory OUTPUT_DIR` 生成 WAV。也可通过 `-Worker` 与 `-Workers` 分配多个进程。完成后执行 `python encode_wav.py OUTPUT_DIR` 生成 24 kHz 单声道、60 ms 的 Ogg Opus 数据。若启用持续编码，可在最后创建输出目录的 `synthesis-finished` 文件。

`public/catalog-full.json` 含完整索引，`public/index` 按诗名哈希查找，`public/lists` 按类别分页。部署整个 `public` 目录到原诗库服务器。
