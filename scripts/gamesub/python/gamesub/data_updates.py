"""Versioned JSON entry point for LocalizationPlus subtitle and recognition updates."""
import argparse
import json
from pathlib import Path

from . import resource_updates as recognition
from . import subtitle_updates as subtitles
from .update_assets import DIGEST, matches, need

API = 1


def data_update(action, kind, resources, *, install_root=None, resource=None, locale=None, index=None,
                offer=None, expected_selection=None, tier='approved', force_full=False, picks=None, launcher_pid=None):
    """Check or mutate the chosen data resource through its existing applier."""
    player_actions = ('check-online', 'queue', 'apply-pending')
    need(kind in ('subtitles', 'recognition') and action in ('check', 'install', *player_actions),
         'Unknown data update kind or action')
    need(expected_selection is None or (action == 'install' and resource is not None
         and matches(DIGEST, expected_selection)), 'An install selection requires one named resource')
    resources = Path(resources).absolute()
    root = Path(install_root).absolute() if install_root is not None else resources.parent
    activation = 'worker-paused' if kind == 'subtitles' else 'player-closed'
    response = {'api': API, 'kind': kind, 'activation': activation}
    if action in player_actions:
        from . import recognition_queue

        need(kind == 'recognition' and not (resource or locale or index or offer or force_full)
             and tier == 'approved', 'Player actions use the portable recognition catalogue')
        if action == 'check-online':
            result = recognition_queue.check_online(root, resources)
        elif action == 'queue':
            result = recognition_queue.queue(root, resources, picks or [])
        else:
            need(type(launcher_pid) is int and launcher_pid > 0, 'Missing portable launcher PID')
            result = recognition_queue.apply_pending(root, resources, launcher_pid)
        return {**response, **result}
    if kind == 'subtitles':
        need(matches(subtitles.SAFE_LOCALE, locale), 'Invalid subtitle language')
        need(resource is None or matches(subtitles.SAFE_ID, resource), 'Invalid subtitle resource ID')
        need(tier in subtitles.TIERS, 'Invalid subtitle tier')
        need(offer is None, 'Subtitle updates expect an index, not a signed component offer')
        result = subtitles.player_update(resources, root, locale, index or subtitles.DEFAULT_INDEX,
                                         install=action == 'install', resource=resource, tier=tier,
                                         expected_selection=expected_selection, force_full=force_full)
        return {**response, **result}

    need(index is None and locale is None and not force_full and tier == 'approved',
         'This command uses a signed recognition offer, not a subtitle index or tier')
    offer = Path(offer) if offer is not None else root/'.updates'/'offer.json'
    if action == 'check':
        decisions, _ = recognition.recognition_plan(resources, recognition.read_recognition_offer(offer), resource)
        return dict(response, status='ok', resources=decisions)
    need(resource is not None, 'Select one recognition resource to install')
    result = recognition.from_offer(resources.parent, offer, resource, resources_path=resources,
                                    expected_selection=expected_selection)
    rid = result.pop('resource')
    return dict(response, status='ok', resources={rid: result})


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('action', choices=('check', 'install', 'check-online', 'queue', 'apply-pending'))
    p.add_argument('--kind', required=True, choices=('subtitles', 'recognition'))
    p.add_argument('--resources', type=Path, required=True, help='Active recognition resources.json')
    p.add_argument('--install-root', type=Path, help='GameSub root for language packs and the cached signed offer')
    p.add_argument('--resource', help='Resource ID')
    p.add_argument('--locale', help='Subtitle locale')
    p.add_argument('--index', help='Subtitle index (HTTPS or local file)')
    p.add_argument('--offer', type=Path, help='Cached signed component offer for recognition')
    p.add_argument('--selection', help='Selection from check; refuse a changed choice')
    p.add_argument('--tier', choices=subtitles.TIERS, default='approved')
    p.add_argument('--force-full', action='store_true', help='Repair a subtitle pack from its complete baseline')
    p.add_argument('--pick', nargs=2, action='append', metavar=('RESOURCE', 'SELECTION'),
                   help='Queue one confirmed direct recognition delta; repeat to queue more than one')
    p.add_argument('--launcher-pid', type=int, help='Apply queued updates before this portable launcher starts the player')
    args = p.parse_args(argv)
    try:
        result = data_update(args.action, args.kind, args.resources, install_root=args.install_root,
                             resource=args.resource, locale=args.locale, index=args.index, offer=args.offer,
                             expected_selection=args.selection, tier=args.tier, force_full=args.force_full,
                             picks=args.pick, launcher_pid=args.launcher_pid)
    except (*recognition.ERRORS, EOFError) as exc:
        result = dict(api=API, kind=args.kind, status='error', detail=str(exc)[:350])
    print(json.dumps(result), flush=True)
    return int(result['status'] == 'error' or
               any(r['mode'] == 'failed' for r in result.get('resources', {}).values()))


if __name__ == '__main__':
    raise SystemExit(main())
