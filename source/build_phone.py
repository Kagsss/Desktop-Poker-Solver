# Builds the phone page (index.html) from the shared source. Run inside the source folder: python3 build_phone.py out_folder
import json,base64,sys,os,subprocess
out=sys.argv[1]; os.makedirs(out,exist_ok=True)
t=open('index.template.html').read(); js=open('app.js').read()
safe=lambda s:s.replace('</','<\\/')
SW='''if("serviceWorker" in navigator&&/^https?:$/.test(location.protocol)){navigator.serviceWorker.register("sw.js").then(()=>{if(!self.crossOriginIsolated&&!sessionStorage.getItem("pfs_r")){const go=()=>{sessionStorage.setItem("pfs_r","1");location.reload()};if(navigator.serviceWorker.controller)go();else navigator.serviceWorker.addEventListener("controllerchange",go)}}).catch(()=>{})}'''
b64=lambda f:base64.b64encode(open(f,'rb').read()).decode()
h=t.replace('/*CSS*/',open('app.css').read())
h=h.replace('"/*WASM_ST*/"','"'+b64('phone_engine/st.wasm')+'"').replace('"/*WASM_MT*/"','"'+b64('phone_engine/mt.wasm')+'"')
h=h.replace('/*LIB*/',safe(open('library.json').read())).replace('/*WORKER*/',safe(json.dumps(open('worker.js').read())))
assert js.count('/*SW*/')==1
h=h.replace('/*APP*/',safe(js.replace('/*SW*/',SW)))
open(out+'/pre_mtt.html','w').write(h)
if os.path.exists('mtt/mtt.json'): subprocess.check_call([sys.executable,'mtt/inject.py',out+'/pre_mtt.html','mtt/mtt.json',out+'/index.html'])
else: open(out+'/index.html','w',encoding='utf8').write(h)
os.remove(out+'/pre_mtt.html')
for f in ('sw.js','manifest.webmanifest','icon-192.png','icon-512.png'): open(out+'/'+f,'wb').write(open(f,'rb').read())
print('phone page',os.path.getsize(out+'/index.html'))
