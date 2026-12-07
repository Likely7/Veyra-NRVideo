from http.server import BaseHTTPRequestHandler,ThreadingHTTPServer
import json,threading
HTML="""<!doctype html><html lang="zh-CN"><meta charset="utf-8"><style>
html,body{margin:0;height:100%;overflow:hidden;background:transparent;color:#fafafa;font-family:'Microsoft YaHei UI','PingFang SC',sans-serif}
main{--em:min(2.5vh,1.40625vw);position:absolute;inset:87.2% 10% 5%;overflow:hidden;display:flex;
flex-direction:column;align-items:center;justify-content:flex-end;
text-align:center;white-space:pre-line;overflow-wrap:anywhere;font-size:var(--em);line-height:1.2;
-webkit-text-stroke:.09em #141414;paint-order:stroke fill;text-shadow:.045em .045em .045em #141414}
main[data-size="0"]{--em:min(2.22222vh,1.25vw)}main[data-size="2"]{--em:min(2.96296vh,1.66667vw)}
main[data-position="1"]{top:8%;bottom:64%;justify-content:flex-start}
main[data-position="2"]{top:46.8%;bottom:25.2%}
#block{width:100%;flex:none;box-sizing:border-box;padding:.15em}
#prefix{color:#f38dbd}#en{display:block;font-size:.82em;color:#e5e5e5;margin-top:.2em}#en:empty{display:none}</style>
<main id="captions"><div id="block"><div><span id="prefix"></span><span id="zh"></span></div><small id="en"></small></div></main>
<script>function fit(){
block.style.fontSize='';
const height=captions.clientHeight, nominal=parseFloat(getComputedStyle(captions).fontSize);
let ratio=1;
while(height&&ratio>.4&&block.scrollHeight>height){
ratio*=Math.min(.9,height/block.scrollHeight);block.style.fontSize=nominal*ratio+'px';
}}
let previous;
function render(s){
const primary=s.translated_text||s.source_text||'';
const secondary=s.translated_text&&s.translated_text!==s.source_text?(s.source_text||''):'';
const label=primary?(s.source_kind==='radio'?(s.radio_label||'电台:\\u00a0'):s.source_kind==='podcast'?(s.podcast_label||'播客:\\u00a0'):''):'';
const presentation=JSON.stringify([s.caption_size,s.caption_position,primary,secondary,label]);
if(presentation===previous)return;
previous=presentation;
captions.dataset.size=s.caption_size??1;captions.dataset.position=s.caption_position??0;
zh.textContent=primary;en.textContent=secondary;prefix.textContent=label;fit();
}
new ResizeObserver(fit).observe(captions);
async function tick(){try{render(await(await fetch('/state',{cache:'no-store',signal:AbortSignal.timeout(800)})).json());
}catch(e){render({})}finally{setTimeout(tick,85)}}tick()</script></html>"""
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
