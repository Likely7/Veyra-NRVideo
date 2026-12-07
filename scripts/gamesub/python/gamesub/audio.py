"""Explicit recording inputs and Windows speaker loopback for live matching.

Keep audio drivers lazy: Veyra's PCM worker does not open local audio devices.
Numeric IDs belong to sounddevice; loopback:N belongs to PyAudioWPatch.
"""
import sys
from types import SimpleNamespace
import warnings

import numpy as np


def device_id(value):
    if isinstance(value, str) and value.startswith('loopback:'):
        index = value.removeprefix('loopback:')
        if index.isascii() and index.isdecimal():
            return f'loopback:{int(index)}'
        raise ValueError('扬声器回环设备应为 loopback:编号')
    try:
        return int(value)
    except (TypeError, ValueError):
        raise ValueError('请选择录音设备编号或 loopback:编号') from None


def _loopback_driver():
    if sys.platform != 'win32':
        raise RuntimeError('扬声器回环采集需要 Windows；其他平台请选择虚拟声卡的录音端点')
    try:
        import pyaudiowpatch
    except ImportError as exc:
        raise RuntimeError('扬声器回环采集需要 PyAudioWPatch，请安装 requirements.txt 中的 Windows 依赖') from exc
    return pyaudiowpatch


def devices():
    import sounddevice as sd

    hosts = sd.query_hostapis()
    result = [(i, d['name'], hosts[d['hostapi']]['name'],
               int(d['default_samplerate']), int(d['max_input_channels']))
              for i, d in enumerate(sd.query_devices()) if d['max_input_channels'] > 0]
    if sys.platform == 'win32':
        try:
            pa = _loopback_driver()
        except RuntimeError as exc:
            warnings.warn(str(exc), RuntimeWarning, stacklevel=2)
        else:
            with pa.PyAudio() as manager:
                result.extend((f"loopback:{int(d['index'])}", d['name'], 'Windows WASAPI 回环',
                               int(d['defaultSampleRate']), int(d['maxInputChannels']))
                              for d in manager.get_loopback_device_info_generator()
                              if d['maxInputChannels'] > 0)
    return result


class AudioInput:
    """Own one selected input; expose float32 frames and the PortAudio ADC clock."""
    def __init__(self, device):
        self.device = device_id(device) if device is not None else None
        self.loopback = isinstance(self.device, str)
        self.manager = self.stream = None
        self.error = None

    def __enter__(self):
        try:
            if self.loopback:
                self.pa = _loopback_driver()
                self.manager = self.pa.PyAudio()
                info = self.manager.get_device_info_by_index(int(self.device.split(':')[1]))
                if not info.get('isLoopbackDevice') or info['maxInputChannels'] <= 0:
                    raise ValueError('所选设备不是扬声器回环端点，请刷新设备列表后重新选择')
                self.rate = int(info['defaultSampleRate'])
                # Shared loopback must use the render endpoint's full mix layout.
                self.channels = int(info['maxInputChannels'])
            else:
                import sounddevice as sd
                self.sd = sd
                info = sd.query_devices(self.device, 'input')
                self.rate = int(info['default_samplerate'])
                self.channels = min(2, int(info['max_input_channels']))
            return self
        except BaseException:
            self.__exit__(None, None, None)
            raise

    def start(self, callback):
        if self.loopback:
            def receive(data, frames, clock, status):
                try:
                    samples = np.frombuffer(data, dtype='float32').reshape(frames, self.channels)
                    timing = SimpleNamespace(inputBufferAdcTime=clock['input_buffer_adc_time'],
                                             currentTime=clock['current_time'])
                    callback(samples, frames, timing, status)
                    return None, self.pa.paContinue
                except Exception as exc:
                    self.error = exc
                    return None, self.pa.paAbort
            self.stream = self.manager.open(input=True, input_device_index=int(self.device.split(':')[1]),
                format=self.pa.paFloat32, rate=self.rate, channels=self.channels,
                frames_per_buffer=0, stream_callback=receive, start=False)
            self.stream.start_stream()
        else:
            self.stream = self.sd.InputStream(device=self.device, samplerate=self.rate,
                channels=self.channels, dtype='float32', callback=callback, blocksize=0)
            self.stream.start()

    @property
    def active(self):
        if self.error is not None:
            raise RuntimeError(f'扬声器回环采集失败：{self.error}') from self.error
        return self.stream.is_active() if self.loopback else self.stream.active

    def __exit__(self, *args):
        try:
            if self.stream is not None:
                self.stream.close()
        finally:
            if self.manager is not None:
                self.manager.terminate()
