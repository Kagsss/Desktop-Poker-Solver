// Solver worker. One copy runs the solve; in the multi-core build it starts helper copies of itself that share its memory.
let X=null,MEM=null,INFO=null,stopFlag=false,helpers=[],idle=[],nextTid=1;
const dv=()=>new DataView(MEM.buffer);
const str=(p,n)=>new TextDecoder().decode(new Uint8Array(MEM.buffer,p,n).slice());
function imports(){
 const w={environ_get:()=>0,environ_sizes_get:(a,b)=>{dv().setUint32(a,0,true);dv().setUint32(b,0,true);return 0},
  clock_time_get:(id,pr,ptr)=>{dv().setBigUint64(ptr,BigInt(Math.round(performance.now()*1e6)),true);return 0},
  fd_close:()=>0,fd_prestat_get:()=>8,fd_prestat_dir_name:()=>8,fd_seek:()=>70,
  fd_write:(fd,iov,n,pw)=>{let t=0;const d=dv();for(let i=0;i<n;i++)t+=d.getUint32(iov+8*i+4,true);d.setUint32(pw,t,true);return 0},
  proc_exit:c=>{throw new Error("engine stopped ("+c+")")},sched_yield:()=>0};
 return{wasi_snapshot_preview1:w,env:{memory:MEM,js_die:(p,n)=>{throw{die:str(p,n)}}},
  wasi:{"thread-spawn":arg=>{const h=idle.pop();if(!h)return -1;const tid=nextTid++;h.postMessage({cmd:"run",tid,arg});return tid}}}}
function sharedMemory(initPages){for(const mx of [65535,49152,32768,24576,16384,8192]){try{return new WebAssembly.Memory({initial:initPages,maximum:mx,shared:true})}catch(e){}}throw{die:"This device would not give the solver shared memory."}}
async function solve(m){
 const t0=performance.now(),secs=()=>(performance.now()-t0)/1000;stopFlag=false;
 let threads=Math.max(1,m.threads|0),mt=m.mt&&threads>1;
 // several trees may be offered, biggest first: take the first that fits the memory limit
 let pick=0;const spots=m.spots||[m.spot];
 if(spots.length>1){const modS=new WebAssembly.Module(m.wasmST);
  for(pick=0;pick<spots.length;pick++){const x=new WebAssembly.Instance(modS,imports()).exports;MEM=x.memory;x._initialize();
   const e=new TextEncoder().encode(spots[pick]),q=x.e_malloc(e.length+1);new Uint8Array(MEM.buffer,q,e.length).set(e);
   const b=JSON.parse(str(x.e_init(q,e.length,1),x.e_outlen())).bytes;if(b<=m.memLimit)break}
  if(pick==spots.length)pick=spots.length-1;MEM=null}
 m.spot=spots[pick];
 const wantMt=mt,wantThreads=threads;
 for(;;){const last=pick>=spots.length-1;let ok=0;mt=wantMt;threads=wantThreads;
  if(mt){try{
    const mod=new WebAssembly.Module(m.wasmMT);MEM=sharedMemory(1024);
    const url=m.selfUrl||URL.createObjectURL(new Blob([m.src],{type:"text/javascript"}));
    await Promise.all(Array.from({length:threads-1},()=>new Promise((res,rej)=>{const h=new Worker(url);helpers.push(h);
      h.onmessage=e=>{if(e.data.cmd=="ready"){idle.push(h);res()}else if(e.data.cmd=="err")postMessage({cmd:"error",msg:e.data.msg})};h.onerror=e=>rej(new Error("helper failed"));
      h.postMessage({cmd:"boot",mod,mem:MEM})})));
    X=new WebAssembly.Instance(mod,imports()).exports;
   }catch(e){if(e&&e.die)throw e;helpers.forEach(h=>h.terminate());helpers=[];idle=[];mt=false;X=null}}
  if(!mt){threads=1;const inst=new WebAssembly.Instance(new WebAssembly.Module(m.wasmST),imports());X=inst.exports;MEM=X.memory}
  X._initialize();
  const enc=new TextEncoder().encode(spots[pick]),p=X.e_malloc(enc.length+1)>>>0;new Uint8Array(MEM.buffer,p,enc.length).set(enc);
  const ip=X.e_init(p,enc.length,threads)>>>0;INFO=JSON.parse(str(ip,X.e_outlen()));INFO.threads=threads;INFO.tier=pick;
  const mb=(INFO.bytes/1048576).toFixed(0);
  if(INFO.bytes>m.memLimit)throw{die:"This tree needs "+mb+" MB and the limit is "+(m.memLimit/1048576).toFixed(0)+" MB. Raise the memory limit, narrow the ranges, or start from the turn."};
  postMessage({cmd:"info",info:INFO});
  try{ok=X.e_alloc()}catch(e){if(e&&e.die)throw e;ok=0}
  if(ok)break;
  if(last)throw{die:"Your phone would not give the solver "+mb+" MB for this tree. Narrow the ranges or start from the turn."};
  helpers.forEach(h=>h.terminate());helpers=[];idle=[];X=null;MEM=null;pick++}       // the phone refused the memory: try the next smaller tree
 postMessage({cmd:"ready",secs:secs()});
 if(m.bench){X.e_iterate();const b0=performance.now();for(let k=0;k<m.bench;k++)X.e_iterate();postMessage({cmd:"bench",rate:(performance.now()-b0)/1000/m.bench,threads,mb:INFO.bytes/1048576});return}
 // An accuracy check costs about as much as one and a half iterations, so instead of checking every 10 the solver
 // estimates from the last two checks when the target will be reached and checks shortly before that.
 let it=0,score=null,last=performance.now(),next=m.checkEvery||10,pIt=0,pSc=0;const every=m.checkEvery||10;
 while(it<m.maxIters&&!stopFlag){it=X.e_iterate();
  if(it>=next||it==m.maxIters){score=X.e_exploit();postMessage({cmd:"progress",it,secs:secs(),score});if(score<=m.target)break;
   let gap=every;
   if(pIt&&score<pSc&&m.target>0){const k=Math.log(pSc/score)/Math.log(it/pIt),pred=it*Math.pow(score/m.target,1/k);if(k>0.2&&isFinite(pred))gap=Math.max(5,Math.min(40,Math.ceil((pred-it)*0.85)))}
   pIt=it;pSc=score;next=it+gap}
  else postMessage({cmd:"progress",it,secs:secs()});
  if(performance.now()-last>80){await new Promise(r=>setTimeout(r,0));last=performance.now()}}
 const solveSecs=secs();postMessage({cmd:"finishing",it,secs:solveSecs});
 if(score===null||stopFlag)score=X.e_exploit();
 X.e_finish();
 let usage=[];try{usage=JSON.parse(str(X.e_usage()>>>0,X.e_outlen()))}catch(e){}
 postMessage({cmd:"done",it,secs:solveSecs,total:secs(),score,ev:[X.e_ev(0),X.e_ev(1)],stopped:stopFlag,mem:MEM.buffer.byteLength,usage})}
function get(keys){const out={},tr=[];
 for(const k of keys){const a=k.split(":");let ptr,len;
  if(a[0]=="r"){const n=INFO.nodes[+a[1]];ptr=X.e_rec(+a[1],+a[2])>>>0;len=INFO.hands[n.p].length*(1+2*n.c.length)}
  else{ptr=X.e_aux(+a[1],+a[2],+a[3])>>>0;len=INFO.hands[+a[1]].length*3}
  if(!ptr){out[k]=null;continue}const f=new Float32Array(len);f.set(new Float32Array(MEM.buffer,ptr,len));out[k]=f;tr.push(f.buffer)}
 return[out,tr]}
onmessage=e=>{const m=e.data;
 if(m.cmd=="solve")solve(m).catch(err=>postMessage({cmd:"error",msg:err&&err.die?err.die:(err&&err.message?(/memory|allocation/i.test(err.message)&&!/out of bounds/i.test(err.message)?"Your phone ran out of memory for this tree. Use fewer bet sizes or start from the turn.":"Solver error: "+err.message):"Solver error")}));
 else if(m.cmd=="stop")stopFlag=true;
 else if(m.cmd=="get"){const[out,tr]=get(m.keys);postMessage({cmd:"data",id:m.id,out},tr)}
 else if(m.cmd=="boot"){MEM=m.mem;try{X=new WebAssembly.Instance(m.mod,imports()).exports;postMessage({cmd:"ready"})}catch(err){postMessage({cmd:"err",msg:"helper: "+err.message})}}
 else if(m.cmd=="run"){try{X.wasi_thread_start(m.tid,m.arg)}catch(err){const msg=err&&err.die?err.die:"Solver thread error: "+(err&&err.message);postMessage({cmd:"err",msg});
  try{const bc=new BroadcastChannel("pfs-solver");bc.postMessage({cmd:"error",msg});bc.close()}catch(e){}}}};      // the solver thread is blocked waiting for this helper, so tell the page directly
