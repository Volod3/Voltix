#!/usr/bin/env python3
"""GameOS — емулятор у браузері: справжня прошивка, зібрана для ПК.

  python3 tools/emulator/emulator.py        → відкрий http://127.0.0.1:8765

Клавіатура: стрілки — хрестовина, Z або Enter — A, X або Esc — B (утримання працює як на залізі).
Праворуч: рівень заряду, «підключити Bluetooth-хост», «надіслати ІЧ-сигнал», перезапуск.
Звук буззера грає браузер (WebAudio), світлодіод — кольорове коло під екраном.
Дані (файли, налаштування, EEPROM) зберігаються в tools/emulator/data — як флеш приставки.
Файли для «Файлів» клади в tools/emulator/data/fs/.
"""
import ctypes, http.server, json, os, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
PORT = int(os.environ.get("PORT", 8765))

subprocess.run(["bash", os.path.join(HERE, "build.sh")], check=True)
L = ctypes.CDLL(os.path.join(HERE, "build", f"libgameos_{os.environ.get('BOARD', 'ultra')}.so"))
L.emu_start.argtypes = [ctypes.c_char_p, ctypes.c_int]
L.emu_key.argtypes = [ctypes.c_int, ctypes.c_int, ctypes.c_int]
L.emu_frame.argtypes = [ctypes.c_char_p]; L.emu_frame.restype = ctypes.c_uint32
L.emu_state.argtypes = [ctypes.c_char_p, ctypes.c_int]
L.emu_set.argtypes = [ctypes.c_char_p, ctypes.c_int]
L.emu_start(os.path.join(HERE, "data").encode(), 1)

PAGE = r"""<!doctype html><html lang="uk"><head><meta charset="utf-8"><title>GameOS — емулятор</title>
<style>
body{margin:0;background:#0b0e17;color:#e8eefc;font:14px system-ui,sans-serif;display:flex;gap:28px;justify-content:center;padding:28px}
.dev{background:linear-gradient(160deg,#2a2f3c,#161a23);border-radius:28px;padding:26px 30px 30px;box-shadow:0 20px 60px #000a,inset 0 1px #fff2}
.scr{background:#020305;padding:12px;border-radius:10px;box-shadow:inset 0 0 0 2px #000}
canvas{display:block;width:640px;height:320px;image-rendering:pixelated;transition:filter .2s}
.row{display:flex;justify-content:space-between;align-items:center;margin-top:24px}
.pad{display:grid;grid-template-columns:repeat(3,58px);grid-template-rows:repeat(3,58px);gap:6px}
button.k{border:0;border-radius:14px;background:#3a4152;color:#cfd8ea;font-weight:700;font-size:18px;cursor:pointer;box-shadow:0 4px #11141b;user-select:none;touch-action:none}
button.k.dn{transform:translateY(3px);box-shadow:0 1px #11141b;background:#5ee1ff;color:#000}
.ab{display:flex;gap:14px;align-items:center}.ab .k{width:70px;height:70px;border-radius:50%}
.led{width:22px;height:22px;border-radius:50%;background:#222;margin:auto;box-shadow:0 0 18px currentColor}
.side{width:260px}.card{background:#141a28;border:1px solid #263047;border-radius:14px;padding:14px;margin-bottom:12px}
h3{margin:0 0 10px;font-size:14px;color:#93a0bd}.btn{background:#1b2335;border:1px solid #263047;color:#e8eefc;padding:8px 12px;border-radius:10px;cursor:pointer;margin:3px 0;width:100%}
.btn:hover{border-color:#5ee1ff}input[type=range]{width:100%;accent-color:#5ee1ff}.sub{color:#93a0bd;font-size:12px}
</style></head><body>
<div class="dev">
 <div class="scr"><canvas id="c" width="128" height="64"></canvas></div>
 <div class="row">
  <div class="pad"><span></span><button class="k" data-k="0">▲</button><span></span><button class="k" data-k="2">◀</button><div class="led" id="led"></div><button class="k" data-k="3">▶</button><span></span><button class="k" data-k="1">▼</button><span></span></div>
  <div class="ab"><button class="k" data-k="5">B</button><button class="k" data-k="4">A</button></div>
 </div>
</div>
<div class="side">
 <div class="card"><h3>Акумулятор <span id="bv"></span>%</h3><input type="range" id="bat" min="0" max="100" value="76"></div>
 <div class="card"><h3>Bluetooth-хост</h3><button class="btn" id="ble">Підключити ПК</button></div>
 <div class="card"><h3>ІЧ-приймач</h3><button class="btn" id="ir1">Сигнал NEC (пульт ТВ)</button><button class="btn" id="ir2">Невідомий сигнал (RAW)</button><div class="sub" id="irtx"></div></div>
 <div class="card"><h3>Звук</h3><button class="btn" id="snd">Увімкнути звук</button><div class="sub" id="tone">—</div></div>
 <div class="card"><h3>Стан</h3><div class="sub" id="st"></div></div>
 <div class="card sub">Клавіатура: стрілки, Z/Enter = A, X/Esc = B</div>
</div>
<script>
const c=document.getElementById('c'),x=c.getContext('2d'),img=x.createImageData(128,64);
let last=-1,ac=null,osc=null,gain=null,st={};
const key=(k,d)=>fetch(`/key?k=${k}&d=${d}`,{method:'POST'});
document.querySelectorAll('[data-k]').forEach(b=>{
 b.onpointerdown=e=>{e.preventDefault();b.classList.add('dn');key(b.dataset.k,1)};
 b.onpointerup=b.onpointerleave=()=>{if(b.classList.contains('dn')){b.classList.remove('dn');key(b.dataset.k,0)}};
});
const KM={ArrowUp:0,ArrowDown:1,ArrowLeft:2,ArrowRight:3,z:4,Z:4,Enter:4,x:5,X:5,Escape:5},held={};
onkeydown=e=>{const k=KM[e.key];if(k===undefined||held[k])return;held[k]=1;e.preventDefault();document.querySelector(`[data-k="${k}"]`).classList.add('dn');key(k,1)};
onkeyup=e=>{const k=KM[e.key];if(k===undefined)return;delete held[k];document.querySelector(`[data-k="${k}"]`).classList.remove('dn');key(k,0)};
async function frame(){
 try{const r=await fetch('/frame');const b=new Uint8Array(await r.arrayBuffer());
  const seq=b[1024]|b[1025]<<8|b[1026]<<16|b[1027]<<24;
  if(seq!==last){last=seq;for(let p=0;p<8;p++)for(let X=0;X<128;X++){const v=b[p*128+X];for(let k=0;k<8;k++){let on=v>>k&1;if(st.invert)on^=1;const i=((p*8+k)*128+X)*4;
   img.data[i]=on?140:3;img.data[i+1]=on?230:5;img.data[i+2]=on?255:9;img.data[i+3]=255}}x.putImageData(img,0,0)}}catch(e){}
 requestAnimationFrame(frame)}
frame();
async function state(){
 try{st=await (await fetch('/state')).json();
  c.style.filter=st.sleep?'brightness(0)':`brightness(${0.35+st.contrast/255*0.75})`;
  const [r,g,b]=st.led;document.getElementById('led').style.background=`rgb(${r},${g},${b})`;document.getElementById('led').style.color=`rgb(${r},${g},${b})`;
  document.getElementById('tone').textContent=st.tone?st.tone+' Гц':'—';
  document.getElementById('irtx').textContent=st.ir?'ІЧ-світлодіод: передає '+st.irLast:'';
  document.getElementById('st').innerHTML=`режим ${st.mode} · ${st.fps} к/с<br>контраст ${st.contrast}${st.invert?' · інверсія':''}${st.d2?' · D2':''}<br>BLE: ${st.ble?'підключено':'ні'}`;
  document.getElementById('ble').textContent=st.ble?'Відключити ПК':'Підключити ПК';
  if(osc){gain.gain.setTargetAtTime(st.tone?0.06:0,ac.currentTime,0.005);if(st.tone)osc.frequency.setValueAtTime(st.tone,ac.currentTime)}
 }catch(e){}
 setTimeout(state,25)}
state();
const set=(w,v)=>fetch(`/set?w=${w}&v=${v}`,{method:'POST'});
document.getElementById('bat').oninput=e=>{document.getElementById('bv').textContent=e.target.value;set('battery',e.target.value)};
document.getElementById('bv').textContent=76;
document.getElementById('ble').onclick=()=>set('ble',st.ble?0:1);
document.getElementById('ir1').onclick=()=>set('ir',1);document.getElementById('ir2').onclick=()=>set('ir',2);
document.getElementById('snd').onclick=e=>{if(ac)return;ac=new AudioContext();osc=ac.createOscillator();osc.type='square';gain=ac.createGain();gain.gain.value=0;osc.connect(gain).connect(ac.destination);osc.start();e.target.textContent='Звук увімкнено'};
</script></body></html>"""


class H(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a): pass

    def reply(self, body, ct):
        self.send_response(200); self.send_header("Content-Type", ct); self.send_header("Cache-Control", "no-store")
        self.send_header("Content-Length", str(len(body))); self.end_headers(); self.wfile.write(body)

    def args(self):
        q = self.path.split("?", 1)[1] if "?" in self.path else ""
        return dict(p.split("=", 1) for p in q.split("&") if "=" in p)

    def do_GET(self):
        p = self.path.split("?")[0]
        if p == "/":
            return self.reply(PAGE.encode(), "text/html; charset=utf-8")
        if p == "/frame":
            b = ctypes.create_string_buffer(1024); seq = L.emu_frame(b)
            return self.reply(b.raw + seq.to_bytes(4, "little"), "application/octet-stream")
        if p == "/state":
            b = ctypes.create_string_buffer(512); L.emu_state(b, 512)
            return self.reply(b.value, "application/json")
        self.send_error(404)

    def do_POST(self):
        a, p = self.args(), self.path.split("?")[0]
        if p == "/key": L.emu_key(int(a["k"]), int(a["d"]), 0)
        elif p == "/set": L.emu_set(a["w"].encode(), int(a["v"]))
        self.reply(b"ok", "text/plain")


if __name__ == "__main__":
    print(f"GameOS емулятор: http://127.0.0.1:{PORT}   (Ctrl+C — вийти)")
    try:
        http.server.ThreadingHTTPServer(("127.0.0.1", PORT), H).serve_forever()
    except KeyboardInterrupt:
        L.emu_stop()
