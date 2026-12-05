"""Console and OBS views of a live session using the prepared subtitle library."""

import json
import sys
import time

from .live import Display, Session
from .web import Server


class CaptionView:
    def __init__(self, display, mode):
        self.display = display
        self.mode = mode

    def snapshot(self):
        state = self.display.snapshot()
        if self.mode == 'source':
            state['translated_text'] = ''
        elif self.mode == 'zh' and state['translated_text']:
            state['source_text'] = ''
        if not (state['source_text'] or state['translated_text']):
            state.update(speaker='', cue_start_seconds=None, cue_end_seconds=None)
        return state


def run(db, cfg, *, device=None, file=None, host='127.0.0.1', port=8765,
        json_output=False, offset_ms=0, captions='bilingual'):
    display = Display()
    display.offset = offset_ms / 1000.0
    view = CaptionView(display, captions)
    session = Session(db, cfg, display)
    server = None
    previous = None
    interrupted = False

    def emit():
        nonlocal previous
        state = view.snapshot()
        key = tuple(state.get(k) for k in (
            'running', 'state', 'audio_id', 'source_text', 'translated_text', 'speaker',
            'cue_start_seconds', 'cue_end_seconds', 'diagnostic',
        ))
        if json_output:
            key += (state['capture_timestamp'], state['level_db'], state['dropped_blocks'])
        if key == previous:
            return
        previous = key
        if json_output:
            print(json.dumps(state, ensure_ascii=False, allow_nan=False), flush=True)
        else:
            position = state['offset_seconds']
            clock = '' if position is None else f' {position:7.2f}s'
            title = f" {state['title']}" if state['title'] else ''
            words = ' | '.join(filter(None, (state['translated_text'], state['source_text'])))
            words = words or state['diagnostic']
            label = state['state'] if state['running'] else 'STOPPED'
            print(f"[{label}{clock}]{title}" + (f' | {words}' if words else ''), flush=True)

    try:
        if port is not None:
            try:
                server = Server(view, host, port)
            except OSError as e:
                print(f'无法启动 OBS 浏览器源：{e}；可换端口或使用 --no-web。', file=sys.stderr)
                return 1
            address = '127.0.0.1' if host == '0.0.0.0' else host
            print(f'OBS 浏览器源：http://{address}:{server.http.server_port}/', file=sys.stderr, flush=True)
        session.start(device=device, file=file)
        while session.th.is_alive():
            if display.running or previous is not None:
                emit()
            time.sleep(.1)
    except KeyboardInterrupt:
        interrupted = True
    finally:
        session.close()
        if server is not None:
            server.close()
    emit()
    return 130 if interrupted else int(bool(display.error))
