#!/usr/bin/env python3
"""GameOS — емулятор у браузері: справжня прошивка, зібрана для ПК.

  python3 tools/emulator/emulator.py        → відкрий http://127.0.0.1:8765

Клавіатура: стрілки — хрестовина, Z або Enter — A, X або Esc — B (утримання працює як на залізі).
Праворуч: стан (заряд, Wi-Fi, Bluetooth, ІЧ), термінал приставки зі штучним інтелектом і файли, які можна кинути мишкою.
Під приставкою: знімок, запис відео, колір екрана. Звук буззера грає браузер, світлодіод — під екраном.
AI=1 python3 tools/emulator/emulator.py — з ШІ говорить справжній сервіс (потрібен інтернет), без цього відповіді вигадані.
Дані (файли, налаштування, EEPROM) зберігаються в tools/emulator/data — як флеш приставки.
Файли для «Файлів» клади в tools/emulator/data/fs/.
"""
import ctypes, http.server, os, subprocess, urllib.parse

HERE = os.path.dirname(os.path.abspath(__file__))
PORT = int(os.environ.get("PORT", 8765))

subprocess.run(["bash", os.path.join(HERE, "build.sh")], check=True)
L = ctypes.CDLL(os.path.join(HERE, "build", f"libgameos_{os.environ.get('BOARD', 'ultra')}.so"))
L.emu_start.argtypes = [ctypes.c_char_p, ctypes.c_int]
L.emu_key.argtypes = [ctypes.c_int, ctypes.c_int, ctypes.c_int]
L.emu_frame.argtypes = [ctypes.c_char_p]; L.emu_frame.restype = ctypes.c_uint32
L.emu_state.argtypes = [ctypes.c_char_p, ctypes.c_int]
L.emu_set.argtypes = [ctypes.c_char_p, ctypes.c_int]
L.emu_pc.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_int]
DATA = os.environ.get("EMU_DATA", os.path.join(HERE, "data"))
os.makedirs(DATA, exist_ok=True); L.emu_start(DATA.encode(), 1)
if os.environ.get("AI"): import ai_bridge; ai_bridge.start(L, print)      # AI=1 — справжній ШІ замість вигаданих відповідей

PAGE = r"""<!doctype html><html lang="uk"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Voltix — перегляд</title>
<style>
:root{--ac:#8ce6ff;--glow:140,230,255;--bg:#07090f;--pn:#10141f;--ln:#1f2738;--tx:#e6ecfa;--mt:#8592b0}
*{box-sizing:border-box}body{margin:0;min-height:100vh;background:radial-gradient(1000px 600px at 32% 18%,rgba(var(--glow),.11),transparent 70%),var(--bg);color:var(--tx);font:14px/1.45 system-ui,sans-serif;display:grid;grid-template-columns:minmax(0,1fr) 380px;transition:background .6s}
main{display:flex;flex-direction:column;align-items:center;justify-content:center;gap:26px;padding:28px;perspective:1600px}
.brand{align-self:flex-start;display:flex;gap:12px;align-items:baseline}.brand b{font-size:22px;letter-spacing:.14em}.brand span{color:var(--mt)}
.dev{position:relative;width:min(760px,96%);border-radius:46px;padding:30px 34px 34px;background:linear-gradient(155deg,#343b4d 0,#1c212d 38%,#12161f 100%);box-shadow:0 50px 110px #000c,0 6px 0 #0a0c12,inset 0 1px 0 #ffffff30,inset 0 -14px 30px #0006;transform-style:preserve-3d;transition:transform .18s ease-out}
.dev:before{content:"";position:absolute;inset:7px;border-radius:40px;border:1px solid #ffffff0f;pointer-events:none}
.sh{position:absolute;top:-9px;width:120px;height:12px;border-radius:10px 10px 0 0;background:#262c3a}.sh.l{left:70px}.sh.r{right:70px}
.scr{position:relative;background:#000;padding:16px;border-radius:20px;box-shadow:inset 0 0 0 2px #05070b,inset 0 0 26px #000,0 0 60px rgba(var(--glow),var(--lum,.18));transition:box-shadow .5s}
.scr canvas{display:block;width:100%;image-rendering:pixelated;border-radius:4px;transition:filter .25s}
.scr:after{content:"";position:absolute;inset:0;border-radius:20px;background:linear-gradient(118deg,#ffffff12 0,#ffffff05 26%,transparent 26.4%);pointer-events:none}
.grid .scr:before{content:"";position:absolute;inset:16px;z-index:1;pointer-events:none;background:linear-gradient(#0007 1px,transparent 1px) 0 0/100% calc(100%/64),linear-gradient(90deg,#0007 1px,transparent 1px) 0 0/calc(100%/128) 100%}
.row{display:flex;justify-content:space-between;align-items:center;margin-top:26px;padding:0 6px}
.pad{position:relative;width:176px;height:176px;border-radius:50%;background:radial-gradient(circle at 50% 40%,#0b0e14,#171c27);box-shadow:inset 0 3px 10px #000a}
.pad .k{position:absolute;width:56px;height:56px;border-radius:12px}.pad [data-k="0"]{left:60px;top:10px}.pad [data-k="1"]{left:60px;bottom:10px}.pad [data-k="2"]{left:10px;top:60px}.pad [data-k="3"]{right:10px;top:60px}
.pad i{position:absolute;left:62px;top:62px;width:52px;height:52px;border-radius:50%;background:#2c3342}
.k{border:0;background:linear-gradient(#3d4558,#2a3040);color:#aeb9d2;font:700 17px system-ui;cursor:pointer;box-shadow:0 5px 0 #0c0f16,0 9px 14px #0008;user-select:none;touch-action:none;transition:transform .06s,box-shadow .06s,background .1s}
.k.dn{transform:translateY(4px);box-shadow:0 1px 0 #0c0f16;background:var(--ac);color:#021018}
.ab{position:relative;width:176px;height:150px}.ab .k{position:absolute;width:78px;height:78px;border-radius:50%;font-size:22px}.ab [data-k="4"]{right:0;top:0}.ab [data-k="5"]{left:0;bottom:0}
.mid{text-align:center;color:#5d6883;font-size:11px;letter-spacing:.22em}.led{width:14px;height:14px;border-radius:50%;margin:0 auto 16px;background:#1b202c;transition:background .1s,box-shadow .1s}.spk{display:grid;grid-template-columns:repeat(6,6px);gap:6px;justify-content:center;margin-top:14px}.spk u{width:6px;height:6px;border-radius:50%;background:#090c12}
.spk.on u{animation:sp .22s infinite alternate}@keyframes sp{to{background:var(--ac)}}
.bar{display:flex;align-items:center;gap:8px;flex-wrap:wrap;justify-content:center}
.b{background:#171d2b;border:1px solid var(--ln);color:var(--tx);padding:8px 14px;border-radius:12px;cursor:pointer;font:inherit;transition:.15s}.b:hover{border-color:var(--ac)}.b.on{background:var(--ac);color:#021018;border-color:var(--ac)}.b:focus-visible,.k:focus-visible{outline:2px solid var(--ac);outline-offset:2px}
.dot{width:26px;height:26px;border-radius:50%;border:2px solid #0000;cursor:pointer;padding:0}.dot.on{border-color:#fff}
aside{background:linear-gradient(180deg,#0f1420,#0a0d15);border-left:1px solid var(--ln);display:flex;flex-direction:column;max-height:100vh;position:sticky;top:0}
.tabs{display:flex;gap:4px;padding:14px 14px 0}.tabs button{flex:1;background:none;border:0;border-bottom:2px solid #0000;color:var(--mt);padding:9px 4px;font:inherit;cursor:pointer}.tabs button.on{color:var(--tx);border-color:var(--ac)}
section{padding:16px;overflow:auto;flex:1;display:none}section.on{display:flex;flex-direction:column;gap:14px}
.c{background:var(--pn);border:1px solid var(--ln);border-radius:16px;padding:14px}.c h3{margin:0 0 10px;font-size:13px;font-weight:600;color:var(--mt);display:flex;justify-content:space-between}.c h3 b{color:var(--tx)}
.wrap{display:flex;flex-wrap:wrap;gap:8px}input[type=range]{width:100%;accent-color:var(--ac)}.sub{color:var(--mt);font-size:12px}
.st{display:grid;grid-template-columns:1fr 1fr;gap:10px}.st div{background:#0b0f18;border-radius:12px;padding:10px}.st b{display:block;font-size:19px;font-variant-numeric:tabular-nums}
#log{flex:1;overflow:auto;background:#05070b;border:1px solid var(--ln);border-radius:14px;padding:12px;font:12.5px/1.45 ui-monospace,monospace;white-space:pre-wrap;overflow-wrap:anywhere;min-height:200px}#log .p{color:var(--ac)}#log .d{color:var(--mt)}
#cmd{width:100%;background:#05070b;border:1px solid var(--ln);border-radius:12px;color:var(--tx);padding:11px 12px;font:13px ui-monospace,monospace}#cmd:focus{outline:none;border-color:var(--ac)}
.drop{border:1.5px dashed #33405c;border-radius:14px;padding:26px;text-align:center;color:var(--mt);cursor:pointer}.drop.on{border-color:var(--ac);color:var(--tx)}
@media(max-width:1080px){body{grid-template-columns:1fr}aside{position:static;border-left:0;border-top:1px solid var(--ln);max-height:none}main{padding:18px}}
@media(max-width:560px){.dev{padding:20px 18px 24px;border-radius:32px}.mid{display:none}.row{padding:0}}
@media(prefers-reduced-motion:reduce){*{transition:none!important;animation:none!important}}
</style></head><body>
<main>
 <div class="brand"><b>VOLTIX</b><span>GameOS у браузері: справжня прошивка, зібрана для ПК</span></div>
 <div class="dev" id="dev"><i class="sh l"></i><i class="sh r"></i>
  <div class="scr"><canvas id="c" width="128" height="64"></canvas></div>
  <div class="row">
   <div class="pad"><i></i><button class="k" data-k="0" aria-label="вгору">▲</button><button class="k" data-k="2" aria-label="ліворуч">◀</button><button class="k" data-k="3" aria-label="праворуч">▶</button><button class="k" data-k="1" aria-label="вниз">▼</button></div>
   <div class="mid"><div class="led" id="led"></div>VOLTIX ULTRA<div class="spk" id="spk"><u></u><u></u><u></u><u></u><u></u><u></u><u></u><u></u><u></u><u></u><u></u><u></u></div></div>
   <div class="ab"><button class="k" data-k="5">B</button><button class="k" data-k="4">A</button></div>
  </div>
 </div>
 <div class="bar"><button class="b" id="home">Додому</button><button class="b" id="snd">Звук</button><button class="b" id="shot">Знімок</button><button class="b" id="rec">Запис відео</button><button class="b" id="grd">Сітка</button><button class="b" id="full">На весь екран</button><span id="cols" class="bar"></span></div>
 <div class="sub">Стрілки · Enter або Z — A · Esc або X — B · файл можна кинути просто на приставку</div>
</main>
<aside>
 <div class="tabs"><button data-t="sys" class="on">Стан</button><button data-t="term">Термінал</button><button data-t="files">Файли</button></div>
 <section id="sys" class="on">
  <div class="st"><div><span class="sub">Кадри</span><b id="fps">—</b></div><div><span class="sub">Екран</span><b id="mode">—</b></div><div><span class="sub">Яскравість</span><b id="con">—</b></div><div><span class="sub">Звук</span><b id="tone">—</b></div></div>
  <div class="c"><h3>Акумулятор <b id="bv">76%</b></h3><input type="range" id="bat" min="0" max="100" value="76"><div class="wrap" style="margin-top:10px"><button class="b" data-s="charge">Зарядка</button><button class="b" data-s="load" data-v="300">Навантаження 300 мА</button><button class="b" data-s="save" data-v="2">Енергозбереження</button></div></div>
  <div class="c"><h3>Зв'язок</h3><div class="wrap"><button class="b" data-s="wifi">Wi-Fi «Home»</button><button class="b" data-s="ble">Bluetooth-ПК</button></div></div>
  <div class="c"><h3>ІЧ-приймач</h3><div class="wrap"><button class="b" id="ir1">Пульт ТВ (NEC)</button><button class="b" id="ir2">Невідомий пульт</button></div><div class="sub" id="irtx"></div></div>
  <div class="c"><h3>Перевірка</h3><div class="wrap"><button class="b" id="oops">Дельфін після збою</button><button class="b" data-s="showfps">Лічильник кадрів</button></div></div>
 </section>
 <section id="term"><div id="log"></div><input id="cmd" placeholder="help, ls, df, ai привіт…" autocomplete="off" spellcheck="false"></section>
 <section id="files"><div class="drop" id="drop">Кинь файл сюди або натисни.<br><span class="sub">.vap — програми, .hex — ігри Arduboy, .vxi і фото — картинки, решта — у Files</span></div><input type="file" id="fin" multiple hidden><div class="c"><h3>Щойно додано</h3><div id="fl" class="sub">поки нічого</div></div></section>
</aside>
<script>
const $=s=>document.querySelector(s),$$=s=>document.querySelectorAll(s),c=$('#c'),x=c.getContext('2d'),img=x.createImageData(128,64);
let last=-1,ac=null,osc,gain,st={},frame0=null,col=[140,230,255];
const P=(u,b)=>fetch(u,{method:'POST',body:b}),key=(k,d)=>P(`/key?k=${k}&d=${d}`),set=(w,v)=>P(`/set?w=${w}&v=${v}`);
$$('[data-k]').forEach(b=>{b.onpointerdown=e=>{e.preventDefault();b.classList.add('dn');key(b.dataset.k,1);navigator.vibrate&&navigator.vibrate(8)};b.onpointerup=b.onpointerleave=b.onpointercancel=()=>{if(b.classList.contains('dn')){b.classList.remove('dn');key(b.dataset.k,0)}}});
const KM={ArrowUp:0,ArrowDown:1,ArrowLeft:2,ArrowRight:3,z:4,Z:4,Enter:4,x:5,X:5,Escape:5},held={},typing=()=>document.activeElement&&document.activeElement.id==='cmd';
onkeydown=e=>{const k=KM[e.key];if(k===undefined||typing()||e.ctrlKey||e.metaKey)return;e.preventDefault();if(held[k])return;held[k]=1;$(`[data-k="${k}"]`).classList.add('dn');key(k,1)};
onkeyup=e=>{const k=KM[e.key];if(!held[k])return;delete held[k];$(`[data-k="${k}"]`).classList.remove('dn');key(k,0)};
onblur=()=>{for(const k in held){delete held[k];$(`[data-k="${k}"]`).classList.remove('dn');key(k,0)}};
function paint(){if(!frame0)return;let n=0;for(let p=0;p<8;p++)for(let X=0;X<128;X++){const v=frame0[p*128+X];for(let k=0;k<8;k++){let on=v>>k&1;if(st.invert)on^=1;n+=on;const i=((p*8+k)*128+X)*4;img.data[i]=on?col[0]:2;img.data[i+1]=on?col[1]:3;img.data[i+2]=on?col[2]:5;img.data[i+3]=255}}x.putImageData(img,0,0);$('#dev').style.setProperty('--lum',st.sleep?0:(.08+n/8192*.5).toFixed(3))}
async function frame(){try{const b=new Uint8Array(await(await fetch('/frame')).arrayBuffer()),q=b[1024]|b[1025]<<8|b[1026]<<16|b[1027]<<24;if(q!==last){last=q;frame0=b;paint()}}catch(e){await new Promise(r=>setTimeout(r,500))}requestAnimationFrame(frame)}
frame();
async function state(){try{const o=st.invert;st=await(await fetch('/state')).json();if(o!==st.invert)paint();
 c.style.filter=st.sleep?'brightness(0)':`brightness(${.4+st.contrast/255*.7})`;const[r,g,b]=st.led,on=r+g+b>0,L=$('#led');L.style.background=on?`rgb(${r},${g},${b})`:'';L.style.boxShadow=on?`0 0 26px 5px rgb(${r},${g},${b})`:'';
 $('#fps').textContent=st.fps;$('#mode').textContent=st.name||st.mode;$('#con').textContent=Math.round(st.contrast/2.55)+'%';$('#tone').textContent=st.tone?st.tone+' Гц':'тихо';$('#spk').classList.toggle('on',!!st.tone);$('#irtx').textContent=st.ir?'передає: '+st.irLast:'';
 $('[data-s=ble]').classList.toggle('on',!!st.ble);if(osc){gain.gain.setTargetAtTime(st.tone?.05:0,ac.currentTime,.005);if(st.tone)osc.frequency.setValueAtTime(st.tone,ac.currentTime)}}catch(e){}setTimeout(state,40)}
state();
$('#bat').oninput=e=>{$('#bv').textContent=e.target.value+'%';set('battery',e.target.value)};
$$('[data-s]').forEach(b=>b.onclick=()=>{const on=b.classList.toggle('on');set(b.dataset.s,on?b.dataset.v||1:0)});
$('#ir1').onclick=()=>set('ir',1);$('#ir2').onclick=()=>set('ir',2);$('#oops').onclick=()=>set('oops',1);$('#home').onclick=()=>set('home',1);
$('#grd').onclick=e=>{e.target.classList.toggle('on');$('#dev').classList.toggle('grid')};$('#full').onclick=()=>document.fullscreenElement?document.exitFullscreen():$('main').requestFullscreen();
$('#snd').onclick=e=>{if(!ac){ac=new AudioContext();osc=ac.createOscillator();osc.type='square';gain=ac.createGain();gain.gain.value=0;osc.connect(gain).connect(ac.destination);osc.start();e.target.classList.add('on')}else if(ac.state==='running'){ac.suspend();e.target.classList.remove('on')}else{ac.resume();e.target.classList.add('on')}};
const save=(b,n)=>{const a=document.createElement('a');a.href=URL.createObjectURL(b);a.download=n;a.click();setTimeout(()=>URL.revokeObjectURL(a.href),5e3)},big=document.createElement('canvas'),bx=big.getContext('2d');big.width=1024;big.height=512;
const grow=()=>{bx.imageSmoothingEnabled=false;bx.drawImage(c,0,0,1024,512)};$('#shot').onclick=()=>{grow();big.toBlob(b=>save(b,'voltix.png'))};
let mr=null;$('#rec').onclick=e=>{if(mr){mr.stop();return}const t=setInterval(grow,16),d=[];mr=new MediaRecorder(big.captureStream(60),{videoBitsPerSecond:8e6});mr.ondataavailable=q=>d.push(q.data);mr.onstop=()=>{clearInterval(t);save(new Blob(d,{type:mr.mimeType}),'voltix.webm');mr=null;e.target.classList.remove('on');e.target.textContent='Запис відео'};mr.start();e.target.classList.add('on');e.target.textContent='Зупинити запис'};
[['140,230,255'],['255,255,255'],['255,214,90'],['120,255,160'],['255,140,200']].forEach(([v],i)=>{const b=document.createElement('button');b.className='dot';b.style.background=`rgb(${v})`;b.title='колір екрана';b.onclick=()=>{$$('.dot').forEach(d=>d.classList.toggle('on',d===b));col=v.split(',').map(Number);document.documentElement.style.setProperty('--glow',v);document.documentElement.style.setProperty('--ac',`rgb(${v})`);paint();localStorage.vxcol=i};$('#cols').append(b);if(+(localStorage.vxcol||0)===i)b.onclick()});
const dev=$('#dev');if(!matchMedia('(prefers-reduced-motion:reduce)').matches)$('main').onpointermove=e=>{if(e.pointerType!=='mouse')return;const r=dev.getBoundingClientRect();dev.style.transform=`rotateY(${((e.clientX-r.left)/r.width-.5)*7}deg) rotateX(${-((e.clientY-r.top)/r.height-.5)*5}deg)`};$('main').onpointerleave=()=>dev.style.transform='';
$$('.tabs button').forEach(b=>b.onclick=()=>{$$('.tabs button').forEach(q=>q.classList.toggle('on',q===b));$$('section').forEach(s=>s.classList.toggle('on',s.id===b.dataset.t));if(b.dataset.t==='term'){if(!$('#log').textContent)run('fastfetch');$('#cmd').focus()}});
const log=(t,k)=>{const s=document.createElement('span');s.textContent=t;if(k)s.className=k;$('#log').append(s);$('#log').scrollTop=1e9;return s},pc=async l=>(await P('/pc',l)).text(),hist=[];let hi=0,busy=false;
async function run(l){busy=true;log((await pc('sh-prompt')).trim()+' ','p');log(l+'\n');let r=await pc('sh '+l);if(r==='PASSWORD\n'){const ok=await pc('sh-pass '+(prompt('Пароль sudo')||''));r=ok.startsWith('granted')?await pc('sh '+l):'sudo: неправильний пароль\n'}
 if(l.trim()==='clear')$('#log').textContent='';const ai=r.endsWith('AI\n');log(ai?r.slice(0,-3):r);
 if(ai){const w=log('…','d');for(;;){const t=await pc('ai-poll'),i=t.indexOf('\n'),ev=t.slice(0,i),b=t.slice(i+1);if(ev==='wait'){const n=+b.split(' ')[0];w.textContent=n?`пише… ${n} знаків`:'думає…';await new Promise(r=>setTimeout(r,150));continue}w.textContent='';if(ev==='text')log(b);else if(ev==='ask')log(await pc('ai-answer '+(confirm('ШІ хоче виконати: '+b.trim())?'y':'n')));else break}}busy=false}
$('#cmd').onkeydown=e=>{if(e.key==='Enter'&&e.target.value.trim()&&!busy){const v=e.target.value.trim();hist.push(v);hi=hist.length;e.target.value='';run(v)}else if(e.key==='ArrowUp'&&hi){e.preventDefault();e.target.value=hist[--hi]}else if(e.key==='ArrowDown'&&hi<hist.length){e.preventDefault();e.target.value=hist[++hi]||''}};
const put=async l=>{for(const f of l){const d=/\.(vap|lua)$/i.test(f.name)?'/apps/':/\.hex$/i.test(f.name)?'/arduboy/':/\.vxi$/i.test(f.name)?'/images/':/\.(jpe?g|png|webp)$/i.test(f.name)?'/photos/':/\.(wav|rtttl)$/i.test(f.name)?'/sounds/':'/';const r=await P('/upload?path='+encodeURIComponent(d+f.name),f);const s=document.createElement('div');s.textContent=(r.ok?'✓ ':'✕ ')+d+f.name;if($('#fl').textContent==='поки нічого')$('#fl').textContent='';$('#fl').prepend(s)}};
$('#drop').onclick=()=>$('#fin').click();$('#fin').onchange=e=>put([...e.target.files]);ondragover=e=>{e.preventDefault();$('#drop').classList.add('on')};ondragleave=()=>$('#drop').classList.remove('on');ondrop=e=>{e.preventDefault();$('#drop').classList.remove('on');put([...e.dataTransfer.files]);$('[data-t=files]').click()};
if(['#term','#files'].includes(location.hash))$(`[data-t=${location.hash.slice(1)}]`).click();
</script></body></html>"""


class H(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a): pass

    def reply(self, body, ct):
        self.send_response(200); self.send_header("Content-Type", ct); self.send_header("Cache-Control", "no-store")
        self.send_header("Content-Length", str(len(body))); self.end_headers(); self.wfile.write(body)

    def args(self):
        q = self.path.split("?", 1)[1] if "?" in self.path else ""
        return dict(urllib.parse.parse_qsl(q))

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
        if self.headers.get("Origin", f"http://{self.headers.get('Host')}") != f"http://{self.headers.get('Host')}": return self.send_error(403)      # чужа сторінка не керує емулятором
        a, p = self.args(), self.path.split("?")[0]; body = self.rfile.read(min(int(self.headers.get("Content-Length") or 0), 64 << 20))
        if p == "/key": L.emu_key(int(a["k"]), int(a["d"]), 0)
        elif p == "/set": L.emu_set(a["w"].encode(), int(a["v"]))
        elif p == "/pc":
            b = ctypes.create_string_buffer(65536); L.emu_pc(body.replace(b"\n", b" "), b, 65536); return self.reply(b.value, "text/plain; charset=utf-8")
        elif p == "/upload":
            root = os.path.realpath(os.path.join(DATA, "fs")); f = os.path.realpath(os.path.join(root, a["path"].lstrip("/")))
            if not f.startswith(root + os.sep): return self.send_error(400)
            os.makedirs(os.path.dirname(f), exist_ok=True); open(f, "wb").write(body)
        self.reply(b"ok", "text/plain")


if __name__ == "__main__":
    print(f"GameOS емулятор: http://127.0.0.1:{PORT}   (Ctrl+C — вийти)")
    try:
        http.server.ThreadingHTTPServer(("127.0.0.1", PORT), H).serve_forever()
    except KeyboardInterrupt:
        L.emu_stop()
