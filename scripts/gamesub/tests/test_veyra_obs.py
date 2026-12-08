import contextlib
import http.client
import io
import json
import os
import socket
import unittest
from unittest.mock import patch

from gamesub import veyra_worker as worker
from gamesub.config import Config


def request(port, path):
    with contextlib.closing(http.client.HTTPConnection(worker.OBS_HOST, port, timeout=2)) as conn:
        conn.request('GET', path)
        res = conn.getresponse()
        return res.status, res.getheader('Cache-Control'), res.read()


def state(port):
    status, cache, data = request(port, '/state')
    assert (status, cache) == (200, 'no-store')
    return json.loads(data)


class VeyraObsTest(unittest.TestCase):
    def setUp(self):
        with socket.socket() as reserve:
            reserve.bind((worker.OBS_HOST, 0))
            self.port = reserve.getsockname()[1]

    def test_one_caption_for_host_and_obs_with_expiry_and_reset(self):
        def exercise(lib, fd, obs):
            stream = worker._Stream(Config(), obs)
            stream._accept(worker.FrameType.RESET, 1, 0, b'')
            self.assertEqual(state(self.port)['source_text'], '')
            self.assertEqual(request(self.port, '/')[0], 200)
            with patch.object(worker, '_clock_us', return_value=1_000_000):
                stream._caption(reason='update', source='original <b>', translation='中文',
                                audio_id='resource-1', state='LOCKED', valid_until_us=2_000_000)
                got = state(self.port)
                host = pipe.call_args.kwargs
                self.assertEqual((got['audio_id'], got['source_text'], got['translated_text']),
                                 (host['audio_id'], host['source'], host['translation']))
                self.assertEqual((got['caption_size'], got['caption_position']), (1, 0))
                for position in (1, 2, 0, 2):
                    config=json.dumps({'caption_size':2,'caption_position':position}).encode()
                    stream._accept(worker.FrameType.CONFIG, 1, 0, config)
                    styled = state(self.port)
                    self.assertEqual((styled['source_text'], styled['translated_text'],
                                      styled['caption_size'], styled['caption_position']),
                                     ('original <b>', '中文', 2, position))
                labels = {'radio_label': '電台:\u00a0', 'podcast_label': 'Podcast:\u00a0'}
                stream._accept(worker.FrameType.CONFIG, 1, 0, json.dumps(labels).encode())
                localized = state(self.port)
                self.assertEqual((localized['radio_label'], localized['podcast_label']),
                                 (labels['radio_label'], labels['podcast_label']))
                self.assertEqual(localized['source_text'], 'original <b>')
                for invalid in [None, 1, False, []]:
                    with self.assertRaises(worker.ProtocolError):
                        stream._accept(worker.FrameType.CONFIG, 1, 0,
                                       json.dumps({'radio_label': invalid}).encode())
            # The browser must not retain an expired caption if fingerprinting stalls.
            with patch.object(worker, '_clock_us', return_value=2_000_000):
                got = state(self.port)
                self.assertEqual((got['audio_id'], got['source_text'], got['translated_text']), (None, '', ''))
                self.assertEqual((got['caption_size'], got['caption_position']), (2, 2))
            with patch.object(worker, '_clock_us', return_value=1_000_000):
                stream._accept(worker.FrameType.RESET, 2, 0, b'')
                self.assertEqual(state(self.port)['source_text'], '')
                stream._caption(reason='update', source='next cue', state='LOCKED', valid_until_us=3_000_000)
                self.assertEqual(state(self.port)['source_text'], 'next cue')
                stream._accept(worker.FrameType.CONFIG, 2, 0, b'{"offset_ms":500}')
                self.assertEqual(state(self.port)['source_text'], '')
                stream._caption(reason='update', source='earlier cue', state='LOCKED', valid_until_us=3_000_000)
                self.assertEqual(state(self.port)['subtitle_offset_ms'], 500)
                stream._accept(worker.FrameType.GAP, 2, 0, b'')
                self.assertEqual(state(self.port)['source_text'], '')

        with patch.dict(os.environ, {worker.OBS_PORT_ENV: str(self.port)}), \
                patch.object(worker, '_write') as pipe, patch.object(worker, '_serve_stream', side_effect=exercise):
            worker._serve(None, -1)
        with self.assertRaises(OSError):
            request(self.port, '/state')

    def test_port_collision_and_explicit_disable_do_not_stop_host(self):
        with socket.socket() as occupied, contextlib.redirect_stderr(io.StringIO()) as errors:
            occupied.bind((worker.OBS_HOST, self.port))
            occupied.listen()
            for setting in (str(self.port), '0', '-2', 'invalid'):
                with self.subTest(setting=setting), patch.dict(os.environ, {worker.OBS_PORT_ENV: setting}), \
                        patch.object(worker, '_serve_stream') as host:
                    worker._serve(None, -1)
                    host.assert_called_once_with(None, -1, None)
            self.assertIn('could not bind', errors.getvalue())

    def test_default_listener_is_loopback(self):
        with patch.dict(os.environ), patch.object(worker, 'Server') as server:
            os.environ.pop(worker.OBS_PORT_ENV, None)
            obs = worker._ObsView()
            worker._start_obs(obs)
            server.assert_called_once_with(obs, '127.0.0.1', 8765)
