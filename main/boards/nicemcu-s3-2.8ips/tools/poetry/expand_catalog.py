# -*- coding: utf-8 -*-
"""Build the larger static library from the checked-in source selections.

Usage: python expand_catalog.py INPUT_DIR OUTPUT_DIR
Requires pypinyin, pypinyin-dict and opencc-python-reimplemented.
Source files are listed in the library's SOURCES.md.
"""
import hashlib
import json
import re
import sys
from collections import defaultdict
from pathlib import Path

from opencc import OpenCC
from pypinyin import Style, lazy_pinyin
from pypinyin_dict.phrase_pinyin_data import large_pinyin
from build_catalog import make_ssml, tone_mark


SOURCE = Path(sys.argv[1])
OUTPUT = Path(sys.argv[2])
PUBLIC = OUTPUT / "public"
HAN = re.compile(r"[\u3400-\u9fff]")
SIMPLE = OpenCC("t2s")
large_pinyin.load()

# The first lines disambiguate different works with the same title. These
# selections correspond to the Ministry of Education's 2022 reading list.
PRIMARY = """江南可采莲 青青园中葵 敕勒川 鹅鹅鹅 解落三秋叶 碧玉妆成一树高 少小离家老大回 黄河远上白云间 白日依山尽 春眠不觉晓 葡萄美酒夜光杯 秦时明月汉时关 寒雨连江夜入吴 空山不见人 渭城朝雨浥轻尘 独在异乡为异客 床前明月光 小时不识月 日照香炉生紫烟 李白乘舟将欲行 故人西辞黄鹤楼 朝辞白帝彩云间 天门中断楚江开 千里黄云白日曛 两个黄鹂鸣翠柳 好雨知时节 迟日江山丽 黄师塔前江水东 月落乌啼霜满天 独怜幽草涧边生 西塞山前白鹭飞 月黑雁飞高 慈母手中线 天街小雨润如酥 湖光秋月两相和 九曲黄河万里沙 离离原上草 小娃撑小艇 江南好 蓬头稚子学垂纶 锄禾日当午 春种一粒粟 千山鸟飞绝 松下问童子 远上寒山石径斜 清明时节雨纷纷 千里莺啼绿映红 不论平地与山尖 江上往来人 爆竹声中一岁除 京口瓜洲一水间 茅檐长扫净无苔 黑云翻墨未遮山 水光潋滟晴方好 竹外桃花三两枝 横看成岭侧成峰 生当作人杰 梅子黄时日日晴 死去元知万事空 三万里河东入海 昼出耘田夜绩麻 梅子金黄杏子肥 泉眼无声惜细流 毕竟西湖六月中 胜日寻芳泗水滨 半亩方塘一鉴开 山外青山楼外楼 应怜屐齿印苍苔 绿遍山原白满川 我家洗砚池头树 千锤万凿出深山 咬定青山不放松 牧童骑黄牛 九州生气恃风雷 草长莺飞二月天""".split()
JUNIOR_POEMS = """关关雎鸠 蒹葭苍苍 十五从军征 东临碣石 结庐在人境 唧唧复唧唧 城阙辅三秦 前不见古人 客路青山外 单车欲问边 杨花落尽子规啼 金樽清酒斗十千 昔人已乘黄鹤去 岱宗夫如何 国破山河在 八月秋高风怒号 北风卷地白草折 巴山楚水凄凉地 卖炭翁 孤山寺北贾亭西 黑云压城城欲摧 折戟沉沙铁未销 烟笼寒水月笼沙 君问归期未有期 相见时难别亦难 无言独上西楼 塞下秋来风景异 一曲新词酒一杯 飞来山上千寻塔 老夫聊发少年狂 明月几时有 天接云涛连晓雾 莫笑农家腊酒浑 何处望神州 醉里挑灯看剑 辛苦遭逢起一经 枯藤老树昏鸦 峰峦如聚 浩荡离愁白日斜 小住京华""".split()
JUNIOR_PROSE = "论语十二章 曹刿论战 孟子三则 庄子一则 礼记一则 吕氏春秋一则 邹忌讽齐王纳谏 出师表 桃花源记 答谢中书书 三峡 马说 陋室铭 小石潭记 岳阳楼记 醉翁亭记 爱莲说 记承天寺夜游 送东阳马生序 湖心亭看雪".split()

# Common names and textbook selections absent from the imported anthologies.
EXTRA = [
    ("风", "李峤", "唐", "解落三秋叶，能开二月花。过江千尺浪，入竹万竿斜。"),
    ("古朗月行（节选）", "李白", "唐", "小时不识月，呼作白玉盘。又疑瑶台镜，飞在青云端。"),
    ("江畔独步寻花（黄师塔）", "杜甫", "唐", "黄师塔前江水东，春光懒困倚微风。桃花一簇开无主，可爱深红爱浅红？"),
    ("望洞庭", "刘禹锡", "唐", "湖光秋月两相和，潭面无风镜未磨。遥望洞庭山水翠，白银盘里一青螺。"),
    ("浪淘沙（其一）", "刘禹锡", "唐", "九曲黄河万里沙，浪淘风簸自天涯。如今直上银河去，同到牵牛织女家。"),
    ("池上", "白居易", "唐", "小娃撑小艇，偷采白莲回。不解藏踪迹，浮萍一道开。"),
    ("渔歌子", "张志和", "唐", "西塞山前白鹭飞，桃花流水鳜鱼肥。青箬笠，绿蓑衣，斜风细雨不须归。"),
    ("相见欢（无言独上西楼）", "李煜", "五代", "无言独上西楼，月如钩。寂寞梧桐深院锁清秋。剪不断，理还乱，是离愁。别是一般滋味在心头。"),
    ("伯牙鼓琴", "《吕氏春秋》", "战国", "伯牙鼓琴，钟子期听之。方鼓琴而志在太山，钟子期曰：善哉乎鼓琴，巍巍乎若太山。少选之间而志在流水，钟子期又曰：善哉乎鼓琴，汤汤乎若流水。钟子期死，伯牙破琴绝弦，终身不复鼓琴，以为世无足复为鼓琴者。"),
]

# Targeted classical readings, applied only in the listed character context.
# Other added verses use the contextual phrase dictionary and remain open to
# subsequent human pronunciation review.
CORRECTIONS = {
    "朝辞": "zhao1 ci2", "一日还": "yi2 ri4 huan2", "万重山": "wan4 chong2 shan1",
    "鹿柴": "lu4 zhai4", "少小": "shao4 xiao3", "鬓毛衰": "bin4 mao2 shuai1",
    "返景": "fan3 ying3", "万里长征人未还": "wan4 li3 chang2 zheng1 ren2 wei4 huan2",
    "但使龙城飞将在": "dan4 shi3 long2 cheng2 fei1 jiang4 zai4",
    "不教胡马度阴山": "bu4 jiao4 hu2 ma3 du4 yin1 shan1", "单于": "chan2 yu2",
    "轻骑": "qing1 qi2", "柴门闻犬吠": "chai2 men2 wen2 quan3 fei4",
    "渭城朝雨": "wei4 cheng2 zhao1 yu3", "客舍": "ke4 she4", "更尽": "geng4 jin4", "劝君更尽": "quan4 jun1 geng4 jin4",
    "数重山": "shu4 chong2 shan1", "意万重": "yi4 wan4 chong2", "还乡": "huan2 xiang1", "何时照我还": "he2 shi2 zhao4 wo3 huan2",
    "将军夜引弓": "jiang1 jun1 ye4 yin3 gong1", "没在石棱中": "mo4 zai4 shi2 leng2 zhong1",
    "潭面无风镜未磨": "tan2 mian4 wu2 feng1 jing4 wei4 mo2", "两相和": "liang3 xiang1 he2",
    "风簸": "feng1 bo3", "九曲": "jiu3 qu1", "一行白鹭": "yi4 hang2 bai2 lu4", "门泊": "men2 bo2", "系船": "ji4 chuan2",
    "应怜": "ying1 lian2", "不值": "bu4 zhi2", "日长篱落": "ri4 chang2 li2 luo4", "童孙未解供耕织": "tong2 sun1 wei4 jie3 gong1 geng1 zhi1",
    "为有源头": "wei4 you3 yuan2 tou2", "只缘身在此山中": "zhi3 yuan2 shen1 zai4 ci3 shan1 zhong1",
    "重抖擞": "chong2 dou3 sou3", "天似穹庐": "tian1 si4 qiong2 lu2", "风吹草低见牛羊": "feng1 chui1 cao3 di1 xian4 niu2 yang2",
    "鳜鱼": "gui4 yu2", "看取": "kan4 qu3", "不知细叶谁裁出": "bu4 zhi1 xi4 ye4 shui2 cai2 chu1",
    "曲项": "qu1 xiang4", "笼盖四野": "long3 gai4 si4 ye3", "朝露": "zhao1 lu4", "焜黄": "kun1 huang2",
    "参差": "cen1 ci1", "好逑": "hao3 qiu2", "乐之": "le4 zhi1", "窈窕": "yao3 tiao3", "溯洄": "su4 hui2",
    "不亦说乎": "bu2 yi4 yue4 hu1", "吾日三省": "wu2 ri4 san1 xing3", "传不习乎": "chuan2 bu4 xi2 hu1",
    "学而不思则罔": "xue2 er2 bu4 si1 ze2 wang3", "知之者不如好之者": "zhi1 zhi1 zhe3 bu4 ru2 hao4 zhi1 zhe3",
    "好之者": "hao4 zhi1 zhe3", "乐之者": "le4 zhi1 zhe3", "不舍昼夜": "bu4 she3 zhou4 ye4", "三军可夺帅也": "san1 jun1 ke3 duo2 shuai4 ye3",
    "可汗": "ke4 han2", "燕山胡骑": "yan1 shan1 hu2 ji4", "鸣溅溅": "ming2 jian1 jian1", "朔气": "shuo4 qi4", "对镜帖花黄": "dui4 jing4 tie1 hua1 huang2",
    "著我旧时裳": "zhuo2 wo3 jiu4 shi2 chang2", "军帖": "jun1 tie3", "愿为市鞍马": "yuan4 wei4 shi4 an1 ma3",
    "斗十千": "dou3 shi2 qian1", "将进酒": "qiang1 jin4 jiu3", "呼儿将出": "hu1 er2 jiang1 chu1", "还复来": "huan2 fu4 lai2",
    "茅飞渡江": "mao2 fei1 du4 jiang1", "长林梢": "chang2 lin2 shao1", "风怒号": "feng1 nu4 hao2", "白草折": "bai2 cao3 zhe2",
    "将军角弓": "jiang1 jun1 jiao3 gong1", "著寒衣": "zhuo2 han2 yi1", "风掣红旗": "feng1 che4 hong2 qi2",
    "铁衣冷难着": "tie3 yi1 leng3 nan2 zhuo2", "翩翩两骑": "pian1 pian1 liang3 qi2", "系向牛头": "ji4 xiang4 niu2 tou2",
    "车辗冰辙": "che1 nian3 bing1 zhe2", "手把文书口称敕": "shou3 ba3 wen2 shu1 kou3 cheng1 chi4", "一丈绫": "yi2 zhang4 ling2",
    "自将磨洗": "zi4 jiang1 mo2 xi3", "商女不知亡国恨": "shang1 nv3 bu4 zhi1 wang2 guo2 hen4", "剪烛": "jian3 zhu2",
    "塞下": "sai4 xia4", "燕然": "yan1 ran2", "酒酣胸胆尚开张": "jiu3 han1 xiong1 dan3 shang4 kai1 zhang1",
    "亲射虎": "qin1 she4 hu3", "鬓微霜": "bin4 wei1 shuang1", "不胜寒": "bu4 sheng1 han2", "转朱阁": "zhuan3 zhu1 ge2",
    "低绮户": "di1 qi3 hu4", "无眠": "wu2 mian2", "长向别时圆": "chang2 xiang4 bie2 shi2 yuan2", "谩有": "man4 you3",
    "星河欲转": "xing1 he2 yu4 zhuan3", "蓬舟吹取": "peng2 zhou1 chui1 qu3", "千骑卷平冈": "qian1 qi2 juan3 ping2 gang1",
    "不闻爷娘唤女声": "bu4 wen2 ye2 niang2 huan4 nv3 sheng1", "九万里风鹏正举": "jiu3 wan4 li3 feng1 peng2 zheng4 ju3",
    "八百里分麾下炙": "ba1 bai3 li3 fen1 hui1 xia4 zhi4", "弦外声": "xian2 wai4 sheng1", "了却": "liao3 que4",
    "干戈寥落": "gan1 ge1 liao2 luo4", "惶恐滩头": "huang2 kong3 tan1 tou2", "零丁洋里": "ling2 ding1 yang2 li3", "兴百姓苦": "xing1 bai3 xing4 ku3",
    "四面歌残终破楚": "si4 mian4 ge1 can2 zhong1 po4 chu3", "身不得男儿列": "shen1 bu4 de2 nan2 er2 lie4",
    "傅说": "fu4 yue4", "曾益": "zeng1 yi4", "法家拂士": "fa3 jia1 bi4 shi4", "亲戚畔之": "qin1 qi1 pan4 zhi1",
    "鹏之徙": "peng2 zhi1 xi3", "抟扶摇": "tuan2 fu2 yao2", "学学半": "xiao4 xue2 ban4", "兑命": "yue4 ming4",
    "汤汤乎": "shang1 shang1 hu1", "少选": "shao3 xuan3", "钟子期": "zhong1 zi3 qi1",
    "期年": "ji1 nian2", "时时而间进": "shi2 shi2 er2 jian4 jin4", "朝于齐": "chao2 yu2 qi2",
    "陟罚臧否": "zhi4 fa2 zang1 pi3", "裨补阙漏": "bi4 bu3 que1 lou4", "行阵和睦": "hang2 zhen4 he2 mu4",
    "性行淑均": "xing4 xing2 shu1 jun1", "行诸人": "xing2 zhu1 ren2", "诹善道": "zou1 shan4 dao4", "猥自枉屈": "wei3 zi4 wang3 qu1",
    "便要还家": "bian4 yao1 huan2 jia1", "间隔": "jian4 ge2", "不足为外人道也": "bu4 zu2 wei4 wai4 ren2 dao4 ye3",
    "朝发白帝": "zhao1 fa1 bai2 di4", "乘奔御风": "cheng2 ben1 yu4 feng1", "属引": "zhu3 yin3", "沿溯阻绝": "yan2 su4 zu3 jue2",
    "空谷传响": "kong1 gu3 chuan2 xiang3", "往来无白丁": "wang3 lai2 wu2 bai2 ding1", "何陋之有": "he2 lou4 zhi1 you3",
    "悄怆幽邃": "qiao3 chuang4 you1 sui4", "佁然": "yi3 ran2", "俶尔远逝": "chu4 er3 yuan3 shi4", "参差披拂": "cen1 ci1 pi1 fu2",
    "浩浩汤汤": "hao4 hao4 shang1 shang1", "朝晖夕阴": "zhao1 hui1 xi1 yin1", "属予作文": "zhu3 yu3 zuo4 wen2",
    "樯倾楫摧": "qiang2 qing1 ji2 cui1", "日星隐曜": "ri4 xing1 yin3 yao4", "朝而往": "zhao1 er2 wang3", "伛偻提携": "yu3 lv3 ti2 xie2",
    "水落而石出": "shui3 luo4 er2 shi2 chu1", "宴酣": "yan4 han1", "不蔓不枝": "bu4 man4 bu4 zhi1", "鲜有闻": "xian3 you3 wen2",
    "鲜有": "xian3 you3", "解衣欲睡": "jie3 yi1 yu4 shui4", "相与步于中庭": "xiang1 yu3 bu4 yu2 zhong1 ting2",
    "既加冠": "ji4 jia1 guan1", "日再食": "ri4 zai4 si4", "被绮绣": "pi1 qi3 xiu4", "容臭": "rong2 xiu4", "四支僵劲": "si4 zhi1 jiang1 jing4",
    "更定": "geng1 ding4", "雾凇沆砀": "wu4 song1 hang4 dang4", "强饮三大白": "qiang3 yin3 san1 da4 bai2",
    "长江": "chang2 jiang1", "长堤": "chang2 di1", "长扫": "chang2 sao3", "不应人": "bu4 ying4 ren2",
    "死亦为鬼雄": "si3 yi4 wei2 gui3 xiong2", "千磨万击还坚劲": "qian1 mo2 wan4 ji1 hai2 jian1 jing4", "降人才": "jiang4 ren2 cai2",
    "不教胡马渡阴山": "bu4 jiao4 hu2 ma3 du4 yin1 shan1", "一岁一枯荣": "yi2 sui4 yi4 ku1 rong2",
    "一树高": "yi2 shu4 gao1", "一片孤城": "yi2 pian4 gu1 cheng2", "一水间": "yi4 shui3 jian1", "一鉴开": "yi2 jian4 kai1",
    "白露为霜": "bai2 lu4 wei2 shuang1", "道阻且长": "dao4 zu3 qie3 chang2", "飞鸟相与还": "fei1 niao3 xiang1 yu3 huan2",
    "当户": "dang1 hu4", "十二卷": "shi2 er4 juan4", "长鞭": "chang2 bian1", "还故乡": "huan2 gu4 xiang1", "同行十二年": "tong2 xing2 shi2 er4 nian2",
    "何处达": "he2 chu4 da2", "杨花落尽": "yang2 hua1 luo4 jin4", "空余": "kong1 yu2", "何处是": "he2 chu4 shi4",
    "忍能对面为盗贼": "ren3 neng2 dui4 mian4 wei2 dao4 zei2", "突兀见此屋": "tu1 wu4 xian4 ci3 wu1", "锦衾薄": "jin3 qin1 bo2",
    "饮归客": "yin4 gui1 ke4", "马行处": "ma3 xing2 chu4", "凄凉地": "qi1 liang2 di4", "衣裳": "yi1 chang2", "夜泊秦淮": "ye4 bo2 qin2 huai2",
    "燕然未勒": "yan1 ran2 wei4 le4", "山重水复": "shan1 chong2 shui3 fu4", "问我归何处": "wen4 wo3 gui1 he2 chu4", "赢得": "ying2 de2",
    "何处觅知音": "he2 chu4 mi4 zhi1 yin1", "吾十有五": "wu2 shi2 you4 wu3", "可以为师": "ke3 yi3 wei2 shi1",
    "所恶": "suo3 wu4", "行道之人": "xing2 dao4 zhi1 ren2", "何不为也": "he2 bu4 wei2 ye3", "得我与": "de2 wo3 yu2",
    "宫室之美为之": "gong1 shi4 zhi1 mei3 wei2 zhi1", "得我而为之": "de2 wo3 er2 wei2 zhi1", "空乏其身": "kong4 fa2 qi2 shen1",
    "故天将降大任": "gu4 tian1 jiang1 jiang4 da4 ren4", "其所为": "qi2 suo3 wei2", "化而为鸟": "hua4 er2 wei2 niao3",
    "其正色邪": "qi2 zheng4 se4 ye2", "无所至极邪": "wu2 suo3 zhi4 ji2 ye2", "教学相长": "jiao4 xue2 xiang1 zhang3",
    "以塞忠谏": "yi3 se4 zhong1 jian4", "俱为一体": "ju4 wei2 yi4 ti3", "为忠善者": "wei2 zhong1 shan4 zhe3", "举宠为督": "ju3 chong3 wei2 du1",
    "还于旧都": "huan2 yu2 jiu4 du1", "捕鱼为业": "bu3 yu2 wei2 ye4", "处处志之": "chu4 chu4 zhi4 zhi1", "与其奇": "yu4 qi2 qi2",
    "巫峡长": "wu1 xia2 chang2", "一食或尽粟一石": "yi4 shi2 huo4 jin4 su4 yi4 dan4", "而食也": "er2 si4 ye3", "才美不外见": "cai2 mei3 bu2 wai4 xian4", "食之不能尽其材": "si4 zhi1 bu4 neng2 jin4 qi2 cai2",
    "为坻": "wei2 chi2", "为屿": "wei2 yu3", "为嵁": "wei2 kan1", "为岩": "wei2 yan2", "二者之为": "er4 zhe3 zhi1 wei2",
    "后者应": "hou4 zhe3 ying4", "酿泉为酒": "niang4 quan2 wei2 jiu3", "是日更定矣": "shi4 ri4 geng1 ding4 yi3",
    "羽扇纶巾": "yu3 shan4 guan1 jin1", "一尊还酹江月": "yi4 zun1 huan2 lei4 jiang1 yue4", "小乔初嫁了": "xiao3 qiao2 chu1 jia4 liao3",
    "朝如青丝暮成雪": "zhao1 ru2 qing1 si1 mu4 cheng2 xue3", "斗酒十千": "dou3 jiu3 shi2 qian1",
    "轻解罗裳": "qing1 jie3 luo2 chang2", "玉簟秋": "yu4 dian4 qiu1", "两情若是久长时": "liang3 qing2 ruo4 shi4 jiu3 chang2 shi2",
    "又岂在朝朝暮暮": "you4 qi3 zai4 zhao1 zhao1 mu4 mu4", "往事知多少": "wang3 shi4 zhi1 duo1 shao3", "雕栏玉砌应犹在": "diao1 lan2 yu4 qi4 ying1 you2 zai4",
}


def load(name):
    return json.loads((SOURCE / name).read_text(encoding="utf-8"))


def flat(items):
    if isinstance(items, str):
        return items
    return "".join(flat(item) for item in items)


def clean(text):
    text = SIMPLE.convert(text)
    return "".join(HAN.findall(text))


def clauses(text):
    text = SIMPLE.convert(text).replace("\n", "").replace(" ", "")
    text = re.sub(r"[《》「」『』“”‘’\u3000]", "", text)
    result = []
    for part in re.findall(r"[\u3400-\u9fff]+(?:[，。！？；：、,.!?;:]*)", text):
        part = part.translate(str.maketrans(",.!?;:", "，。！？；："))
        if len(clean(part)) > 24:
            # Long unpunctuated source lines are rare; split them into displayable sections.
            result.extend(part[i:i+20] for i in range(0, len(part), 20))
        else:
            result.append(part)
    return result


def annotate(text):
    han = clean(text)
    readings = lazy_pinyin(han, style=Style.TONE3, neutral_tone_with_five=True, tone_sandhi=True)
    for phrase, pronunciation in sorted(CORRECTIONS.items(), key=lambda x: len(x[0])):
        if phrase in han:
            phones = pronunciation.split()
            assert len(phrase) == len(phones), phrase
            for found in re.finditer(re.escape(phrase), han):
                readings[found.start():found.end()] = phones
    if len(readings) != len(han) or any(not re.fullmatch(r"[a-z]+[1-5]", x) for x in readings):
        raise ValueError(f"Unresolved pronunciation: {text} {readings}")
    return " ".join(readings)


def candidate(title, author, dynasty, content, groups=(), aliases=()):
    title = SIMPLE.convert(title).strip().replace("・", "·")
    return {"title": title, "author": SIMPLE.convert(author), "dynasty": dynasty,
            "text": SIMPLE.convert(flat(content)), "groups": list(groups), "aliases": list(aliases)}


def hash_title(title):
    value = 2166136261
    for byte in title.encode("utf-8"):
        value = ((value ^ byte) * 16777619) & 0xffffffff
    return f"{value & 255:02x}"


def write_json(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(data, ensure_ascii=False, separators=(",", ":")), encoding="utf-8")


def main():
    original = json.loads(Path(__file__).with_name("poems.json").read_text(encoding="utf-8"))
    candidates = [candidate(t,a,d,c, aliases=[t.split("（")[0]]) for t,a,d,c in EXTRA]
    for record in load("primary.json").values():
        if record["title"] == "长征":
            continue
        candidates.append(candidate(record["title"],record["author"],record.get("epoch", ""),record["content"], ["小学拓展"]))
    for record in load("secondary.json").values():
        if record.get("epoch") in ("现代", "当代", "民国") or record["author"] in ("毛泽东", "鲁迅", "陈毅", "郭沫若", "闻一多"):
            continue
        groups = ["中学拓展"]
        if record["title"] in ("念奴娇·赤壁怀古", "鹊桥仙·纤云弄巧", "一剪梅·红藕香残玉簟秋", "虞美人·春花秋月何时了", "江城子·密州出猎", "破阵子·醉里挑灯看剑"):
            groups.append("宋词名篇补充")
        candidates.append(candidate(record["title"],record["author"],record.get("epoch", ""),record["content"], groups))
    junior = load("junior.json")
    for record in junior[:84]:
        if record["author"] in ("毛泽东", "陈毅") or record["title"] == "梅岭三章":
            continue
        candidates.append(candidate(record["title"],record["author"],"",record["content"], ["中学拓展"]))
    for record in load("tang.json"):
        candidates.append(candidate(record["title"],record["author"],"唐",record["paragraphs"],["唐诗三百首"]))
    for record in load("song.json"):
        text = flat(record["paragraphs"])
        first = clauses(text)[0].rstrip("，。！？；：、")
        title = record["rhythmic"] + "·" + first
        candidates.append(candidate(title,record["author"],"宋",text,["宋词三百首"], [record["rhythmic"]+"（"+first+"）"]))

    prose = {record["title"]:record for record in junior[84:]}
    def prose_record(title, old_title, text=None, aliases=()):
        r = prose[old_title]
        return candidate(title,r["author"],"",r["content"] if text is None else text,["初中必背"],aliases)

    for title in JUNIOR_PROSE:
        if title == "论语十二章":
            r=prose["《论语》十二章"]
            candidates.append(prose_record(title,"《论语》十二章",re.sub(r"《[^》]+》", "",r["content"]),["论语", "《论语》十二章"]))
        elif title == "孟子三则":
            source = prose["《孟子》三章"]["content"]
            text = prose["鱼我所欲也"]["content"] + source.split("富贵不能淫：")[0].replace("得道多助，失道寡助：", "") + source.split("生于忧患，死于安乐：")[1]
            candidates.append(prose_record(title,"《孟子》三章",text,["孟子三章", "《孟子》三则"]))
            candidates.append(prose_record("鱼我所欲也","鱼我所欲也"))
            candidates.append(prose_record("得道多助失道寡助","《孟子》三章",source.split("富贵不能淫：")[0].replace("得道多助，失道寡助：", ""),["得道多助，失道寡助"]))
            candidates.append(prose_record("生于忧患死于安乐","《孟子》三章",source.split("生于忧患，死于安乐：")[1],["生于忧患，死于安乐"]))
        elif title == "庄子一则":
            text = prose["《庄子》二则"]["content"].split("亦若是则已矣。")[0].replace("北冥有鱼：", "") + "亦若是则已矣。"
            candidates.append(prose_record(title,"《庄子》二则",text,["北冥有鱼", "《庄子》一则"]))
        elif title == "礼记一则":
            text = prose["《礼记》二则"]["content"].split("大道之行也：")[0].replace("虽有嘉肴：", "")
            candidates.append(prose_record(title,"《礼记》二则",text,["虽有嘉肴", "《礼记》一则"]))
        elif title == "吕氏春秋一则":
            for r in candidates:
                if r["title"] == "伯牙鼓琴":
                    r["groups"].append("初中必背"); r["aliases"].extend([title,"《吕氏春秋》一则"])
                    break
        elif title == "送东阳马生序":
            text=prose[title]["content"].split("况才之过于余者乎？")[0]+"况才之过于余者乎？"
            candidates.append(prose_record(title,title,text))
        else:
            old = "邹忌讽秦王纳谏" if title == "邹忌讽齐王纳谏" else title
            candidates.append(prose_record(title,old,aliases=["杂说四","杂说（四）"] if title=="马说" else []))

    # Keep previously corrected originals and their audio file names exactly.
    poems = []
    by_text = {}
    for record in original:
        record.setdefault("aliases", [])
        record["groups"] = []
        record["pronunciation"] = "curated"
        key = clean("".join(line[0] for line in record["lines"]))
        by_text[key] = record
        poems.append(record)

    def add(r, group=None):
        key = clean(r["text"])
        if not key:
            return None
        if key in by_text:
            poem = by_text[key]
        else:
            identifier = "p" + hashlib.sha256((r["author"]+key).encode()).hexdigest()[:12]
            poem = {"id":identifier, "title":r["title"],"author":r["author"],"dynasty":r["dynasty"],
                    "aliases":[],"groups":[],"pronunciation":"contextual", "lines":[]}
            for line in clauses(r["text"]):
                poem["lines"].append([line,annotate(line)])
            by_text[key] = poem
            poems.append(poem)
        for value in r["groups"] + ([group] if group else []):
            if value not in poem["groups"]:
                poem["groups"].append(value)
        for alias in [r["title"],r["title"].split("（")[0]] + r["aliases"]:
            if alias != poem["title"] and alias not in poem["aliases"]:
                poem["aliases"].append(alias)
        return poem

    # Prefer the known existing poem, then the shortest matching school
    # selection (rather than a multi-poem collection).
    for starts, group in [(PRIMARY,"小学必背"),(JUNIOR_POEMS,"初中必背")]:
        for prefix in starts:
            existing = [p for k,p in by_text.items() if k.startswith(prefix)]
            matches = [r for r in candidates if clean(r["text"]).startswith(prefix)]
            if existing:
                record=min(existing,key=lambda p: len(p["lines"]))
                if group not in record["groups"]: record["groups"].append(group)
            elif matches:
                add(min(matches,key=lambda r: len(clean(r["text"]))),group)
            else:
                print("MISSING SCHOOL",group,prefix)

    for r in candidates:
        if not any(group in ("唐诗三百首", "宋词三百首", "宋词名篇补充", "初中必背") for group in r["groups"]) and clean(r["text"]) not in by_text:
            continue
        try:
            add(r)
        except ValueError as error:
            print("UNRESOLVED", r["title"], str(error))
            # Reported works are kept out until their pronunciations are resolved.

    # Prefer distinct common names for colliding titles and support author/first-line searches.
    names = defaultdict(list)
    for p in poems:
        if "小学必背" in p["groups"]:
            first = clean(p["lines"][0][0])
            if first.startswith("千里黄云白日曛"):
                p["author"], p["dynasty"] = "高适", "唐"
            if first.startswith("敕勒川"):
                p["author"], p["dynasty"] = "北朝民歌", "北朝"
            school_names = {"渭城朝雨浥轻尘":"送元二使安西", "故人西辞黄鹤楼":"黄鹤楼送孟浩然之广陵", "迟日江山丽":"绝句（迟日江山丽）", "离离原上草":"赋得古原草送别（节选）", "黑云翻墨未遮山":"六月二十七日望湖楼醉书", "竹外桃花三两枝":"惠崇春江晚景", "昼出耘田夜绩麻":"四时田园杂兴（昼出耘田夜绩麻）", "梅子金黄杏子肥":"四时田园杂兴（梅子金黄杏子肥）"}
            if first in school_names:
                p["aliases"].append(p["title"])
                p["title"] = school_names[first]
        names[p["title"]].append(p)
        if p["dynasty"] == "": p["dynasty"] = "古代"
    for title, records in names.items():
        if len(records) > 1:
            for p in records:
                first = clean(p["lines"][0][0])
                p["title"] = title+"（"+first+"）"
                if title not in p["aliases"]: p["aliases"].append(title)

    common_titles = {"唧唧复唧唧":["木兰诗","木兰辞"], "浔阳江头夜送客":["琵琶行","琵琶引"],
        "东风夜放花千树":["青玉案·元夕","青玉案元夕"], "千古江山":["永遇乐·京口北固亭怀古","永遇乐京口北固亭怀古"],
        "十年生死两茫茫":["江城子·乙卯正月二十日夜记梦","江城子·记梦"], "明月几时有":["水调歌头·明月几时有"],
        "醉里挑灯看剑":["破阵子·为陈同甫赋壮词以寄之"], "黄河远上白云间":["凉州词","凉州词（黄河远上白云间）"],
        "春种一粒粟":["悯农（其一）","悯农其一"], "锄禾日当午":["悯农其二"], "大江东去":["念奴娇赤壁怀古","赤壁怀古"],
        "红藕香残玉簟秋":["一剪梅"], "纤云弄巧":["鹊桥仙"], "春花秋月何时了":["虞美人"], "怒发冲冠":["满江红·写怀","岳飞满江红"]}
    for p in poems:
        first = clean(p["lines"][0][0])
        for alias in common_titles.get(first,[]):
            if alias!=p["title"] and alias not in p["aliases"]: p["aliases"].append(alias)

    catalog, jobs = [], []
    for poem in poems:
        p = {k:v for k,v in poem.items() if k!="lines"}
        p["lines"] = []
        for num, (line,numeric) in enumerate(poem["lines"],1):
            syllables=numeric.split()
            audio=f"audio/{poem['id']}/{num}.ogg"
            p["lines"].append({"text":line,"pinyin":" ".join(tone_mark(s) for s in syllables),"numeric":numeric,"audio":audio})
            jobs.append({"audio":audio,"ssml":make_ssml(line,syllables)})
        write_json(PUBLIC/f"{p['id']}.json",p)
        item={k:p[k] for k in ("id","title","author","groups","aliases","pronunciation")}
        item["line_count"]=len(p["lines"])
        item["first_line"]=clean(p["lines"][0]["text"])
        catalog.append(item)
    write_json(OUTPUT/"poems-expanded.json",poems)
    write_json(OUTPUT/"synthesis-jobs.json",jobs)
    write_json(PUBLIC/"catalog-full.json",{"version":2,"poems":catalog})
    # Legacy devices can still read the original catalog. New devices resolve a
    # title using a small bucket and only request a page when listing the library.
    write_json(PUBLIC/"catalog.json",{"version":1,"poems":[p for p in catalog if p["id"] in {r["id"] for r in original} or "小学必背" in p["groups"]]})
    buckets=defaultdict(dict)
    for item in catalog:
        title=item["title"]
        aliases=set(item["aliases"]+[item["id"],title,item["first_line"],title.replace("·",""),title.split("·")[0]])
        aliases.update(item["author"]+name for name in list(aliases) if name!=item["id"] and item["author"])
        for name in aliases:
            if name:
                buckets[hash_title(name)].setdefault(name,[]).append({k:item[k] for k in ("id","title","author")})
    for bucket, names in buckets.items():
        write_json(PUBLIC/"index"/f"{bucket}.json",{"names":names})
    for group in ["全部","小学必背","初中必背","唐诗三百首","宋词三百首"]:
        code={"全部":"all","小学必背":"primary","初中必背":"junior","唐诗三百首":"tang","宋词三百首":"song"}[group]
        records=[{k:p[k] for k in ("id","title","author","line_count")} for p in catalog if group=="全部" or group in p["groups"] or (group=="宋词三百首" and "宋词名篇补充" in p["groups"])]
        for start in range(0,len(records),20):
            write_json(PUBLIC/"lists"/f"{code}_{start//20+1}.json",{"total":len(records),"page":start//20+1,"pages":(len(records)+19)//20,"poems":records[start:start+20]})
        print(group,len(records))
    print("Total verses",len(jobs),"largest poem",max(len(p["lines"]) for p in poems),flush=True)


if __name__=="__main__":
    main()
