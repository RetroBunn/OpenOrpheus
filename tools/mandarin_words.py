"""Mandarin's readings by word, for tools/mandarin.py (docs/mandarin.md): which
words languages/00086/sttp.rules has, how each is read, and how a character
that no word takes is read beside its neighbours.

The sources, in one folder (the repo carries none of them):

- cedict_ts.u8: CC-CEDICT, the words and their readings with the light
  syllables (https://www.mdbg.net/chinese/dictionary?page=cc-cedict;
  CC BY-SA 4.0, which the rules made from it keep: languages/NOTICE);
- dict.txt: jieba's counts of words (https://github.com/fxsj/jieba, MIT): a
  word it has seen fewer than LEAST times is left out;
- train.sent and train.lb: 79,117 sentences with one character's reading in
  each, checked by people (the CPP data of g2pM, Park and Lee 2020,
  https://github.com/kakaobrain/g2pM, Apache 2.0): how a character with
  several readings is read when no word takes it. Its other two parts, dev and
  test, are kept for measuring.
"""
import collections
import math
import os
import re

ACCENT = {'a': 'āáǎà', 'e': 'ēéěè', 'i': 'īíǐì', 'o': 'ōóǒò', 'u': 'ūúǔù', 'ü': 'ǖǘǚǜ'}
LEAST = 5      # jieba's count
LONGEST = 8    # characters

# Said light, or with a change of tone that the light syllable hides: pinyin as
# said. A third tone before a light one that was a third is a second.
AS_SAID = {
    '一个': 'yí ge', '一個': 'yí ge', '小姐': 'xiáo jie', '哪里': 'ná li', '哪裡': 'ná li', '哪裏': 'ná li',
    '怎么着': 'zěn me zhāo', '两个': 'liǎng ge', '兩個': 'liǎng ge', '几个': 'jǐ ge', '幾個': 'jǐ ge',
}
AS_SAID.update({c + g: p + ' ge' for c, p in zip('二三四五六七八九十', 'èr sān sì wǔ liù qī bā jiǔ shí'.split()) for g in '个個'})
# Where the dictionary has a light reading and a full one, the full one is the usual
AS_SAID.update({'不是': 'bú shì', '过去': 'guò qù', '過去': 'guò qù', '精神': 'jīng shén', '女人': 'nǚ rén',
                '地下': 'dì xià', '温和': 'wēn hé', '溫和': 'wēn hé', '冷战': 'lěng zhàn', '冷戰': 'lěng zhàn',
                '大意': 'dà yì', '下水': 'xià shuǐ', '烟火': 'yān huǒ', '煙火': 'yān huǒ', '款式': 'kuǎn shì',
                '言语': 'yán yǔ', '言語': 'yán yǔ', '黑子': 'hēi zǐ', '德性': 'dé xìng', '老公': 'lǎo gōng', '不了': 'bù liǎo'})
# Verbs said twice, the second time light, also around a light yi (看看, 看一看)
TWICE = {'看': 'kàn', '听': 'tīng', '说': 'shuō', '试': 'shì', '想': 'xiǎng', '走': 'zǒu', '问': 'wèn', '找': 'zhǎo',
         '谈': 'tán', '坐': 'zuò', '玩': 'wán', '写': 'xiě', '读': 'dú', '学': 'xué', '用': 'yòng', '尝': 'cháng',
         '聊': 'liáo', '笑': 'xiào', '动': 'dòng', '查': 'chá', '帮': 'bāng', '管': 'guǎn', '比': 'bǐ', '猜': 'cāi',
         '摸': 'mō', '洗': 'xǐ', '扫': 'sǎo', '擦': 'cā', '歇': 'xiē', '逛': 'guàng', '跳': 'tiào', '唱': 'chàng',
         '画': 'huà', '讲': 'jiǎng', '聽': 'tīng', '說': 'shuō', '試': 'shì', '問': 'wèn', '談': 'tán', '寫': 'xiě',
         '讀': 'dú', '學': 'xué', '嘗': 'cháng', '動': 'dòng', '幫': 'bāng', '畫': 'huà', '講': 'jiǎng', '掃': 'sǎo'}
# Asked with a light bu in the middle (是不是)
OR_NOT = {'是': 'shì', '能': 'néng', '会': 'huì', '會': 'huì', '要': 'yào', '去': 'qù', '来': 'lái', '來': 'lái', '对': 'duì',
          '對': 'duì', '好': 'hǎo', '行': 'xíng', '想': 'xiǎng', '看': 'kàn', '吃': 'chī', '买': 'mǎi', '買': 'mǎi',
          '高': 'gāo', '大': 'dà', '多': 'duō', '贵': 'guì', '貴': 'guì', '远': 'yuǎn', '遠': 'yuǎn', '冷': 'lěng',
          '热': 'rè', '熱': 'rè', '快': 'kuài', '难': 'nán', '難': 'nán', '累': 'lèi', '忙': 'máng', '走': 'zǒu', '在': 'zài'}
# de after a verb or an adverb, guo after a verb, the light syllables that mark
# them, and dei, must, after who must: no dictionary lists them
DE_AFTER = '跑说說做吃写寫走玩睡长長笑唱跳听聽看想学學变變显顯打讲講起来來过過穿住考'
GUO_AFTER = '去来來看吃听聽说說做见見到学學用读讀写寫玩住买買喝问問坐试試想有当當没沒打'
DEI_AFTER = '我你您他她它们們就还還都也又总總可'
# An adverb and 地, de: after a syllable said twice (慢慢地), and these
ADVERBS = ('不断 逐渐 积极 认真 仔细 努力 迅速 深刻 热烈 严重 正确 直接 完全 成功 自动 安静 高兴 轻轻 悄悄 渐渐 默默 紧紧 静静 '
           '深深 狠狠 好好 慢慢 匆匆 偷偷 纷纷 牢牢 远远 愉快 顺利 普遍 明显 强烈 有效 自然 自由 大量 充分 全面 主动 '
           '很快 非常 特别 随意 简单 清楚 耐心 小心 热情 幸福 快乐 痛苦 生气 惊讶 温柔 大声 小声 勇敢 坚决 坚定 进一步 '
           '不停 不知不觉 一步步 一步一步 一个个 一个一个 源源不断').split()
# Characters the sentences are too literary, or too few, to settle
ALONE = {'啦': 'la', '啊': 'a', '吧': 'ba', '呢': 'ne', '嘛': 'ma', '率': 'lǜ', '地': 'dì', '载': 'zài'}
SHUAI_BEFORE = '领領军軍队隊团團部兵众眾师師先'


def light(p):
    """Whether a syllable is light: no tone written."""
    return p != 'r' and not any(c in row for c in p for row in ACCENT.values())


def toned(s):
    """CC-CEDICT's hang2 as háng; r, its r after a syllable; None for what is no syllable."""
    m = re.fullmatch(r'([a-zü]+)([1-5])', s.lower().replace('u:', 'ü'))
    if not m:
        return None
    b, t = m.group(1), int(m.group(2))
    if t == 5:
        return b
    k = next((b.index(v) for v in 'ae' if v in b), None)
    if k is None:
        k = b.index('o') if 'ou' in b else max((i for i, c in enumerate(b) if c in ACCENT), default=None)
    return None if k is None else b[:k] + ACCENT[b[k]][t - 1] + b[k + 1:]


def han(w):
    return all('\u4e00' <= c <= '\u9fff' or c == '〇' for c in w)


def cedict(path):
    """Each word's readings, in the file's order, and each traditional form's simplified one."""
    words, simple = collections.OrderedDict(), {}
    with open(path, encoding='utf-8') as f:
        for ln in f:
            m = re.match(r'(\S+) (\S+) \[([^\]]*)\] /(.*)/', ln)
            if ln[0] == '#' or not m:
                continue
            trad, simp, pinyin, gloss = m.groups()
            said = [toned(x) for x in pinyin.split()]
            if None in said:
                continue
            simple.setdefault(trad, simp)
            for w in (simp, trad) if simp != trad else (simp,):
                if 2 <= len(w) == len(said) <= LONGEST and han(w):
                    words.setdefault(w, []).append((said, pinyin, gloss, w))
    return words, simple


def best(entries, heard, single, same):
    """A word's reading when it has several: the one heard most in the checked
    sentences (heard: by the character's place, how often each reading), then a
    variant's or a surname's last, then one with a light syllable (东西, a thing,
    not east and west), then the one with the most characters read as they are
    alone, then a name's last."""
    def rank(e):
        said, pinyin, gloss, word = e
        votes = sum(n for (k, p), n in heard.items() if p != 'r' and said[k] != 'r' and same(p, said[k]))
        return (-votes, light(said[0]), 'variant of' in gloss[:40] or gloss.startswith(('surname', 'see ')),
                not any(light(p) for p in said[1:]),
                -sum(p != 'r' and same(p, single.get(c, 'a')) for c, p in zip(word, said)), pinyin[0].isupper())
    return min(entries, key=rank)[0]


def segment(s, words):
    """The words a text is read in, as the rules find them: at each character the longest that starts there."""
    out, i = [], 0
    while i < len(s):
        n = next((n for n in range(min(LONGEST, len(s) - i), 1, -1) if s[i:i + n] in words), 1)
        out.append((i, n))
        i += n
    return out


def sentences(folder, part):
    with open(os.path.join(folder, part + '.sent'), encoding='utf-8') as a, \
            open(os.path.join(folder, part + '.lb'), encoding='utf-8') as b:
        for s, said in zip(a, b):
            s, said = s.rstrip('\n'), toned(said.strip())
            i = s.index('\u2581')  # on either side of the character
            if said:
                yield s.replace('\u2581', ''), i, said


def likeliest(s, count, total):
    """The words a text most probably has, by each word's share of all counted."""
    score, back = [0.0] + [None] * len(s), [0] * (len(s) + 1)
    for k in range(1, len(s) + 1):
        for a in range(max(0, k - LONGEST), k):
            n = count.get(s[a:k], 0) or (1 if a == k - 1 else 0)
            if n:
                x = score[a] + math.log(n / total)
                if score[k] is None or x > score[k]:
                    score[k], back[k] = x, a
    out, k = [], len(s)
    while k:
        out.append((back[k], k - back[k]))
        k = back[k]
    return out[::-1]


def repairs(folder, words, count):
    """Where the longest word that starts at a character takes the first part of
    the next (吃水 in 吃水果): the characters up to where both agree again, and
    the words they are, for those met twice or more in the train sentences."""
    total, met, parts = sum(count.values()), collections.Counter(), {}
    for s, _, _ in sentences(folder, 'train'):
        ours = segment(s, words)
        theirs = likeliest(s, count, total)
        starts = {a: n for a, n in theirs}
        starts[len(s)] = 0
        both = set(starts) & ({a for a, _ in ours} | {len(s)})
        for a, n in ours:
            if n > 1 and a in both and a + n not in starts and starts[a] < n:
                end = min(x for x in both if x > a)
                span = s[a:end]
                if len(span) <= LONGEST and han(span):
                    met[span] += 1
                    parts[span] = [s[b:b + m] for b, m in theirs if a <= b < end]
    # not 出|生于 for 出生|于: what counts of single words get wrong
    return {w: parts[w] for w, n in met.items() if n >= 2 and w[-1] not in '于從从'}


def beside(s, i):
    """A character's neighbours, the narrowest first: (how many before, how many after, the characters)."""
    out = []
    if i >= 2:
        out.append((2, 0, s[i - 2:i]))
    out.append((0, 2, s[i + 1:i + 3]))
    if i >= 1:
        out.append((1, 0, s[i - 1]))
    out.append((0, 1, s[i + 1:i + 2]))
    return [x for x in out if len(x[2]) == x[0] + x[1] and han(x[2])]


def alone(folder, words, same):
    """From the train sentences: each character's reading when no word takes it
    (the most frequent), and the neighbours that give it another: seen twice or
    more, three quarters of the times with that reading."""
    total = collections.defaultdict(collections.Counter)
    near = collections.defaultdict(lambda: collections.defaultdict(collections.Counter))
    for s, i, said in sentences(folder, 'train'):
        # only the words around it matter, but where they start depends on all before
        a, n = next((a, n) for a, n in segment(s, words) if a <= i < a + n)
        if n > 1:
            continue
        total[s[i]][said] += 1
        for x in beside(s, i):
            near[s[i]][x][said] += 1
    usual = {c: ALONE.get(c, v.most_common(1)[0][0]) for c, v in total.items()}
    rules = {}
    for c, where in near.items():
        out = []
        for x, v in where.items():
            said, n = v.most_common(1)[0]
            all_ = sum(v.values())
            if n >= 2 and n / all_ >= 0.75 and not same(said, usual[c]):
                out.append((-n / (all_ + 1), x, said))
        if out:
            rules[c] = [(x, said) for _, x, said in sorted(out)]
    return usual, rules


def load(folder, single, same):
    """The words with their readings (a list of pinyin, one a character; 'r' an
    r ending), the stretches whose longest word would be the wrong one (their
    words with their readings), the characters' readings alone, and by their
    neighbours.
    single: Unihan's readings by character; same: whether two are one sound."""
    entries, simple = cedict(os.path.join(folder, 'cedict_ts.u8'))
    count = {}
    with open(os.path.join(folder, 'dict.txt'), encoding='utf-8') as f:
        for ln in f:
            w, n, *_ = ln.split()
            count[w] = int(n)
    used = {w for w in entries if max(count.get(w, 0), count.get(simple.get(w, w), 0)) >= LEAST}
    heard = collections.defaultdict(collections.Counter)
    for s, i, said in sentences(folder, 'train'):
        a, n = next((a, n) for a, n in segment(s, used) if a <= i < a + n)
        if n > 1:
            heard[s[a:a + n]][i - a, said] += 1
    words = {w: best(v, heard[w], single, same) for w, v in entries.items() if w in used}
    for v, p in TWICE.items():
        weak = p.translate({ord(c): b for b, row in ACCENT.items() for c in row})
        third = any(c in p for c in (r[2] for r in ACCENT.values()))
        second = p.translate({ord(r[2]): r[1] for r in ACCENT.values()})
        words[v + v] = [second if third else p, weak]
        words[v + '一' + v] = [p, 'yi', p]
    for v, p in OR_NOT.items():
        words[v + '不' + v] = [p, 'bu', p]
    for w, said in AS_SAID.items():
        words[w] = said.split()
    adverbs = [(w, words.get(w) or sum((words.get(w[a:a + n], [single.get(w[a], '')] * n)
                                        for a, n in segment(w, words)), [])) for w in ADVERBS]
    for w, said in adverbs:
        if len(said) == len(w) < LONGEST:
            words[w + '地'] = said + ['de']
    usual, rules = alone(folder, words, same)
    usual = {**single, **usual}
    # the longer ones that their parts already read alike
    for w in sorted(words, key=len, reverse=True):
        if len(w) < 4:
            break
        said = words.pop(w)
        parts = []
        for a, n in segment(w, words):
            parts += words[w[a:a + n]] if n > 1 else [usual.get(w[a], '')]
        if len(parts) != len(said) or not all(a == b or (a != 'r' and b != 'r' and a and same(a, b))
                                              for a, b in zip(parts, said)):
            words[w] = said
    # where the longest word is the wrong one, its neighbours' own words
    cut = {}
    for w, parts in repairs(folder, words, count).items():
        said = []
        for x in parts:
            got = []
            for a, n in segment(x, words):
                got += words[x[a:a + n]] if n > 1 else [usual.get(x[a], '')]
            said.append((x, got))
        if w not in words and all(p for _, got in said for p in got):
            cut[w] = said
    by_hand = {'得': [((1, 0, c), 'de') for c in DE_AFTER] + [((1, 0, c), 'děi') for c in DEI_AFTER],
               '过': [((1, 0, c), 'guo') for c in GUO_AFTER], '過': [((1, 0, c), 'guo') for c in GUO_AFTER],
               '率': [((0, 1, c), 'shuài') for c in SHUAI_BEFORE]}
    for g in '个個':  # a counted thing
        by_hand[g] = [((1, 0, c), 'ge') for c in '一壹二两兩三四五六七八九十几幾第这這那哪每某各半百千万萬亿億']
    by_hand['还'] = [((0, 1, c), 'huán') for c in '钱款债书']
    by_hand['還'] = [((0, 1, c), 'huán') for c in '錢款債書']
    for c, more in by_hand.items():
        rules[c] = more + [r for r in rules.get(c, []) if r[0] not in {x for x, _ in more}]
    return words, cut, usual, rules
