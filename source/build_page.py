import json,re
t=open('index.template.html').read(); js=open('app.js').read(); css=open('app.css').read()
def rep(a,b,cnt=1):
    global js
    assert js.count(a)==cnt,(a,js.count(a)); js=js.replace(a,b)
rep('const MT_OK=typeof SharedArrayBuffer!=="undefined"&&self.crossOriginIsolated===true,HC=Math.max(1,navigator.hardwareConcurrency||4);',
    'const MT_OK=NATIVE?true:typeof SharedArrayBuffer!=="undefined"&&self.crossOriginIsolated===true,HC=NATIVE?NATIVE.cores:Math.max(1,navigator.hardwareConcurrency||4);')
rep('mem:!MT_OK?600:(navigator.deviceMemory||4)>=8?1500:800','mem:NATIVE?NATIVE.memMB:!MT_OK?600:(navigator.deviceMemory||4)>=8?1500:800')
rep('new Worker(workerUrl())','mkWorker()',2)
rep('$("tuneRow").style.display=MT_OK&&HC>2?"":"none"','$("tuneRow").style.display=MT_OK&&HC>2&&!NATIVE?"":"none"')
# river spots: asked from the engine by their real cards
rep('function keyOf(id,n,dealt){return n.d>D.exportDepth?null:','function keyOf(id,n,dealt){if(NATIVE&&n.d==2&&D.exportDepth==1&&dealt.length==2)return id+"_"+dealt[0]+dealt[1];return n.d>D.exportDepth?null:')
rep('function baseKey(k){const m=k.match(KRE);','const KR2=/^(a(\\d)_)?(\\d+)_(..)(..)$/;\nfunction baseKey(k){if(KR2.test(k))return k;const m=k.match(KRE);')
rep('function wkey(k){const m=k.match(KRE),','function wkey(k){const r=k.match(KR2);if(r)return r[1]?"A:"+r[2]+":"+r[3]+":"+r[4]+":"+r[5]:"R:"+r[3]+":"+r[4]+":"+r[5];const m=k.match(KRE),')

# desktop: several flop sizes at once, and the full tree by default
rep('+(Z.flop[0].trim()==k&&Z.flop[1].trim()==k?" on":"")+','+((NATIVE?szList(Z.flop[0]).includes(k):Z.flop[0].trim()==k&&Z.flop[1].trim()==k)?" on":"")+')
rep('else if(d.flop){readSetupSafe();ST.sizes.flop[0]=ST.sizes.flop[1]=d.flop;save();drawSetup()}',
    'else if(d.flop){readSetupSafe();if(NATIVE){let l=szList(ST.sizes.flop[0]).filter(x=>FLOPS.includes(x));l=l.includes(d.flop)?l.filter(x=>x!=d.flop):l.concat(d.flop);if(!l.length)l=[d.flop];l.sort((a,b)=>a-b);ST.sizes.flop[0]=ST.sizes.flop[1]=l.join(", ")}else ST.sizes.flop[0]=ST.sizes.flop[1]=d.flop;save();drawSetup()}')
rep('flopMode:"fast",donk:','flopMode:NATIVE?"detailed":"fast",donk:')
rep(' $("fmode").innerHTML=',' if(NATIVE)$("flopRow").firstElementChild.textContent="Flop bet sizes: tap to switch each one on or off";\n $("fmode").innerHTML=')
js=js.replace("The tree may be too big for this phone's memory.","The tree may be too big for this computer's memory.")
js=js.replace('/*SW*/','')
# flop-list runs and saved solves (desktop only)
lists={}
for n in ('25','49','95','184'): lists[n]=open('flops/PulseGTO_%s_flops.txt'%n).read().strip()
js+='\nconst FLOPLISTS='+json.dumps(lists)+';\n'+open('saved.js').read()+'\nif(NATIVE)$("savedPanel").style.display="";\n'
if js.startswith('"use strict";'): js='"use strict";\n'+open('native.js').read()+js[len('"use strict";'):]
else: js=open('native.js').read()+js
css+='''
.svt td,.svt th{padding:5px 8px;text-align:right}.svt td.ph,.svt th:first-child{text-align:left}.svt td.ph{font-weight:700;white-space:nowrap}.svt tr:hover td{background:rgba(255,255,255,.05)}
#sv.screen{max-width:1100px}

/* desktop: grid on the left, numbers on the right */
@media(min-width:1100px){
 .screen{max-width:760px}
 #res.screen{max-width:1320px}
 #res #main{display:grid;grid-template-columns:minmax(520px,620px) minmax(420px,1fr);column-gap:20px;align-items:start}
 #res #who{grid-area:1/1}#res #modes{grid-area:2/1}#res #pbar{grid-area:2/1}#res #grid{grid-area:3/1}#res #legend{grid-area:4/1}
 #res #vs{grid-area:1/2/3/3;margin-top:0!important;align-self:start}
 #res #ptabs{grid-area:3/2;align-self:start}
 #res #detail{grid-area:3/2/6/3;margin-top:46px;align-self:start}
}
'''
safe=lambda s:s.replace('</','<\\/')
h=t.replace('/*CSS*/',css).replace('"/*WASM_ST*/"','""').replace('"/*WASM_MT*/"','""')
h=h.replace('/*LIB*/',safe(open('library.json').read())).replace('/*WORKER*/','""').replace('/*APP*/',safe(js))
h=h.replace('<link rel="manifest" href="manifest.webmanifest">\n','')
assert ')PAGEHTML"' not in h and '/*NATIVE_INFO*/null' in h
open('page_pre_mtt.html','w').write(h)
import subprocess,sys,os
if os.path.exists('mtt/mtt.json'): subprocess.check_call([sys.executable,'mtt/inject.py','page_pre_mtt.html','mtt/mtt.json','page.html'])
else: open('page.html','w',encoding='utf8').write(h)      # no tournament charts: they are not part of the public source
h=open('page.html',encoding='utf8').read(); os.remove('page_pre_mtt.html')
assert ')PAGEHTML"' not in h
open('page.cpp','w').write('const char* PAGE_HTML = R"PAGEHTML('+h+')PAGEHTML";\n')
print('page',len(h))
