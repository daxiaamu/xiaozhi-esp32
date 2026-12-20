"""Prepare the annotated poem catalog and explicit-pronunciation SSML.

Run: python build_catalog.py OUTPUT_DIRECTORY
The generated public/ folder can be served as static files on the LAN.
"""

import json
import re
import sys
from pathlib import Path
from xml.sax.saxutils import escape

TONES = {
    "a": "āáǎàa", "e": "ēéěèe", "i": "īíǐìi",
    "o": "ōóǒòo", "u": "ūúǔùu", "ü": "ǖǘǚǜü",
}


def tone_mark(syllable):
    base = syllable[:-1].replace("v", "ü")
    tone = int(syllable[-1])
    if "a" in base:
        index = base.index("a")
    elif "e" in base:
        index = base.index("e")
    elif "ou" in base:
        index = base.index("o")
    else:
        index = max(pos for pos, letter in enumerate(base) if letter in TONES)
    return base[:index] + TONES[base[index]][tone - 1] + base[index + 1:]


def make_ssml(text, syllables):
    phrases = []
    pos = 0
    for chunk in re.findall(r"[\u3400-\u9fff]+|[^\u3400-\u9fff]+", text):
        if re.fullmatch(r"[\u3400-\u9fff]+", chunk):
            initials = syllables[pos:pos + len(chunk)]
            pos += len(chunk)
            # SAPI uses lue/nue for Pinyin lüe/nüe. Huihui Desktop also
            # rejects explicit kua, so keep the unambiguous 夸/跨 as text.
            start = 0
            for end in range(len(chunk) + 1):
                skip = end < len(chunk) and chunk[end] in "夸跨" and initials[end].startswith("kua")
                if not skip and end != len(chunk):
                    continue
                if start < end:
                    phones = " ".join(f"{p[:-1].replace('lve','lue').replace('nve','nue')} {p[-1]}" for p in initials[start:end])
                    phrases.append(f'<phoneme alphabet="x-microsoft-sapi" ph="{phones}">{escape(chunk[start:end])}</phoneme>')
                if skip:
                    phrases.append(escape(chunk[end]))
                start = end + 1
        else:
            pause = 320 if any(c in chunk for c in "。！？") else 220
            phrases.append(f'<break time="{pause}ms"/>')
    if pos != len(syllables):
        raise ValueError(f"Pronunciation count mismatch: {text}")
    return ('<speak version="1.0" xmlns="http://www.w3.org/2001/10/synthesis" '
            'xml:lang="zh-CN">' + "".join(phrases) + "</speak>")


def main():
    root = Path(sys.argv[1])
    public = root / "public"
    public.mkdir(parents=True, exist_ok=True)
    poems = json.loads(Path(__file__).with_name("poems.json").read_text(encoding="utf-8"))
    catalog, jobs = [], []
    for poem in poems:
        poem_id = poem["id"]
        info = {key: poem[key] for key in ("id", "title", "author", "dynasty")}
        info["aliases"] = poem.get("aliases", [])
        info["lines"] = []
        for number, (text, numeric) in enumerate(poem["lines"], 1):
            syllables = numeric.split()
            if any(not re.fullmatch(r"[a-z]+[1-5]", p) for p in syllables):
                raise ValueError(f"Invalid pinyin: {poem_id} {numeric}")
            audio = f"audio/{poem_id}/{number}.ogg"
            ssml = make_ssml(text, syllables)
            info["lines"].append({
                "text": text, "pinyin": " ".join(map(tone_mark, syllables)),
                "numeric": numeric, "audio": audio,
            })
            jobs.append({"audio": audio, "ssml": ssml})
        summary = {key: info[key] for key in ("id", "title", "author", "aliases")}
        summary["line_count"] = len(info["lines"])
        catalog.append(summary)
        (public / f"{poem_id}.json").write_text(
            json.dumps(info, ensure_ascii=False, separators=(",", ":")), encoding="utf-8")
    (public / "catalog.json").write_text(
        json.dumps({"version": 1, "poems": catalog}, ensure_ascii=False, separators=(",", ":")),
        encoding="utf-8")
    (root / "synthesis-jobs.json").write_text(
        json.dumps(jobs, ensure_ascii=False), encoding="utf-8")
    print(f"Validated {len(poems)} poems and {len(jobs)} annotated verses.")


if __name__ == "__main__":
    main()
