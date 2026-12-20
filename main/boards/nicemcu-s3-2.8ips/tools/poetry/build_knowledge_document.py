# -*- coding: utf-8 -*-
import json
import sys
from pathlib import Path

if len(sys.argv) != 3:
    raise SystemExit("Usage: python build_knowledge_document.py PUBLIC_DIR OUTPUT.md")
public=Path(sys.argv[1])
catalog=json.loads((public/'catalog-full.json').read_text(encoding='utf8'))['poems']
parts=[
    '# 古诗词与文言文教学知识库',
    f'本知识库含 {len(catalog)} 篇古诗文，正文和逐字拼音依据古文之家的人工校对注音页面取得。每篇附原始参考页面。',
    '## 朗读与教学方式',
    '用户要求朗读、背诵、教读、复读或跟读古诗文时，优先调用设备工具 `self.education.recite_poem`，title 使用准确诗名，若同名可使用作者加诗名或首句，line=0 表示全篇，follow=true 表示跟读。工具成功后只作简短确认，由设备播放对应逐字注音录音。用户问读音时，以本资料中的逐字拼音为参考，不猜测多音字；例如《将进酒》中“朝如青丝暮成雪”的朝读 zhāo，“将进酒”的将读 qiāng，“斗酒十千”的斗读 dǒu。若找不到资料则说明没有查到。',
]
for item in catalog:
    detail=json.loads((public/f"{item['id']}.json").read_text(encoding='utf8'))
    parts.extend([f"## {detail['title']}（{detail['author']}）",f"朝代：{detail['dynasty']}。所属篇目：{'、'.join(detail['groups'])}。",f"来源：{detail['source_url']}"])
    if detail.get('aliases'): parts.append('别名：'+'、'.join(detail['aliases']))
    for i,line in enumerate(detail['lines'],1):
        if i>1 and (i-1)%12==0: parts.append(f"### {detail['title']}（{detail['author']}）第{i}句起")
        parts.append(f"{i}. {line['text']}\n   {line['pinyin']}")
out=Path(sys.argv[2])
out.write_text('\n\n'.join(parts),encoding='utf8')
print(str(out),out.stat().st_size,'bytes',len(catalog),'works')
