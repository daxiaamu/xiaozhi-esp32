"""Fetch the public, manually proofread pronunciation pages (no media or PDFs)."""
import concurrent.futures
import html
import json
import re
import sys
import threading
import time
from pathlib import Path

import requests


if len(sys.argv) != 2:
    raise SystemExit("Usage: python fetch_reviewed.py SOURCE_DIR")
ROOT=Path(sys.argv[1])
PAGES=ROOT/'pages'
PAGES.mkdir(exist_ok=True)
lock=threading.Lock()
thread_state=threading.local()
last_request=0.0


def get_links(name,groups):
    text=(ROOT/f'{name}.html').read_text(encoding='utf8')
    links=re.findall(r'<a href="(https://www\.cngwzj\.com/pygushi/[^\"]+)"[^>]*>(.*?)</a>\s*</ul>\s*<ul class="tj_main"[^>]*>(.*?)</ul>',text,re.S)
    result=[]
    for i,(url,label,preview) in enumerate(links):
        label=html.unescape(re.sub('<[^>]+>','',label)).strip()
        match=re.match(r'\d+\.《(.+?)》(.+?)-(.*)',label)
        if not match:
            print('Unparsed listing',url,label,flush=True)
            continue
        title,dynasty,author=match.groups()
        result.append({'url':url,'title':title,'author':author,'dynasty':dynasty,'group':groups(i),'preview':html.unescape(re.sub('<[^>]+>','',preview)).strip()})
    return result


def fetch(url):
    global last_request
    name=url.rstrip('/').split('/')[-1]
    path=PAGES/f'{name}.html'
    if path.exists() and 'id="gsbox"' in path.read_text(encoding='utf8'):
        return True
    if not hasattr(thread_state,'session'):
        s=requests.Session()
        s.headers.update({'User-Agent':'XiaozhiPoetry/1.0 (personal educational pronunciation reference)'})
        thread_state.session=s
    for attempt in range(3):
        with lock:
            delay=max(0,0.28-(time.monotonic()-last_request))
            if delay: time.sleep(delay)
            last_request=time.monotonic()
        try:
            response=thread_state.session.get(url,timeout=20)
            response.raise_for_status()
            text=response.content.decode('utf8')
            if 'id="gsbox"' not in text: raise ValueError('No pronunciation text')
            path.write_text(text,encoding='utf8')
            return True
        except Exception as error:
            if attempt==2:
                print('FAILED',url,type(error).__name__,flush=True)
                return False
            time.sleep(2*(attempt+1))


def main():
    listings=get_links('school',lambda i:'小学必背' if i<75 else '初中必背')
    listings+=get_links('tang',lambda i:'唐诗三百首')
    listings+=get_links('song',lambda i:'宋词三百首')
    (ROOT/'listings.json').write_text(json.dumps(listings,ensure_ascii=False),encoding='utf8')
    urls=list(dict.fromkeys(x['url'] for x in listings))
    print('Public source pages',len(urls),flush=True)
    failures=0
    with concurrent.futures.ThreadPoolExecutor(max_workers=5) as pool:
        tasks=[pool.submit(fetch,url) for url in urls]
        for i,future in enumerate(concurrent.futures.as_completed(tasks),1):
            if not future.result(): failures+=1
            if i%50==0 or i==len(tasks): print(f'{i}/{len(tasks)} source pages; {failures} failed',flush=True)
    if failures: sys.exit(1)


if __name__=='__main__': main()
