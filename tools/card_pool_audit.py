"""Audit the design tables with Python 3.9+. Pass --write to refresh docs/18."""
from collections import defaultdict, Counter
from itertools import combinations
import configparser
from pathlib import Path
import csv
import io
import re
import sys

DOCS = Path(__file__).resolve().parents[1] / 'docs'
TIERS = ('普通', '稀有', '炫彩')
FACTIONS = ('A US EU PA', 'S USR CN LC', 'E EP ES EH', 'F FH FC FL')


def require(ok, context):
    if not ok:
        raise ValueError(context)


deferred_keys = set()


def read_tables():
    global deferred_keys
    deferred_keys = set()
    cards = {}
    for i in range(11, 16):
        path, = DOCS.glob(f'{i}_*.md')
        tier = None
        for line_no, line in enumerate(path.read_text('utf-8-sig').splitlines(), 1):
            header = re.match(r'^#{2,4}\s*(?:\d+(?:\.\d+)*\.?\s*)?(?:(?:大阵营|焚风共用|共用)\s*·\s*)?(普通|稀有|炫彩)', line)
            if header:
                tier = header[1]
            if not re.match(r'^\|\s*`?HX_', line):
                continue
            row = [re.sub(r'[*` ]', '', col) for col in line.strip('|').split('|')]
            key, name, relation, effect = row[:4]
            require(tier and len(row) in (5, 6), (path, line_no))
            require(key not in cards and effect, key)
            cards[key] = (i, line_no, name, relation, effect, tier)
            if 'Deferred=1' in row[4]:
                deferred_keys.add(key)
    require(Counter(v[-1] for v in cards.values()) == dict(zip(TIERS, (196, 189, 215))), 'tier counts')
    return cards


cards = read_tables()
by_name = {v[2]: k for k, v in cards.items()}
require(len(by_name) == len(cards), 'ambiguous card name')
parents, either = {}, {}
dependents = defaultdict(set)
excluded, groups = defaultdict(set), defaultdict(list)
for key, (_, _, name, rel, *_) in cards.items():
    require(rel.startswith(('前置←', '前置（任选）←', '根', '独立')), rel)
    if rel.startswith(('前置←', '前置（任选）←')):
        raw = re.split('[；（]', rel.split('←', 1)[1])[0]
        sources = [by_name[n] for n in raw.split('+') if n]
        require(key not in sources and sources, key)
        if rel.startswith('前置（任选）←'):
            parents[key], either[key] = [], sources
        else:
            parents[key], either[key] = sources, []
    else:
        parents[key], either[key] = [], []
    for group in re.findall(r'互斥组(\w+)', rel):
        groups[group].append(key)
    for conflict in re.findall(r'(?:互斥[：:]|Exclude)([^）]+)', rel):
        other = by_name[conflict.strip()]
        excluded[key].add(other)
        excluded[other].add(key)
for key, (_, _, name, rel, *_) in cards.items():
    for source in parents[key] + either[key]:
        dependents[source].add(key)
for key, (_, _, name, rel, *_) in cards.items():
    if rel.startswith('根'):
        require(bool(dependents[key]), ('root without dependents', key))
    elif rel.startswith('独立'):
        require(not dependents[key], ('independent with dependents', key))
for group, members in groups.items():
    require(len(members) >= 2, group)
    for key in members:
        excluded[key].update(set(members) - {key})


def chain(key, visited=frozenset()):
    require(key not in visited, 'cycle ' + key)
    path = {key}
    for source in parents[key]:
        path.update(chain(source, visited | {key}))
    if either[key]:
        choices = [path | chain(source, visited | {key}) for source in either[key]]
        path = min(choices, key=lambda p: (len(p), sorted(p)))
    for item in path:
        require(not excluded[item] & path, ('exclusive prerequisites', key, item))
    return path


def legal(key, held):
    return (key not in held and not excluded[key] & held
            and held.issuperset(parents[key])
            and (not either[key] or not held.isdisjoint(either[key])))


def index_text():
    stream = io.StringIO()
    writer = csv.writer(stream, lineterminator='\n')
    writer.writerow('卡片ID 卡名 品质 文档号 现稿行号 关系 全部直接前置 任选其一 直接互斥 替换效果来源 最少总张数 含普通 含稀有 含炫彩 直接后继（含任选） 核查提示（关键词）'.split())
    for key, (i, line, name, rel, effect, tier) in cards.items():
        path = chain(key)
        flags = []
        if key in deferred_keys:
            flags.append('待实现')
        if key in licenses:
            flags.append('需建造权限 ' + licenses[key])
        if '焚风池排除' in rel:
            flags.append('排除焚风')
        if tier == '炫彩' and len(path) == 1:
            flags.append('无卡牌前置')
        if any(cards[p][-1] == tier for p in parents[key]):
            flags.append('同品质接续')
        if len(path) >= 4:
            flags.append('合流成本')
        for pattern, label in PATTERNS:
            if re.search(pattern, effect, re.I):
                flags.append(label)
        base = '前置（任选）' if rel.startswith('前置（任选）←') else ('前置' if rel.startswith('前置←') else ('根' if rel.startswith('根') else '独立'))
        writer.writerow([key, name, tier, i, line, base,
                         '/'.join(parents[key]), '/'.join(either[key]),
                         '/'.join(sorted(excluded[key])), '/'.join(parents[key]) if 'Evolve' in rel else '',
                         len(path), *(sum(cards[p][-1] == t for p in path) for t in TIERS),
                         '/'.join(k for k in cards if key in parents[k] + either[k]),
                         '、'.join(flags)])
    return stream.getvalue()


PATTERNS = [('造价|价格|资金|售价|现金|收入|收益|赏金|返还|回收','经济结算'),('装填|攻速|冷却|CD|射速','计时分类'),('死亡|击毁|摧毁|被毁|击落|坠毁|亡语|自爆','死亡归因'),('复活|生成|弹射|克隆|复制|分裂|重生|空降|幻影|免费获得','派生来源'),('隐形|隐身|显形|反隐|黑幕|视野|侦察','情报边界'),('免疫|无法|瘫痪|减速|EMP|控制|冻结|定身|心控','反制窗口'),('上限|解锁|前置|生产权限','科技限制'),('载员|进驻|搭载|载客','容量继承'),('随机|概率|几率|重抽|候选|选一','同步随机'),('溅射|连锁|折射|反弹|传递|穿透|扩散','二次触发')]


def fill(tier, available, width, old=()):
    """Stable order suffices for testing capacity after all gameplay filters."""
    fresh = sorted(set(available) - set(old))
    hand = fresh[:width]
    reserve = [code + '-' + tier for code in tactics]
    while len(hand) < width:
        hand.append(reserve[(len(hand) - len(fresh)) % len(reserve)])
    require(len(hand) == width, hand)
    require(len(set(hand) & set(fresh)) == min(len(fresh), width), 'reserve used too soon')
    return hand


universal, = DOCS.glob('11_*.md')
tactics = re.findall(r'^\|(B\d\d)\|[^|]+\|[^|]+\|[1-9]\d*\|[1-9]\d*\|[1-9]\d*\|$',
                     universal.read_text('utf-8').replace(' ', ''), re.M)
require(len(tactics) == len(set(tactics)) == 5, tactics)
ini_text = (DOCS.parent / 'config' / 'HEXCore.ini').read_text('utf-8')
require(not re.search(r'^\s*Upgrade\w*\s*=', ini_text, re.M),
        'upgrade fields are removed from card config')
ini = configparser.ConfigParser(interpolation=None, strict=True, inline_comment_prefixes=(';',))
ini.optionxform = str
ini.read_string(ini_text)
ini_cards = {s for s in ini.sections() if s.startswith('HX_')}
ini_deferred = {s for s in ini_cards if ini[s].get('Deferred', '0') == '1'}
require(set(cards) == ini_cards, ('card ID mismatch between docs and INI', sorted(set(cards) ^ ini_cards)))
# The two generators replace consecutive blocks at the end of the INI.
block = None
for section in ini.sections():
    if section == 'HX_E_MIND_01':
        require(block is None, 'Epsilon catalog must precede Foehn')
        block = 14
    elif section == 'HX_F_V1C_02':
        require(block == 14, 'Foehn catalog must follow Epsilon')
        block = 15
    source = cards[section][0] if section in cards else None
    expected = source if source in (14, 15) else None
    require(block == expected, f'Unexpected catalog position for [{section}] in HEXCore.ini')
require(deferred_keys == ini_deferred, ('Deferred mismatch between docs and INI', sorted(deferred_keys ^ ini_deferred)))
licenses = {k: ini[k]['RequiresBuildable'] for k in ini_cards if 'RequiresBuildable' in ini[k]}
require(len(licenses) == len(set(licenses.values())) == 16, 'expected one preview per infiltration model')
review = next(DOCS.glob('16_*.md')).read_text('utf-8-sig')
require('HX_S_RAVA_01' not in deferred_keys and ini['HX_S_RAVA_01']['Pool']=='Faction:Soviet'
        and ini['HX_S_RAVA_01']['Rarity']=='Rare' and 'RequiresBuildable' not in ini['HX_S_RAVA_01'],
        'missing Soviet prison card')
for key, model in licenses.items():
    source, line, name, rel, _, rarity = cards[key]
    section = ini[key]
    row = next(DOCS.glob(f'{source}_*.md')).read_text('utf-8-sig').splitlines()[line - 1]
    require(key not in deferred_keys and section.get('Deferred', '0') != '1'
            and rel == '独立' and rarity == '炫彩' and section['Rarity'] == 'Prismatic'
            and section['Name'] == name and section['Summary'] == row.split('|')[4].strip()
            and f'RequiresBuildable={model}`' in row
            and f"`{key}`\n\n> {section['Summary']}\n" in review, ('infiltration card mismatch', key))
checks = 0
for tier in 'CRP':
    for width in (3, 4):
        for count in range(width + 1):
            for used in combinations(tactics, count):
                old = [code + '-' + tier for code in used] + [f'card{i}' for i in range(width - count)]
                for n in range(width + 1):
                    fill(tier, old + [f'new{i}' for i in range(n)], width, old)
                    checks += 1

        for n in range(width + 1):
            hand = fill(tier, [f'card{i}' for i in range(n)], width)
            for retained in range(width + 1):
                # Partial repair retains the still-legal slots, even if all remaining real cards vanish.
                kept = hand[:retained]
                repaired = kept[:]
                reserve = [c + '-' + tier for c in tactics]
                while len(repaired) < width:
                    repaired.append(reserve[len(repaired) % len(reserve)])
                require(len(repaired) == width, repaired)
                checks += 1

print('cards, links, OR, exclusions, reserve checks:',
      len(cards), sum(map(len, parents.values())),
      sum(map(bool, either.values())), len(groups), checks)
for tier in TIERS:
    print(tier, 'open, dependents:', sum(k not in deferred_keys and v[-1] == tier and len(chain(k)) == 1 for k, v in cards.items()),
          sum(v[-1] == tier and bool(dependents[k]) for k, v in cards.items()))

total = 0
for group in FACTIONS:
    main, *subs = group.split()
    for sub in subs:
        pool = [k for k, v in cards.items() if k.split('_')[1] in ('U', main, sub)
                and not (main == 'F' and '焚风池排除' in v[3])]
        openers = [k for k in pool if k not in deferred_keys and cards[k][-1] == '普通' and legal(k, set())]
        prisms = [k for k in pool if k not in deferred_keys and cards[k][-1] == '炫彩' and k not in ('HX_U_STR_11', 'HX_U_STR_21')]
        first = min(sum(legal(k, {root}) for k in prisms) for root in openers)
        # Ignore unlocks from held cards. Enumerate all triples, including impossible ones,
        # to get a conservative floor for the fourth prismatic offer.
        base = {k for k in prisms if legal(k, set())}
        # Also subtract every possible cross-tier exclusion simultaneously.
        cross = {p for p in base if any(k not in deferred_keys and cards[k][-1] != '炫彩' for k in excluded[p])}
        base -= cross
        blocks = {frozenset(base & (excluded[k] | {k})) for k in prisms}
        blocks.add(frozenset())
        worst = max(len(a | b | c) for a in blocks for b in blocks for c in blocks)
        floor = len(base) - worst
        if main == 'E':
            if first < 4 or floor < 4:
                print('WARN epsilon capacity', sub, 'first', first, 'fourth-floor', floor)
            require(first >= 1 and floor >= 1, sub)
        else:
            require(first >= 4 and floor >= 4, sub)
        total += len(openers)
        print(sub, len(openers), first, floor)
print('opening cases:', total)
require(not legal('HX_U_STR_13', set()) and legal('HX_U_STR_13', {'HX_U_UNI_11'}), 'evolve')
require(all(legal('HX_A_IFV_20', {p}) for p in ('HX_A_IFV_10', 'HX_A_IFV_11')), 'OR')
require(not legal('HX_A_IFV_20', set()), 'missing both')
# Check Allied tiers and prism route.
for prefix, expected in zip(FACTIONS[0].split(), [(18, 16, 19), (10, 7, 9), (8, 8, 11), (9, 9, 11)]):
    counts = Counter(v[-1] for k, v in cards.items() if k.split('_')[1] == prefix)
    require(tuple(counts[t] for t in TIERS) == expected, (prefix, counts))
for key, tier in [('HX_A_CHR_13', '炫彩'), ('HX_A_INF_11', '普通'),
                  ('HX_A_INF_21', '稀有'), ('HX_US_INF_10', '普通')]:
    require(cards[key][-1] == tier, key)
require(parents['HX_EU_ARM_20'] == ['HX_EU_ARM_10'], 'prism route')

# Epsilon v1.5 keeps four pools; Headquarters Guard is rebalanced to 10/6/9.
epsilon_tiers = {'E': (17, 16, 22), 'EP': (8, 10, 9), 'ES': (10, 9, 7), 'EH': (10, 6, 9)}
for prefix in FACTIONS[2].split():
    subset = [k for k in cards if k.split('_')[1] == prefix]
    counts = tuple(sum(cards[k][-1] == t for k in subset) for t in TIERS)
    require(counts == epsilon_tiers[prefix], (prefix, counts))
    for k in subset:
        require(cards[k][0] == 14, ('epsilon pool', k))
        for source in parents[k] + either[k]:
            require(source.split('_')[1] in ('E', prefix), ('route', k))
            require(TIERS.index(cards[source][-1]) < TIERS.index(cards[k][-1]), ('tier', source, k))
for group, members in (
        ('E_Mind', (('HX_E_MIND_05', '炫彩'), ('HX_E_MIND_06', '炫彩'))),
        ('EP_Whipper', (('HX_EP_TNK_03', '炫彩'), ('HX_EP_TNK_04', '炫彩'))),
        ('EP_Control', (('HX_EP_CTRL_03', '炫彩'), ('HX_EP_CTRL_04', '炫彩'), ('HX_EP_CTRL_05', '炫彩'))),
        ('SC_Mora', (('HX_ES_MORA_03', '炫彩'), ('HX_ES_MORA_04', '炫彩'))),
        ('EH_Colossus', (('HX_EH_COLOSSUS_03', '炫彩'), ('HX_EH_COLOSSUS_04', '炫彩'))),
        ('EH_Larin', (('HX_EH_LARIN_03', '炫彩'), ('HX_EH_LARIN_04', '炫彩'))),
        ('EH_Ilkala', (('HX_EH_ILK_03', '炫彩'), ('HX_EH_ILK_04', '炫彩')))):
    require(set(groups[group]) == {m for m, _ in members}, group)
    for i, (a, tier) in enumerate(members):
        require(cards[a][-1] == tier, group)
        for b, _ in members[i + 1:]:
            require(not legal(a, {b}) and not legal(b, {a}), group)

# Foehn routes use soft recommendations, with two-way exclusions at the endpoint.
foehn_tiers = {'F': (18, 14, 12), 'FH': (8, 8, 7), 'FC': (8, 8, 8), 'FL': (8, 7, 8)}
for prefix in FACTIONS[-1].split():
    subset = [k for k in cards if k.split('_')[1] == prefix]
    counts = tuple(sum(cards[k][-1] == t for k in subset) for t in TIERS)
    require(counts == foehn_tiers[prefix], (prefix, counts))
    for k in subset:
        for source in parents[k] + either[k]:
            require(source.split('_')[1] in ('F', prefix), ('route', k))
            require(TIERS.index(cards[source][-1]) < TIERS.index(cards[k][-1]), ('tier', source, k))
for group in ('FH_Hunt', 'FC_Eureka', 'FL_Mastodon', 'FL_Uragan'):
    a, b = groups[group]
    require(not legal(a, {b}) and not legal(b, {a}), group)
require(not legal('HX_U_STR_02', {'HX_U_INF_10'}), 'explicit exclusion')
output = DOCS / '18_卡池前置与实现核查.csv'
result = index_text()
if sys.argv[1:] == ['--write']:
    output.write_bytes(result.encode('utf-8-sig'))
require(output.read_text('utf-8-sig') == result, 'outdated CSV, run with --write')
