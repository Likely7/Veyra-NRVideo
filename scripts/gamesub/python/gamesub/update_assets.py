"""Shared validation and transport for LocalizationPlus data updates."""
from contextlib import contextmanager
import hashlib
import json
import re
from urllib.parse import urlsplit
from urllib.request import HTTPRedirectHandler, build_opener

DIGEST = re.compile(r'[0-9a-f]{64}')
FILENAME = re.compile(r'[A-Za-z0-9][A-Za-z0-9._-]{0,240}')


def integer(value, minimum=1):
    return type(value) is int and minimum <= value <= 2**63 - 1


def need(ok, message):
    if not ok:
        raise ValueError(message)


def matches(regex, value):
    return isinstance(value, str) and regex.fullmatch(value) is not None


def unique_object(pairs):
    result = {}
    for key, value in pairs:
        need(key not in result, f'duplicate JSON key: {key}')
        result[key] = value
    return result


def document(data):
    value = json.loads(data.decode('utf-8'), object_pairs_hook=unique_object)
    need(isinstance(value, dict), 'expected a JSON object')
    return value


def secure_url(url):
    parsed = urlsplit(url)
    need(parsed.scheme == 'https' and parsed.hostname and not parsed.username and not parsed.password,
         'update downloads require HTTPS')
    return parsed


class HttpsRedirects(HTTPRedirectHandler):
    def redirect_request(self, request, fp, code, msg, headers, newurl):
        secure_url(newurl)
        return super().redirect_request(request, fp, code, msg, headers, newurl)


@contextmanager
def asset_source(asset, parent):
    local = parent / asset['filename'] if parent else None
    if local is not None and local.is_file() and local.resolve().parent == parent:
        with local.open('rb') as stream:
            yield stream
    elif asset['url']:
        secure_url(asset['url'])
        with build_opener(HttpsRedirects()).open(asset['url'], timeout=30) as stream:
            yield stream
    else:
        raise FileNotFoundError(asset['filename'])


def copy_bounded(source, output, size, digest=None):
    received = 0
    while chunk := source.read(min(1024**2, size - received + 1)):
        received += len(chunk)
        need(received <= size, 'update asset exceeds advertised size')
        if digest:
            digest.update(chunk)
        output.write(chunk)
    need(received == size, 'incomplete update asset')


def fetch(asset, parent, path):
    digest = hashlib.sha256()
    with asset_source(asset, parent) as source, path.open('wb') as output:
        copy_bounded(source, output, asset['bytes'], digest)
    need(digest.hexdigest() == asset['sha256'], f'SHA-256 mismatch: {asset["filename"]}')
