"""Queue confirmed recognition deltas for the portable launcher to install offline."""
from pathlib import Path
import sys

from . import resource_updates as recognition
from .update_assets import DIGEST, matches, need
from .update_manager import check, json_file, path_in, write_json
from .update_workflow import RECOGNITION_WORK, assert_selection

PENDING = 'recognition-pending.json'


def paths(root, resources):
    root = Path(root).absolute()
    resources = Path(resources).absolute()
    need(resources == root / 'resources.json', 'Queued recognition requires the portable resource directory')
    return path_in(root, '.updates')


def check_online(root, resources):
    cache = paths(root, resources)
    cache.mkdir(exist_ok=True)
    if check(root, cache)['status'] == 'disabled':
        return dict(status='disabled', resources={})
    database = recognition.read_recognition_offer(path_in(cache, 'offer.json'))
    # Old notice-only offers predate these packages and may describe an older library.
    if database.get('resource_update_api') != 1:
        return dict(status='ok', resources={})
    decisions, _ = recognition.recognition_plan(resources, database)
    return dict(status='ok', resources=decisions)


def validate_picks(resources, offer, pairs):
    chosen = dict(pairs)
    need(chosen and len(chosen) == len(pairs) and all(matches(DIGEST, token) for token in chosen.values()),
         'Select at least one exact recognition update')
    database = recognition.read_recognition_offer(offer)
    decisions, _ = recognition.recognition_plan(resources, database)
    for rid, token in chosen.items():
        decision = decisions.get(rid, {})
        need(decision.get('mode') == 'available', 'A recognition update is no longer available; check again')
        assert_selection(token, decision.get('selection'))
    return chosen


def queue(root, resources, pairs):
    cache = paths(root, resources)
    pending = path_in(cache, PENDING)
    need(not pending.exists(), 'Restart to apply the pending recognition updates')
    chosen = validate_picks(resources, path_in(cache, 'offer.json'), pairs)
    write_json(pending, {'resources': chosen})
    return dict(status='queued')


def apply_pending(root, resources, launcher_pid):
    cache = paths(root, resources)
    pending = path_in(cache, PENDING)
    work = cache/RECOGNITION_WORK
    if recognition.exists(work):
        recognition.recover(root, launcher_pid=launcher_pid)
        pending.unlink(missing_ok=True)
        return dict(status='recovered')
    if not pending.exists():
        return dict(status='none')
    recognition.require_closed(launcher_pid=launcher_pid)
    offer = path_in(cache, 'offer.json')
    results = {}
    try:
        recognition.check_prepared(root)
        picks = json_file(pending)['resources']
        chosen = validate_picks(resources, offer, list(picks.items()))
        for rid, token in chosen.items():
            # The launcher has no player UI yet; let the visible installer console show which bank is in progress.
            print(f'LocalizationPlus: installing recognition update ({rid})...', file=sys.stderr, flush=True)
            try:
                results[rid] = recognition.from_offer(
                    root, offer, rid, resources_path=resources, expected_selection=token, launcher_pid=launcher_pid)
            except recognition.ERRORS as exc:
                print(f'LocalizationPlus: {rid}: {exc}', file=sys.stderr, flush=True)
                results[rid] = dict(mode='failed', detail=str(exc)[:350])
    finally:
        pending.unlink()
    return dict(status='ok', resources=results)
