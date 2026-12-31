"""Compile the reviewed non-pilot mission ceilings. No mission is enabled by this tool.

python -B tools/generate_campaign_profiles.py "path/to/Mental Omega" [--check]
"""

import argparse
from pathlib import Path
import re

from campaign_audit import DIFFICULTIES, PILOT, ROOT, audit, check, review_data

OUTPUT = ROOT / 'src/hex/integration/CampaignProfiles.inc'
SIDES = {'GDI': 0, 'Nod': 1, 'ThirdSide': 2, 'FourthSide': 3}
LEVELS = {level: 1 << i for i, level in enumerate(DIFFICULTIES)}


def quoted(value):
    # Only identifiers and delimiters are copied to compiled code, never map text.
    check(re.fullmatch(r'[a-zA-Z0-9_.| -]*', value), f'invalid campaign identifier {value!r}')
    return '"' + value + '"'


def input_masks(info):
    """For a mission with a scripted lock, an observed unlock is mandatory."""
    locked = unlocked = 0
    for event in info['triggers'].values():
        if 'debug' in event['label'].lower():
            continue
        mask = sum(LEVELS[d] for d in event['difficulties'])
        for op, _, _ in event['effects']:
            if op == 'lock':
                locked |= mask
            elif op == 'unlock':
                unlocked |= mask
    return locked, unlocked


def choice_mask(card):
    if card['blocked'] or not card['models']:
        return 0
    mask = 0
    for difficulty, bit in LEVELS.items():
        evidence = card['byDifficulty'][difficulty]
        # An order still requires an operational production line and CanBuild in
        # the live scenario. A placed object cannot substitute for an order.
        if card['kind'] != 'order' and not evidence['modelEvidence']:
            continue
        if card['kind'] in ('pair', 'crew', 'income') and not evidence['partnerEvidence']:
            continue
        mask |= bit
    return mask


def with_forms(models, forms, excluded):
    # An authorized unit may change form after it enters play. Never infer
    # arrival, a crew, a new paid order or a wider difficulty mask from this.
    result = list(models)
    for model in models:
        for other in forms.get(model, []):
            if other not in result and other not in excluded:
                result.append(other)
    return ' '.join(result)


def profile(name, info, source):
    review = info['review']
    entry = review['entry']
    groups = entry['groups']
    check(entry['mode'] in ('unlock_owned', 'script_required', 'identity_blocked'),
          f'{name}: unknown campaign stage')
    mask = entry['difficultyMask']
    check(0 <= mask <= 7 and all(groups), f'{name}: invalid difficulty mask or empty entry group')
    if info['controlConflict'] or entry['mode'] != 'unlock_owned' or not groups:
        mask = 0
    check(all(set(group) <= set(source['focus'].split()) for group in groups),
          f'{name}: entry group contains a non-player or excluded model')
    gates = [' '.join(group) for group in groups]
    check(not any(model.startswith('__') for group in groups for model in group),
          f'{name}: reserved token in model groups')
    condition = entry.get('condition', 'owned')
    check(condition in ('owned', 'order', 'mining', 'trigger'), f'{name}: unknown entry condition')
    if condition == 'order':
        check(source['orders'].split(), f'{name}: no reviewed orders')
        gates.append('__ORDER__')
    elif condition == 'mining':
        gates.append('__MINING__')
    elif condition == 'trigger':
        check(re.fullmatch(r'[a-zA-Z0-9_]+', entry['trigger']), f'{name}: invalid trigger marker')
        check(entry['trigger'] in source['signals'].split(), f'{name}: missing reviewed trigger')
        gates.append('__TRIGGER_' + entry['trigger'])
    locked, unlocked = input_masks(info)
    mask &= (~locked | unlocked)
    forms = review['forms']
    excluded = set(review['excluded'])
    focus = with_forms(source['focus'].split(), forms, excluded)
    choices = []
    available = 0
    check(len(info['candidateCeiling']) in (2, 3), f'{name}: invalid candidate width')
    for card_id in info['candidateCeiling']:  # Keep the authored order in docs/32.
        card = review['candidates'][card_id]
        allowed = mask & choice_mask(card)
        available |= allowed
        models = (' '.join(card['models']) if card['kind'] == 'order'
                  else with_forms(card['models'], forms, excluded))
        choices.append('{' + ','.join((
            quoted(card_id), quoted(card['kind']), quoted(models),
            quoted(' '.join(card['partners'])), str(allowed))) + '}')
    fields = [
        quoted(name), str(info['bytes']), f'0x{int(info["crc32"], 16):08X}u',
        quoted(info['player']), str(info['houseIndex']), quoted(info['country']),
        str(SIDES[info['side']]), quoted(focus), quoted(source['excluded']),
        quoted(source['orders']), quoted(source['signals']), str(available),
        quoted('|'.join(gates)), str(locked),
        '{' + ','.join(choices) + '}',
    ]
    return '{' + ','.join(fields) + '},', available


def generate(game):
    maps = audit(game)['maps']
    sources = review_data('map', 'review.csv')
    lines = [
        '// Generated by tools/generate_campaign_profiles.py. Do not edit.',
        '// Review ceilings only. Difficulty bits: easy 1, normal 2, hard 4.',
    ]
    slots = trials = 0
    for name, info in maps.items():
        if name == PILOT:
            continue
        line, mask = profile(name, info, sources[name])
        lines.append(line)
        trials += bool(mask)
        slots += len(info['candidateCeiling'])
    check(len(sources) == 77 and slots == 226, 'unexpected campaign map or choice count')
    return '\n'.join(lines) + '\n', trials


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('game', type=Path)
    parser.add_argument('--check', action='store_true',
                        help='compare the checked-in profiles without writing files')
    args = parser.parse_args()
    try:
        content, trials = generate(args.game)
        if args.check:
            check(OUTPUT.read_text(encoding='ascii') == content,
                  f'{OUTPUT.name} out of date; regenerate without --check')
        else:
            OUTPUT.write_bytes(content.encode('ascii'))
        print(f'77 profiles, 226 choices, {trials} maps with static entry evidence. '
              'No runtime approval implied.')
    except (ValueError, KeyError, OSError, StopIteration) as error:
        parser.error(f'campaign generation failed: {error}')


if __name__ == '__main__':
    main()
