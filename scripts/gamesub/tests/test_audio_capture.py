"""Exercise speaker enumeration and the actual listener's capture boundary."""
import sys
from types import SimpleNamespace
import unittest
from unittest.mock import MagicMock, Mock, patch

import numpy as np

from gamesub.audio import AudioInput, device_id, devices
from gamesub.config import Config
from gamesub.live import Display, Session, capture_end_time


class AudioCaptureTest(unittest.TestCase):
    def setUp(self):
        self.endpoint = dict(index=7, name='Virtual Speakers [Loopback]',
                             defaultSampleRate=48000., maxInputChannels=2,
                             isLoopbackDevice=True)
        self.manager = MagicMock()
        self.manager.__enter__.return_value = self.manager
        self.manager.__exit__.side_effect = lambda *args: self.manager.terminate()
        self.manager.get_loopback_device_info_generator.return_value = iter([self.endpoint])
        self.manager.get_device_info_by_index.return_value = self.endpoint
        self.pa = SimpleNamespace(PyAudio=Mock(return_value=self.manager),
                                  paFloat32=1, paContinue=0, paAbort=2)
        self.sd = Mock()
        self.sd.query_hostapis.return_value = [dict(name='Windows WASAPI')]
        self.sd.query_devices.return_value = [
            dict(name='HDMI capture', hostapi=0, default_samplerate=48000., max_input_channels=2),
            dict(name='Virtual Speakers', hostapi=0, default_samplerate=48000., max_input_channels=0),
        ]
        self.drivers = patch.dict(sys.modules, sounddevice=self.sd, pyaudiowpatch=self.pa)
        self.drivers.start()
        self.addCleanup(self.drivers.stop)

    def test_enumeration_keeps_old_ids_and_adds_virtual_playback_endpoint(self):
        with patch('gamesub.audio.sys.platform', 'win32'):
            self.assertEqual(devices(), [
                (0, 'HDMI capture', 'Windows WASAPI', 48000, 2),
                ('loopback:7', 'Virtual Speakers [Loopback]', 'Windows WASAPI 回环', 48000, 2),
            ])
        self.manager.terminate.assert_called_once()

    def test_non_windows_inputs_do_not_initialize_windows_driver(self):
        with patch('gamesub.audio.sys.platform', 'darwin'):
            self.assertEqual(len(devices()), 1)
        self.pa.PyAudio.assert_not_called()

    def test_missing_optional_driver_keeps_recording_inputs_and_explains_install(self):
        with patch('gamesub.audio.sys.platform', 'win32'), \
             patch.dict(sys.modules, pyaudiowpatch=None), \
             self.assertWarnsRegex(RuntimeWarning, 'PyAudioWPatch'):
            self.assertEqual(len(devices()), 1)

    def test_device_ids_accept_both_capture_backends(self):
        self.assertEqual(device_id('3'), 3)
        self.assertEqual(device_id('loopback:7'), 'loopback:7')
        for value in ('loopback:-1', 'loopback:abc', 'speakers', 'loopback:1:2'):
            with self.subTest(value=value), self.assertRaises(ValueError):
                device_id(value)

    def test_cli_passes_loopback_selection_to_live_session(self):
        from gamesub.__main__ import main
        with patch('gamesub.headless.run', return_value=0) as run:
            self.assertEqual(main(['listen', '--device', 'loopback:7', '--no-web']), 0)
        self.assertEqual(run.call_args.kwargs['device'], 'loopback:7')

    def test_loopback_callback_uses_selected_endpoint_pcm_layout_and_adc_clock(self):
        self.endpoint['maxInputChannels'] = 6
        samples = np.arange(60, dtype='float32').reshape(10, 6)/100
        callback = Mock()
        with patch('gamesub.audio.sys.platform', 'win32'):
            with AudioInput('loopback:7') as audio:
                self.assertEqual((audio.rate, audio.channels), (48000, 6))
                audio.start(callback)
                opened = self.manager.open.call_args.kwargs
                self.assertEqual((opened['input_device_index'], opened['channels']), (7, 6))
                self.assertTrue(opened['input'])
                self.assertFalse(opened.get('output', False))
                self.assertEqual(opened['format'], self.pa.paFloat32)
                result = opened['stream_callback'](samples.tobytes(), 10,
                    dict(input_buffer_adc_time=150.1, current_time=150.3), 2)
                self.assertEqual(result, (None, self.pa.paContinue))
                data, frames, clock, status = callback.call_args.args
                np.testing.assert_array_equal(data, samples)
                self.assertEqual((frames, status), (10, 2))
                self.assertAlmostEqual(capture_end_time(clock, 480, 48000, 975), 974.81)
                self.assertTrue(audio.active)
        self.manager.open.return_value.close.assert_called_once()
        self.manager.terminate.assert_called_once()

    def test_physical_input_keeps_sounddevice_path(self):
        self.sd.query_devices.return_value = dict(default_samplerate=44100., max_input_channels=8)
        with AudioInput(3) as audio:
            self.assertEqual((audio.rate, audio.channels), (44100, 2))
            callback = Mock()
            audio.start(callback)
            self.sd.InputStream.assert_called_once_with(device=3, samplerate=44100,
                channels=2, dtype='float32', callback=callback, blocksize=0)
        self.sd.InputStream.return_value.close.assert_called_once()
        self.pa.PyAudio.assert_not_called()

    def test_changed_device_index_cannot_open_a_microphone_as_loopback(self):
        self.endpoint['isLoopbackDevice'] = False
        with patch('gamesub.audio.sys.platform', 'win32'), self.assertRaisesRegex(ValueError, '回环'):
            with AudioInput('loopback:7'):
                self.fail('not a loopback endpoint')
        self.manager.open.assert_not_called()
        self.manager.terminate.assert_called_once()

    def test_open_failure_releases_driver(self):
        self.manager.open.side_effect = OSError('device disconnected')
        with patch('gamesub.audio.sys.platform', 'win32'), self.assertRaisesRegex(OSError, 'disconnected'):
            with AudioInput('loopback:7') as audio:
                audio.start(Mock())
        self.manager.terminate.assert_called_once()

    def test_callback_failure_aborts_and_reaches_capture_thread(self):
        with patch('gamesub.audio.sys.platform', 'win32'):
            with AudioInput('loopback:7') as audio:
                audio.start(Mock(side_effect=ValueError('bad PCM')))
                cb = self.manager.open.call_args.kwargs['stream_callback']
                self.assertEqual(cb(np.zeros((4,2), 'float32').tobytes(), 4,
                    dict(input_buffer_adc_time=1., current_time=1.), 0), (None, self.pa.paAbort))
                with self.assertRaisesRegex(RuntimeError, 'bad PCM'):
                    _ = audio.active

    def test_loopback_pcm_reaches_the_real_session_capture_loop(self):
        session = Session(None, Config(interval=.01, warmup=.01, window=.02, fresh=.01), Display())
        samples = np.column_stack((np.full(960, .5, 'float32'), np.full(960, .25, 'float32')))
        def feed():
            cb = self.manager.open.call_args.kwargs['stream_callback']
            cb(samples.tobytes(), 960, dict(input_buffer_adc_time=10., current_time=10.02), 0)
        self.manager.open.return_value.start_stream.side_effect = feed
        engine = Mock()
        engine.step.side_effect = lambda *args: session.stop.set()
        with patch('gamesub.audio.sys.platform', 'win32'):
            session._capture(engine, 'loopback:7')
        engine.step.assert_called_once()
        signal, end = engine.step.call_args.args
        self.assertEqual(signal.ndim, 2)
        self.assertEqual(signal.shape[1], 2)
        self.assertAlmostEqual(float(np.median(signal[:,0])), .5, places=4)
        self.assertAlmostEqual(float(np.median(signal[:,1])), .25, places=4)
        self.assertGreater(end, 0)
        self.sd.InputStream.assert_not_called()


if __name__ == '__main__':
    unittest.main()
