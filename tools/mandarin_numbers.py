"""Mandarin's numbers, dates, times, money, units and signs, for
tools/mandarin.py (docs/mandarin.md): the rules of languages/00086/stan.rules,
which write them in characters for sttp.rules to read by words, and the names
of the signs.

The sources are Unicode's CLDR (https://cldr.unicode.org), for Chinese:

- the numbers: its spell-out rules (common/rbnf/zh.xml), spellout-cardinal-
  alternate2, which has 两 for 2 before 百, 千, 万 and 亿: 十 alone at a
  number's start (十二) and 一十 inside (一百一十), 零 once for the zeros
  between two digits but not after 万 where a 千 follows; a year digit by digit
  (spellout-numbering-year); 负 for a minus, 点 and the digits one by one;
- the date, year, month, day: its long pattern, y年M月d日;
- the units, the currencies and the signs: its names (common/main/zh.xml,
  common/annotations/zh.xml), but for the punctuation marks, which have the
  names of the national standard, GB/T 15834 (句号, 书名号, 顿号).

两 before a measure word is Shih and Sproat's (1996, pp. 57-58). A telephone
number's 1 is 幺, as CC-CEDICT reads 110 and 119.
"""

import collections

ANY, NOT0 = '{?}', '{$}'
MOST = 15            # digits after a number's first: up to 9999 times 万亿
# the same signs at full width, and what they are read as
FULL = {chr(c + 0xFEE0): chr(c) for c in range(0x21, 0x7F)}
# (the brackets as 〔〕, of their own: a pause, where English's ) is a full stop)
FULL.update({'￥': '¥', '￡': '£', '\u3000': ' ', '（': '〔', '）': '〕'})


def esc(text):
    return ''.join('\\' + c if c in '[]{}=\\"#' else '\\s' if c == ' ' else c for c in text)


def tail(n, commas=False):
    """The n digits after a target, with a comma before every three."""
    return ''.join((',' if commas and k % 3 == 0 else '') + ANY for k in range(n, 0, -1))


def tails(n):
    return [tail(n)] + ([tail(n, True)] if n >= 3 else [])


def next_not0(n, commas):
    """The same, its first digit not 0."""
    t = tail(n, commas)
    i = t.index(ANY)
    return t[:i] + NOT0 + t[i + len(ANY):]


class Numbers:
    """Mandarin's; Cantonese's (cantonese_numbers.py) are made from them."""

    FULL, esc = FULL, staticmethod(esc)

    # 壹 is the 1 whose tone nothing changes: in a date, after 十 or a point; 一 is
    # the one that counts (一个, 一百), whose tone the next syllable says
    DIGITS = '零壹二三四五六七八九'
    ONE = '幺'  # in a telephone number

    YEARS_AGO = '前来间'  # after 年, a number of years

    # 2 before these is 两 (measure words, and the units counted with them)
    MEASURES = ['个', '個', '位', '本', '张', '張', '把', '条', '條', '件', '只', '隻', '次', '天', '年', '周', '週', '星期', '小时',
                '小時', '分钟', '分鐘', '秒', '点', '點', '种', '種', '家', '台', '臺', '辆', '輛', '杯', '瓶', '碗', '块', '塊',
                '片', '双', '雙', '对', '對', '套', '倍', '人', '名', '斤', '公斤', '千克', '公里', '米', '岁', '歲', '句', '篇',
                '首', '部', '座', '所', '间', '間', '棵', '朵', '头', '頭', '匹', '份', '组', '組', '项', '項', '元', '美元', '欧元',
                '英镑', '百', '千', '万', '萬', '亿', '億']
    # ... but not here
    NOT_COUNTED = ['年级', '年級', '年代', '点钟方向', '百分', '元旦']

    # ... nor after these: the second, not two
    ORDINAL = ['第', '第\\s', '\\#']

    # a 1 before these names one and does not count it
    NAMED = ['月', '号', '號', '日', '楼', '樓', '层', '層', '级', '級', '班', '等', '路', '年级', '年級', '线', '線', '区', '區']

    # signs before a number, what is said after it
    MONEY = [('¥', '元'), ('$', '美元'), ('€', '欧元'), ('£', '英镑'), ('₩', '韩元'), ('₹', '印度卢比'), ('₽', '卢布'),
             ('฿', '泰铢'), ('₫', '越南盾')]
    YUAN = '¥'
    LARGE = ['万亿', '百万', '千万', '亿', '億', '万', '萬']

    # after a number, the longest first
    UNITS = [
        ('km/h', '公里每小时'), ('m/s', '米每秒'), ('km²', '平方公里'), ('cm²', '平方厘米'), ('m²', '平方米'), ('m³', '立方米'),
        ('kWh', '千瓦时'), ('kHz', '千赫'), ('MHz', '兆赫'), ('GHz', '吉赫'), ('Hz', '赫兹'), ('kW', '千瓦'), ('mAh', '毫安时'),
        ('km', '公里'), ('cm', '厘米'), ('mm', '毫米'), ('kg', '千克'), ('mg', '毫克'), ('ml', '毫升'), ('°C', '摄氏度'),
        ('°F', '华氏度'), ('m', '米'), ('g', '克'), ('L', '升'),
        ('℃', '摄氏度'), ('℉', '华氏度'), ('°', '度'), ('㎡', '平方米'), ('㎥', '立方米'), ('㎞', '公里'), ('㎝', '厘米'), ('㎜', '毫米'),
        ('㎏', '千克'), ('㎎', '毫克'),
    ]
    # networks and memory, not grams
    NOT_GRAMS = ['2', '3', '4', '5', '6', '8', '16', '32', '64', '128', '256', '512']
    RANGE = '~～–—'                              # between two numbers: to
    BETWEEN = [('+', '加'), ('×', '乘'), ('÷', '除以'), ('=', '等于'), ('±', '正负'), ('≈', '约等于'), ('≠', '不等于'),
               ('<', '小于'), ('>', '大于'), ('≤', '小于等于'), ('≥', '大于等于')]
    EACH = ['小时', '小時', '分钟', '分鐘', '秒', '天', '日', '周', '月', '年', '人', '次', '个', '斤', '公斤', '千克', '平方米', '米']

    # The signs' names, for a sign alone (typed, or read by character)
    NAMES = {
        '!': '感叹号', '"': '引号', '#': '井号', '$': '美元符号', '%': '百分号', '&': '与号', "'": '单引号', '(': '左括号', ')': '右括号',
        '*': '星号', '+': '加号', ',': '逗号', '-': '连字符', '.': '句点', '/': '斜杠', ':': '冒号', ';': '分号', '<': '小于号',
        '=': '等号', '>': '大于号', '?': '问号', '@': '艾特', '[': '左方括号', '\\': '反斜杠', ']': '右方括号', '^': '脱字符',
        '_': '下划线', '`': '反引号', '{': '左花括号', '|': '竖线', '}': '右花括号', '~': '波浪号', '£': '英镑符号', '§': '章节符号',
        '©': '版权符号', '®': '注册商标', '°': '度', '±': '正负号', '¶': '段落标记', '、': '顿号', '。': '句号',
        '〔': '左括号', '〕': '右括号', '“': '左双引号', '”': '右双引号', '《': '左书名号', '》': '右书名号', '〈': '左单书名号',
        '〉': '右单书名号', '【': '左方头括号', '】': '右方头括号', '「': '左直角引号', '」': '右直角引号', '『': '左双直角引号',
        '』': '右双直角引号', '…': '省略号', '—': '破折号', '–': '连接号', '·': '间隔号', '×': '乘号', '÷': '除号', '≈': '约等于',
        '≠': '不等于', '≤': '小于等于', '≥': '大于等于', '℃': '摄氏度', '℉': '华氏度', '¥': '元符号', '€': '欧元符号', '₩': '韩元',
        '₹': '印度卢比', '₽': '卢布', '฿': '泰铢', '₫': '越南盾', '‰': '千分号', '™': '商标', '•': '项目符号', '→': '向右的箭头', '←': '向左的箭头',
        '㎡': '平方米', '㎥': '立方米', '㎞': '公里', '㎝': '厘米', '㎜': '毫米', '㎏': '千克', '㎎': '毫克',
    }
    # In a text: these are read by name, these are a comma's pause, the others are not said
    READ = '≈≠≤≥℃℉£₩₹₽฿₫€¥§©®™→←㎡㎥㎞㎝㎜㎏㎎'
    PAUSES = '…—〔〕'

    def place(self, n):
        """What a digit other than 0 with n after it says after its name."""
        return ('', '十', '百', '千')[n % 4] + ({4: '万', 8: '亿', 12: '万'}.get(n, ''))

    def said(self, d, n, first):
        """What a digit other than 0 says with n digits after it."""
        if d == 1 and n % 4 == 1 and first:
            return self.place(n)
        if d == 2 and n and (n % 4 in (2, 3) or n % 4 == 0 and first):
            return '两' + self.place(n)
        if d == 1 and (n % 4 in (2, 3) or n % 4 == 0 and first):
            return '一' + self.place(n)
        return self.DIGITS[d] + self.place(n)

    def later_rules(self, d, n):
        """A digit's rules with n after it and others before it."""
        out = []
        for commas in ((False, True) if n >= 3 else (False,)):
            right = tail(n, commas)
            befores = (ANY, ANY + ',')
            if d:
                out += ['%s[%d]%s = "%s"' % (b, d, right, self.said(d, n, False)) for b in befores]
            elif n in (8, 12):  # 亿, 万 at their places, whatever is there
                out += ['%s[0]%s = "%s"' % (b, right, self.place(n)) for b in befores]
            else:
                if n == 4:  # 万, when one of the three before it is not 0
                    for left in (NOT0, NOT0 + ANY, NOT0 + ANY * 2, NOT0 + ',' + ANY, NOT0 + ANY + ',' + ANY):
                        out.append('%s[0]%s = "万"' % (left, right))
                if n:  # 零 before a digit that is not
                    out += ['%s[0]%s = "零"' % (b, next_not0(n, commas)) for b in befores]
                out += ['%s[0]%s = ""' % (b, right) for b in befores]
        return out

    def first_rules(self, d, n):
        """The same for a number's first digit (after later_rules)."""
        return ['[%d]%s = "%s"' % (d, t, self.said(d, n, True) if d else '零') for t in tails(n)]

    def in_hundred(self, n):
        """1 to 100 as it is said alone."""
        if n == 100:
            return '百'
        return self.DIGITS[n // 10] * (n >= 20) + '十' * (n >= 10) + (self.DIGITS[n % 10] if n % 10 else '')

    def years(self, d):
        """A year from 1001 to 2999, digit by digit, but for 2500年前."""
        c, name, rules = str(d), self.DIGITS[d], []
        ends = ['年'] + [x + ANY * 4 + '年' for x in '-—–~至到']
        for x in self.YEARS_AGO:
            if d in (1, 2):
                rules.append('[%s]%s00年%s = "%s"' % (c, ANY, x, self.said(d, 3, True)))
            rules += ['%s[%s]00年%s = "%s"' % (f, c, x, self.said(d, 2, False) if d else '') for f in '12']
            if not d:
                rules += ['%s%s[00]年%s = ""' % (f, ANY, x) for f in '12']
        if d in (1, 2):
            rules.append('[%s]000年 = "%s"' % (c, self.said(d, 3, True)))
            rules += ['[%s]%s%s = "%s"' % (c, ANY * 3, y, name) for y in ends]
        for f in '12':
            if not d:
                rules.append('%s[000]年 = ""' % f)
            for k in range(1, 4):
                rules += ['%s%s[%s]%s%s = "%s"' % (f, ANY * (k - 1), c, ANY * (3 - k), y, name) for y in ends]
        # a date's: 2026-12-19, 2026/12/19, 2026.12.19
        for sep in '-/.':
            for month in (ANY, ANY * 2):
                rules += ['%s[%s]%s%s%s%s%s = "%s"' % (ANY * k, c, ANY * (3 - k), sep, month, sep, ANY, name) for k in range(4)]
        return rules

    def days(self, c):
        """A date's day, and an hour's 0 or 2, by their first digit."""
        rules = []
        for day in range(31, 0, -1):
            for text in dict.fromkeys([str(day), '%02d' % day]):
                if text[0] == c:
                    rules += [(len(text), '%s%s%s%s[%s] = "%s日"' % (ANY * 4, sep, month, sep, text, self.in_hundred(day)))
                              for sep in '-/.' for month in (ANY, ANY * 2)]
        rules = [r for _, r in sorted(rules, key=lambda x: -x[0])]
        if c == '0':
            rules += ['[00]:%s = "零"' % (ANY * 2), '[02]:%s = "两"' % (ANY * 2), '[0]%s:%s = ""' % (ANY, ANY * 2)]
        if c == '2':
            rules += ['%s[2]:%s = "二"' % (ANY, ANY * 2), '[2]:%s = "两"' % (ANY * 2)]
        return rules

    def telephone(self, d, n):
        """A digit of a mobile number, eleven digits from 13 to 19, with n after it
        (after the rules for more after it)."""
        c, name, k = str(d), self.ONE if d == 1 else self.DIGITS[d], 10 - n
        if k == 0:
            return ['%s[1]%d%s = "%s"' % (ANY, s, ANY * 9, self.said(1, 10, False)) for s in range(3, 10)] + \
                ['[1]%d%s = "%s"' % (s, ANY * 9, name) for s in range(3, 10)] if d == 1 else []
        # in a longer number, as there
        local = ['%s-%s[%s]%s = "%s"' % (ANY, ANY * (size - 1 - n), c, ANY * n, name) for size in (8, 7) if size > n]
        rules = ['%s1%s%s' % (ANY, ANY * (k - 1), r[len(ANY):]) for r in self.later_rules(d, n) if r.startswith(ANY + '[')]
        if not d and n == 4:
            rules = ['%s1%s%s[0]%s = "万"' % (ANY, ANY * 2, three, ANY * 4)
                     for three in (NOT0 + ANY * 2, ANY + NOT0 + ANY, ANY * 2 + NOT0)] + rules
        rules = local + rules  # the seven or eight after an area code
        if k == 1:
            return rules + (['1[%s]%s = "%s"' % (c, ANY * 9, name)] if d >= 3 else [])
        return rules + ['1%d%s[%s]%s = "%s"' % (s, ANY * (k - 2), c, ANY * n, name) for s in range(3, 10)]

    def hyphenated(self, d):
        """A telephone number in three parts: 400-820-8820, 138-1234-5678."""
        c, name, rules = str(d), self.ONE if d == 1 else self.DIGITS[d], []
        for middle in (3, 4):
            rest = '-' + ANY * middle + '-' + ANY * 4
            rules += ['%s[%s]%s%s = "%s"' % (ANY * k, c, ANY * (2 - k), rest, name) for k in range(3)]
            rules += ['%s-%s[%s]%s-%s = "%s"' % (ANY * 3, ANY * k, c, ANY * (middle - 1 - k), ANY * 4, name) for k in range(middle)]
            rules += ['%s-%s-%s[%s]%s = "%s"' % (ANY * 3, ANY * middle, ANY * k, c, ANY * (3 - k), name) for k in range(4)]
        return rules

    def by_name(self, d):
        """The digits of a number too long to count, and of three or more after a letter (A380)."""
        c, name = str(d), self.DIGITS[d]
        rules = ['[%s]%s = "%s"' % (c, ANY * (MOST + 1), name)]
        rules += ['%s[%s]%s = "%s"' % (ANY * (MOST + 1 - n), c, ANY * n, name) for n in range(MOST, -1, -1)]
        for k in range(6):
            for n in range(5, -1, -1):
                if k + 1 + n >= 3:
                    rules += ['%s%s[%s]%s = "%s"' % (x, ANY * k, c, ANY * n, name) for x in ('{!}', '{#}')]
        return rules

    def fractions(self, d):
        """3/4, 四分之三; not a part of a longer number's or a date's."""
        c, name = str(d), self.DIGITS[d]
        rules = ['%s[%s]/%s = "%s"' % (ANY, c, ANY, name), '/[%s]/%s = "%s"' % (c, ANY, name),
                 '[%s]/%s = "%s"' % (c, ANY * 3, name)] + ['[%s]/%s/ = "%s"' % (c, x, name) for x in (ANY, ANY * 2)]
        below = sorted(range(2, 100), key=lambda b: (-len(str(b)), b))
        return rules + ['[%s/%d] = "%s分之%s"' % (c, b, self.in_hundred(b), name) for b in below]

    def whole(self, sign):
        """What may stand between a currency's sign and a digit of its number."""
        return [sign + '{*}'] + [sign + '{*}' + (',' + ANY * 3) * k + ',{*}' for k in range(3)]

    def decimals(self, d):
        """After a point: the digits' names; an amount's, with its currency after
        the last; and 元, 角 and 分."""
        c, name, rules = str(d), self.DIGITS[d], []
        for y in self.YUAN:
            for left in self.whole(y):
                rules += ['%s.{*}[%s]{*}%s = "%s"' % (left, c, x, name) for x in self.LARGE]
                if not d:
                    rules.append('%s.[00] = ""' % left)
                rules += ['%s.[%s]%s = "%s"' % (left, c, ANY, name + '角' if d else '零'),
                          '%s.%s[%s] = "%s"' % (left, ANY, c, name + '分' if d else ''),
                          '%s.[%s] = "%s"' % (left, c, name + '角' if d else '')]
        for sign, currency in self.MONEY:
            if sign not in self.YUAN:
                for left in self.whole(sign):
                    rules += ['%s.{*}[%s]%s = "%s"' % (left, c, x, name) for x in [ANY] + self.LARGE]
                    rules.append('%s.{*}[%s] = "%s%s"' % (left, c, name, currency))
        rules.append('%s.{*}[%s] = "%s"' % (ANY, c, name))
        return rules

    def amount_ends(self, d, first):
        """The last digit of a whole amount, with its currency after it."""
        c, rules = str(d), []
        name = ('' if not d and not first else '两' if d == 2 and first else self.DIGITS[d])
        for sign, currency in self.MONEY:
            for left in [sign] if first else [x + ANY if x.endswith('{*}') and ',' not in x else x[:-3] + ANY * 2 for x in self.whole(sign)]:
                if not (first and not d and sign in self.YUAN):
                    rules += ['%s[%s]%s = "%s"' % (left, c, x, name if d or first else '') for x in self.LARGE + ['.' + ANY]]
                rules.append('%s[%s] = "%s%s"' % (left, c, name, currency))
        if first and not d:  # ¥0.50 is 五角
            rules = ['%s[0].%s = ""' % (y, ANY) for y in self.YUAN] + rules
        return rules

    def percentages(self, d):
        """百分之 before a percentage's first digit."""
        rules = []
        for n in range(5, -1, -1):
            for sign, parts in (('%', '百分之'), ('‰', '千分之')):
                rules += ['[%d]%s%s%s = "%s%s"' % (d, ANY * n, x, sign, parts, self.said(d, n, True) if d else '零')
                          for x in ('', '.{*}', '\\s')]
        return rules

    def digit_group(self, d):
        """All of a digit's rules, in their order."""
        c = str(d)
        rules = ['[%s]%s%s{ } = "%s"' % (c, ANY * n, x, c) for n in range(3, -1, -1) for x in ('ST', 'ND', 'RD', 'TH')]  # 21st
        rules += self.days(c) + self.years(d) + self.decimals(d)
        if d:
            rules += self.fractions(d)
        rules += self.by_name(d)
        for n in range(MOST, 10, -1):
            rules += self.later_rules(d, n)
        for n in range(MOST, 10, -1):
            rules += self.first_rules(d, n)
        # after a 0 that starts a number: 007, an area code (not 1,005's, after a comma)
        if d == 1:
            rules += ['\\s0%s[1]%s-%s = "幺"' % (ANY * k, ANY * (size - 2 - k), ANY) for size in (3, 4) for k in range(size - 1)]
        rules += ['\\s0%s[%s] = "%s"' % (ANY * k, c, self.DIGITS[d]) for k in range(11)]
        rules += self.hyphenated(d)
        for n in range(10, 0, -1):
            rules += self.telephone(d, n) + self.later_rules(d, n)
        rules += self.telephone(d, 0) + self.amount_ends(d, False) + self.later_rules(d, 0) + self.percentages(d)
        if d == 1:
            rules += ['[1]%s = "壹"' % x for x in self.NAMED]
        for n in range(10, 0, -1):
            rules += self.first_rules(d, n)
        if d == 2:  # by itself: after the rules of 20, 200 and the rest, or 第20个 is 第二个
            rules += ['%s[2] = "二"' % x for x in self.ORDINAL]
            rules += ['[2]%s = "二"' % x for x in self.NOT_COUNTED]
            rules += ['[2]%s%s = "两"' % (gap, x) for x in sorted(self.MEASURES, key=len, reverse=True) for gap in ('', '\\s')]
        rules += self.amount_ends(d, True)
        if d == 1:  # alone, as in 1 2 3, it is a name too, but for 1 个
            rules += ['[1]\\s%s = "一"' % x for x in sorted(self.MEASURES, key=len, reverse=True)] + ['[1]{ } = "壹"']
        return rules + self.first_rules(d, 0)

    def two(self, n):
        """Minutes and seconds: 05 is 零五."""
        return '零' + self.DIGITS[n] if n < 10 else self.in_hundred(n)

    def groups(self):
        """STAN's groups: by the target's first character, its rules in order."""
        out = collections.defaultdict(list)
        for d in range(10):
            out[str(d)] = self.digit_group(d)
        # the months of 2026-12-19
        for sep in '-/.':
            months = [(text, m) for m in range(1, 13) for text in dict.fromkeys(['%02d' % m, str(m)])]
            out[sep] += ['%s[%s%s%s]%s = "年%s月"' % (ANY * 4, sep, text, sep, ANY, self.in_hundred(m))
                         for text, m in sorted(months, key=lambda x: -len(x[0]))]
        # times, 10:30:15; and 3:2, 三比二
        minute, hour = '%s:%s' % (ANY, ANY * 2), ANY
        out[':'] += ['%s[:%02d] = "分%s秒"' % (minute, n, self.two(n) if n else '零') for n in range(60)]
        out[':'] += ['%s[:%02d]:%s = "点%s"' % (hour, n, ANY * 2, self.two(n) if n else '零') for n in range(60)]
        out[':'] += ['%s[:%02d] = "点%s"' % (hour, n, self.two(n) + '分' if n else '') for n in range(60)]
        out[':'].append('%s[:]%s = "比"' % (ANY, ANY))
        # money
        for y in self.YUAN:
            for left in self.whole(y):
                out['.'] += ['%s[.]{*}%s = "点"' % (left, x) for x in self.LARGE]
            out['.'].append('%s0[.]%s = ""' % (y, ANY))
            out['.'] += ['%s[.]%s = "元"' % (left, ANY) for left in self.whole(y)]
        out['.'].append('%s[.]%s = "点"' % (ANY, ANY))
        for sign, currency in self.MONEY:
            for x in self.LARGE:
                out[x[0]] += ['%s[%s] = "%s%s"' % (left, x, x, currency) for w in self.whole(sign) for left in (w, w + '.{*}')]
            out[sign] += ['[%s]%s = ""' % (sign, ANY), '%s[%s] = "%s"' % (ANY, sign, currency)]
        out[','].append('%s[,]%s = ""' % (ANY, ANY * 3))
        for sign in '%‰':
            out[sign] += ['%s[%s] = ""' % (left, sign) for left in (ANY, ANY + '\\s')]
        # a hyphen: less, nothing (telephone numbers, A-5), from one to another, or a minus
        ends = [ANY, '%', '℃', '年', '月', '日', '点']
        out['-'] += ['%s[-]{*}\\= = "减"' % ANY, '%s[-]%s = " "' % (ANY * 7, ANY), '%s[-]%s = " "' % (ANY, ANY * 7),
                     '{ }0%s[-]%s = " "' % (ANY * 2, ANY), '{ }0%s[-]%s = " "' % (ANY * 3, ANY)]
        for middle in (3, 4):
            out['-'] += ['%s[-]%s-%s = " "' % (ANY * 3, ANY * middle, ANY * 4), '%s-%s[-]%s = " "' % (ANY * 3, ANY * middle, ANY * 4)]
        out['-'] += ['%s[-]%s = "到"' % (x, ANY) for x in ends]
        out['-'] += ['{!}[-]%s = " "' % ANY, '{#}[-]%s = " "' % ANY, '[-]%s = "负"' % ANY]
        for sign in self.RANGE:
            out[sign] += ['%s[%s]%s = "到"' % (x, sign, ANY) for x in ends]
        out['−'] += ['%s[−]%s = "减"' % (ANY, ANY), '[−]%s = "负"' % ANY]
        for sign, name in self.BETWEEN:
            out[sign] += ['%s%s[%s]%s%s = "%s"' % (ANY, a, esc(sign), b, ANY, name) for a in ('', '\\s') for b in ('', '\\s')]
        out['/'] += ['[/]%s = "每"' % x for x in self.EACH]
        out['#'].append('{ }[\\#]%s = "第"' % ANY)
        for unit, name in self.UNITS:
            text = unit.upper()
            for gap in ('', '\\s'):
                if text[-1].isascii():  # not a word's first letters
                    out[text[0]] += ['%s%s[%s]%s = "%s"' % (ANY, gap, text, x, text) for x in ('{!}', '{#}')]
                out[text[0]].append('%s%s[%s] = "%s"' % (ANY, gap, text, name))
        out['G'][:0] = ['%s[G] = "G"' % x for x in sorted(self.NOT_GRAMS, key=len, reverse=True)]
        return out
