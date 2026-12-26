"""Cantonese's numbers, dates, times, money, units and signs, for
tools/cantonese.py (docs/cantonese.md): the rules of languages/10086/stan.rules,
which write them in characters for sttp.rules to read by words, and the names
of the signs. They are Mandarin's (mandarin_numbers.py) where the two agree.

The sources are Unicode's CLDR (https://cldr.unicode.org), for Cantonese and
for the Chinese of Hong Kong, and the Hong Kong Cantonese Corpus (HKCanCor), for
what its speakers say:

- the numbers: CLDR's spell-out rules (common/rbnf/yue.xml, spellout-numbering):
  二 before 百, 千, 萬 and 億 (the corpus has 二百 16 times and 二千 18, and 兩
  before neither), 十 alone at a number's start and 一十 inside;
- 兩 before a measure word: the measure words the corpus has after 兩, and others
  of its measure words, but not those a number names (二月, 二號, 二樓);
- the dates: day, month, year (common/main/zh_Hant_HK.xml, d/M/y);
- the parts of the day by the hour: CLDR's (common/supplemental/dayPeriods.xml and
  common/main/yue.xml), but for 朝早 from five, as the corpus's 朝早七點 and
  朝頭早五點 are, and 下晝 for the afternoon, CLDR's word for pm;
- $: 蚊 and 毫, which are what the corpus's speakers say (蚊 70 times after a
  number, 元 never); other currencies, the units and the signs: CLDR's names
  (yue.xml and zh_Hant_HK.xml in common/main and common/annotations).

A telephone number of Hong Kong has eight digits, said one by one.
"""
import collections

import mandarin_numbers
from mandarin_numbers import ANY, MOST, NOT0, esc, next_not0

HAN = str.maketrans('两万亿点负减', '兩萬億點負減')  # what the shared rules say, in traditional characters


class Numbers(mandarin_numbers.Numbers):
    DIGITS = '零一二三四五六七八九'
    ONE = '一'
    YEARS_AGO = '前來来間间'

    MEASURES = [
        # after 兩 in the corpus
        '個', '年', '次', '隻', '粒', '日', '部', '點', '張', '句', '晚', '成', '本', '冊', '份', '間', '蚊', '下', '折', '架',
        '尺', '題', '樣', '種', '程', '條', '杯', '夜', '毫', '截', '首', '番',
        # others of its measure words
        '歲', '科', '分鐘', '套', '分', '堂', '節', '笪', '倍', '件', '場', '度', '餐', '聲', '位', '款', '啲', '團', '層', '類',
        '輪', '嚿', '缸', '世紀', '集', '盆', '封', '拃', '寸', '步', '名', '對', '篇', '行', '吋', '塊', '頁', '週年', '群', '羣',
        '齣', '棵', '季', '袋', '樽', '碟', '批', '項', '筆', '幅', '單', '刻', '米', '課',
        # and the units counted with them
        '小時', '鐘頭', '秒', '星期', '禮拜', '週', '周', '人', '元', '港元', '美元', '歐元', '日圓', '英鎊', '公里', '厘米', '毫米', '呎',
        '平方', '立方', '公斤', '斤', '磅', '安士', '克', '毫克', '公升', '升', '毫升', '英里', '碗', '包', '盒', '箱', '支', '枝', '朵', '組',
        '把', '台', '輛', '幢', '棟', '瓶', '家',
        # the same in simplified characters
        '个', '只', '张', '点', '册', '间', '题', '样', '种', '条', '岁', '分钟', '节', '场', '声', '团', '层', '类', '轮', '世纪', '对',
        '块', '页', '项', '笔', '单', '课', '小时', '钟头', '礼拜', '欧元', '日元', '英镑', '辆', '栋', '组',
    ]
    NOT_COUNTED = ['年級', '年级', '年代', '元旦', '點鐘方向', '点钟方向', '分之', '人組', '人组', '對對', '日元']

    DOLLAR = '$'  # 蚊 and 毫
    MONEY = [('HK$', '港元'), ('US$', '美元'), ('NT$', '新台幣'), (DOLLAR, '蚊'), ('¥', '元'), ('€', '歐元'), ('£', '英鎊'),
             ('₩', '韓圓'), ('₹', '印度盧比'), ('₽', '盧布'), ('฿', '泰銖'), ('₫', '越南盾')]
    LARGE_FIRST = '百千萬万億亿'  # the same by their first characters
    LARGE = ['萬億', '万亿', '百萬', '百万', '千萬', '千万', '億', '亿', '萬', '万']

    UNITS = [
        ('km/h', '公里'), ('m/s', '米'), ('mph', '英里'), ('km²', '平方公里'), ('cm²', '平方厘米'), ('m²', '平方米'), ('ft²', '平方呎'),
        ('sq. ft.', '平方呎'), ('sq ft', '平方呎'), ('m³', '立方米'), ('kWh', '千瓦時'), ('kHz', '千赫'), ('MHz', '兆赫'), ('GHz', '吉赫'),
        ('Hz', '赫茲'), ('kW', '千瓦'), ('mAh', '毫安時'), ('km', '公里'), ('cm', '厘米'), ('mm', '毫米'), ('kg', '公斤'), ('mg', '毫克'),
        ('ml', '毫升'), ('lbs', '磅'), ('lb', '磅'), ('oz', '安士'), ('ft', '呎'), ('HKD', '港元'), ('USD', '美元'), ('RMB', '人民幣'), ('mins', '分鐘'), ('min', '分鐘'),
        ('hrs', '小時'), ('hr', '小時'),
        ('°C', '度'), ('°F', '度'), ('m', '米'), ('g', '克'), ('L', '公升'),
        ('℃', '度'), ('℉', '度'), ('°', '度'), ('㎡', '平方米'), ('㎥', '立方米'), ('㎞', '公里'), ('㎝', '厘米'), ('㎜', '毫米'),
        ('㎏', '公斤'), ('㎎', '毫克'),
    ]
    # said before the number, and not (or not only) after it
    BEFORE = [('%', '百分之'), ('‰', '千分之'), ('℃', '攝氏'), ('°C', '攝氏'), ('℉', '華氏'), ('°F', '華氏'), ('KM/H', '每小時'),
              ('MPH', '每小時'), ('M/S', '每秒')]
    BETWEEN = [('+', '加'), ('×', '乘'), ('÷', '除'), ('=', '等於'), ('±', '加減'), ('≈', '約等於'), ('≠', '唔等於'),
               ('<', '小過'), ('>', '大過'), ('≤', '小過或等於'), ('≥', '大過或等於')]
    EACH = ['小時', '小时', '分鐘', '分钟', '秒', '日', '週', '周', '星期', '月', '年', '人', '次', '個', '个', '斤', '公斤', '磅',
            '平方米', '平方呎', '呎', '米', '晚', '位', '件', '張', '包', '盒']

    # before a number that is said digit by digit
    CALLED = ['熱線', '热线', '致電', '致电', '電話', '电话', '號碼', '号码', '編號', '编号']
    FIRSTS = '23456789'  # of a telephone number's

    NAMES = {
        '!': '感嘆號', '"': '引號', '#': '井號', '$': '貨幣符號', '%': '百分比', '&': '同埋', "'": '撇號', '(': '開括弧', ')': '閂括弧',
        '*': '星號', '+': '加號', ',': '逗號', '-': '減號', '.': '句號', '/': '斜線', ':': '冒號', ';': '分號', '<': '小過',
        '=': '等號', '>': '大過', '?': '問號', '[': '開方括號', '\\': '反斜線', ']': '閂方括號', '^': '抑揚音符號',
        '_': '底線', '`': '重音符', '{': '開波形括號', '|': '垂直線', '}': '閂波形括號', '~': '波浪符號', '£': '英鎊', '§': '部分',
        '©': '版權', '®': '註冊', '°': '度', '±': '加減號', '¶': '段落標記', '、': '頓號', '。': '中文句號',
        '〔': '開括弧', '〕': '閂括弧', '“': '左引號', '”': '右引號', '《': '開雙尖括號', '》': '閂雙尖括號', '〈': '開尖括號',
        '〉': '閂尖括號', '【': '開實心透鏡括號', '】': '閂實心透鏡括號', '「': '開引號', '」': '閂引號', '『': '開雙引號',
        '』': '閂雙引號', '…': '省略號', '—': '長破折號', '–': '短破折號', '·': '中點', '×': '乘號', '÷': '除號', '≈': '約等於',
        '≠': '唔等於', '≤': '小過或等於', '≥': '大過或等於', '℃': '攝氏度', '℉': '華氏度', '¥': '日圓', '€': '歐元', '₩': '韓圓',
        '₹': '印度盧比', '₽': '盧布', '฿': '泰銖', '₫': '越南盾', '‰': '千分比', '™': '商標', '•': '要點', '→': '指向右嘅箭咀',
        '←': '指向左嘅箭咀', '㎡': '平方米', '㎥': '立方米', '㎞': '公里', '㎝': '厘米', '㎜': '毫米', '㎏': '公斤', '㎎': '毫克',
        '½': '二分之一', '¼': '四分之一', '¾': '四分之三',
    }

    def place(self, n):
        return super().place(n).translate(HAN)

    def said(self, d, n, first):
        if d == 1 and n % 4 == 1 and first:
            return self.place(n)
        return self.DIGITS[d] + self.place(n)

    def counted(self, d):
        """A digit by itself before a measure word."""
        return '兩' if d == 2 else self.DIGITS[d]

    # -- dates and times

    def day_first(self):
        """19/12/2026: 二零二六年十二月十九日. A symbol can only be replaced where it
        is, so the year is said in the place of the day, from the digits after it."""
        out = collections.defaultdict(list)
        months = [('%02d' % m, m) for m in range(1, 13)] + [(str(m), m) for m in range(1, 10)]
        valid = ('0' + NOT0, '10', '11', '12', NOT0)  # a month
        for s in '/-.':
            for text in valid:
                for y in ('19', '20'):
                    first, second = (self.DIGITS[int(x)] for x in y)
                    after = '%s%s%s%s%s%s' % (s, text, s, y, ANY, ANY)
                    for c in range(4):
                        out[str(c)].append('[%d]%s%s = "%s"' % (c, ANY, after, first))
                    for c in range(10):
                        out[str(c)].append('%s[%d]%s = "%s"' % (ANY, c, after, second))
                    for c in range(1, 10):
                        out['alone' + str(c)].append('[%d]%s = "%s"' % (c, after, first + second))
                for y3 in range(10):
                    out[s].append('%s[%s]%s%s%s%d%s = "%s"' % (ANY, s, text, s, ANY * 2, y3, ANY, self.DIGITS[y3]))
            for text, m in months:
                for y3 in range(10):
                    tail = '%s%s%d' % (s, ANY * 3, y3)
                    month = self.in_hundred(m) + '月' if len(text) == 1 else ''
                    out[text[0]].append('%s%s[%s]%s%s = "%s年%s"' % (ANY, s, text[0], text[1:], tail, self.DIGITS[y3], month))
                if len(text) == 2:
                    out[text[1]].append('%s%s%s[%s]%s%s = "%s月"' % (ANY, s, text[0], text[1], s, ANY * 4, self.in_hundred(m)))
            for month in valid:
                for text, n in [('%02d' % n, n) for n in range(1, 32)] + [(str(n), n) for n in range(1, 10)]:
                    out[s].append('%s%s%s[%s]%s = "%s日"' % (text, s, month, s, ANY * 4, self.in_hundred(n)))
                for c in range(10):
                    out[str(c)] += ['%s%s%s%s%s[%d]%s = ""' % (ANY, s, month, s, ANY * k, c, ANY * (3 - k)) for k in range(4)]
        for c in '123456789':
            out[c] += out.pop('alone' + c)
        return out

    def clock(self, d):
        """The first digit of an hour with AM or PM: the part of the day before it."""
        rules = []
        ends = [m + g + x + '{ }' for m in (':' + ANY * 2, ':%s:%s' % (ANY * 2, ANY * 2), '') for g in ('', '\\s') for x in ('AM', 'A.M.', 'PM', 'P.M.')]
        if d < 3:  # the second digit of 10, 11 and 12
            rules += ['1[%d]%s = "%s"' % (d, x, self.DIGITS[d] if d else '') for x in ends]
        for h in range(1, 13):
            for pm in (0, 12):
                hour = h % 12 + pm
                part = next(name for start, name in ((19, '夜晚'), (13, '下晝'), (12, '中午'), (5, '朝早'), (0, '凌晨')) if hour >= start)
                for text in dict.fromkeys(('%02d' % h, str(h))):
                    if text[0] != str(d):
                        continue
                    for minutes in (':' + ANY * 2, ':%s:%s' % (ANY * 2, ANY * 2), ''):
                        for gap in ('', '\\s'):
                            for mark in (('PM', 'P.M.') if pm else ('AM', 'A.M.')):
                                target, after = (text, '') if text[0] == '0' else (text[0], text[1:])
                                rules.append('[%s]%s%s%s%s{ } = "%s"' % (target, after, minutes, gap, mark,
                                                                        part + ('十' if h >= 10 else self.counted(h))))
        return rules

    def years(self, d):
        """The shared rules, with two years with a line between them and without
        年 (2019-2026), and the 0 of 01月02日 left out."""
        c, name, rules = str(d), self.DIGITS[d], []
        for a in ('19', '20'):
            for s in '-–/':  # 2026-27年度
                text = [a[0], a[1], ANY, ANY, s, ANY, ANY, '年度']
                rules += ['%s[%s]%s = "%s"' % (''.join(text[:k]), c, ''.join(text[k + 1:]), name)
                          for k in range(7) if text[k] in (c, ANY)]
            for b in ('19', '20'):
                for s in '-–~':
                    text = [a[0], a[1], ANY, ANY, s, b[0], b[1], ANY, ANY]
                    rules += ['%s[%s]%s = "%s"' % (''.join(text[:k]), c, ''.join(text[k + 1:]), name)
                              for k in range(9) if text[k] in (c, ANY)]
        if not d:
            rules += ['%s[0]%s%s = ""' % (x, ANY, y) for x, y in (('', '月'), ('月', '日'), ('月', '號'), ('月', '号'))]
        return rules + super().years(d)

    # -- money

    def left_of_end(self, sign, first):
        """What may stand between a currency's sign and an amount's last digit,
        with the range's first amount (100-200)."""
        lefts = [sign] if first else [x + ANY if x.endswith('{*}') and ',' not in x else x[:-3] + ANY * 2 for x in self.whole(sign)]
        return lefts + [sign + '{*}' + s + ('' if first else '{*}' + ANY) for s in '-~' if sign == self.DOLLAR]

    def amount_ends(self, d, first):
        c, rules = str(d), []
        name = '' if not d and not first else self.DIGITS[d]
        counted = self.counted(d) if first else name
        for sign, currency in self.MONEY:
            lefts = self.left_of_end(sign, first)
            rules += ['%s[%s]%s = "%s"' % (lefts[0], c, x, name) for x in self.LARGE_FIRST]
            for left in lefts:
                if sign == self.DOLLAR:
                    rules += ['%s[%s]%s%s = "%s"' % (left, c, s, ANY, name) for s in '-~']
                if sign == self.DOLLAR:
                    if first and not d:
                        rules += ['%s[0].00 = "零蚊"' % left, '%s[0].%s = ""' % (left, ANY)]
                    rules.append('%s[%s].%s = "%s"' % (left, c, ANY, counted))
                else:
                    rules.append('%s[%s].%s = "%s"' % (left, c, ANY, name))
                rules.append('%s[%s] = "%s%s"' % (left, c, counted, currency))
        return rules

    def decimals(self, d):
        c, name, rules = str(d), self.DIGITS[d], []
        for sign, currency in self.MONEY:
            if sign == self.DOLLAR:  # 毫 for ten cents, 仙 for one
                cents = self.counted(d)
                if d:
                    rules += ['$0.[%s]0 = "%s毫子"' % (c, cents), '$0.[%s]%s = "%s毫"' % (c, ANY, cents), '$0.[%s] = "%s毫子"' % (c, cents),
                              '$0.0[%s] = "%s仙"' % (c, cents)]
                else:
                    rules.append('$0.[0] = ""')
            lefts = self.whole(sign)
            rules += ['%s.{*}[%s]{*}%s = "%s"' % (lefts[0], c, x, name) for x in self.LARGE_FIRST]
            for left in lefts:
                if sign != self.DOLLAR:
                    rules += ['%s.{*}[%s]%s = "%s"' % (left, c, ANY, name), '%s.{*}[%s] = "%s%s"' % (left, c, name, currency)]
                    continue
                rules += ['%s.[%s]%s = "%s"' % (left, c, ANY * 2, name), '%s.%s[%s]%s = "%s"' % (left, ANY, c, ANY, name),
                          '%s.%s[%s]%s = "%s"' % (left, ANY * 2, c, ANY, name), '%s.%s[%s] = "%s蚊"' % (left, ANY * 2, c, name),
                          '%s.%s[%s] = "%s蚊"' % (left, ANY * 3, c, name)]
                if not d:
                    rules.append('%s.[00] = ""' % left)
                rules += ['%s.[%s]%s = "%s"' % (left, c, ANY, self.counted(d) + '毫' if d else '零'),
                          '%s.%s[%s] = "%s"' % (left, ANY, c, name if d else ''),
                          '%s.[%s] = "%s"' % (left, c, self.counted(d) + '毫' if d else '')]
        rules.append('%s.{*}[%s] = "%s"' % (ANY, c, name))
        return rules

    # -- what is said before a number

    def percentages(self, d):
        """百分之 before a percentage's first digit, 攝氏 before a temperature's: once
        for the two of a range, and not where a minus has said it."""
        rules = []
        for n in range(5, -1, -1):
            for sign, before in self.BEFORE:
                name = self.said(d, n, True) if d else '零'
                speed, sign = before.startswith('每'), esc(sign)
                if speed and n > 2:
                    continue
                for x in ('', '.{*}', '\\s'):
                    said = self.counted(d) if not n and x != '.{*}' and before not in ('百分之', '千分之') else name
                    if n < 3 and not speed:
                        rules += ['%s[%d]%s%s%s = "%s"' % (s, d, ANY * n, x, sign, said) for s in '-~–至']
                    rules.append('[%d]%s%s%s = "%s%s"' % (d, ANY * n, x, sign, before, said))
                    if n < 3 and x != '\\s' and not speed:
                        rules += ['[%d]%s%s%s%s{*}%s%s = "%s%s"' % (d, ANY * n, x, s, ANY, y, sign, before, said)
                                  for s in '-~–至' for y in ('', '.{*}')]
        return rules

    # -- telephone numbers

    def by_digit(self, d):
        """2345 6789 and 2345-6789, a number after 電話 and its like, +852, 999."""
        c, name, rules = str(d), self.DIGITS[d], []
        for g in ('\\s', '-'):
            for f in self.FIRSTS:
                rules += ['%s[%s]%s%s%s = "%s"' % ((f + ANY * (k - 1)) if k else '', c, ANY * (3 - k), g, ANY * 4, name)
                          for k in range(4) if k or c == f]
                rules += ['%s%s%s%s[%s]%s = "%s"' % (f, ANY * 3, g, ANY * k, c, ANY * (3 - k), name) for k in range(4)]
            rules += ['+%s[%s]%s%s%s = "%s"' % (ANY * k, c, ANY * (size - 1 - k), g, ANY, name) for size in (1, 2, 3) for k in range(size)]
        for w in self.CALLED:
            for g in ('', ':', '\\s', ':\\s'):  # three digits or more
                rules += ['%s%s%s[%s]%s = "%s"' % (w, g, left, c, right, name)
                          for left, right in (('', ANY * 2), (ANY, ANY), ('{*}' + ANY * 2, ''))]
        if d == 9:
            rules += ['%s%s[9]%s = "九"' % (w, '9' * k, '9' * (2 - k)) for w in ('打', '報', '报') for k in range(3)]
        return rules

    def eight(self, d, n):
        """A digit of a number of eight without commas, with n after it: one by one,
        but in a longer number, an amount, or one that ends in four zeros."""
        c, name, k, rules = str(d), self.DIGITS[d], 7 - n, []
        if not k:
            if c in self.FIRSTS:
                rules += ['%s[%s]%s = "%s"' % (x, c, ANY * 7, self.said(d, 7, False)) for x in (ANY, ANY + ',', '$')]
                rules += ['[%s]%s0000 = "%s"' % (c, ANY * 3, self.said(d, 7, True)), '[%s]%s = "%s"' % (c, ANY * 7, name)]
            return rules
        later = [r[len(ANY):] for r in self.later_rules(d, n) if r.startswith(ANY + '[')]
        if not d and n == 4:
            later = ['[0]%s = "萬"' % (ANY * 4)]
        for f in self.FIRSTS:
            before = f + ANY * (k - 1)
            rules += [x + before + r for x in (ANY, ANY + ',', '$') for r in later]
            if n >= 4:
                if d or n == 4:
                    rules.append('%s[%s]%s0000 = "%s"' % (before, c, ANY * (n - 4), self.said(d, n, False) if d else '萬'))
                else:
                    rules += ['%s[0]%s%s0000 = "零"' % (before, NOT0, ANY * (n - 5)), '%s[0]%s0000 = ""' % (before, ANY * (n - 4))]
            elif not d:
                rules.append('%s%s%s[0]%s = ""' % (f, ANY * 3, '0' * (k - 4), '0' * n))
            rules.append('%s[%s]%s = "%s"' % (before, c, ANY * n, name))
        return rules

    def digit_group(self, d):
        c, rules = str(d), []
        for x in ('ST', 'ND', 'RD', 'TH'):  # English's ordinals, 1st to 99th, left to its rules; 121st is 第一百二十一
            rules += [ANY * (not n) + r.replace(' = ', x + '{ } = ') for n in (3, 2, 1, 0) for r in self.later_rules(d, n) if ',' not in r]
            rules += ['[%s]%s%s{ } = "第%s"' % (c, ANY * n, x, self.said(d, n, True)) for n in (3, 2) if d]
            rules += ['{ }[%s]%s%s{ } = "%s"' % (c, ANY, x, c), '[%s]%s%s{ } = " %s"' % (c, ANY, x, c), '%s[%s]%s{ } = "%s"' % (ANY, c, x, c),
                      '{ }[%s]%s{ } = "%s"' % (c, x, c), '[%s]%s{ } = " %s"' % (c, x, c)]
        rules += self.first_dates[c] + self.clock(d) + self.days(c) + self.years(d) + self.decimals(d)
        if d:
            rules += self.fractions(d)
        rules += self.by_name(d) + self.by_digit(d)
        for n in range(MOST, 10, -1):
            rules += self.later_rules(d, n)
        for n in range(MOST, 10, -1):
            rules += self.first_rules(d, n)
        rules += ['\\s0%s[%s] = "%s"' % (ANY * k, c, self.DIGITS[d]) for k in range(11)]  # 007
        rules += self.hyphenated(d)
        for n in range(10, 0, -1):
            rules += self.telephone(d, n)
            if n < 8:
                rules += self.eight(d, n)
            rules += self.later_rules(d, n)
            if n > 7:
                rules += self.first_rules(d, n)
        rules += self.telephone(d, 0) + self.eight(d, 0) + self.amount_ends(d, False) + self.later_rules(d, 0) + self.percentages(d)
        for n in range(7, 0, -1):
            rules += self.first_rules(d, n)
        if d == 2:  # by itself: after the rules of 20, 200 and the rest, or 第20個 is 第二個
            rules += ['%s[2] = "二"' % x for x in self.ORDINAL + ['初']]
            rules += ['%s[2]%s = "二"' % (x, y) for x, y in (('月', '日'), ('月', '至'), ('月', '-'), ('月', '~'))]
            rules += ['[2]%s = "二"' % x for x in self.NOT_COUNTED]
            measures = sorted(self.MEASURES, key=len, reverse=True)
            rules += ['[2]%s%s = "兩"' % (gap, x) for x in measures for gap in ('', '\\s')]
            rules += ['[2]%s%s%s = "兩"' % (s, ANY, x) for x in measures for s in '-~至']
            rules += ['[2]%s%s%s = "兩"' % (gap, esc(u.upper()), '{ }' if u[-1].isascii() else '') for u, _ in self.UNITS for gap in ('', '\\s')]
        return rules + self.amount_ends(d, True) + self.first_rules(d, 0)

    def groups(self):
        """STAN's groups: by the target's first character, its rules in order."""
        self.first_dates = self.day_first()
        out = collections.defaultdict(list)
        for d in range(10):
            out[str(d)] = self.digit_group(d)
        for sep in '-/.':
            months = [(text, m) for m in range(1, 13) for text in dict.fromkeys(['%02d' % m, str(m)])]
            out[sep] += ['%s[%s%s%s]%s = "年%s月"' % (ANY * 4, sep, text, sep, ANY, self.in_hundred(m))
                         for text, m in sorted(months, key=lambda x: -len(x[0]))] + self.first_dates[sep]
        # times, 10:30:15; and 3:2, 三比二
        minute = '%s:%s' % (ANY, ANY * 2)
        out[':'] += ['%s[:%02d] = "分%s秒"' % (minute, n, self.two(n) if n else '零') for n in range(60)]
        out[':'] += ['%s[:%02d]:%s = "點%s"' % (ANY, n, ANY * 2, self.two(n) if n else '零') for n in range(60)]
        out[':'] += ['%s[:%02d] = "點%s"' % (ANY, n, self.two(n) + '分' if n else '') for n in range(60)]
        out[':'].append('%s[:]%s = "比"' % (ANY, ANY))
        for mark in ('AM', 'PM', 'A.M.', 'P.M.'):
            for gap in ('', '\\s'):
                out[mark[0]] += ['%s%s[%s]{ } = "%s"' % (x, gap, mark, said) for x, said in ((':' + ANY * 2, ''), (ANY, '點'))]
            out[' '].append('%s[\\s]%s{ } = ""' % (ANY, mark))
        # money
        for sign, currency in self.MONEY:
            lefts = self.whole(sign)
            if sign == self.DOLLAR:
                out['.'] += ['%s[.]{*}%s = "點"' % (left, x) for left in lefts for x in self.LARGE]
                out['.'] += ['$0[.]%s = ""' % ANY] + ['%s[.]%s = "點"' % (left, ANY * 3) for left in lefts]
            out['.'] += ['%s[.]%s = "%s"' % (left, ANY, '蚊' if sign == self.DOLLAR else '點') for left in lefts]
            for x in self.LARGE:
                out[x[0]] += ['%s[%s] = "%s%s"' % (left, x, x.translate(HAN), currency) for w in lefts for left in (w, w + '.{*}')]
            out[sign[0]] += ['[%s]%s = ""' % (sign, ANY), '[%s]\\s%s = ""' % (sign, ANY), '%s[%s] = "%s"' % (ANY, sign, currency)]
        out['.'].append('%s[.]%s = "點"' % (ANY, ANY))
        out[','].append('%s[,]%s = ""' % (ANY, ANY * 3))
        for sign in '%‰':
            out[sign] += ['%s[%s] = ""' % (left, sign) for left in (ANY, ANY + '\\s')]
        # a line: less, from one to another, nothing in a telephone number, or a minus
        ends = [ANY, '%', '℃', '年', '月', '日', '號', '点', '點', 'M', '元', '蚊']
        for a in ('19', '20'):
            out['-'] += ['%s%s[-]%s%s = "至"' % (a, ANY * 2, b, ANY * 2) for b in ('19', '20')]
        out['-'] += ['%s[-]{*}\\= = "減"' % ANY, '%s[-]%s = " "' % (ANY * 7, ANY), '%s[-]%s = " "' % (ANY, ANY * 7)]
        out['-'] += ['%s%s[-]%s = " "' % (f, ANY * 3, ANY * 4) for f in self.FIRSTS]
        out['-'] += ['+%s[-]%s = " "' % (ANY * n, ANY) for n in (1, 2, 3)]
        for middle in (3, 4):
            out['-'] += ['%s[-]%s-%s = " "' % (ANY * 3, ANY * middle, ANY * 4), '%s-%s[-]%s = " "' % (ANY * 3, ANY * middle, ANY * 4)]
        for sign in '-~～–—':
            out[sign] += ['%s\\s[%s]\\s%s = "減"' % (ANY, sign, ANY + '{*}\\s\\=')] if sign in '-–' else []
            out[sign] += ['%s%s[%s]%s%s = "至"' % (x, gap, sign, gap, ANY) for x in ends for gap in ('', '\\s')]
        out['-'] += ['{!}[-]%s = " "' % ANY, '{#}[-]%s = " "' % ANY]
        out['−'] += ['%s%s[−]%s%s = "減"' % (ANY, gap, gap, ANY) for gap in ('', '\\s')]
        for minus in '-−':
            for sign, before in self.BEFORE:
                out[minus] += ['[%s]%s{*}%s%s = "%s"' % (minus, ANY, x, esc(sign), '負' + before if '分之' in before else before + '負')
                               for x in ('', '.{*}')]
            out[minus].append('[%s]%s = "負"' % (minus, ANY))
        for sign, name in self.BETWEEN:
            out[sign] += ['%s%s[%s]%s%s = "%s"' % (ANY, a, esc(sign), b, ANY, name) for a in ('', '\\s') for b in ('', '\\s')]
        out['±'].append('[±]%s = "加減"' % ANY)
        out['/'] += ['%s%s[/]%s年度 = "至"' % (a, ANY * 2, ANY * 2) for a in ('19', '20')]
        for x in ('ST', 'ND', 'RD', 'TH'):
            out[x[0]].append('%s[%s]{ } = ""' % (ANY * 3, x))
        out['+'] += ['[+]%s%s%s = ""' % (ANY * n, g, ANY) for n in (1, 2, 3) for g in ('\\s', '-')] + ['[+]%s = "加"' % ANY]
        out['/'] += ['%s[/F]{ } = "樓"' % ANY] + ['[/]%s = "每"' % x for x in self.EACH]
        out['G'].append('{ }[G/F]{ } = "地下"')
        out['/'] += ['[/%s]{ } = "每%s"' % (esc(u.upper()), name) for u, name in self.UNITS if u[-1].isascii() and name[-1] not in '度元幣']
        out['#'].append('[\\#]%s = "第"' % ANY)
        for unit, _ in self.UNITS:
            text, name = unit.upper(), dict(self.UNITS)[unit]
            for gap in ('', '\\s'):
                if text[-1].isascii():  # not a word's first letters
                    out[text[0]] += ['%s%s[%s]%s = "%s"' % (ANY, gap, esc(text), x, esc(text)) for x in ('{!}', '{#}')]
                out[text[0]].append('%s%s[%s] = "%s"' % (ANY, gap, esc(text), name))
        for sign, name in (('½', '二分之一'), ('¼', '四分之一'), ('¾', '四分之三')):
            out[sign] += ['%s[%s] = "又%s"' % (ANY, sign, name), '[%s] = "%s"' % (sign, name)]
        out['G'][:0] = ['%s[G] = "G"' % x for x in sorted(self.NOT_GRAMS, key=len, reverse=True)]
        return {c: [self.traditional(r) for r in dict.fromkeys(rules)] for c, rules in out.items() if rules}

    @staticmethod
    def traditional(rule):
        """A rule with what it says in traditional characters."""
        left, said = rule.rsplit(' = "', 1)
        return left + ' = "' + said.translate(HAN)
