// ---------------------------------------------------------------- saved flop-list runs: the all-flops report, and opening a saved flop
// A run is a folder of saved flops made by "Run a flop list". Each file holds the flop and every turn; rivers are solved when picked.
let SV={runs:[],run:null,dec:0,sort:"w",dir:-1,tex:"all",timer:0};
const svNum=(x,d)=>x==null||!isFinite(x)?"-":x.toFixed(d===undefined?1:d);
function svTex(f){const r=[f[0],f[2],f[4]],s=[f[1],f[3],f[5]],ns=new Set(s).size,nr=new Set(r).size,hi=Math.max(...r.map(x=>RK.indexOf(x)));
 return{suit:ns==1?"mono":ns==2?"two":"rain",paired:nr<3,hi:hi==12?"A":hi>=10?"KQ":hi>=8?"JT":"low"}}
const SVTEX=[["all","All flops"],["rain","Rainbow"],["two","Two-tone"],["mono","Monotone"],["paired","Paired"],["unpaired","Unpaired"],["A","Ace high"],["KQ","K or Q high"],["JT","J or T high"],["low","9 high or lower"]];
function svKeep(f){const t=svTex(f),k=SV.tex;return k=="all"||t.suit==k||(k=="paired"&&t.paired)||(k=="unpaired"&&!t.paired)||t.hi==k}
function svDecName(d){const steps=d.line?d.line.split(" ").map(x=>{const [p,l]=x.split(":");return p+" "+act(l).short.toLowerCase()}):[];return(steps.length?steps.join(", ")+": ":"")+d.player+" to act"}
async function svOpen(){show("sv");$("svBody").innerHTML='<p class="note">Loading saved solves.</p>';await svRefresh()}
async function svRefresh(){clearTimeout(SV.timer);
 try{SV.runs=await(await fetch("/saved")).json()}catch(e){$("svBody").innerHTML='<p class="note">Saved solves are only available in the desktop app.</p>';return}
 if(!SV.runs.find(r=>r.run==SV.run)){SV.run=SV.runs.length?SV.runs[0].run:null;SV.dec=-1}
 svDraw();
 if($("sv").classList.contains("on")&&SV.runs.some(r=>r.total&&r.flops.length<r.total))SV.timer=setTimeout(()=>{if($("sv").classList.contains("on"))svRefresh()},20000)}
function svDraw(){const body=$("svBody");
 if(!SV.runs.length){$("svRuns").innerHTML="";body.innerHTML='<div class="panel"><b>No saved solves yet.</b><p class="note">On the setup screen, set up a spot and tap "Run a flop list". Each flop is saved as it finishes and shows up here.</p></div>';return}
 $("svRuns").innerHTML=SV.runs.map(r=>'<button class="chip'+(r.run==SV.run?" on":"")+'" data-svrun="'+esc(r.run)+'">'+esc(r.run)+'</button>').join("");
 const run=SV.runs.find(r=>r.run==SV.run),F=run.flops;
 if(!F.length){body.innerHTML='<div class="panel"><b>0 of '+run.total+' flops saved.</b><p class="note">This run has started and is solving its first flop in its own window. Flops show up here as they finish; the list refreshes by itself.</p></div>';return}
 const decs=F[0].meta.flop||[];
 if(SV.dec<0||SV.dec>=decs.length){let best=0,br=-1;decs.forEach((d,i)=>{if(d.actions.length>1&&d.reach>br){br=d.reach;best=i}});SV.dec=best}
 const D0=decs[SV.dec],labels=D0?D0.actions.map(a=>a[0]):[],cols=labels.length?colors(labels):[];
 const rows=F.filter(x=>svKeep(x.flop)).map(x=>{const m=x.meta,d=(m.flop||[])[SV.dec];return{flop:x.flop,w:m.weight,ev0:m.ev[0],ev1:m.ev[1],sc:m.score,reach:d?d.reach:0,dev:d?d.ev:0,fr:d?d.actions.map(a=>a[1]):labels.map(()=>0)}});
 let W=0,E0=0,E1=0,M=0,DE=0;const tot=labels.map(()=>0);
 for(const r of rows){W+=r.w;E0+=r.w*r.ev0;E1+=r.w*r.ev1;M+=r.w*r.reach;DE+=r.w*r.reach*r.dev;r.fr.forEach((f,a)=>tot[a]+=r.w*r.reach*f)}
 const key=SV.sort,val=r=>key=="flop"?-"AKQJT98765432".indexOf(r.flop[0])*100-"AKQJT98765432".indexOf(r.flop[2]):key=="w"?r.w:key=="ev0"?r.ev0:key=="ev1"?r.ev1:key=="dev"?r.dev:r.fr[+key.slice(1)]||0;
 rows.sort((a,b)=>(val(a)-val(b))*SV.dir||a.flop.localeCompare(b.flop));
 const names=run.names&&run.names.length==2?run.names:["OOP","IP"],th=(k,l)=>'<th data-svsort="'+k+'" style="cursor:pointer;white-space:nowrap">'+l+(SV.sort==k?(SV.dir<0?" ▼":" ▲"):"")+'</th>';
 let h='<div class="panel"><div class="row" style="gap:14px;flex-wrap:wrap"><div class="fact"><b>'+F.length+(run.total&&run.total>F.length?" of "+run.total:"")+'</b><span>flops saved</span></div>'
  +'<div class="fact"><b>'+rows.length+'</b><span>shown</span></div><div class="fact"><b>'+(W?svNum(E0/W,2):"-")+'</b><span>EV '+esc(names[0])+'</span></div><div class="fact"><b>'+(W?svNum(E1/W,2):"-")+'</b><span>EV '+esc(names[1])+'</span></div></div>'
  +(run.total&&run.total>F.length?'<p class="note" style="margin:8px 0 0">This run is not finished. The list refreshes as flops are saved; totals cover the flops saved so far.</p>':"")+'</div>';
 h+='<div class="panel"><div class="small dim" style="margin-bottom:6px">Flop decision</div><div class="chips">'+decs.map((d,i)=>d.actions.length>1?'<button class="chip'+(i==SV.dec?" on":"")+'" data-svdec="'+i+'">'+esc(svDecName(d))+'</button>':"").join("")+'</div>'
  +(D0&&M?'<div style="margin-top:10px">'+bar(tot,cols,M)+'</div><div class="small" style="margin-top:6px">'+labels.map((l,a)=>'<span style="margin-right:12px"><i class="sw" style="background:'+cols[a]+'"></i>'+act(l).long+" <b>"+svNum(tot[a]/M*100)+'%</b></span>').join("")+'<span class="dim">EV '+svNum(DE/M,2)+'</span></div><div class="small dim" style="margin-top:4px">Weighted by how often each flop is dealt and how often this decision comes up.</div>':"")+'</div>';
 h+='<div class="panel"><div class="chips" style="margin-bottom:8px">'+SVTEX.map(([k,l])=>'<button class="chip'+(SV.tex==k?" on":"")+'" data-svtex="'+k+'">'+l+'</button>').join("")+'</div>'
  +'<div class="scroll" style="max-height:none"><table class="svt"><tr>'+th("flop","Flop")+th("w","Weight")+th("ev0","EV "+esc(names[0]))+th("ev1","EV "+esc(names[1]))+labels.map((l,a)=>th("a"+a,act(l).short)).join("")+'<th style="text-align:left;min-width:90px">Strategy</th>'+th("dev","EV here")+'<th>Accuracy</th></tr>';
 for(const r of rows)h+='<tr data-svflop="'+r.flop+'" style="cursor:pointer"><td class="ph">'+cardsOf(r.flop).map(mini).join("")+'</td><td>'+r.w+'</td><td>'+svNum(r.ev0,2)+'</td><td>'+svNum(r.ev1,2)+'</td>'+r.fr.map(f=>'<td>'+svNum(f*100)+'</td>').join("")+'<td>'+bar(r.fr,cols,1)+'</td><td>'+svNum(r.dev,2)+'</td><td>'+svNum(r.sc,2)+'%</td></tr>';
 h+='</table></div><p class="note">Tap a flop to open it. Tap a column to sort. Numbers under the actions are percentages.</p></div>';
 body.innerHTML=h}
// half-precision number to a normal one
const H2F=(()=>{const t=new Float32Array(65536);for(let i=0;i<65536;i++){const s=i&0x8000?-1:1,e=(i>>10)&31,m=i&1023;t[i]=e==0?s*m*Math.pow(2,-24):e==31?(m?NaN:s*Infinity):s*(1+m/1024)*Math.pow(2,e-15)}return t})();
function svParse(buf){const dv=new DataView(buf),u8=new Uint8Array(buf),td=new TextDecoder();if(td.decode(u8.subarray(0,4))!="PFS1")throw new Error("This file is not a saved flop.");
 let off=4;const str=()=>{const n=dv.getUint32(off,true);off+=4;const s=td.decode(u8.subarray(off,off+n));off+=n;return s};
 const meta=JSON.parse(str()),info=JSON.parse(str()),spot=str(),cnt=dv.getUint32(off,true);off+=4;const data={};
 for(let i=0;i<cnt;i++){const kind=String.fromCharCode(u8[off]),p=u8[off+1],node=dv.getUint32(off+2,true),slot=dv.getUint32(off+6,true),rows=dv.getUint32(off+10,true),nh=dv.getUint32(off+14,true);off+=18;
  const out=new Float32Array(rows*nh),sparse=kind=="R"||kind=="A";let idx=null;      // sparse records list which hands are kept; the rest stay 0
  if(sparse){idx=[];for(let h=0;h<nh;h++)if(u8[off+(h>>3)]>>(h&7)&1)idx.push(h);off+=(nh+7)>>3}
  const m=sparse?idx.length:nh,at=sparse?j=>idx[j]:j=>j;
  for(let r=0;r<rows;r++){const enc=u8[off++];
   if(enc==0){for(let j=0;j<m;j++)out[r*nh+at(j)]=dv.getFloat32(off+4*j,true);off+=4*m}
   else if(enc==2){for(let j=0;j<m;j++)out[r*nh+at(j)]=u8[off+j]/255;off+=m}
   else{for(let j=0;j<m;j++)out[r*nh+at(j)]=H2F[u8[off+2*j]|u8[off+2*j+1]<<8];off+=2*m}}
  data[kind=="r"||kind=="R"?"r:"+node+":"+slot:"a:"+p+":"+node+":"+slot]=out}
 return{meta,info,spot,data}}
// the bet sizes a saved flop was solved with, so a river picked from it is solved the same way
function svSizes(spot,names){const kv={};for(const l of spot.split("\n")){const c=l.indexOf("#"),s=c>=0?l.slice(0,c):l,e=s.indexOf("=");if(e>0)kv[s.slice(0,e).trim().toLowerCase()]=s.slice(e+1).trim()}
 const nm=names.map(n=>n.toLowerCase()),sizes={cap:+(kv.raise_cap||2)},donk={},donkSz={};
 for(const st of STREETS){sizes[st]=[0,1].map(p=>kv[st+"_bet_"+nm[p]]??kv[st+"_bet"]??"").concat([0,1].map(p=>kv[st+"_raise_"+nm[p]]??kv[st+"_raise"]??""));
  const d=kv[st+"_donk"];donk[st]=d===undefined||d!=="";donkSz[st]=d||""}
 return{sizes,donk,donkSz,thr:+(kv.allin_threshold||0.67),prevAgg:kv.prev_aggressor===undefined?-1:+kv.prev_aggressor}}
class SavedWorker{constructor(data){this.data=data;this.onmessage=null}
 postMessage(m){if(m.cmd=="get"){const out={};for(const k of m.keys)out[k]=this.data[k]||null;setTimeout(()=>{if(this.onmessage)this.onmessage({data:{cmd:"data",id:m.id,out}})},0)}}
 terminate(){}}
async function svFlop(run,flop){try{const r=await fetch("/savedfile?run="+encodeURIComponent(run)+"&flop="+encodeURIComponent(flop));if(!r.ok)throw new Error(await r.text());
  const f=svParse(await r.arrayBuffer()),I=f.info,sz=svSizes(f.spot,I.names);
  Object.assign(I,{ev:f.meta.ev,score:f.meta.score,iters:f.meta.iters,secs:f.meta.secs,stopped:false,prevAgg:sz.prevAgg,threads:1,tier:0});I.exportDepth=Math.min(I.exportDepth,f.meta.turns?1:0);
  const w=new SavedWorker(f.data),ses={w,D:I,cache:{},path:[],pend:{},rid:0,sub:false,thin:"",dyn:"",saved:Object.assign(sz,{run,flop})};
  w.onmessage=ev=>{const d=ev.data;if(d.cmd=="data"&&ses.pend[d.id]){ses.pend[d.id](d.out);delete ses.pend[d.id]}};
  SS.forEach(s=>s.w.terminate());SS=[ses];openSession();$("backBtn").textContent="Saved"}
 catch(e){$("svBody").insertAdjacentHTML("afterbegin",'<p class="note" style="color:#ff9a8f">'+esc(e.message||String(e))+'</p>')}}
// run a later-street solve with the saved flop's own sizes, then put the setup screen's sizes back
function withSaved(sv,fn){const keep={sizes:ST.sizes,donk:ST.donk,donkSz:ST.donkSz,thr:ST.thr,dyn:ST.dyn.on};
 try{ST.sizes=sv.sizes;ST.donk=sv.donk;ST.donkSz=sv.donkSz;ST.thr=sv.thr;ST.dyn.on=false;return fn()}finally{ST.sizes=keep.sizes;ST.donk=keep.donk;ST.donkSz=keep.donkSz;ST.thr=keep.thr;ST.dyn.on=keep.dyn}}
// a river picked inside a saved flop: solve it straight away
function autoRiver(){if(!S||!S.saved||SS.length!=1)return;const {cur,dealt}=state(),n=D.nodes[cur];if(dealt.length!=2||n.t!=0||n.d!=2||!(D.stack-Math.max(...n.cm)>1e-9))return;S.auto=1;subSolve()}

// ---------------------------------------------------------------- start a flop-list run from the setup screen
function runListSheet(){try{readSetup();if(isPLO())throw new Error("Flop lists are for NL Hold'em.");for(const p of [0,1])if(rangeCombos(RANGES[p])<=0)throw new Error(ST.names[p]+" has an empty range.")}catch(e){return flash(e.message)}
 const fl=szList(ST.sizes.flop[0]).map(x=>"b"+x).join(" "),def=(ST.spotName+(ST.forceBet?" - range bet":"")+" "+fl).replace(/[^A-Za-z0-9 ._-]/g,"").replace(/\s+/g," ").trim();
 $("rlName").value=def;$("rlLists").innerHTML=Object.keys(FLOPLISTS).map(k=>'<button class="chip'+(k=="184"?" on":"")+'" data-rllist="'+k+'">'+k+' flops</button>').join("");
 $("rlSum").innerHTML="<b>"+esc(ST.spotName)+"</b>, pot "+ST.pot+", stack "+ST.stack+"<br>Flop "+fl+(ST.forceBet?" (forced bet from "+esc(ST.names[ST.pfr])+")":"")+", stops under "+ST.target+"% of pot, at most "+ST.iters+" iterations";
 $("rlErr").textContent="";sheet("shRun")}
async function runListGo(){const name=$("rlName").value.replace(/[^A-Za-z0-9 ._-]/g,"").replace(/\s+/g," ").trim(),list=(document.querySelector("[data-rllist].on")||{dataset:{}}).dataset.rllist||"184";
 if(!name)return $("rlErr").textContent="Give the run a name.";
 try{const T=tiers(ST.sizes)[0],spot=spotText(["2c","3d","4h"],ST.pot,ST.stack,ST.names,RANGES.map(r=>r.text),T.sz,ST.pfr).split("\n").filter(l=>!/^board\s*=/.test(l)).join("\n");
  const job="run_name = "+name+"\nrun_target = "+ST.target+"\nrun_max_iterations = "+ST.iters+"\nrun_threads = "+ST.cores+"\nrun_memory_mb = "+ST.mem+"\nrun_save_turns = "+($("rlTurns").checked?1:0)+"\n"+spot+"\n";
  // how much memory one flop of this tree needs, before anything is started
  {const first=FLOPLISTS[list].split("\n")[0].split(":")[0],pr=await fetch("/spawn",{method:"POST"});if(pr.ok){const base="http://"+location.hostname+":"+(await pr.text()).trim();
    try{const ir=await fetch(base+"/init?threads=1",{method:"POST",body:"board = "+first.match(/../g).join(" ")+"\n"+spot});if(!ir.ok)throw new Error(await ir.text());const mb=JSON.parse(await ir.text()).bytes/1048576;
     if(mb>ST.mem)throw new Error("Each flop of this tree needs "+mb.toFixed(0)+" MB and the memory limit is "+ST.mem+" MB. Use fewer bet sizes or raises, then start the run again.")}
    finally{fetch(base+"/quit",{method:"POST"}).catch(()=>{})}}}
  const r=await fetch("/runlist?name="+encodeURIComponent(name),{method:"POST",body:FLOPLISTS[list]+"\n===JOB===\n"+job});if(!r.ok)throw new Error(await r.text());
  sheet(null);SV.run=name;SV.dec=-1;svOpen()}catch(e){$("rlErr").textContent=e.message||String(e)}}
document.addEventListener("click",e=>{const t=e.target.closest("button,[data-svflop],[data-svsort]");if(!t)return;const d=t.dataset;
 if(t.id=="savedBtn")svOpen();else if(t.id=="svBack"){clearTimeout(SV.timer);show("setup");drawSetup()}else if(t.id=="svReload")svRefresh();
 else if(d.svrun){SV.run=d.svrun;SV.dec=-1;svDraw()}else if(d.svdec!==undefined){SV.dec=+d.svdec;if(SV.sort[0]=="a")SV.sort="w";svDraw()}else if(d.svtex){SV.tex=d.svtex;svDraw()}
 else if(d.svsort){if(SV.sort==d.svsort)SV.dir=-SV.dir;else{SV.sort=d.svsort;SV.dir=-1}svDraw()}
 else if(d.svflop)svFlop(SV.run,d.svflop);
 else if(t.id=="runListBtn")runListSheet();else if(d.rllist){for(const b of document.querySelectorAll("[data-rllist]"))b.classList.toggle("on",b===t)}else if(t.id=="rlGo")runListGo()});
