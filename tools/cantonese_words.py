"""Cantonese's readings by word, for tools/cantonese.py (docs/cantonese.md): which
words languages/10086/sttp.rules has, how each is read, and how a character
that no word takes is read, alone and beside its neighbours.

The sources, in one folder (the repo carries none of them):

- Unihan_Readings.txt, Unihan_Variants.txt: Unicode's Unihan.zip
  (https://www.unicode.org/Public/UCD/latest/ucd/): the readings of characters
  the next has none of, and the simplified forms;
- jyut6ping3.chars.dict.yaml, jyut6ping3.words.dict.yaml, essay-cantonese.txt:
  rime-cantonese's characters, words and counts of words
  (https://github.com/rime/rime-cantonese, CC BY 4.0);
- hkcancor: the files of the Hong Kong Cantonese Corpus, some 230,000
  words of conversation and radio, each with its reading (Luke and Wong 2015;
  https://github.com/fcbond/hkcancor, data/hkcancor-utf8.zip, CC BY 4.0): how a
  character with several readings is read when no word takes it. Every third
  file is kept for measuring.
"""
import collections
import os
import re

LONGEST = 8    # characters
ENOUGH, AGREED = 6, 0.75
FULL = 100     # rime-cantonese's weight of a reading that has none written

# The corpus writes some words as nobody does now, or its speakers' sound for
# one: 喇 for 啦, 來 for 嚟, 呀 only for aa4, 哩 for 呢 (this), 喀 for 𠺢
READ = {'喇': 'laa3', '啦': 'laa1', '來': 'loi4', '呀': 'aa3', '哩': 'lei5', '喀': 'kaa3', '㗎': 'gaa3', '架': 'gaa3', '嘎': 'gaa3',
        '吓': 'haa5', '哦': 'o4', '囖': 'lo1', '囉': 'lo1', '嘛': 'maa3', '吖': 'aa1', '啫': 'ze1', '咋': 'zaa3', '啩': 'gwaa3', '噃': 'bo3'}
SPELT = set(READ)  # not measured, nor their neighbours learnt
# At the end of a question without a word that asks, by what the corpus's
# speakers say there: 呀 asks to be told it is so (cantonese.py, write_language)
ASKED = {'呀': 'aa4', '嘅': 'ge2', '咋': 'zaa4', '㗎': 'gaa4', '架': 'gaa4', '嘎': 'gaa4'}
# The list has phrases with a particle at their end (返工啊), in whatever tone
# one speaker gave it: the particle has its own, but in these words
PARTICLES = '呀啊嘅咋㗎呢嗎吗喎喇啦'
NO_PARTICLE = '哎呀 騎呢 骑呢 升呢 哈喇 卡喇 大喇喇 誇喇喇 夸喇喇 唿喇喇 离离喇喇 離離喇喇 格子呢 臺面呢 台面呢 斜紋軟呢 斜纹软呢 飛哩啡呢 飞哩啡呢'.split()
# Tenths (八成) are sing4, a whole one (成個) is seng4
TENTHS = '一二兩两三四五六七八九十幾几'
# 零 is ling4, the digit, but leng4 in 百零蚊, a hundred dollars odd: between
# these; and 分 is fan6 in a fraction (四分之三), before 之 and these
ODD = ('十百千萬万個个', '蚊鐘钟月日度歲岁線线囖萬万人年'), ('點点', '鐘钟囖')
PARTS = '一二三四五六七八九十百千零兩两幾几'
# 呢 is ne1, a particle, but ni1, this, before a measure word or a number (the
# corpus writes it 哩, and its speakers say ni1 in 973 of 975)
THIS = '個啲樣度份件隻張種本套間句科部條排下招段行類方支架粒團邊餅項筆班疊課位場次首封對雙把杯棟期層區所片批輪屆世處頭便陣' \
    '年日晚刻座台臺檯枱塊頁盒箱包袋樽瓶碗碟煲鍋盆餐頓節堂集齣幅幢棵朵枝群組隊代回番鋪味道面裏裡輩戶家名單宗款系級號站' \
    '一二兩三四五六七八九十百千幾'
# Words it lacks
AS_SAID = {'卡拉': 'kaa1 laa1'}  # OK
# Words the list writes one way and people another: the character of the list,
# and what is typed for it
WRITTEN = {'爲': '為', '裏': '裡', '衛': '衞', '麪': '麵', '線': '綫', '牀': '床', '羣': '群', '臺': '台', '着': '著', '啓': '啟', '峯': '峰',
           '祕': '秘', '喫': '吃', '雞': '鷄', '妝': '粧', '蔥': '葱', '臥': '卧', '冊': '册', '強': '强', '說': '説', '畀': '俾', '搵': '揾',
           '囉': '囖', '內': '内', '產': '産', '溫': '温', '戶': '户', '稅': '税', '脫': '脱', '閱': '閲', '悅': '悦', '匯': '滙', '啲': 'D'}


def han(w):
    return all('\u3400' <= c <= '\u9fff' or c == '〇' for c in w)


def table(path):
    """One of rime-cantonese's tables: what is written, its reading, its weight."""
    with open(path, encoding='utf-8') as f:
        for ln in f:
            if ln.startswith('...'):
                break
        for ln in f:
            p = ln.rstrip('\n').split('\t')
            if len(p) >= 2 and not ln.startswith('#'):
                yield p[0], p[1], float(p[2].rstrip('%')) if len(p) > 2 else FULL


def unihan(folder, name, field):
    with open(os.path.join(folder, name), encoding='utf-8') as f:
        for ln in f:
            p = ln.rstrip('\n').split('\t')
            if len(p) == 3 and p[1] == field:
                yield chr(int(p[0][2:], 16)), p[2]


def counts(folder):
    """How often each word was met."""
    with open(os.path.join(folder, 'essay-cantonese.txt'), encoding='utf-8') as f:
        return {w: int(n) for w, n in (ln.rstrip('\n').split('\t') for ln in f)}


def often(folder):
    """The characters met three thousand times or more by themselves."""
    return sorted(c for c, n in counts(folder).items() if len(c) == 1 and n >= 3000 and han(c))


def simplified(folder):
    """Each traditional character's simplified form."""
    out = {}
    for c, to in unihan(folder, 'Unihan_Variants.txt', 'kSimplifiedVariant'):
        to = [chr(int(x[2:], 16)) for x in to.split()]
        if c not in to and to[0] <= '\uffff':  # the rules' characters are 16 bits
            out[c] = to[0]
    return out


def corpus(folder, part):
    """Its stretches of characters: the text, each character's reading, the mark
    after it, and the lengths of its words."""
    names = sorted(os.listdir(os.path.join(folder, 'hkcancor')))
    for k, name in enumerate(names):
        if (k % 3 == 2) != (part == 'test'):
            continue
        with open(os.path.join(folder, 'hkcancor', name), encoding='utf-8', errors='replace') as f:
            text = f.read()
        for s in re.findall(r'<sent_tag>(.*?)</sent_tag>', text, re.S):
            run, said, lengths = '', [], []
            for w in s.split('\n') + ['']:
                p = w.strip().split('/')
                if len(p) < 3:
                    p = ['', '', '']
                syllables = re.findall(r'[a-z]+[1-6]', p[2])
                if p[0] and han(p[0]) and len(syllables) == len(p[0]):
                    run += p[0]
                    said += syllables
                    lengths.append(len(p[0]))
                elif run:
                    yield run, said, p[0], lengths
                    run, said, lengths = '', [], []


def segment(s, words):
    """The words a text is read in, as the rules find them: at each character the longest that starts there."""
    out, i = [], 0
    while i < len(s):
        n = next((n for n in range(min(LONGEST, len(s) - i), 1, -1) if s[i:i + n] in words), 1)
        out.append((i, n))
        i += n
    return out


def astray(folder, words):
    """The words that take the first part of the next (你去邊 in 你去邊度), by the
    corpus's own words: met there twice or more, half the times so."""
    met, cut = collections.Counter(), collections.Counter()
    for s, _, _, lengths in corpus(folder, 'train'):
        ends, i = {0}, 0
        for n in lengths:
            i += n
            ends.add(i)
        for i, n in segment(s, words):
            if n > 1:
                met[s[i:i + n]] += 1
                cut[s[i:i + n]] += i + n not in ends
    return {w for w, n in cut.items() if n >= 2 and 2 * n >= met[w]}


def beside(s, i):
    """A character's neighbours, the narrowest first: (how many before, how many after, the characters)."""
    out = []
    if i >= 2:
        out.append((2, 0, s[i - 2:i]))
    out.append((0, 2, s[i + 1:i + 3]))
    if i >= 1:
        out.append((1, 0, s[i - 1]))
    out.append((0, 1, s[i + 1:i + 2]))
    return [x for x in out if len(x[2]) == x[0] + x[1]]


def alone(folder, words, single):
    """From the corpus: each character's reading when no word takes it (the most
    frequent, said three times or more), and the neighbours that give it
    another: met three times or more, four fifths of them with that reading."""
    total = collections.defaultdict(collections.Counter)
    near = collections.defaultdict(lambda: collections.defaultdict(collections.Counter))
    for s, said, *_ in corpus(folder, 'train'):
        for i, n in segment(s, words):
            if n > 1 or s[i] in SPELT:
                continue
            total[s[i]][said[i]] += 1
            for x in beside(s, i):
                near[s[i]][x][said[i]] += 1
    usual = {**single, **{c: v.most_common(1)[0][0] for c, v in total.items() if sum(v.values()) >= 3}, **READ}
    rules = {}
    for c, where in near.items():
        out = []
        for x, v in where.items():
            said, n = v.most_common(1)[0]
            if n >= 3 and n / sum(v.values()) >= 0.8 and said != usual[c]:
                out.append((-n / (sum(v.values()) + 1), x, said))
        if out:
            rules[c] = [(x, said) for _, x, said in sorted(out)]
    return usual, rules


def load(folder, can_say):
    """The words with their readings, the characters' readings alone, and those
    their neighbours give them. can_say: whether a syllable is Cantonese's."""
    single, best = {c: p.split()[0] for c, p in unihan(folder, 'Unihan_Readings.txt', 'kCantonese')}, {}
    for c, said, weight in table(os.path.join(folder, 'jyut6ping3.chars.dict.yaml')):
        if len(c) == 1 and can_say(said) and weight > best.get(c, (0, ''))[0]:
            best[c] = (weight, said)
    # of its readings of one weight Unihan's first is the likelier
    for c, said, weight in table(os.path.join(folder, 'jyut6ping3.chars.dict.yaml')):
        if c in best and weight == best[c][0] and said == single.get(c):
            best[c] = (weight, said)
    simple = simplified(folder)
    single.update({c: said for c, (_, said) in best.items()})
    # the words, each with the reading the corpus's speakers give it, or the heaviest
    said_by = collections.defaultdict(dict)
    for w, said, weight in table(os.path.join(folder, 'jyut6ping3.words.dict.yaml')):
        said = said.split()
        if weight and 2 <= len(w) == len(said) <= LONGEST and han(w) and all(map(can_say, said)):
            said_by[w][tuple(said)] = weight
    # what its speakers agree on: said ENOUGH times or more, most of them the same
    as_written = {t: c for c, t in WRITTEN.items() if len(t) == 1 and han(t)}
    heard = collections.defaultdict(collections.Counter)
    for s, said, _, lengths in corpus(folder, 'train'):
        i = 0
        for n in lengths:
            if n > 1:
                heard[s[i:i + n]][tuple(said[i:i + n])] += 1
            i += n
        s = ''.join(as_written.get(c, c) for c in s)
        ends, i = {0}, 0
        for n in lengths:
            i += n
            ends.add(i)
        for i, n in segment(s, said_by):
            if n > 1 and i in ends and i + n in ends and s[i] != '呢' and not SPELT & set(s[i:i + n]):  # it writes 呢, this, as 哩
                heard[s[i:i + n]][tuple(said[i:i + n])] += 1
    words = {w: list(max(v, key=lambda p: (heard[w][p] if w in heard else 0, v[p], p))) for w, v in said_by.items()}
    for w, v in heard.items():
        said, n = v.most_common(1)[0]
        if n >= ENOUGH and n / sum(v.values()) >= AGREED and not SPELT & set(w) and all(map(can_say, said)):
            words[w] = list(said)
    words.update((w, said.split()) for w, said in AS_SAID.items())
    for w, said in words.items():
        words[w] = ['ni1' if c == '呢' and p == 'nei1' else p for c, p in zip(w, said)]
    count = counts(folder)
    # the same words as people write them, and in simplified characters
    for w in sorted(words, key=lambda w: (-count.get(w, 0), w)):
        typed = {w, ''.join(WRITTEN.get(c, c) for c in w)} | {w.replace(c, WRITTEN[c]) for c in w if c in WRITTEN}
        for v in sorted(typed | {''.join(simple.get(c, c) for c in x) for x in typed}):
            if han(v):
                words.setdefault(v, words[w])
    for c, to in list(simple.items()) + list(WRITTEN.items()):  # a form the list has no reading of has the other's
        if to not in best and c in best:
            single[to] = single[c]
    for w in [w for w in words if w[-1] in PARTICLES and w not in NO_PARTICLE]:
        del words[w]
    for w in [w for w in words if w[0] in TENTHS and w[1:] == '成']:
        del words[w]

    def characters():
        usual, rules = alone(folder, words, single)
        rules['成'] = [((1, 0, n), 'sing4') for n in TENTHS] + rules.get('成', [])
        usual['零'], rules['零'] = 'ling4', [((1, 1, a + b), 'leng4') for before, after in ODD for a in before for b in after]
        rules['呢'] = [((0, 1, n), 'ni1') for c in THIS for n in dict.fromkeys((c, simple.get(c, c)))] + rules.get('呢', [])
        rules['分'] = [((0, 2, '之' + n), 'fan6') for n in PARTS] + rules.get('分', [])
        for c, to in list(simple.items()) + list(WRITTEN.items()):
            if to not in best and c in usual:
                usual[to] = usual[c]
                if c in rules:
                    rules[to] = [((a, b, ''.join(simple.get(x, x) for x in near)), said) for (a, b, near), said in rules[c]]
        return usual, rules

    # without those that their parts already read alike, when they are longer,
    # are counted nowhere (phrases, 我條女) or take a part of the next word
    usual, rules = characters()
    counted = {v for w in count for v in (w, ''.join(simple.get(c, c) for c in w))}
    for turn in range(3):
        wrong = astray(folder, words)
        wrong |= {''.join(simple.get(c, c) for c in w) for w in wrong}
        for w in sorted(words, key=len, reverse=True):
            if len(w) >= 4 or w in wrong or len(w) == 3 and w not in counted:
                said = words.pop(w)
                if read(w, words, usual, rules) != said:
                    words[w] = said
        usual, rules = characters()
    return words, usual, rules


def read(s, words, usual, rules):
    """A text's syllables, as the rules read it."""
    out = []
    for i, n in segment(s, words):
        if n > 1:
            out += words[s[i:i + n]]
            continue
        c = s[i]
        near = beside(s, i)
        out.append(next((said for x, said in rules.get(c, ()) if x in near), usual.get(c)))
    return out


def measure(folder, words, usual, rules, show=30):
    """How much of the corpus's third kept for it the rules read as its speakers do."""
    right = total = 0
    missed = collections.Counter()
    ends = whole = 0
    for s, said, _, lengths in corpus(folder, 'test'):
        at, i = {0}, 0
        for n in lengths:
            i += n
            at.add(i)
        for i, n in segment(s, words):
            ends += 1
            whole += i + n in at
        for c, a, b in zip(s, said, read(s, words, usual, rules)):
            if c in SPELT:
                continue
            total += 1
            right += a == b
            if a != b:
                missed[c, a, b] += 1
    print('%.1f%% of %d syllables; %.1f%% of the words read end where a word does' % (100 * right / total, total, 100 * whole / ends))
    print('missed most: ' + ', '.join('%s %s, not %s (%d)' % (c, a, b, n) for (c, a, b), n in missed.most_common(show)))
