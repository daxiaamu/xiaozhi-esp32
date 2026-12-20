# -*- coding: utf-8 -*-
"""Import explicit, editorially reviewed pinyin from public source pages.

Only the classical text and its factual pronunciation are imported. Pages
without a complete, aligned pronunciation are reported and excluded.
"""
import hashlib
import html
import json
import re
import shutil
import subprocess
import sys
import unicodedata
from difflib import SequenceMatcher
from html.parser import HTMLParser
from collections import Counter, defaultdict
from pathlib import Path

from build_catalog import make_ssml


HAN = re.compile(r"[\u3400-\u9fff]")
PUNCTUATION = "，。！？；：、"
SOURCE = Path(sys.argv[1])
OUTPUT = Path(sys.argv[2])
OLD = Path(sys.argv[3])
PUBLIC = OUTPUT / "public"


def clean(text):
    return "".join(HAN.findall(text))


def normalize(text):
    return html.unescape(re.sub(r"<[^>]+>", "", text)).strip()


def numeric(pinyin):
    result = ""
    tone = 5
    for char in unicodedata.normalize("NFD", pinyin.lower().replace("ɡ","g")):
        if char in "\u0304\u0301\u030c\u0300":
            tone = "\u0304\u0301\u030c\u0300".index(char)+1
        elif char=="\u0308" and result.endswith("u"):
            result=result[:-1]+"v"
        elif char=="\u0302":
            continue
        else:
            result+=char
    if not re.fullmatch(r"[a-z]+",result):
        raise ValueError(f"Unknown source pinyin {pinyin!r}")
    return result+str(tone)


class PronunciationBody(HTMLParser):
    """Read source spans even when the source uses nested list markup."""
    def __init__(self):
        super().__init__(convert_charrefs=True)
        self.depth=0
        self.finished=False
        self.list_count=0
        self.span=None
        self.parts=[]

    def handle_starttag(self,tag,attrs):
        attrs=dict(attrs)
        if tag=='div' and attrs.get('id')=='gsbox' and not self.finished:
            self.depth=1
            return
        if not self.depth: return
        if tag=='div': self.depth+=1
        if tag=='ul' and 'g_main' in attrs.get('class','').split(): self.list_count+=1
        if self.list_count<3: return
        if tag=='span' and self.span is None: self.span=['','']
        elif tag=='br' and self.span is not None: self.span.append('')

    def handle_data(self,data):
        if self.span is not None:
            # The first two strings hold the Pinyin and the characters.
            self.span[-1]+=data

    def handle_endtag(self,tag):
        if not self.depth: return
        if tag=='span' and self.span is not None:
            if len(self.span)==3: self.parts.append((self.span[1].strip(),self.span[2].strip()))
            self.span=None
        if tag=='li' and self.list_count>=3: self.parts.append(None)
        if tag=='div':
            self.depth-=1
            if self.depth==0: self.finished=True


def parse_page(path):
    page=path.read_text(encoding="utf8")
    parser=PronunciationBody(); parser.feed(page)
    if parser.list_count<3: raise ValueError("Missing source pronunciation blocks")
    rows=[]
    text=[]
    pinyin=[]
    numbers=[]

    def flush():
        if text and numbers:
            line="".join(text)
            if len(clean(line))!=len(numbers): raise ValueError("Mismatched source line")
            rows.append((line," ".join(pinyin)," ".join(numbers)))
        text.clear(); pinyin.clear(); numbers.clear()

    alternative=False
    for part in parser.parts:
        if part is None:
            flush()
            continue
        pronunciation,char=part
        if not char: continue
        if char.endswith('+') and HAN.fullmatch(char[:-1]):
            char=char[:-1]
        if path.stem=='72474' and char=='（廉）' and text and text[-1]=='纤':
            # The collection and title use 廉纤, and the source explicitly
            # annotates 廉 as the alternative with pronunciation lián.
            text[-1]='廉'
            continue
        if re.fullmatch(r'[（(][\u3400-\u9fff]+[）)]',char) and not pronunciation:
            continue
        if char in ('（','('): alternative=True;continue
        if char in ('）',')'): alternative=False;continue
        if alternative: continue
        if HAN.fullmatch(char):
            if pronunciation in ("", "　"):
                raise ValueError(f"Missing source pronunciation for {char}")
            if path.stem=='49480' and char=='背' and pronunciation=='bè':
                # The source omitted the final i in this otherwise unambiguous
                # word; the cross-reference below supplies the complete form.
                # https://www.gushiwenku.cn/mingju/d3345c40/
                pronunciation='bèi'
            pronunciation=pronunciation.replace("ɡ","g")
            phonetic=numeric(pronunciation)
            text.append(char);pinyin.append(pronunciation);numbers.append(phonetic)
            if len(numbers)>=20: flush()
        elif char in PUNCTUATION or char in ",.!?;:":
            if numbers:
                text.append(char.translate(str.maketrans(",.!?;:", "，。！？；：")))
                flush()
        elif HAN.search(char):
            raise ValueError(f"Unexpected source glyph group: {char}")
    flush()
    if not rows or sum(len(row[2].split()) for row in rows)<4:
        raise ValueError("No poem body recovered")
    return rows


def write_json(path,data):
    path.parent.mkdir(parents=True,exist_ok=True)
    path.write_text(json.dumps(data,ensure_ascii=False,separators=(",",":")),encoding="utf8")


def bucket(title):
    value=2166136261
    for byte in title.encode("utf8"): value=((value^byte)*16777619)&0xffffffff
    return f'{value&255:02x}'


def main():
    listings=json.loads((SOURCE/'listings.json').read_text(encoding='utf8'))
    old_catalog=json.loads((OLD/'public'/'catalog-full.json').read_text(encoding='utf8'))['poems']
    old_records={}
    old_by_text={}
    old_by_first=defaultdict(list)
    old_audio={}
    for item in old_catalog:
        detail=json.loads((OLD/'public'/f"{item['id']}.json").read_text(encoding='utf8'))
        old_records[item['id']]=detail
        full=clean("".join(x['text'] for x in detail['lines']))
        old_by_text.setdefault(full,item)
        for prefix in (full[:5],full[:7]): old_by_first[prefix].append(item)
        for row in detail['lines']:
            old_audio.setdefault((row['text'],row['numeric']),OLD/'public'/row['audio'])
    grouped={}
    for item in listings:
        url=item['url']
        if url not in grouped: grouped[url]=dict(item,groups=[])
        if item['group'] not in grouped[url]['groups']: grouped[url]['groups'].append(item['group'])
    by_text={}
    poems=[]
    ids=set()
    failures=[]
    for url,item in grouped.items():
        key=url.rstrip('/').split('/')[-1]
        try:
            lines=parse_page(SOURCE/'pages'/f'{key}.html')
        except (ValueError,IndexError,OSError) as error:
            failures.append((item['title'],url,str(error)))
            continue
        full=clean("".join(row[0] for row in lines))
        preview=clean(item.get('preview',''))
        if preview:
            prefix=preview[:20]
            ratio=SequenceMatcher(None,prefix,full[:len(prefix)]).ratio()
            if ratio<0.9 or len(full)+1<len(preview):
                failures.append((item['title'],url,f"Source preview and pronunciation body disagree: {preview[:20]} / {full[:20]} ({len(preview)} / {len(full)})"))
                continue
        prior=by_text.get(full)
        if prior:
            prior['groups']=list(dict.fromkeys(prior['groups']+item['groups']))
            if item['title']!=prior['title'] and item['title'] not in prior['aliases']: prior['aliases'].append(item['title'])
            continue
        old=old_by_text.get(full)
        if not old:
            candidates=[x for x in old_by_first[full[:7]] if x['author']==item['author']]
            old=candidates[0] if candidates else None
        identifier=old['id'] if old and old['id'] not in ids else 'gw_'+key
        if identifier in ids: raise ValueError('Duplicate identifier: '+identifier)
        ids.add(identifier)
        aliases=[]
        if old:
            aliases=old.get('aliases',[])+[old['title']]
        aliases=list(dict.fromkeys(x for x in aliases if x and x!=item['title']))
        poem={k:item[k] for k in ('title','author','dynasty','groups')}
        poem.update(id=identifier,aliases=aliases,source_url=url,pronunciation='editorial_source',lines=lines)
        by_text[full]=poem
        poems.append(poem)

    # Common shorthand, alternate textbook titles and author-qualified names.
    common={"将进酒":["将进酒·李白","李白将进酒"],"木兰诗":["木兰辞"],"琵琶行":["琵琶引"],"琵琶引":["琵琶行"],
            "念奴娇·赤壁怀古":["赤壁怀古","念奴娇赤壁怀古"],"青玉案·元夕":["青玉案元夕"],
            "送元二使安西":["渭城曲","阳关三叠"],"回乡偶书二首·其一":["回乡偶书"],
            "早春呈水部张十八员外·其一":["早春呈水部张十八员外"],"别董大二首·其一":["别董大"],
            "古朗月行":["古朗月行节选"],"悯农·其一":["悯农（其一）","悯农其一"],"悯农·其二":["悯农（其二）","悯农其二"]}
    names=defaultdict(list)
    for poem in poems:
        for alias in common.get(poem['title'],[]):
            if alias!=poem['title'] and alias not in poem['aliases']: poem['aliases'].append(alias)
        names[poem['title']].append(poem)
    for title,records in names.items():
        if len(records)>1:
            for p in records:
                if title not in p['aliases']: p['aliases'].append(title)
                p['title']=title+'（'+clean(p['lines'][0][0])+'）'

    catalog=[];jobs=[];reused=0;changed_polyphones=0
    for poem in poems:
        detail={k:v for k,v in poem.items() if k!='lines'}
        detail['lines']=[]
        for number,(text,pinyin,phones) in enumerate(poem['lines'],1):
            audio=f"audio/{poem['id']}/{number}.ogg"
            detail['lines'].append(dict(text=text,pinyin=pinyin,numeric=phones,audio=audio))
            ssml=make_ssml(text,phones.split())
            jobs.append(dict(audio=audio,ssml=ssml))
            previous=old_audio.get((text,phones))
            if previous and previous.is_file():
                target=PUBLIC/audio;target.parent.mkdir(parents=True,exist_ok=True)
                shutil.copyfile(previous,target);reused+=1
            old=old_records.get(poem['id'])
            if old:
                same=next((x for x in old['lines'] if clean(x['text'])==clean(text)),None)
                if same and same['numeric']!=phones: changed_polyphones+=1
        write_json(PUBLIC/f"{poem['id']}.json",detail)
        item={k:detail[k] for k in ('id','title','author','groups','aliases','pronunciation','source_url')}
        item['line_count']=len(detail['lines']);item['first_line']=clean(detail['lines'][0]['text'])
        catalog.append(item)
    write_json(OUTPUT/'synthesis-jobs.json',jobs)
    write_json(PUBLIC/'catalog-full.json',{'version':2,'poems':catalog})
    # Local HA verses bypass the cloud's glyph push. Check before publishing indexes.
    font_check = Path(__file__).resolve().parents[1] / 'build_poetry_font.py'
    subprocess.run([sys.executable, str(font_check), str(PUBLIC), '--check'], check=True)
    write_json(PUBLIC/'catalog.json',{'version':1,'poems':[p for p in catalog if '小学必背' in p['groups']]})
    buckets=defaultdict(dict)
    for item in catalog:
        title=item['title']
        aliases=set(item['aliases']+[item['id'],title,item['first_line'],title.replace('·',''),title.split('·')[0]])
        aliases.update(item['author']+name for name in list(aliases) if name!=item['id'] and item['author'])
        for name in aliases:
            if name: buckets[bucket(name)].setdefault(name,[]).append({k:item[k] for k in ('id','title','author')})
    for code,records in buckets.items(): write_json(PUBLIC/'index'/f'{code}.json',{'names':records})
    groups={'all':'全部','primary':'小学必背','junior':'初中必背','tang':'唐诗三百首','song':'宋词三百首'}
    for code,group in groups.items():
        members=[{k:p[k] for k in ('id','title','author','line_count')} for p in catalog if group=='全部' or group in p['groups']]
        for start in range(0,len(members),20):
            write_json(PUBLIC/'lists'/f'{code}_{start//20+1}.json',{'total':len(members),'page':start//20+1,'pages':(len(members)+19)//20,'poems':members[start:start+20]})
        print(group,len(members),flush=True)
    write_json(OUTPUT/'import-failures.json',failures)
    print(f'{len(catalog)} editorially annotated works, {len(jobs)} verses, {reused} unchanged recordings; {changed_polyphones} matching lines differ from previous pronunciation.',flush=True)
    if failures:
        print(f'{len(failures)} unresolved source pages; see import-failures.json.',flush=True)


if __name__=='__main__': main()
