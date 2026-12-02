from http.server import BaseHTTPRequestHandler,ThreadingHTTPServer
import json,threading
HTML="""<!doctype html><html lang="zh-CN"><meta charset="utf-8"><style>
html,body{margin:0;height:100%;overflow:hidden;background:transparent;color:#fafafa;font-family:'Microsoft YaHei UI','PingFang SC',sans-serif}
main{--em:min(2.77778vh,1.5625vw);position:absolute;inset:67% 10% 5%;overflow:hidden;display:flex;
flex-direction:column;align-items:center;justify-content:flex-end;box-sizing:border-box;padding:.15em;
text-align:center;white-space:pre-line;overflow-wrap:anywhere;font-size:var(--em);line-height:1.2;
-webkit-text-stroke:.09em #141414;paint-order:stroke fill;text-shadow:.045em .045em .045em #141414}
main[data-size="0"]{--em:min(2.22222vh,1.25vw)}main[data-size="2"]{--em:min(3.51852vh,1.97917vw)}
main[data-top="true"]{top:8%;bottom:64%;justify-content:flex-start}
#radio{color:#f38dbd}#en{font-size:.82em;color:#e5e5e5;margin-top:.2em}#en:empty{display:none}</style>
<main id="captions"><div><span id="radio" hidden>电台:&nbsp;</span><span id="zh"></span></div><small id="en"></small></main>
<script>async function tick(){try{let s=await(await fetch('/state',{cache:'no-store',signal:AbortSignal.timeout(800)})).json();
captions.dataset.size=s.caption_size??1;captions.dataset.top=s.caption_top===true;
zh.textContent=s.translated_text||s.source_text||'';radio.hidden=!(s.is_radio&&zh.textContent);
en.textContent=s.translated_text&&s.translated_text!==s.source_text?(s.source_text||''):''
}catch(e){zh.textContent=en.textContent='';radio.hidden=true}finally{setTimeout(tick,85)}}tick()</script></html>"""
class Server:
    def __init__(self,display,host='127.0.0.1',port=8765):
        class Handler(BaseHTTPRequestHandler):
            def do_GET(self):
                p=self.path.partition('?')[0]
                if p=='/': body,typ=HTML.encode(),'text/html'
                elif p=='/state': body,typ=json.dumps(display.snapshot(),ensure_ascii=False).encode(),'application/json'
                else: self.send_error(404); return
                self.send_response(200); self.send_header('Content-Type',typ+'; charset=utf-8')
                self.send_header('Cache-Control','no-store'); self.send_header('Content-Length',str(len(body))); self.end_headers()
                try: self.wfile.write(body)
                except (BrokenPipeError,ConnectionResetError): pass
            def log_message(self,*args): pass
        self.http=ThreadingHTTPServer((host,port),Handler)
        try:
            threading.Thread(target=self.http.serve_forever,kwargs={'poll_interval':.1},daemon=True).start()
        except RuntimeError:
            self.http.server_close()
            raise
    def close(self):
        self.http.shutdown(); self.http.server_close()
