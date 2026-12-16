"""Versioned resource entries within the existing signed GameSub announcement."""
import re

from .update_assets import DIGEST, FILENAME, integer, matches, need, secure_url

API = 1
MAX_ARCHIVE = 8 * 1024**3
SAFE_ID = re.compile(r'[A-Za-z0-9_-]{1,64}')
REVISION = re.compile(r'[A-Za-z0-9](?:[A-Za-z0-9._-]{0,125}[A-Za-z0-9_-])?')
DEVICE = re.compile(r'(?i)(?:con|prn|aux|nul|com[0-9]|lpt[0-9])(?:\..*)?')


def valid_name(pattern, name):
    return matches(pattern, name) and not DEVICE.fullmatch(name)


def recognition_entries(database):
    """Return the revision map and edges; old notice-only feeds remain valid."""
    need(isinstance(database, dict), 'Invalid signed recognition announcement')
    revisions = database.get('revisions', {})
    deltas = database.get('resource_deltas', [])
    need(isinstance(revisions, dict) and isinstance(deltas, list) and len(deltas) <= 128
         and all(valid_name(SAFE_ID, k) and valid_name(REVISION, v) for k, v in revisions.items()),
         'Invalid signed recognition catalog')
    need(type(database.get('resource_update_api', 1)) is int and database.get('resource_update_api', 1) == API,
         'Recognition catalog requires a different updater API')
    if database.get('url'):
        secure_url(database['url'])
    seen = set()
    for a in deltas:
        need(isinstance(a, dict) and valid_name(SAFE_ID, a.get('resource'))
             and valid_name(REVISION, a.get('base')) and a.get('target') == revisions.get(a['resource'])
             and valid_name(REVISION, a.get('target')) and a['base'].casefold() != a['target'].casefold()
             and matches(FILENAME, a.get('filename')) and matches(DIGEST, a.get('sha256'))
             and integer(a.get('bytes')) and a['bytes'] <= MAX_ARCHIVE and isinstance(a.get('url'), str),
             'Invalid signed recognition delta asset')
        secure_url(a['url'])
        pair = (a['resource'], a['base'])
        need(pair not in seen, 'Duplicate recognition delta for the same base revision')
        seen.add(pair)
    return revisions, deltas
