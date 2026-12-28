// Desktop build: the engine is a native program on this computer, reached over a local port. One engine process per solve.
const NATIVE=/*NATIVE_INFO*/null;
if(NATIVE)fetch("/reset",{method:"POST"}).catch(()=>{});
class NativeWorker{
 constructor(){this.onmessage=null;this.onerror=null;this.base=null;this.stopFlag=false;this.dead=false}
 emit(m){if(!this.dead&&this.onmessage)this.onmessage({data:m})}
 async rpc(path,body){const r=await fetch(this.base+path,{method:"POST",body:body===undefined?"":body});if(!r.ok)throw{die:await r.text()};return r}
 async spawn(){const r=await fetch("/spawn",{method:"POST"});if(!r.ok)throw{die:"Could not start a solver process."};this.base="http://"+location.hostname+":"+(await r.text()).trim()}
 quit(){const b=this.base;this.base=null;if(b)return fetch(b+"/quit",{method:"POST"}).catch(()=>{})}
 postMessage(m){
  if(m.cmd=="solve")this.solve(m).catch(err=>{if(this.dead)return;this.emit({cmd:"error",msg:err&&err.die?err.die:"Solver error: "+(err&&err.message?err.message:err)})});
  else if(m.cmd=="stop")this.stopFlag=true;
  else if(m.cmd=="get")this.get(m).catch(()=>this.emit({cmd:"data",id:m.id,out:{}}))}
 async solve(m){
  const t0=performance.now(),secs=()=>(performance.now()-t0)/1000,spots=m.spots,mbs=b=>(b/1048576).toFixed(0);let INFO=null;
  // several trees may be offered, biggest first: take the first that fits the memory limit
  for(let pick=0;pick<spots.length;pick++){const last=pick==spots.length-1;
   await this.spawn();if(this.dead){this.quit();return}
   INFO=JSON.parse(await(await this.rpc("/init?threads="+m.threads,spots[pick])).text());INFO.threads=m.threads;INFO.tier=pick;
   if(INFO.bytes>m.memLimit){if(last)throw{die:"This tree needs "+mbs(INFO.bytes)+" MB and the limit is "+mbs(m.memLimit)+" MB. Raise the memory limit, use fewer bet sizes, or narrow the ranges."};await this.quit();continue}
   this.emit({cmd:"info",info:INFO});
   if((await(await this.rpc("/alloc")).text()).trim()=="1")break;
   if(last)throw{die:"This computer would not give the solver "+mbs(INFO.bytes)+" MB for this tree. Use fewer bet sizes or narrower ranges."};
   await this.quit()}
  this.INFO=INFO;{const dm=await(await this.rpc("/device")).text();if(dm)this.emit({cmd:"device",msg:dm})}
  this.emit({cmd:"ready",secs:secs()});
  const num=async p=>+(await(await this.rpc(p)).text());
  // An accuracy check costs about as much as one and a half iterations, so the solver estimates from the last two
  // checks when the target will be reached and checks shortly before that.
  let it=0,score=null,next=m.checkEvery||10,pIt=0,pSc=0;const every=m.checkEvery||10;
  while(it<m.maxIters&&!this.stopFlag&&!this.dead){it=await num("/iterate");
   if(it>=next||it==m.maxIters){score=await num("/exploit");this.emit({cmd:"progress",it,secs:secs(),score});if(score<=m.target)break;
    let gap=every;
    if(pIt&&score<pSc&&m.target>0){const k=Math.log(pSc/score)/Math.log(it/pIt),pred=it*Math.pow(score/m.target,1/k);if(k>0.2&&isFinite(pred))gap=Math.max(5,Math.min(40,Math.ceil((pred-it)*0.85)))}
    pIt=it;pSc=score;next=it+gap}
   else this.emit({cmd:"progress",it,secs:secs()})}
  if(this.dead)return;
  const solveSecs=secs();this.emit({cmd:"finishing",it,secs:solveSecs});
  if(score===null||this.stopFlag)score=await num("/exploit");
  await this.rpc("/finish");
  const ev=JSON.parse(await(await this.rpc("/ev")).text());
  let usage=[];try{usage=JSON.parse(await(await this.rpc("/usage")).text())}catch(e){}
  this.emit({cmd:"done",it,secs:solveSecs,total:secs(),score,ev,stopped:this.stopFlag,mem:INFO.bytes,usage})}
 async get(m){const buf=await(await this.rpc("/get",m.keys.join("\n"))).arrayBuffer(),dv=new DataView(buf),out={};let off=0;
  for(const k of m.keys){const len=dv.getUint32(off,true);off+=4;if(!len){out[k]=null;continue}out[k]=new Float32Array(buf.slice(off,off+4*len));off+=4*len}
  this.emit({cmd:"data",id:m.id,out})}
 terminate(){this.dead=true;this.quit()}}
const mkWorker=()=>NATIVE?new NativeWorker():new Worker(workerUrl());
