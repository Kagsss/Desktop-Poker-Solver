"use strict";
const R="AKQJT98765432",RK="23456789TJQKA",SU="cdhs",GL={c:"♣",d:"♦",h:"♥",s:"♠"},$=id=>document.getElementById(id);
const STREETS=["flop","turn","river"],SNAME={flop:"Flop",turn:"Turn",river:"River"};
const NAT=typeof NATIVE!="undefined"&&!!NATIVE,GAMES=[["nlh","NL Hold'em"],["plo4","PLO4"],["plo5","PLO5"],["plo6","PLO6"]],GK={nlh:2,plo4:4,plo5:5,plo6:6};
const cardsOf=h=>h.match(/../g),hasCard=(h,c)=>{for(let k=0;k<h.length;k+=2)if(h[k]==c[0]&&h[k+1]==c[1])return true;return false};
const MT_OK=typeof SharedArrayBuffer!=="undefined"&&self.crossOriginIsolated===true,HC=Math.max(1,navigator.hardwareConcurrency||4);
const cardH=(c,cls)=>'<span class="card k'+SU.indexOf(c[1])+" "+(cls||"")+'">'+c[0]+GL[c[1]]+'</span>';
const mini=c=>c[0]+'<span class="m'+SU.indexOf(c[1])+'">'+GL[c[1]]+'</span>';
const esc=s=>String(s).replace(/[&<>"]/g,c=>({"&":"&amp;","<":"&lt;",">":"&gt;",'"':"&quot;"}[c]));
function b64buf(s){const b=atob(s),u=new Uint8Array(b.length);for(let i=0;i<b.length;i++)u[i]=b.charCodeAt(i);return u.buffer}
let WURL=null;const workerUrl=()=>WURL||(WURL=URL.createObjectURL(new Blob([WORKER_SRC],{type:"text/javascript"})));
function show(id){for(const s of document.querySelectorAll(".screen"))s.classList.toggle("on",s.id==id);window.scrollTo(0,0)}
function sheet(id){for(const s of document.querySelectorAll(".sheet"))s.classList.toggle("on",s.id==id);$("shade").classList.toggle("on",!!id)}
let flashT=0;function flash(msg){const e=$("serr");e.textContent=msg;e.style.display="block";clearTimeout(flashT);flashT=setTimeout(()=>e.style.display="none",15000)}

// ---------------------------------------------------------------- ranges
function cellName(i){const r=Math.floor(i/13),c=i%13;return r==c?R[r]+R[c]:r<c?R[r]+R[c]+"s":R[c]+R[r]+"o"}
const cellCombos=i=>{const r=Math.floor(i/13),c=i%13;return r==c?6:r<c?4:12};
// The exact combos of one grid cell, in a fixed order, higher card first.
function cellList(i){const r=Math.floor(i/13),c=i%13,o=[];if(r==c){for(let a=0;a<4;a++)for(let b=a+1;b<4;b++)o.push(R[r]+SU[a]+R[r]+SU[b])}else if(r<c){for(let a=0;a<4;a++)o.push(R[r]+SU[a]+R[c]+SU[a])}else{for(let a=0;a<4;a++)for(let b=0;b<4;b++)if(a!=b)o.push(R[c]+SU[a]+R[r]+SU[b])}return o}
const CELLS=Array.from({length:169},(_,i)=>cellList(i)),uniform=a=>a.every(x=>x==a[0]);
// Range text from exact combo weights: a cell whose combos all match is written as a class, any other cell combo by combo.
function comboText(r){const out=[];for(let i=0;i<169;i++){const a=r.cw[i];if(uniform(a)){if(a[0]>0)out.push(cellName(i)+(a[0]<0.9995?":"+(+a[0].toFixed(3)):""))}else a.forEach((x,k)=>{if(x>0)out.push(CELLS[i][k]+(x<0.99995?":"+(+x.toFixed(4)):""))})}return out.join(",")}
function setCell(r,i,x){r.cw[i].fill(x);r.w[i]=x;r.raw=r.cw.some(a=>!uniform(a));r.text=r.raw?comboText(r):rangeText(r.w)}
function parseRange(text){const w=new Float32Array(169),cw=CELLS.map(l=>new Float32Array(l.length));let raw=false;
 const v=ch=>RK.indexOf(ch.toUpperCase());
 const setC=(hi,lo,ty,x)=>{const a=12-hi,b=12-lo;if(hi==lo){cw[a*14].fill(x);return}if(ty!=2)cw[a*13+b].fill(x);if(ty!=1)cw[b*13+a].fill(x)};
 const cls=t=>{const m=t.match(/^([2-9TJQKA])([2-9TJQKA])([so])?$/i);if(!m)return null;let a=v(m[1]),b=v(m[2]);if(a<b)[a,b]=[b,a];const ty=m[3]?(m[3].toLowerCase()=="s"?1:2):0;if(a==b&&ty)return null;return[a,b,ty]};
 for(let tok of text.split(/[,\s]+/)){if(!tok)continue;let x=1;const col=tok.indexOf(":");
  if(col>=0){x=parseFloat(tok.slice(col+1));tok=tok.slice(0,col);if(!(x>=0&&x<=1))throw new Error("Weight must be between 0 and 1: "+tok)}
  const cm=tok.match(/^([2-9TJQKA])([cdhs])([2-9TJQKA])([cdhs])$/i);
  if(cm){raw=true;let a=v(cm[1]),b=v(cm[3]),sa=cm[2].toLowerCase(),sb=cm[4].toLowerCase();if(a<b||(a==b&&SU.indexOf(sa)>SU.indexOf(sb))){[a,b]=[b,a];[sa,sb]=[sb,sa]}const su=sa==sb;if(a==b&&su)throw new Error("Not a hand: "+tok);const i=a==b?(12-a)*14:su?(12-a)*13+(12-b):(12-b)*13+(12-a);
   cw[i][CELLS[i].indexOf(RK[a]+sa+RK[b]+sb)]=x;continue}      // an exact combo sets just that combo, as the engine reads it
  const d=tok.indexOf("-");
  if(d>=0){const A=cls(tok.slice(0,d)),B=cls(tok.slice(d+1));if(!A||!B||A[2]!=B[2])throw new Error("Can't read: "+tok);
   if(A[0]==A[1]&&B[0]==B[1])for(let r=Math.min(A[0],B[0]);r<=Math.max(A[0],B[0]);r++)setC(r,r,0,x);
   else if(A[0]==B[0]&&A[0]!=A[1]&&B[0]!=B[1])for(let r=Math.min(A[1],B[1]);r<=Math.max(A[1],B[1]);r++)setC(A[0],r,A[2],x);
   else throw new Error("Can't read: "+tok);continue}
  const plus=tok.endsWith("+");if(plus)tok=tok.slice(0,-1);const C=cls(tok);if(!C)throw new Error("Can't read: "+tok);
  if(!plus)setC(C[0],C[1],C[2],x);else if(C[0]==C[1])for(let r=C[0];r<=12;r++)setC(r,r,0,x);else for(let r=C[1];r<C[0];r++)setC(C[0],r,C[2],x)}
 for(let i=0;i<169;i++){let t=0;for(const x of cw[i])t+=x;w[i]=t/cw[i].length}
 return{w,cw,raw,text:text.trim()}}
function rangeText(w){const out=[];for(let i=0;i<169;i++)if(w[i]>0)out.push(cellName(i)+(w[i]<0.9995?":"+(+w[i].toFixed(3)):""));return out.join(",")}
const rangeCombos=r=>{if(r.plo)return r.text.split(/[,;\s]+/).filter(Boolean).length;let n=0;for(let i=0;i<169;i++)n+=r.w[i]*cellCombos(i);return n};
const mkRange=t=>{const r=parseRange(t);if(!r.raw)r.text=rangeText(r.w);return r};

// ---------------------------------------------------------------- setup state
const CASH={flop:["30","30","60, allin","60, allin"],turn:["33, 50, 75, 150","33, 50, 75, 150","60, allin","60, allin"],river:["33, 50, 75, 150, allin","50, 75, 150, allin","60, allin","60, allin"],cap:3};
const TARGETS=[2.5,1,0.5,0.25],TARGETS2=[0.25,0.1,0.05],clone=o=>JSON.parse(JSON.stringify(o));
let FLOPS=["30","50","75"];
// Omaha defaults: pot-limit sizes, and a placeholder range until real preflop ranges are loaded
const PLOSZ={flop:["50","50","100","100"],turn:["50, 100","50, 100","100","100"],river:["50, 100","50, 100","100","100"],cap:1},PLODEF="AA**,KK**,QQ**,JJ**,AK**$ds,KQJ*,QJT*,JT9*,T98*,987*";
const PLOHELP="Omaha range. AhKhQsJs is one exact hand. AA** is every hand with two aces, KQJT every suit combination (* is any card). Add $ds, $ss or $r for double-suited, single-suited or rainbow, and :0.5 for a weight. Separate entries with commas or new lines.";
const szList=v=>v.split(/[,\s%]+/).filter(Boolean);
const szShow=v=>szList(v).map(t=>/^a/i.test(t)?"all-in":"b"+t).join(" ")||"none";
const one=v=>{const l=szList(v).filter(t=>!/^a/i.test(t));return l.includes("75")?"75":l[Math.floor(l.length/2)]||(szList(v).length?"allin":"")};
// A flop solve with every turn and river size is too big for a phone, so later streets are thinned until the tree fits.
function tiers(Z){const mk=(f,note)=>{const z=clone(Z);f(z);return{sz:z,note}},nr=z=>{z.river[2]=z.river[3]=""},r1=z=>{z.river[0]=one(z.river[0]);z.river[1]=one(z.river[1]);nr(z)},t1=z=>{z.turn[0]=one(z.turn[0]);z.turn[1]=one(z.turn[1])};
 // Detailed: at most three turn bet sizes (smallest, middle, largest), one river size plus all-in, and all-in as the only river raise
 const t3=v=>{const l=szList(v),s=l.filter(t=>!/^a/i.test(t));if(s.length<=3)return v;const k=[s[0],one(v),s[s.length-1]];return l.filter(t=>/^a/i.test(t)||k.includes(t)).join(", ")},ra=v=>{const o=one(v);return o&&!/^a/i.test(o)?o+", allin":o},dt=z=>{z.turn[0]=t3(z.turn[0]);z.turn[1]=t3(z.turn[1]);z.river[0]=ra(z.river[0]);z.river[1]=ra(z.river[1]);for(const i of[2,3])if(szList(z.river[i]).length)z.river[i]="allin"};
 return[{sz:Z,note:""},mk(nr,"no river raises"),mk(dt,"three turn sizes, one river size plus all-in, all-in river raises"),mk(r1,"one river size"),mk(z=>{r1(z);z.turn[2]=z.turn[3]=""},"one river size, no turn raises"),mk(z=>{r1(z);t1(z)},"one turn size and one river size"),mk(z=>{r1(z);t1(z);z.turn[2]=z.turn[3]=""},"one turn size and one river size, no turn raises")]}
// Flop trees to try, biggest first: Fast is the lightest only; Balanced starts at full turn sizes and raises with one river size; Detailed starts at three turn sizes with a river size, all-in and all-in river raises.
// The first two entries (everything, and no river raises) are not used by any mode: the full tree took about 70 minutes on a single-raised flop. Flop-list runs still use entry 0.
function modeTiers(){const T=tiers(ST.sizes);return ST.flopMode=="fast"?[T[T.length-1]]:ST.flopMode=="balanced"?T.slice(3):T.slice(2)}
// Pot and stack for a library line. Plain 3-bet and 4-bet pots use the cash-game sizes below; everything else keeps the pack's numbers.
function autoPot(s){const a=s.n.split(", ").map(x=>x.split(" ")),kinds=a.map(x=>x[1]).join(" "),agg=a.length>=2?a[a.length-2][0]:"",ip=agg==s.pl[1];
 const dead=1.5-(s.pl.includes("SB")?0.5:0)-(s.pl.includes("BB")?1:0);
 if(kinds=="open 3bet call"){if(ip)return{pot:16+dead,stack:92};const pot=agg=="SB"?20.5:agg=="BB"?24.5:null;if(pot)return{pot,stack:+(100-(pot-dead)/2).toFixed(2)}}
 if(kinds=="open 3bet 4bet call"){const to=ip?22:25,cold=!s.pl.includes(a[0][0])?2.5:0;return{pot:+(2*to+dead+cold).toFixed(2),stack:100-to}}      // cold: the opener folded and left the open raise in the pot
 return{pot:s.pot,stack:s.stack}}
function pfrOf(s){const a=s.n.split(", ").map(x=>x.split(" ")).filter(x=>x[1]!="call");const i=s.pl.indexOf(a[a.length-1][0]);return i<0?1:i}
const DEF_OOP="22-99,A2s-A9s,K2s-KJs,Q2s-QJs,J4s-JTs,T6s-T9s,96s-98s,85s-87s,75s-76s,64s-65s,53s-54s,43s,A2o-AJo,K8o-KQo,Q9o-QJo,J9o-JTo,T9o,98o";
const DEF_IP="22+,A2s+,K2s+,Q5s+,J7s+,T7s+,97s+,86s+,75s+,65s,54s,A7o+,K9o+,QTo+,JTo";
let ST={board:["Qs","Jh","2h"],pot:5.5,stack:97.5,names:["BB","BTN"],rt:[DEF_OOP,DEF_IP],sizes:clone(CASH),showSizes:false,thr:0.67,target:0.5,target2:0.1,flopMode:"fast",donk:{flop:false,turn:false,river:true},donkSz:{flop:"",turn:"",river:""},forceBet:false,dyn:{on:false,keep:2,riv1:false,rivAI:true,turn:"33, 50, 75, 100, 150, 200",river:"25, 50, 75, 100, 150, allin"},pfr:1,iters:500,
 cores:MT_OK?HC:1,mem:!MT_OK?600:(navigator.deviceMemory||4)>=8?1500:800,spotName:"BTN open, BB call",spotSub:"SRP, 2.5x open"};
{const d=LIB[0].spots.find(x=>x.n=="BTN open, BB call");if(d){const ap=autoPot(d);ST.pot=ap.pot;ST.stack=ap.stack;ST.names=d.pl.slice();ST.rt=d.r.slice();ST.pfr=pfrOf(d)}}
let RANGES=[];
try{const s=JSON.parse(localStorage.getItem("pfs_setup5")||"null");if(s&&s.board&&s.rt&&s.sizes){const keep={mem:ST.mem};if(!(MT_OK&&s.cores>=1&&s.cores<=HC))keep.cores=ST.cores;Object.assign(ST,s,keep)}}catch(e){}
function save(){try{localStorage.setItem("pfs_setup5",JSON.stringify(ST))}catch(e){}}
if(!ST.dyn)ST.dyn={on:false,keep:2,riv1:false,rivAI:true,turn:"33, 50, 75, 100, 150, 200",river:"25, 50, 75, 100, 150, allin"};if(!ST.capV2){ST.capV2=1;if(ST.sizes.cap==1)ST.sizes.cap=2}if(!ST.capV3){ST.capV3=1;const fix=(g)=>{if(!g||!g.sizes)return;if(g.sizes.cap==2)g.sizes.cap=3;[2,3].forEach(i=>{if(String(g.sizes.flop[i]).trim()=="60")g.sizes.flop[i]="60, allin"});["turn","river"].forEach(st=>[0,1].forEach(i=>{g.sizes[st][i]=String(g.sizes[st][i]).replace(/\b133\b/g,"150").split(",").map(x=>x.trim()).filter((x,k,a)=>x&&a.indexOf(x)==k).join(", ")}))};if(!GK[ST.game]||ST.game=="nlh")fix(ST);if(ST.saved&&ST.saved.nlh)fix(ST.saved.nlh)}if(ST.dyn.riv1===undefined)ST.dyn.riv1=false;if(ST.dyn.rivAI===undefined)ST.dyn.rivAI=true;if(!["fast","balanced","detailed"].includes(ST.flopMode))ST.flopMode="fast";if(!TARGETS.includes(ST.target))ST.target=0.5;if(!TARGETS2.includes(ST.target2))ST.target2=0.1;if(!ST.donk)ST.donk={flop:false,turn:false,river:true};if(!ST.donkSz)ST.donkSz={flop:"",turn:"",river:""};if(ST.donkSz.flop===undefined)ST.donkSz.flop="";
if(!NAT||!GK[ST.game])ST.game="nlh";const isPLO=()=>GK[ST.game]>2;if(isPLO())FLOPS=["33","50","75","100"];
function gameDefault(g){const lab=GAMES.find(x=>x[0]==g)[1],r=PLODEF.split(",").map(t=>t.replace(/^[^$:]+/,m=>m+"*".repeat(GK[g]-4))).join(",");
 return{rt:[r,r],sizes:clone(PLOSZ),names:["BB","BTN"],spotName:"Custom "+lab+" spot",spotSub:"Type or paste the two ranges",pot:7.5,stack:96.5,pfr:1,donk:{flop:false,turn:false,river:true},donkSz:{flop:"",turn:"",river:""}}}
// Each game keeps its own ranges, sizes, pot and stack.
function setGame(g){if(g==ST.game||!GK[g])return;readSetupSafe();const keep=["rt","sizes","names","spotName","spotSub","pot","stack","pfr","donk","donkSz"];ST.saved=ST.saved||{};ST.saved[ST.game]=clone(Object.fromEntries(keep.map(k=>[k,ST[k]])));
 ST.game=g;Object.assign(ST,clone(ST.saved[g]||gameDefault(g)));FLOPS=isPLO()?["33","50","75","100"]:["30","50","75"];initRanges();save();drawSetup()}
function ploRangeKeep(){if(isPLO()&&$("shRange").classList.contains("on"))RANGES[rEd]={plo:true,text:$("rText").value.trim()}}
function initRanges(){RANGES=ST.rt.map(t=>{if(isPLO())return{plo:true,text:t};try{return mkRange(t)}catch(e){return mkRange("")}})}

function drawSetup(){
 $("coreNote").textContent="v33 · "+(MT_OK?HC+" cores":"1 core");
 $("spotName").textContent=ST.spotName;$("spotSub").textContent=ST.spotSub;$("libBtn").style.display=isPLO()?"none":"";
 $("gamePanel").style.display=NAT?"":"none";$("games").innerHTML=GAMES.map(([k,l])=>'<button class="chip'+(ST.game==k?" on":"")+'" data-game="'+k+'">'+l+'</button>').join("");
 $("gameNote").textContent=isPLO()?"Pot-limit: no bet or raise is bigger than the pot, and a hand uses exactly two of its hole cards. Every street stops at the flop accuracy target below.":"";
 const b=ST.board;$("boardBtn").innerHTML=[0,1,2,3,4].map(i=>b[i]?cardH(b[i]):'<span class="card empty">'+(i<3?"":"+")+'</span>').join("");
 $("pot").value=ST.pot;$("stack").value=ST.stack;
 for(const p of [0,1]){$("rn"+p).textContent=ST.names[p];const n=rangeCombos(RANGES[p]);$("rc"+p).textContent=RANGES[p].plo?n+(n==1?" range entry":" range entries"):n.toFixed(1)+" combos"+(RANGES[p].raw?", exact combos from a previous solve":"")}
 const Z=ST.sizes,flopOn=b.length<=3;$("flopRow").style.display=flopOn?"":"none";
 $("presets").innerHTML=FLOPS.map(k=>'<button class="chip'+(Z.flop[0].trim()==k&&Z.flop[1].trim()==k?" on":"")+'" data-flop="'+k+'">b'+k+'</button>').join("");
 const same=(x,y)=>x.replace(/\s/g,"")==y.replace(/\s/g,""),ln=(st,k)=>same(Z[st][0],Z[st][1])?"<div><span class='dim'>"+SNAME[st]+", both:</span> "+szShow(Z[st][0])+"</div>":[0,1].map(q=>"<div><span class='dim'>"+SNAME[st]+" "+esc(ST.names[q])+":</span> "+szShow(Z[st][q])+"</div>").join("");
 $("szSum").innerHTML=(b.length<=4?ln("turn"):"")+ln("river")+"<div><span class='dim'>Raises:</span> "+(Z.cap>0?STREETS.slice(Math.max(0,Math.min(2,b.length-3))).map(st=>st+" "+([...new Set([Z[st][2],Z[st][3]].flatMap(szList))].map(x=>/^a/i.test(x)?"all-in":x+"%").join(", ")||"none")).join("; ")+" ("+Z.cap+" per street)":"none")+"</div>";
 $("custom").style.display=ST.showSizes?"":"none";$("szEdit").textContent=ST.showSizes?"Hide sizes":"Edit sizes";
 const first=Math.max(0,Math.min(2,b.length-3)),lab=["bet","bet","raise","raise"];
 $("sizes").innerHTML=STREETS.slice(first).map(s=>'<div class="small" style="margin:8px 0 4px"><b>'+SNAME[s]+'</b></div><div class="sz">'+[0,2,1,3].map(k=>'<div class="field"><label for="sz_'+s+k+'">'+esc(ST.names[k%2])+" "+lab[k]+'</label><input type="text" id="sz_'+s+k+'" data-sz="'+s+'" data-k="'+k+'" value="'+esc(ST.sizes[s][k])+'" autocapitalize="off" autocomplete="off"></div>').join("")+'</div>').join("");
 $("cap").value=ST.sizes.cap;$("thr").value=ST.thr;
 $("fmode").innerHTML=[["fast","Fast"],["balanced","Balanced"],["detailed","Detailed"]].map(([k,l])=>'<button class="chip'+(ST.flopMode==k?" on":"")+'" data-fmode="'+k+'">'+l+'</button>').join("");
 $("targets2").innerHTML=TARGETS2.map(t=>'<button class="chip'+(ST.target2==t?" on":"")+'" data-target2="'+t+'">'+t+'%</button>').join("");
 $("donks").innerHTML=STREETS.slice(Math.max(0,Math.min(2,b.length-3))).map(s=>'<label class="chk"><input type="checkbox" data-dk="'+s+'"'+(ST.donk[s]?" checked":"")+'> '+SNAME[s]+' donk bets</label>'+(ST.donk[s]?'<div class="field" style="margin:0 0 8px 30px"><label for="dz_'+s+'">'+SNAME[s]+' donk sizes (empty: same as the bet sizes)</label><input type="text" id="dz_'+s+'" data-dz="'+s+'" value="'+esc(ST.donkSz[s])+'" autocapitalize="off" autocomplete="off"></div>':"")).join("")
  +(b.length<=3?'<label class="chk"><input type="checkbox" data-fb="1"'+(ST.forceBet?" checked":"")+'> Force '+esc(ST.names[ST.pfr])+' (preflop raiser) to bet the flop: range-bet study</label>':"")
  +'<label class="chk"><input type="checkbox" data-dyn="1"'+(ST.dyn.on?" checked":"")+'> Dynamic sizing on turn and river: find the best sizes</label>'
  +(ST.dyn.on?'<div style="margin:0 0 8px 30px"><div class="chips" style="margin-bottom:8px">'+[1,2].map(k=>'<button class="chip'+(ST.dyn.keep==k?" on":"")+'" data-dkeep="'+k+'">Keep '+k+(k>1?" sizes":" size")+'</button>').join("")+'</div>'
   +["turn","river"].map(st=>'<div class="field" style="margin-bottom:6px"><label for="dc_'+st+'">'+SNAME[st]+' sizes to choose from</label><input type="text" id="dc_'+st+'" data-dc="'+st+'" value="'+esc(ST.dyn[st])+'" autocapitalize="off" autocomplete="off"></div>').join("")
   +'<label class="chk"><input type="checkbox" data-dopt="riv1"'+(ST.dyn.riv1?" checked":"")+'> River: keep one size only</label><label class="chk"><input type="checkbox" data-dopt="rivAI"'+(ST.dyn.rivAI?" checked":"")+'> River: keep all-in as well</label>'
   +'<p class="note" style="margin:0">Used when a solve starts on the turn or river, including turns picked from a flop solve. It runs a quick solve with every size listed, keeps the ones each player uses most, then solves with those. The Keep choice sets the turn. The river keeps two sizes plus all-in unless you change the two boxes above.</p></div>':"")
  +'<p class="note" style="margin:2px 0 0">A donk is the out-of-position player betting into the last aggressor'+(b.length<=3?" (on the flop, into the preflop raiser: "+esc(ST.names[ST.pfr])+")":"")+'. Everyone else bets as normal.</p>';
 $("targets").innerHTML=TARGETS.map(t=>'<button class="chip'+(ST.target==t?" on":"")+'" data-target="'+t+'">'+t+'%</button>').join("");
 $("iters").value=ST.iters;$("cores").value=ST.cores;$("cores").disabled=!MT_OK;$("cores").max=HC;$("mem").value=ST.mem;
 $("solveBtn").textContent="Solve";$("tuneRow").style.display=MT_OK&&HC>2?"":"none";}
function readSetup(){ST.pot=parseFloat($("pot").value);ST.stack=parseFloat($("stack").value);ST.sizes.cap=Math.max(0,parseInt($("cap").value)||0);ST.thr=parseFloat($("thr").value)||0.67;
 ST.iters=Math.max(10,parseInt($("iters").value)||500);ST.cores=MT_OK?Math.max(1,Math.min(HC,parseInt($("cores").value)||1)):1;ST.mem=Math.max(50,parseInt($("mem").value)||500);
 for(const i of document.querySelectorAll("[data-sz]"))ST.sizes[i.dataset.sz][+i.dataset.k]=i.value;for(const i of document.querySelectorAll("[data-dz]"))ST.donkSz[i.dataset.dz]=i.value;for(const i of document.querySelectorAll("[data-dc]"))ST.dyn[i.dataset.dc]=i.value;ST.rt=RANGES.map(r=>r.text);save()}
function checkSizes(v){for(const t of v.split(/[,\s%]+/)){if(!t)continue;const l=t.toLowerCase();if(l=="allin"||l=="a"||l=="all-in")continue;if(!/^\d+(\.\d+)?$/.test(t)||!(parseFloat(t)>0))throw new Error("Bet size not understood: "+t+". Use numbers like 33 or 62.5, or allin.")}return v}
function spotText(board,pot,stack,names,rtext,SZ,prevAgg){SZ=SZ||ST.sizes;const nm=names.map(n=>n.replace(/[^A-Za-z0-9]/g,"")||"P"),L=[];if(nm[0].toLowerCase()==nm[1].toLowerCase()){nm[0]+="1";nm[1]+="2"}
 if(isPLO())L.push("game = "+ST.game);
 L.push("board = "+board.join(" "),"pot = "+pot,"stack = "+stack,"range_"+nm[0]+" = "+rtext[0],"range_"+nm[1]+" = "+rtext[1]);
 for(const s of STREETS){const z=SZ[s];L.push(s+"_bet_"+nm[0].toLowerCase()+" = "+checkSizes(z[0]),s+"_bet_"+nm[1].toLowerCase()+" = "+checkSizes(z[1]),s+"_raise_"+nm[0].toLowerCase()+" = "+checkSizes(z[2]),s+"_raise_"+nm[1].toLowerCase()+" = "+checkSizes(z[3]))}
 for(const s of STREETS){if(!ST.donk[s])L.push(s+"_donk = ");else if(ST.donkSz[s]&&ST.donkSz[s].trim())L.push(s+"_donk = "+checkSizes(ST.donkSz[s]))}
 L.push("prev_aggressor = "+(prevAgg===undefined?-1:prevAgg));
 if(ST.forceBet&&board.length==3&&(prevAgg===0||prevAgg===1))L.push("force_bet = "+prevAgg);
 L.push("allin_threshold = "+ST.thr,"raise_cap = "+SZ.cap,"compression = "+(board.length>(isPLO()?4:3)?0:1),"dither = 1");return L.join("\n")}

// board picker
function drawPick(){const b=ST.board;$("pickRow").innerHTML=[0,1,2,3,4].map(i=>b[i]?cardH(b[i]):'<span class="card empty"></span>').join("");
 let h="";for(const s of "shdc")for(const r of R){const c=r+s,on=b.includes(c);h+='<button class="k'+SU.indexOf(s)+(on?" on":"")+'" data-card="'+c+'">'+r+'</button>'}$("pick").innerHTML=h}
// library
let libPack=0,libType="SRP";
function drawLib(){$("packs").innerHTML=LIB.map((p,i)=>'<button class="chip'+(i==libPack?" on":"")+'" data-pack="'+i+'">'+p.label+'</button>').join("");
 const types=[...new Set(LIB[libPack].spots.map(s=>s.t))];if(!types.includes(libType))libType=types[0];
 const TN={SRP:"Single-raised",["3BP"]:"3-bet",["4BP"]:"4-bet",["5BP"]:"5-bet"};
 $("types").innerHTML=types.map(t=>'<button class="chip'+(t==libType?" on":"")+'" data-type="'+t+'">'+(TN[t]||t)+'</button>').join("");
 $("libList").innerHTML=LIB[libPack].spots.map((s,i)=>s.t!=libType?"":'<button data-spot="'+i+'"><span class="grow">'+esc(s.n)+'<br><span class="small dim">'+s.pl[0]+" vs "+s.pl[1]+", pot "+autoPot(s).pot+", stack "+autoPot(s).stack+'</span></span></button>').join("")}
// range editor
let rEd=0,painting=null;
function drawRange(){const r=RANGES[rEd];$("rTitle").textContent=ST.names[rEd]+" range";let h="";
 const P=!!r.plo;$("rNL").style.display=P?"none":"";$("rApply").style.display=P?"none":"";$("rLabel").textContent=P?PLOHELP:"Range as text (AA, TT+, 99-66, ATs+, KQs:0.5)";$("rText").style.minHeight=P?"300px":"";
 if(P){$("rgrid").innerHTML="";$("rText").value=r.text;return}
 for(let i=0;i<169;i++)h+='<div class="cell'+(r.w[i]>0?"":" off")+'" data-i="'+i+'"><span class="nm">'+cellName(i)+'</span>'+(r.w[i]>0?'<span class="fill" style="height:'+r.w[i]*100+'%"></span>'+(r.w[i]<0.995?'<span class="val">'+Math.round(r.w[i]*100)+'</span>':""):"")+'</div>';
 $("rgrid").innerHTML=h;$("rText").value=r.text;$("rCount").textContent=rangeCombos(r).toFixed(1)+" combos"}
function paint(el){const c=el&&el.closest&&el.closest("#rgrid .cell");if(!c)return;const i=+c.dataset.i,r=RANGES[rEd];if(painting.seen.has(i))return;painting.seen.add(i);
 if(painting.val===null)painting.val=r.w[i]==painting.brush?0:painting.brush;setCell(r,i,painting.val);drawRange()}

// ---------------------------------------------------------------- solving
let SS=[],S=null,D=null,RUN=null;
function startSolve(spec){
 const tgt=spec.target||(spec.board.length>3&&!isPLO()?ST.target2:ST.target),mxi=spec.board.length>3&&ST.iters==500&&!isPLO()?3000:ST.iters;      // 500 is the untouched default: turns and rivers then get 3000; any other value is used as typed
 const w=new Worker(workerUrl());RUN={w,spec,first:null,t0:performance.now(),tgt};
 $("runTitle").textContent=spec.stage||"Solving";$("runBoard").innerHTML=spec.board.map(c=>cardH(c)).join("");$("runInfo").textContent="Building the tree";$("runScore").textContent="-";$("runTarget").textContent="target "+tgt+"%";
 $("runBar").style.width="0";$("runNote").textContent="";$("runIt").textContent="0";$("runSecs").textContent="0.0";$("runRate").textContent="-";$("stopBtn").textContent="Stop and view";$("stopBtn").disabled=false;show("run");
 w.onmessage=e=>{const m=e.data;if(RUN==null||RUN.w!==w)return;
  if(m.cmd=="info"){RUN.info=m.info;$("runInfo").textContent=m.info.nAct+" decision points, "+(m.info.bytes/1048576).toFixed(0)+" MB, "+m.info.threads+(m.info.threads>1?" cores":" core")+", "+m.info.hands[0].length+" vs "+m.info.hands[1].length+" combos";RUN.note=spec.notes[m.info.tier]||"";$("runNote").textContent=RUN.note?"This flop solve uses lighter later streets ("+RUN.note+"). Your full turn and river sizes are solved when you pick a turn card.":""}
  else if(m.cmd=="progress"){$("runIt").textContent=m.it;$("runSecs").textContent=m.secs.toFixed(1);$("runRate").textContent=(m.secs/m.it).toFixed(m.secs/m.it<1?3:2);
   if(m.score!==undefined){$("runScore").textContent=m.score.toFixed(m.score<1?3:2)+"%";if(RUN.first===null)RUN.first=Math.max(m.score,RUN.tgt*1.01);
    const f=Math.log(RUN.first/Math.max(m.score,1e-9))/Math.log(RUN.first/RUN.tgt);$("runBar").style.width=Math.max(0,Math.min(1,f))*100+"%"}}
  else if(m.cmd=="finishing"){$("stopBtn").textContent="Finishing";$("stopBtn").disabled=true}
  else if(m.cmd=="done"&&spec.onDone&&m.stopped){w.terminate();RUN=null;if(spec.sub){show("res");resNote("Stopped while finding sizes. Nothing was solved.")}else{show("setup");flash("Stopped while finding sizes. Nothing was solved.")}}
  else if(m.cmd=="done"&&spec.onDone){w.terminate();RUN=null;try{spec.onDone(m)}catch(err){if(spec.sub){show("res");resNote(err.message)}else{show("setup");flash(err.message)}}}
  else if(m.cmd=="done"){const I=RUN.info;Object.assign(I,{ev:m.ev,score:m.score,iters:m.it,secs:m.secs,stopped:m.stopped});
   I.prevAgg=spec.prevAgg;const ses={w,D:I,cache:{},path:[],pend:{},rid:0,sub:!!spec.sub,thin:RUN.note||"",dyn:spec.dyn||"",b:spec.b||null,sz:spec.sz||null};w.onmessage=ev=>{const d=ev.data;if(d.cmd=="data"&&ses.pend[d.id]){ses.pend[d.id](d.out);delete ses.pend[d.id]}};
   if(!spec.sub){SS.forEach(s=>s.w.terminate());SS=[]}else if(spec.replace&&SS.length>1)SS.pop().w.terminate();SS.push(ses);RUN=null;openSession()}
  else if(m.cmd=="error")failRun(m.msg)};
 w.onerror=e=>{w.terminate();if(RUN&&RUN.w===w){RUN=null;const msg="The solver stopped unexpectedly. The tree may be too big for this phone's memory.";if(spec.sub){show("res");resNote(msg)}else{show("setup");flash(msg)}}};
 w.postMessage({cmd:"solve",spots:spec.spots,threads:ST.cores,mt:MT_OK&&ST.cores>1,wasmST:b64buf(WASM_ST),wasmMT:MT_OK?b64buf(WASM_MT):null,src:WORKER_SRC,memLimit:ST.mem*1048576,target:tgt,maxIters:mxi,checkEvery:10})}
function openSession(){S=SS[SS.length-1];D=S.D;mode=mode||"strat";who=null;sel=null;filt=null;blkA=null;tab="hand";$("backBtn").textContent=SS.length>1?"Back":S.saved?"Saved":"Setup";show("res");render()}
function solveClick(){try{readSetup();if(ST.board.length<3)throw new Error("Pick at least 3 board cards.");if(!(ST.pot>0))throw new Error("Pot must be more than 0.");if(!(ST.stack>=0))throw new Error("Enter the stack behind.");
  for(const p of [0,1])if(rangeCombos(RANGES[p])<=0)throw new Error(ST.names[p]+" has an empty range.");
  $("serr").style.display="none";if(ST.board.length>3){launch({board:ST.board,pot:ST.pot,stack:ST.stack,names:ST.names,rt:RANGES.map(r=>r.text),prevAgg:-1,sub:false});return}let T=modeTiers();const pa=ST.board.length==3?ST.pfr:-1;startSolve({spots:T.map(t=>spotText(ST.board,ST.pot,ST.stack,ST.names,RANGES.map(r=>r.text),t.sz,pa)),notes:T.map(t=>t.note),board:ST.board,prevAgg:pa})}catch(e){flash(e.message)}}

// ---------------------------------------------------------------- tune for this phone
function benchOne(spots,threads){return new Promise(res=>{const w=new Worker(workerUrl());let done=false;const fin=v=>{if(!done){done=true;w.terminate();res(v)}};
 w.onmessage=e=>{if(e.data.cmd=="bench")fin(e.data);else if(e.data.cmd=="error")fin(null)};w.onerror=()=>fin(null);setTimeout(()=>fin(null),180000);
 w.postMessage({cmd:"solve",bench:5,spots,threads,mt:threads>1,wasmST:b64buf(WASM_ST),wasmMT:b64buf(WASM_MT),src:WORKER_SRC,memLimit:ST.mem*1048576,target:0,maxIters:6,checkEvery:99})})}
async function tune(){const out=$("tuneOut"),btn=$("tuneBtn");try{readSetup();if(ST.board.length<3)throw new Error("Pick a board first.");
  let T=modeTiers();const spots=ST.board.length>3?[spotText(ST.board,ST.pot,ST.stack,ST.names,RANGES.map(r=>r.text),ST.sizes,-1)]:T.map(t=>spotText(ST.board.slice(0,3),ST.pot,ST.stack,ST.names,RANGES.map(r=>r.text),t.sz,ST.pfr));
  const cand=[...new Set([HC,HC-3,4,2,1].filter(n=>n>=1&&n<=HC))];btn.disabled=true;const rows=[];let best=null;
  for(const n of cand){out.textContent="Timing "+n+(n>1?" cores":" core")+"..."+(rows.length?" ("+rows.join(", ")+")":"");const r=await benchOne(spots,n);
   if(r){rows.push(n+": "+r.rate.toFixed(2)+" s");if(!best||r.rate<best.rate*0.97)best={n,rate:r.rate}}else rows.push(n+": failed")}
  if(best){ST.cores=best.n;save();$("cores").value=best.n;out.textContent="Seconds per iteration by core count: "+rows.join(", ")+". Now using "+best.n+"."}else out.textContent="The test could not run on this spot. "+rows.join(", ")}
 catch(e){out.textContent=e.message}btn.disabled=false}

// A failed solve: stop it and say why. Helper threads report here directly, because the main solver thread is busy and cannot pass their message on.
function failRun(msg){if(!RUN)return;const spec=RUN.spec;RUN.w.terminate();RUN=null;if(spec.sub){show("res");resNote(msg)}else{show("setup");flash(msg)}}
try{new BroadcastChannel("pfs-solver").onmessage=e=>{if(e.data&&e.data.cmd=="error")failRun(e.data.msg)}}catch(e){}
// ---------------------------------------------------------------- dynamic sizing
// Picks the sizes a player uses most from a quick solve that offered all the candidates.
function pickSizes(usage,d,p,keep,withAllin){const u=usage.filter(x=>x.d==d&&x.p==p&&x.l!="Check"&&x.w>0&&!(withAllin&&x.l=="AI")).map(x=>({s:x.l=="AI"?"allin":x.l.slice(1),v:x.l=="AI"?1e4:+x.l.slice(1),w:x.w})).sort((a,b)=>b.w-a.w);
 if(!u.length)return null;const tot=u.reduce((a,x)=>a+x.w,0),out=[u[0]];
 if(keep>1){const c=u.slice(1).filter(x=>x.w/tot>=0.08),far=c.find(x=>Math.max(x.v/out[0].v,out[0].v/x.v)>=(withAllin?1.45:1.6))||c[0];if(far)out.push(far)}      // second size: well used, and not a near-copy of the first
 return out.sort((a,b)=>a.v-b.v).map(x=>x.s).concat(withAllin?["allin"]:[]).join(", ")}
// Every size from both lists, smallest first, all-in last.
function allSizes(a,b){const l=[...new Set(szList(a).concat(szList(b)).map(t=>/^a/i.test(t)?"allin":String(+t)))].filter(t=>t=="allin"||+t>0);return l.sort((x,y)=>(x=="allin"?1e9:+x)-(y=="allin"?1e9:+y)).join(", ")}
// Starts a turn or river solve: straight away, or through the size-finding stages when dynamic sizing is on.
function launch(b){const mk=(sz,extra)=>Object.assign({spots:[spotText(b.board,b.pot,b.stack,b.names,b.rt,sz,b.prevAgg)],notes:[""],board:b.board,sub:b.sub,prevAgg:b.prevAgg,b,sz:clone(sz),replace:!!b.replace},extra||{});
 if(b.custom){const Z=clone(ST.sizes),sts=Object.keys(b.custom);sts.forEach(st=>[0,1].forEach(p=>{Z[st][p]=b.custom[st][p]}));return startSolve(mk(Z,{dyn:"Your sizes: "+sts.map(st=>[0,1].map(p=>st+" "+b.names[p]+" "+szShow(Z[st][p])).join(", ")).join("; ")}))}
 if(b.allRiver){const Z=clone(ST.sizes);[0,1].forEach(p=>{Z.river[p]=allSizes(ST.sizes.river[p],ST.dyn.river)});return startSolve(mk(Z,{dyn:"River solved with all sizes: "+[0,1].map(p=>b.names[p]+" "+szShow(Z.river[p])).join(", ")}))}
 if(!ST.dyn.on||b.board.length<4)return startSolve(mk(ST.sizes));
 const Z=clone(ST.sizes),hasTurn=b.board.length==4,keep=ST.dyn.keep,got={turn:[null,null],river:[null,null]};
 const fin=()=>startSolve(mk(Z,{dyn:"Sizes found: "+(hasTurn?["turn","river"]:["river"]).map(st=>[0,1].map(p=>st+" "+b.names[p]+" "+(got[st][p]?szShow(got[st][p]):"no bets used, your sizes kept")).join(", ")).join("; ")}));
 const riverStage=()=>{const s2=clone(Z);s2.river=[ST.dyn.river,ST.dyn.river,Z.river[2],Z.river[3]];startSolve(mk(s2,{stage:"Finding river sizes",target:1,onDone:m=>{const d=hasTurn?1:0;[0,1].forEach(p=>{const k=pickSizes(m.usage,d,p,ST.dyn.riv1?1:2,ST.dyn.rivAI?true:false);got.river[p]=k;if(k)Z.river[p]=k});fin()}}))};
 if(!hasTurn)return riverStage();
 const s1=clone(Z);s1.turn[0]=s1.turn[1]=ST.dyn.turn;s1.river=[one(Z.river[0]),one(Z.river[1]),Z.river[2],Z.river[3]];
 startSolve(mk(s1,{stage:"Finding turn sizes",target:1,onDone:m=>{[0,1].forEach(p=>{const k=pickSizes(m.usage,0,p,keep);got.turn[p]=k;if(k)Z.turn[p]=k});riverStage()}}))}

// ---------------------------------------------------------------- result data
function req(keys){return new Promise(res=>{const id=++S.rid;S.pend[id]=res;S.w.postMessage({cmd:"get",id,keys})})}
const KRE=/^(a(\d)_)?(\d+)(?:_(..))?$/;
function baseKey(k){const m=k.match(KRE);return m[4]&&D.iso[m[4]]?(m[1]||"")+m[3]+"_"+D.iso[m[4]][0]:k}
function wkey(k){const m=k.match(KRE),slot=m[4]?D.slot1[m[4]]:0;return m[1]?"a:"+m[2]+":"+m[3]+":"+slot:"r:"+m[3]+":"+slot}
async function ensure(keys){const ses=S,want=[...new Set(keys.filter(Boolean).map(baseKey))].filter(k=>!(k in ses.cache));if(!want.length)return;
 const out=await req(want.map(wkey));want.forEach(k=>ses.cache[k]=out[wkey(k)]||null)}
const cidx=c=>RK.indexOf(c[0])*4+SU.indexOf(c[1]),hkey=(a,b)=>cidx(a)<cidx(b)?a+b:b+a;
const hk=h=>{const c=cardsOf(h);return c.length==2?hkey(c[0],c[1]):c.sort((a,b)=>cidx(a)-cidx(b)).join("")};
function handIndex(p){if(!D.hmap)D.hmap=[];if(!D.hmap[p]){D.hmap[p]={};D.hands[p].forEach((h,i)=>D.hmap[p][hk(h)]=i)}return D.hmap[p]}
function dec(k){const cache=S.cache;if(k in cache)return cache[k];
 const m=k.match(KRE),iso=m&&m[4]&&D.iso[m[4]];if(!iso)return null;              // a suit-swapped copy of another card
 const src=cache[(m[1]||"")+m[3]+"_"+iso[0]];if(!src)return null;
 const p=m[2]!==undefined?+m[2]:D.nodes[+m[3]].p,hs=D.hands[p],nh=hs.length,ix=handIndex(p),sw=c=>c[0]+(c[1]==iso[1]?iso[2]:c[1]==iso[2]?iso[1]:c[1]);
 const pm=hs.map(h=>ix[hk(cardsOf(h).map(sw).join(""))]),out=new Float32Array(src.length),rows=src.length/nh;
 for(let r=0;r<rows;r++)for(let h=0;h<nh;h++)out[r*nh+h]=src[r*nh+pm[h]];return cache[k]=out}
// ---- actions
function act(l){const [code,chips]=l.split("|");
 if(code=="Fold")return{short:"Fold",long:"Fold",kind:"fold"};if(code=="Check")return{short:"Check",long:"Check",kind:"call"};if(code=="Call")return{short:"Call",long:"Call",kind:"call"};
 if(code=="AI")return{short:"All-in",long:"All-in",chips,kind:"bet"};
 return{short:code.toLowerCase(),long:(code[0]=="B"?"Bet ":"Raise ")+code.slice(1)+"%",chips,kind:"bet"}}
function colors(labels){const bets=labels.map((l,i)=>act(l).kind=="bet"?i:-1).filter(i=>i>=0),ramp=["--b1","--b2","--b3","--b4","--b5"];
 return labels.map((l,i)=>{const k=act(l).kind;if(k=="fold")return"var(--fold)";if(k=="call")return"var(--call)";
  const j=bets.indexOf(i),n=bets.length;return"var("+ramp[n==1?2:Math.round(j*(ramp.length-1)/(n-1))]+")"})}
// ---- position in the tree
let mode="strat",who=null,sel=null,filt=null,tab="hand",blkA=null,rtok=0,note="";
function state(){let cur=0,dealt=[];for(const s of S.path){const n=D.nodes[cur];if(n.t==1){dealt.push(s.card);cur=n.c[0]}else cur=n.c[s.a]}return{cur,dealt}}
function keyOf(id,n,dealt){return n.d>D.exportDepth?null:n.d==0?""+id:n.d==1?id+"_"+dealt[0]:null}
function go(i,s){S.path=S.path.slice(0,i);if(s)S.path.push(s);sel=null;filt=null;blkA=null;who=null;note="";render()}
function resNote(m){note=m;render()}
function neededKeys(){const {cur,dealt}=state(),n=D.nodes[cur],keys=[];
 if(n.t==0){const k=keyOf(cur,n,dealt);if(k){keys.push(k,"a0_"+k,"a1_"+k);n.c.forEach(c=>{const cn=D.nodes[c];if(cn.t==0&&cn.p!=n.p)keys.push(keyOf(c,cn,dealt))})}}
 else if(n.t==1){const cn=D.nodes[n.c[0]];if(n.d==0&&cn.t==0&&D.exportDepth>=1){const used=new Set(D.board);for(const r of R)for(const s of SU)if(!used.has(r+s))keys.push(n.c[0]+"_"+r+s)}}
 return keys}
async function render(){const tok=++rtok,ses=S;try{await ensure(neededKeys())}catch(e){}if(tok!==rtok||ses!==S)return;draw()}
// ---- hand reading
const ci=c=>[RK.indexOf(c[0]),SU.indexOf(c[1])];
function straight(m){const x=m<<1|((m>>12)&1);for(let h=13;h>=4;h--)if(((x>>(h-4))&31)==31)return true;return false}      // h=4 is the wheel, A to 5
function classify(hole,board){const all=hole.concat(board).map(ci),cnt=new Array(13).fill(0),sc=[0,0,0,0];let mask=0;
 for(const [r,s] of all){cnt[r]++;sc[s]++;mask|=1<<r}
 const h=hole.map(ci),bc=new Array(13).fill(0);board.map(ci).forEach(([r])=>bc[r]++);
 const br=[];for(let r=12;r>=0;r--)if(bc[r])br.push(r);
 const fs=sc.findIndex(x=>x>=5);
 if(fs>=0){let m=0;for(const [r,s] of all)if(s==fs)m|=1<<r;return straight(m)?"Straight flush":"Flush"}
 if(cnt.some(x=>x==4))return"Quads";
 const t3=cnt.map((x,r)=>x>=3?r:-1).filter(r=>r>=0),p2=cnt.map((x,r)=>x==2?r:-1).filter(r=>r>=0);
 if(t3.length&&(t3.length>1||p2.length))return"Full house";
 if(straight(mask))return"Straight";
 const pp=h[0][0]==h[1][0];
 if(t3.length){const t=t3[0];if(pp&&h[0][0]==t)return"Set";if(h.some(([r])=>r==t))return"Trips"}
 const hit=h.filter(([r])=>bc[r]>0).map(([r])=>r);
 if(!pp&&hit.length==2&&hit[0]!=hit[1])return"Two pair";
 if(pp)return h[0][0]>br[0]?"Overpair":"Underpair";
 if(hit.length){const i=br.indexOf(Math.max(...hit));return i==0?"Top pair":i==1?"Second pair":"Low pair"}
 const hi=Math.max(h[0][0],h[1][0]);return hi==12?"Ace high":hi==11?"King high":"No made hand"}
const TYPES=["Straight flush","Quads","Full house","Flush","Straight","Set","Trips","Two pair","Overpair","Top pair","Second pair","Low pair","Underpair","Ace high","King high","No made hand"];
function drawOf(hole,board){if(board.length>=5)return null;const all=hole.concat(board).map(ci),h=hole.map(ci),sc=[0,0,0,0];let mask=0;
 for(const [r,s] of all){sc[s]++;mask|=1<<r}
 if(sc.some(x=>x>=5)||straight(mask))return"No draw";
 const fd=sc.some((x,s)=>x==4&&h.some(c=>c[1]==s)),bd=board.length==3&&sc.some((x,s)=>x==3&&h.some(c=>c[1]==s));
 let outs=0;for(let r=0;r<13;r++)if(!(mask>>r&1)&&straight(mask|1<<r))outs++;
 if(fd&&outs)return"Combo draw";if(fd)return"Flush draw";if(outs>=2)return"Open-ended";if(outs==1)return"Gutshot";if(bd)return"Backdoor flush";return"No draw"}
const DRAWS=["Combo draw","Flush draw","Open-ended","Gutshot","Backdoor flush","No draw"];
// ---- Omaha hand reading: the best five cards from exactly two hole cards and three board cards
const PTYPES=["Nuts","Straight flush","Quads","Full house","Flush","Straight","Set","Trips","Two pair","Overpair","Top pair","Pair","No made hand"],PDRAWS=["Combo draw","Nut flush draw","Flush draw","Wrap","Open-ended","Gutshot","No draw"];
const pop=m=>{let n=0;while(m){m&=m-1;n++}return n};
function ev5(a,b,c,d,e){const rc=[0,0,0,0,0,0,0,0,0,0,0,0,0];let rm=0;const cs=[a,b,c,d,e];for(const x of cs){rc[x>>2]++;rm|=1<<(x>>2)}
 const nd=pop(rm),fl=(a&3)==(b&3)&&(a&3)==(c&3)&&(a&3)==(d&3)&&(a&3)==(e&3);let cat=0,tb=0;
 if(nd==5){let st=-1;for(let h=12;h>=4;h--)if(((rm>>(h-4))&31)==31){st=h;break}if(st<0&&(rm&0x100F)==0x100F)st=3;
  if(st>=0){cat=fl?8:4;tb=st}else{cat=fl?5:0;for(let r=12;r>=0;r--)if(rc[r])tb=tb*13+r}}
 else{const mx=Math.max(...rc);cat=nd==4?1:nd==3?(mx==3?3:2):(mx==4?7:6);for(let k=4;k>=1;k--)for(let r=12;r>=0;r--)if(rc[r]==k)tb=tb*13+r}
 return cat*1048576+tb}
const PT={};
function ploTab(board){const key=board.join("");if(PT[key])return PT[key];const B=board.map(cidx),n=B.length,pv=new Int32Array(2704),pt=new Uint8Array(2704),used=new Set(B),top=Math.max(...B.map(x=>x>>2));let nuts=0;
 for(let a=0;a<52;a++){if(used.has(a))continue;for(let b=a+1;b<52;b++){if(used.has(b))continue;let best=-1,ty=12;const ra=a>>2,rb=b>>2;
  for(let i=0;i<n;i++)for(let j=i+1;j<n;j++)for(let k=j+1;k<n;k++){const v=ev5(a,b,B[i],B[j],B[k]);if(v<=best)continue;best=v;const cat=v>>20,t=[B[i]>>2,B[j]>>2,B[k]>>2],tp=t[0]==t[1]||t[0]==t[2]||t[1]==t[2];
   ty=cat==8?1:cat==7?2:cat==6?3:cat==5?4:cat==4?5:cat==3?(ra==rb?6:7):cat==2?(ra==rb?(ra>top?9:11):tp?11:8):cat==1?(ra==rb?(ra>top?9:11):t.includes(ra)||t.includes(rb)?((t.includes(ra)?ra:rb)==top?10:11):12):12}
  pv[a*52+b]=best;pt[a*52+b]=ty;if(best>nuts)nuts=best}}
 // ranks that would complete a straight for each pair of hole ranks
 const so=new Uint16Array(169),br=B.map(x=>x>>2);
 if(n<5)for(let r1=0;r1<13;r1++)for(let r2=r1+1;r2<13;r2++){let m=0;for(let x=0;x<13;x++){const l=br.concat(x);let ok=false;
  for(let i=0;i<l.length&&!ok;i++)for(let j=i+1;j<l.length&&!ok;j++)for(let k=j+1;k<l.length&&!ok;k++){const q=1<<r1|1<<r2|1<<l[i]|1<<l[j]|1<<l[k];if(pop(q)==5&&straight(q))ok=true}
  if(ok)m|=1<<x}so[r1*13+r2]=m}
 const bs=[0,0,0,0],bm=[0,0,0,0];for(const x of B){bs[x&3]++;bm[x&3]|=1<<(x>>2)}
 return PT[key]={pv,pt,nuts,so,bs,bm,n}}
function ploRead(hole,board){const T=ploTab(board),c=hole.map(cidx).sort((a,b)=>a-b),K=c.length;let best=-1,ty=12,om=0;const hs=[0,0,0,0],hm=[0,0,0,0];
 for(let i=0;i<K;i++){hs[c[i]&3]++;hm[c[i]&3]|=1<<(c[i]>>2);for(let j=i+1;j<K;j++){const x=c[i]*52+c[j],v=T.pv[x];if(v>best||(v==best&&T.pt[x]<ty)){best=v;ty=T.pt[x]}const r1=c[i]>>2,r2=c[j]>>2;if(r1!=r2)om|=T.so[r1*13+r2]}}
 const type=best==T.nuts?"Nuts":PTYPES[ty];if(T.n>=5)return{type,draw:null};if((best>>20)>=4)return{type,draw:"No draw"};
 let fd=false,nfd=false;for(let s=0;s<4;s++)if(T.bs[s]==2&&hs[s]>=2){fd=true;let hi=12;while(hi>=0&&(T.bm[s]>>hi&1))hi--;if(hm[s]>>hi&1)nfd=true}
 const outs=pop(om);return{type,draw:fd&&outs>=2?"Combo draw":nfd?"Nut flush draw":fd?"Flush draw":outs>=3?"Wrap":outs==2?"Open-ended":outs==1?"Gutshot":"No draw"}}
const readHand=(hole,board)=>D.k>2?ploRead(hole,board):{type:classify(hole,board),draw:drawOf(hole,board)};
const bucket=e=>e>=.75?"Best (75%+)":e>=.5?"Good (50-75%)":e>=.25?"Weak (25-50%)":"Trash (under 25%)";
const BUCKETS=["Best (75%+)","Good (50-75%)","Weak (25-50%)","Trash (under 25%)"];
function cellOf(h){const a=R.indexOf(h[0]),b=R.indexOf(h[2]);if(a==b)return a*14;return h[1]==h[3]?Math.min(a,b)*13+Math.max(a,b):Math.max(a,b)*13+Math.min(a,b)}
function fullCombos(i,dead){const r=Math.floor(i/13),c=i%13;let n=0;
 for(let s1=0;s1<4;s1++)for(let s2=0;s2<4;s2++){if(r==c&&s1>=s2)continue;if(r!=c&&((r<c)!=(s1==s2)))continue;
  const hi=Math.min(r,c),lo=Math.max(r,c);if(!dead.has(R[hi]+SU[s1])&&!dead.has(R[lo]+SU[s2]))n++}return n}
const heat=t=>{t=Math.max(0,Math.min(1,t));const a=[[52,52,52],[58,150,92],[244,220,90]],x=t*2,i=Math.min(1,Math.floor(x)),f=x-i;return"rgb("+a[i].map((v,k)=>Math.round(v+(a[i+1][k]-v)*f)).join(",")+")"};
const pc=x=>(x*100).toFixed(1)+"%",f2=x=>x.toFixed(2);
function bar(parts,cols,total){return'<div class="bar">'+parts.map((p,i)=>'<i style="width:'+(total?p/total*100:0)+'%;background:'+cols[i]+'"></i>').join("")+'</div>'}
// ---- one decision point, fully loaded
function load(){const {cur,dealt}=state(),n=D.nodes[cur],board=D.board.concat(dealt),pot=+(D.pot+n.cm.reduce((a,b)=>a+b,0)).toFixed(2);
 const ck=cur+"|"+dealt.join("");if(S.lc&&S.lc.k==ck)return S.lc.o;      // big Omaha ranges: read each decision point once
 const o={cur,n,dealt,board,pot,ok:false};if(n.t!=0)return o;
 const key=keyOf(cur,n,dealt);if(key===null)return o;const data=dec(key);if(!data)return o;
 o.ok=true;o.key=key;const p=n.p,hs=D.hands[p],nh=hs.length,A=n.c.length;o.cols=colors(n.l);
 const ax=dec("a"+p+"_"+key);o.combos=[];
 for(let h=0;h<nh;h++){const w=data[h];if(w<=1e-6)continue;const st=[],evs=[];let ev=0;
  for(let a=0;a<A;a++){st.push(data[(1+a)*nh+h]);evs.push(data[(1+A+a)*nh+h]);ev+=st[a]*evs[a]}
  const hole=cardsOf(hs[h]),eq=ax?ax[2*nh+h]:0,rd=readHand(hole,board);
  o.combos.push({name:hs[h],hole,w,st,evs,ev,eq,type:rd.type,draw:rd.draw,bucket:bucket(eq)})}
 o.players=D.names.map((nm,q)=>{const a=dec("a"+q+"_"+key),hq=D.hands[q],m=hq.length,list=[];if(!a)return{list};
  for(let h=0;h<m;h++)if(a[h]>1e-6)list.push({name:hq[h],hole:cardsOf(hq[h]),w:a[h],ev:a[m+h],eq:a[2*m+h]});
  let W=0;for(const c of list)W+=c.w;return{list,W,ev:0,eq:0}});
 // Range EV and equity: each hand counts by its weight times the opponent weight it can actually be dealt against.
 const pk=c=>c.hole[0]<c.hole[1]?c.hole[0]+c.hole[1]:c.hole[1]+c.hole[0];
 o.players.forEach((P,q)=>{const O=o.players[1-q];if(!P.list.length||!O.list||!O.list.length)return;
  if(D.k>2){let Z=0,E=0,Q=0;for(const c of P.list){Z+=c.w;E+=c.w*c.ev;Q+=c.w*c.eq}if(Z>0){P.ev=E/Z;P.eq=Q/Z}return}      // Omaha: plain weighted average
  const cs={},same={};let tot=0;for(const c of O.list){tot+=c.w;cs[c.hole[0]]=(cs[c.hole[0]]||0)+c.w;cs[c.hole[1]]=(cs[c.hole[1]]||0)+c.w;same[pk(c)]=c.w}
  let Z=0,E=0,Q=0;for(const c of P.list){const m=Math.max(0,tot-(cs[c.hole[0]]||0)-(cs[c.hole[1]]||0)+(same[pk(c)]||0))*c.w;Z+=m;E+=m*c.ev;Q+=m*c.eq}if(Z>0){P.ev=E/Z;P.eq=Q/Z}});
 S.lc={k:ck,o};return o}
function matches(c){return!filt||c[filt.k]==filt.v}
// ---- blockers: how holding a card changes what the next player does
function blockers(o,a){const cn=D.nodes[o.n.c[a]];if(!cn||cn.t!=0||cn.p==o.n.p)return null;const k=keyOf(o.n.c[a],cn,o.dealt),d=k&&dec(k);if(!d)return null;
 const hs=D.hands[cn.p],nh=hs.length,cw={},cf={},pair={};let W=0,F=0;
 for(let h=0;h<nh;h++){const w=d[h];if(w<=1e-6)continue;const f=w*d[nh+h];W+=w;F+=f;
  for(let k=0;k<hs[h].length;k+=2){const c=hs[h].substr(k,2);cw[c]=(cw[c]||0)+w;cf[c]=(cf[c]||0)+f}if(hs[h].length==4)pair[hs[h]]=[w,f]}
 const base=W?F/W:0,without=cards=>{let w=W,f=F;for(const c of cards){w-=cw[c]||0;f-=cf[c]||0}
  if(cards.length==2){const p=pair[cards[0]+cards[1]]||pair[cards[1]+cards[0]];if(p){w+=p[0];f+=p[1]}}return w>1e-9?f/w-base:0};
 return{base,without,resp:act(cn.l[0]).long.toLowerCase(),name:D.names[cn.p]}}
// ---- drawing
function draw(){const o=load(),n=o.n,PN=D.names,path=S.path;$("backBtn").textContent=SS.length>1||path.some(s=>s.card)?"Back":S.saved?"Saved":"Setup";
 $("board").innerHTML=D.board.map(c=>cardH(c)).join("")+o.dealt.map(c=>cardH(c,"new")).join("");
 $("fpot").textContent=o.pot;$("fstack").textContent=+(D.stack-Math.max(...n.cm)).toFixed(2);
 $("fev").textContent=D.ev.map((e,i)=>PN[i]+" "+e.toFixed(2)).join("  ");
 $("dynNote").textContent=S.dyn||"";$("reRow").innerHTML=S.b?'<button class="tab" id="reBtn" style="box-shadow:inset 0 0 0 1px var(--line)">Re-solve this '+(S.b.board.length==4?"turn":"river")+' with sizes you pick</button>':"";$("fq").textContent=D.score.toFixed(D.score<1?3:2)+"%";$("fql").textContent=D.iters+" iterations, "+D.secs.toFixed(1)+" s";
 // the line so far
 let cur=0,rail='<button class="step" data-go="0"><small>&nbsp;</small>Start</button>';
 path.forEach((s,i)=>{const nd=D.nodes[cur];
  if(nd.t==1){rail+='<button class="step" style="--c:var(--acc)" data-go="'+i+'"><small>'+(nd.d==0&&D.n0==3?"Turn":"River")+'</small>'+mini(s.card)+'</button>';cur=nd.c[0]}
  else{rail+='<button class="step" style="--c:'+colors(nd.l)[s.a]+'" data-go="'+i+'"><small>'+esc(PN[nd.p])+'</small>'+act(nd.l[s.a]).short+'</button>';cur=nd.c[s.a]}});
 $("rail").innerHTML=rail;$("rail").scrollLeft=1e5;
 const alt=$("alt"),main=$("main");alt.style.display="none";alt.innerHTML="";main.style.display="";$("actp").innerHTML="";$("legend").innerHTML="";
 const noteH=note?'<p class="note" style="color:#ff9a8f;margin:0 0 8px">'+esc(note)+'</p>':"";
 if(n.t==1)return drawChance(o);
 if(n.t==2){main.style.display="none";alt.style.display="block";const inh=PN.filter((x,q)=>n.act>>q&1);
  alt.innerHTML=inh.length==1?"<b>"+esc(inh[0])+" wins "+o.pot+".</b> The other player folded.":"<b>Showdown</b> between "+inh.map(esc).join(" and ")+" for a pot of "+o.pot+".";return}
 const canSub=path.length&&path[path.length-1].card&&o.board.length<=5&&D.nodes[0].t==0&&D.stack-Math.max(...n.cm)>1e-9;
 if(!o.ok){main.style.display="none";alt.style.display="block";$("actp").innerHTML=actTiles(o,null);
  alt.innerHTML=noteH+"<b>"+esc(PN[n.p])+" to act.</b><p class='note'>A solve keeps its first two streets ready to browse. This street is solved on its own from the ranges that reach it, which is quick.</p>"+(canSub?'<button class="btn pri big" id="subBtn" style="margin-top:10px">Solve this '+(o.board.length==5?"river":"turn")+'</button>'+(o.board.length==5?'<button class="btn big" id="subAllBtn" style="margin-top:10px">Solve this river with all sizes</button>':"")+'<button class="btn big" id="subPickBtn" style="margin-top:10px">Solve this '+(o.board.length==5?"river":"turn")+' with sizes you pick</button>':"");return}
 if(who===null)who=n.p;
 $("who").innerHTML=PN.map((nm,q)=>'<button class="tab'+(who==q?" on":"")+'" data-who="'+q+'">'+esc(nm)+(q==n.p?" (to act)":"")+'</button>').join("");
 const ms=[["strat","Strategy"],["sev","Strategy + EV"],["seq","Strategy + EQ"],["ev","EV"],["eq","Equity"],["eqr","EQR"]];
 $("modes").innerHTML=ms.map(([k,l])=>'<button class="tab'+(mode==k?" on":"")+'" data-mode="'+k+'">'+l+'</button>').join("");
 // grid
 const PLO=D.k>2,acting=who==n.p,list=acting?o.combos:(o.ol||(o.ol={}))[who]||(o.ol[who]=o.players[who].list.map(c=>Object.assign(readHand(c.hole,o.board),{bucket:bucket(c.eq)},c)));
 const A=n.c.length,cells=[];for(let i=0;i<169;i++)cells.push({w:0,act:new Array(A).fill(0),ev:0,eq:0,combos:[]});
 const tot=new Array(A).fill(0);let W=0;
 for(const c of list){if(!matches(c))continue;const cl=cells[PLO?0:cellOf(c.name)];cl.w+=c.w;cl.ev+=c.w*c.ev;cl.eq+=c.w*c.eq;cl.combos.push(c);W+=c.w;
  if(acting)for(let a=0;a<A;a++){cl.act[a]+=c.w*c.st[a];tot[a]+=c.w*c.st[a]}}
 const dead=new Set(o.board),stratMode=PLO||mode=="strat"||mode=="sev"||mode=="seq";let gh="";
 $("grid").className=PLO?"plo":"grid";$("pbar").style.display=PLO?"":"none";$("modes").style.display=PLO?"none":"";
 if(PLO){if(/^a/.test(psort)&&(!acting||+psort.slice(1)>=A))psort="w";
  $("psort").innerHTML='<span class="small dim" style="align-self:center;margin-right:4px">Sort by</span>'+[["w","Weight"],["ev","EV"],["eq","Equity"]].concat(acting?n.l.map((l,a)=>["a"+a,act(l).short]):[]).map(([k,l])=>'<button class="tab'+(psort==k?" on":"")+'" data-psort="'+k+'">'+l+'</button>').join("");
  gh=ploRows(o,cells[0].combos,acting)}
 else for(let i=0;i<169;i++){const c=cells[i];let inner='<span class="nm">'+cellName(i)+'</span>';
  if(c.w){const full=fullCombos(i,dead)||1,ht=Math.min(100,c.w/full*100),ev=c.ev/c.w,eq=c.eq/c.w,eqr=eq>1e-4?ev/(eq*o.pot):0;let bg;
   if(stratMode&&acting){let x=0;const st=[];for(let a=A-1;a>=0;a--){const f=c.act[a]/c.w*100;st.push(o.cols[a]+" "+x+"% "+(x+f)+"%");x+=f}bg="linear-gradient(90deg,"+st.join(",")+")"}
   else if(stratMode)bg="#8a8a8a";else bg=heat(mode=="ev"?ev/o.pot:mode=="eq"?eq:eqr/2);
   inner+='<span class="fill" style="height:'+(stratMode?ht:100)+'%;background:'+bg+'"></span>';
   const v=mode=="sev"||mode=="ev"?ev.toFixed(ev<10?1:0):mode=="seq"||mode=="eq"?Math.round(eq*100):mode=="eqr"?Math.round(eqr*100):"";
   if(v!=="")inner+='<span class="val">'+v+'</span>'}
  gh+='<button class="cell'+(c.w?"":" off")+(sel==i?" sel":"")+'" data-cell="'+i+'">'+inner+'</button>'}
 $("grid").innerHTML=gh;
 $("legend").innerHTML=noteH+(stratMode?(acting?n.l.map((l,a)=>'<span><i class="sw" style="background:'+o.cols[a]+'"></i>'+act(l).long+'</span>').join(""):"")+'<span>'+(PLO?'':'Bar height: how much of the hand is still in range')+(filt?(PLO?'':'. ')+'Showing only: '+filt.v+' <button class="tab on" style="padding:1px 7px;min-height:0" data-clear="1">clear</button>':'')+'</span>'
  :'<span><i class="sw" style="background:'+heat(0)+'"></i>low</span><span><i class="sw" style="background:'+heat(.5)+'"></i>middle</span><span><i class="sw" style="background:'+heat(1)+'"></i>high</span><span>'+(mode=="ev"?"EV in chips; folding now counts as 0":mode=="eq"?"Equity: chance to win at showdown, in %":"EQR: EV as a % of equity x pot")+'</span>')
  +(canSub&&!S.thin?'<button class="tab" id="subBtn" style="box-shadow:inset 0 0 0 1px var(--line)">Re-solve from this card</button>'+(o.board.length==5?'<button class="tab" id="subAllBtn" style="box-shadow:inset 0 0 0 1px var(--line);margin-left:6px">Re-solve river with all sizes</button>':"")+'<button class="tab" id="subPickBtn" style="box-shadow:inset 0 0 0 1px var(--line);margin-left:6px">Re-solve with sizes you pick</button>':"");

 const P=o.players,row=(l,f)=>'<div>'+f(P[0])+'</div><div class="l">'+l+'</div><div class="r">'+f(P[1])+'</div>';
 $("vs").innerHTML=P[0].W&&P[1].W?'<div class="vs"><div class="h">'+esc(PN[0])+'</div><div></div><div class="h r">'+esc(PN[1])+'</div>'+row("combos",p=>p.W.toFixed(1))+row("EV",p=>f2(p.ev))+row("equity",p=>pc(p.eq))+row("EQR",p=>p.eq>1e-4?pc(p.ev/(p.eq*o.pot)):"-")+'</div>':"One of the ranges is empty here.";
 $("actp").innerHTML=(canSub&&S.thin?'<button class="btn pri big" id="subBtn" style="margin-bottom:8px">Solve this turn with your full sizes</button><button class="btn big" id="subPickBtn" style="margin-bottom:8px">Solve this turn with sizes you pick</button><p class="note" style="margin:0 0 8px">Shown now: the quick version from the flop solve ('+esc(S.thin)+').</p>':"")+actTiles(o,acting&&!filt?tot.map(t=>[t,W]):null,W);
 const tabs=PLO?[["type","Hand types"]]:[["hand","Hand"],["type","Hand types"]];if(o.board.length<5)tabs.push(["draw","Draws"]);tabs.push(["bucket","Equity groups"],["block","Blockers"],["chart","Equity chart"]);
 if(!tabs.some(t=>t[0]==tab))tab=tabs[0][0];
 $("ptabs").innerHTML=tabs.map(([k,l])=>'<button class="tab'+(tab==k?" on":"")+'" data-tab="'+k+'">'+l+'</button>').join("");
 const det=$("detail");
 if(tab=="hand"){if(sel==null){det.innerHTML="<b>Tap a hand in the grid</b> to see each suit combination: how often it takes each action, what each action earns, its equity and its blocker effect.";return}
  const c=cells[sel];if(!c.w){det.innerHTML="<b>"+cellName(sel)+"</b> is not in "+esc(PN[who])+"'s range here.";return}
  const bl=acting?n.l.map((l,a)=>blockers(o,a)):[];const ba=bl.findIndex((b,a)=>b&&act(n.l[a]).kind=="bet"),B=ba>=0?bl[ba]:null;
  let h="<b>"+cellName(sel)+"</b> <span class='note'>EV "+f2(c.ev/c.w)+", equity "+pc(c.eq/c.w)+"</span><div class='scroll'><table><tr><th>Combo</th><th>Weight</th>"+(acting?n.l.map(l=>"<th>"+act(l).short+"</th>").join(""):"")+"<th>EV</th><th>Equity</th>"+(B?"<th>Blocks</th>":"")+"</tr>";
  for(const k of c.combos){h+="<tr><td>"+mini(k.hole[0])+mini(k.hole[1])+"</td><td>"+k.w.toFixed(2)+"</td>"+(acting?k.st.map((s,a)=>"<td>"+Math.round(s*100)+"% <span class='dim'>"+k.evs[a].toFixed(2)+"</span></td>").join(""):"")+"<td>"+f2(k.ev)+"</td><td>"+pc(k.eq)+"</td>"+(B?"<td>"+(B.without(k.hole)*100>=0?"+":"")+(B.without(k.hole)*100).toFixed(1)+"</td>":"")+"</tr>"}
  det.innerHTML=h+"</table></div><p class='note'>"+(acting?"The grey number beside each frequency is the EV of that action. ":"")+(B?"Blocks: change, in percentage points, in how often "+esc(B.name)+" will "+B.resp+" against "+act(n.l[ba]).long.toLowerCase()+" when you hold this combo.":"")+"</p>";return}
 if(tab=="type"||tab=="draw"||tab=="bucket"){const names=tab=="type"?(PLO?PTYPES:TYPES):tab=="draw"?(PLO?PDRAWS:DRAWS):BUCKETS,all=acting?o.combos:list;let WW=0;const g={};
  for(const c of all){WW+=c.w;const k=c[tab];if(!g[k])g[k]={w:0,act:new Array(A).fill(0),ev:0};g[k].w+=c.w;g[k].ev+=c.w*c.ev;if(acting)for(let a=0;a<A;a++)g[k].act[a]+=c.w*c.st[a]}
  let h="<table><tr><th>"+(tab=="type"?"Hand type":tab=="draw"?"Draw":"Equity group")+"</th><th>Share</th><th>EV</th>"+(acting?"<th style='text-align:left'>Strategy</th>":"")+"</tr>";
  for(const k of names){const x=g[k];if(!x)continue;const on=filt&&filt.k==tab&&filt.v==k;
   h+='<tr class="'+(on?"on":"")+'" data-filt="'+tab+'|'+k+'"><td>'+k+"</td><td>"+pc(x.w/WW)+"</td><td>"+f2(x.ev/x.w)+"</td>"+(acting?"<td>"+bar(x.act,o.cols,x.w)+"</td>":"")+"</tr>"}
  det.innerHTML=h+"</table><p class='note'>Tap a row to show only those hands in the "+(PLO?"list":"grid")+".</p>";return}
 if(tab=="block"){if(!acting){det.innerHTML="Blockers are shown for the player to act. Switch the grid to "+esc(PN[n.p])+".";return}
  const opts=n.l.map((l,a)=>blockers(o,a)?a:-1).filter(a=>a>=0);if(!opts.length){det.innerHTML="No action here hands the decision to the other player on this street, so there is nothing to block.";return}
  if(blkA==null||!opts.includes(blkA))blkA=opts.find(a=>act(n.l[a]).kind=="bet")??opts[0];const B=blockers(o,blkA);
  let h='<div class="tabs">'+opts.map(a=>'<button class="tab'+(a==blkA?" on":"")+'" data-blk="'+a+'">after '+act(n.l[a]).short+'</button>').join("")+"</div><p style='margin:0 0 8px'>"+esc(B.name)+" will "+B.resp+" <b>"+pc(B.base)+"</b> of the time. Holding one of these cards changes that by:</p><div class='deck'>";
  let mx=.001;const v={};for(const r of R)for(const s of "shdc"){const c=r+s;if(!dead.has(c)){v[c]=B.without([c]);mx=Math.max(mx,Math.abs(v[c]))}}
  for(const s of "shdc")for(const r of R){const c=r+s;if(dead.has(c)){h+='<div class="tile" style="opacity:.15"><span class="cd">'+mini(c)+'</span></div>';continue}const x=v[c],t=Math.abs(x)/mx;
   h+='<div class="tile" style="background:'+(x>=0?"rgba(88,179,104,"+(.12+.7*t)+")":"rgba(224,60,49,"+(.12+.7*t)+")")+'"><span class="cd">'+mini(c)+"</span><br>"+(x>=0?"+":"")+(x*100).toFixed(1)+"</div>"}
  det.innerHTML=h+"</div><p class='note'>Numbers are percentage points. Green: the card removes hands that would have continued, so "+esc(B.name)+" will "+B.resp+" more often. Red: the opposite.</p>";return}
 if(tab=="chart"){const Wd=360,Hd=200,pad=28;let h='<svg viewBox="0 0 '+Wd+' '+Hd+'" width="100%">';
  for(const y of [0,.25,.5,.75,1]){const Y=Hd-pad-y*(Hd-pad-8);h+='<line x1="'+pad+'" x2="'+(Wd-4)+'" y1="'+Y+'" y2="'+Y+'" stroke="#404040"/><text x="2" y="'+(Y+4)+'">'+y*100+'%</text>'}
  const lc=["#f0b400","#6fb7e9"];
  o.players.forEach((p,q)=>{if(!p.W)return;const s=p.list.slice().sort((a,b)=>a.eq-b.eq);let acc=0,pts="";for(const c of s){const x0=pad+acc/p.W*(Wd-pad-4);acc+=c.w;const x1=pad+acc/p.W*(Wd-pad-4),Y=Hd-pad-c.eq*(Hd-pad-8);pts+=x0.toFixed(1)+","+Y.toFixed(1)+" "+x1.toFixed(1)+","+Y.toFixed(1)+" "}
   h+='<polyline fill="none" stroke="'+lc[q]+'" stroke-width="2" points="'+pts+'"/><text x="'+(pad+8+q*60)+'" y="'+(Hd-6)+'" style="fill:'+lc[q]+'">'+esc(PN[q])+'</text>'});
  det.innerHTML=h+'<text x="'+(Wd-150)+'" y="'+(Hd-6)+'">weakest to strongest hands</text></svg><p class="note">Each line sorts a player\'s range from its weakest hand to its strongest and plots equity. The higher line has the stronger range at that point.</p>';return}}
// ---- Omaha: a searchable list of hands in place of the 13x13 grid
let psort="w",pq="",pT=0;
function ploMatch(q){const terms=q.trim().split(/\s+/).filter(Boolean).map(t=>{const m=t.match(/^([2-9TJQKA])([cdhs])$/i);return m?{card:m[1].toUpperCase()+m[2].toLowerCase()}:{ranks:t.toUpperCase().replace(/[^2-9TJQKA]/g,"")}});
 return c=>terms.every(t=>{if(t.card)return hasCard(c.name,t.card);const cnt={};for(let k=0;k<c.name.length;k+=2)cnt[c.name[k]]=(cnt[c.name[k]]||0)+1;for(const r of t.ranks){if(!cnt[r])return false;cnt[r]--}return true})}
function ploRows(o,L,acting){const n=o.n,A=n.c.length,q=pq.trim();let v=q?L.filter(ploMatch(q)):L.slice();const ai=+psort.slice(1);
 v.sort(psort=="ev"?(a,b)=>b.ev-a.ev:psort=="eq"?(a,b)=>b.eq-a.eq:psort[0]=="a"?(a,b)=>b.st[ai]-a.st[ai]||b.w-a.w:(a,b)=>b.w-a.w||b.eq-a.eq);
 const N=Math.min(v.length,120),t=new Array(A).fill(0);let W=0,E=0,Q=0;for(const c of v){W+=c.w;E+=c.w*c.ev;Q+=c.w*c.eq;if(acting)for(let a=0;a<A;a++)t[a]+=c.w*c.st[a]}
 let h='<div class="small dim" style="margin:2px 0 6px">'+v.length.toLocaleString("en-US")+(q||filt?" matching hands, ":" hands, ")+W.toFixed(1)+" combos"+(W?", EV "+f2(E/W)+", equity "+pc(Q/W):"")+(v.length>N?". The first "+N+" are listed.":"")+'</div>'
  +(acting&&W?'<div style="margin-bottom:6px">'+bar(t,o.cols,W)+'</div><div class="small dim" style="margin-bottom:6px">'+n.l.map((l,a)=>act(l).short+" "+pc(t[a]/W)).join(" · ")+'</div>':"")
  +'<div class="scroll"><table><tr><th>Hand</th><th>Weight</th>'+(acting?n.l.map(l=>'<th>'+act(l).short+'</th>').join("")+'<th style="text-align:left">Strategy</th>':"")+'<th>EV</th><th>Equity</th><th style="text-align:left">Made hand, draw</th></tr>';
 for(let i=0;i<N;i++){const c=v[i];h+='<tr><td class="ph">'+c.hole.map(mini).join("")+'</td><td>'+c.w.toFixed(2)+'</td>'+(acting?c.st.map(s=>'<td>'+Math.round(s*100)+'%</td>').join("")+'<td>'+bar(c.st,o.cols,1)+'</td>':"")+'<td>'+f2(c.ev)+'</td><td>'+pc(c.eq)+'</td><td style="text-align:left" class="dim">'+c.type+(c.draw&&c.draw!="No draw"?", "+c.draw.toLowerCase():"")+'</td></tr>'}
 return h+'</table></div>'}
function actTiles(o,tot,W){const n=o.n,cols=colors(n.l);return'<div class="acts">'+n.l.map((l,a)=>{const A=act(l);
 return'<button class="act" style="--c:'+cols[a]+'" data-act="'+a+'"><b>'+A.long+(A.chips?' <small>'+A.chips+'</small>':'')+'</b>'+(tot?'<span class="pc">'+(W?(tot[a][0]/W*100).toFixed(1):"0")+'%</span><small>'+tot[a][0].toFixed(1)+' combos</small>':'<small>go to this line</small>')+'</button>'}).join("")+'</div>'}
function drawChance(o){const n=o.n,cn=D.nodes[n.c[0]],used=new Set(o.board),PN=D.names;$("main").style.display="none";const alt=$("alt");alt.style.display="block";
 const report=n.d==0&&cn.t==0&&D.exportDepth>=1,cols=report?colors(cn.l):[];
 let h="<b>Pick the "+(o.board.length==3?"turn":"river")+" card.</b>"+(report?" Each tile shows how "+esc(PN[cn.p])+" plays the next decision on that card, and that player's EV.":"")+"<div class='deck' style='margin-top:10px'>";
 for(const s of "shdc")for(const r of R){const c=r+s;if(used.has(c)){h+='<button class="tile" disabled><span class="cd">'+mini(c)+'</span></button>';continue}let extra="";
  if(report){const d=dec(n.c[0]+"_"+c);if(d){const hs=D.hands[cn.p],nh=hs.length,A=cn.c.length,t=new Array(A).fill(0);let W=0,E=0;
    for(let x=0;x<nh;x++){const w=d[x];if(w<=1e-6)continue;W+=w;for(let a=0;a<A;a++){const sx=d[(1+a)*nh+x];t[a]+=w*sx;E+=w*sx*d[(1+A+a)*nh+x]}}
    extra=bar(t,cols,W)+(W?(E/W).toFixed(1):"")}}
  h+='<button class="tile" data-pick="'+c+'"><span class="cd">'+mini(c)+'</span>'+extra+'</button>'}
 h+="</div>"+(report?'<div class="legend">'+cn.l.map((l,a)=>'<span><i class="sw" style="background:'+cols[a]+'"></i>'+act(l).long+'</span>').join("")+'</div>':"");
 alt.innerHTML=h}
// ---- solve a later street from the ranges that reach it
async function subSolve(allRiver,custom){const {cur,dealt}=state(),n=D.nodes[cur],path=S.path;
 let c=0,dl=[];const keys=["a0_0","a1_0"];for(const s of path){const nd=D.nodes[c];if(nd.t==1){dl.push(s.card);c=nd.c[0]}else{keys.push(keyOf(c,nd,dl));c=nd.c[s.a]}}
 await ensure(keys);
 const reach=[0,1].map(p=>{const a=dec("a"+p+"_0");return a?Array.from(a.subarray(0,D.hands[p].length)):null});if(!reach[0]||!reach[1])return resNote("The starting ranges are not available for this solve.");
 c=0;dl=[];let agg=-1,lastAgg=-1;      // agg: who bet last on the street being walked. A street that checks through leaves nobody to lead into.
 for(const s of path){const nd=D.nodes[c];if(nd.t==1){lastAgg=agg;agg=-1}else if(act(nd.l[s.a]).kind=="bet")agg=nd.p;
  if(nd.t==1){for(const p of [0,1])D.hands[p].forEach((h,i)=>{if(hasCard(h,s.card))reach[p][i]=0});dl.push(s.card);c=nd.c[0]}
  else{const d=dec(keyOf(c,nd,dl));if(!d)return resNote("This line can't be re-solved from here.");const nh=D.hands[nd.p].length;for(let h=0;h<nh;h++)reach[nd.p][h]*=d[(1+s.a)*nh+h];c=nd.c[s.a]}}
 const rt=reach.map((r,p)=>{const mx=Math.max(...r);if(!(mx>0))return"";return r.map((w,i)=>w>0&&w/mx>=1e-6?D.hands[p][i]+":"+(w/mx).toFixed(8).replace(/0+$/,"").replace(/\.$/,""):"").filter(Boolean).join(",")});
 if(!rt[0]||!rt[1])return resNote("One player has no hands left on this line, so there is nothing to solve.");
 const board=D.board.concat(dealt),pot=+(D.pot+n.cm[0]+n.cm[1]).toFixed(4),stack=+(D.stack-Math.max(...n.cm)).toFixed(4);
 try{readSetup();const run=()=>launch({board,pot,stack,names:D.names,rt,prevAgg:lastAgg,sub:true,allRiver:!!allRiver&&board.length==5,custom:custom||null});if(S.saved)withSaved(S.saved,run);else run()}catch(e){resNote(e.message)}}

// ---- sizes picked by hand for one turn or river solve
document.body.insertAdjacentHTML("beforeend",'<div class="sheet" id="shSizes"><h1>Sizes for this solve <button class="btn" data-close>Cancel</button></h1><div id="pkBody"></div><p class="note">Bet sizes in % of pot, separated by commas. "allin" adds a shove. Raises, donk rules and the all-in threshold stay as on the setup screen. Dynamic sizing is skipped: the solve uses exactly these sizes.</p><div class="small" id="pkErr" style="color:#ff9a8f;margin-top:6px"></div><button class="btn pri big" id="pkGo" style="margin-top:10px">Solve with these sizes</button></div>');
$("dynNote").insertAdjacentHTML("afterend",'<div id="reRow" style="margin-bottom:6px"></div>');
let PK=null;
// mode "re": run the solve on screen again. mode "sub": solve from the card just picked.
function pickSheet(mode){let hasTurn,names,sz;
 if(mode=="re"){if(!S.b)return;hasTurn=S.b.board.length==4;names=S.b.names;sz=S.sz||ST.sizes}
 else{const {dealt}=state();hasTurn=D.board.length+dealt.length==4;names=D.names;sz=S.saved?S.saved.sizes:ST.sizes}
 PK={mode,sts:hasTurn?["turn","river"]:["river"]};
 $("pkBody").innerHTML=PK.sts.map(st=>[0,1].map(p=>'<div class="field" style="margin-bottom:6px"><label for="pk_'+st+p+'">'+SNAME[st]+' bets, '+esc(names[p])+'</label><input type="text" id="pk_'+st+p+'" value="'+esc(sz[st][p])+'" autocapitalize="off" autocomplete="off"></div>').join("")).join("");
 $("pkErr").textContent="";sheet("shSizes")}
function pickGo(){if(!PK)return;const c={};PK.sts.forEach(st=>{c[st]=[0,1].map(p=>$("pk_"+st+p).value.trim())});
 try{if(PK.mode=="re"){readSetup();const sv=SS[0]&&SS[0].saved,run=()=>launch(Object.assign({},S.b,{custom:c,allRiver:false,replace:true}));if(sv)withSaved(sv,run);else run();sheet(null)}else{const Z=clone(ST.sizes);PK.sts.forEach(st=>[0,1].forEach(p=>{Z[st][p]=c[st][p]}));const {dealt}=state();spotText(D.board.concat(dealt),10,10,D.names,["AA","KK"],Z,-1);sheet(null);subSolve(false,c)}}catch(e){$("pkErr").textContent=e.message}}

// A turn picked inside a thinned flop solve is solved with the full sizes straight away; the rough version is not worth reading.
function autoTurn(){if(!S.thin||D.board.length!=3||D.nodes[0].t!=0)return;const {cur,dealt}=state(),n=D.nodes[cur];if(dealt.length!=1||n.t!=0||!(D.stack-Math.max(...n.cm)>1e-9))return;S.auto=1;subSolve()}
// ---------------------------------------------------------------- events
document.addEventListener("click",e=>{const t=e.target.closest("button,[data-filt]");if(!t)return;const d=t.dataset;
 if(t.id=="libBtn"){drawLib();sheet("shLib")}
 else if(t.id=="boardBtn"){drawPick();sheet("shBoard")}
 else if(t.id=="boardClr"){ST.board=[];save();drawSetup()}
 else if(d.game)setGame(d.game);
 else if(d.psort){psort=d.psort;draw()}
 else if("close" in d){ploRangeKeep();sheet(null);readSetupSafe();drawSetup()}
 else if(d.card){const i=ST.board.indexOf(d.card);if(i>=0)ST.board.splice(i,1);else if(ST.board.length<5)ST.board.push(d.card);save();drawPick()}
 else if(d.pack){libPack=+d.pack;drawLib()}else if(d.type){libType=d.type;drawLib()}
 else if(d.spot){const s=LIB[libPack].spots[+d.spot];readSetupSafe();const ap=autoPot(s);ST.pot=ap.pot;ST.stack=ap.stack;ST.names=s.pl.slice();ST.rt=s.r.slice();ST.pfr=pfrOf(s);ST.spotName=s.n;ST.spotSub=s.t+", "+LIB[libPack].label;initRanges();ST.rt=RANGES.map(r=>r.text);save();sheet(null);drawSetup()}
 else if(d.range){readSetupSafe();rEd=+d.range;drawRange();sheet("shRange")}
 else if(t.id=="rClear"){const r=RANGES[rEd];r.w.fill(0);r.cw.forEach(a=>a.fill(0));r.raw=false;r.text="";drawRange()}
 else if(t.id=="rAll"){const r=RANGES[rEd];r.w.fill(1);r.cw.forEach(a=>a.fill(1));r.raw=false;r.text=rangeText(r.w);drawRange()}
 else if(t.id=="rApply"){try{RANGES[rEd]=mkRange($("rText").value);drawRange()}catch(err){$("rCount").textContent=err.message}}
 else if(d.flop){readSetupSafe();ST.sizes.flop[0]=ST.sizes.flop[1]=d.flop;save();drawSetup()}
 else if(t.id=="szEdit"){readSetupSafe();ST.showSizes=!ST.showSizes;save();drawSetup()}
 else if(t.id=="szReset"){readSetupSafe();const f=ST.sizes.flop[0];ST.sizes=clone(isPLO()?PLOSZ:CASH);if(FLOPS.includes(f.trim()))ST.sizes.flop[0]=ST.sizes.flop[1]=f.trim();save();drawSetup()}
 else if(d.target){readSetupSafe();ST.target=+d.target;save();drawSetup()}
 else if(d.dkeep){readSetupSafe();ST.dyn.keep=+d.dkeep;save();drawSetup()}
 else if(d.fmode){readSetupSafe();ST.flopMode=d.fmode;save();drawSetup()}
 else if(d.target2){readSetupSafe();ST.target2=+d.target2;save();drawSetup()}

 else if(t.id=="solveBtn")solveClick();
 else if(t.id=="tuneBtn")tune();
 else if(t.id=="stopBtn"){if(RUN){RUN.w.postMessage({cmd:"stop"});t.textContent="Stopping";t.disabled=true}}
 else if(t.id=="cancelBtn"){if(RUN){RUN.w.terminate();const sub=RUN.spec.sub;RUN=null;if(sub){if(S)S.auto=0;show("res")}else show("setup")}}
 else if(t.id=="backBtn"){const ci=S?S.path.map(s=>!!s.card).lastIndexOf(true):-1;if(ci>=0)go(ci);else if(SS.length>1){SS.pop().w.terminate();const P=SS[SS.length-1];if(P.auto){P.auto=0;if(P.path.length&&P.path[P.path.length-1].card)P.path.pop()}openSession()}else if(S&&S.saved){SS=[];svOpen()}else{show("setup");drawSetup();$("solveBtn").textContent="Solve again"}}
 else if(t.id=="subBtn")subSolve();else if(t.id=="subAllBtn")subSolve(true);
 else if(t.id=="reBtn")pickSheet("re");else if(t.id=="subPickBtn")pickSheet("sub");else if(t.id=="pkGo")pickGo();
 else if(d.go!==undefined)go(+d.go);
 else if(d.act!==undefined)go(S.path.length,{a:+d.act});
 else if(d.pick){go(S.path.length,{card:d.pick});autoTurn();autoRiver()}
 else if(d.who!==undefined){who=+d.who;sel=null;filt=null;draw()}
 else if(d.mode){mode=d.mode;draw()}
 else if(d.cell!==undefined){sel=sel==+d.cell?null:+d.cell;tab="hand";draw()}
 else if(d.tab){tab=d.tab;draw()}
 else if(d.blk!==undefined){blkA=+d.blk;draw()}
 else if(d.clear){filt=null;draw()}
 else if(d.filt){const [k,v]=d.filt.split("|");filt=filt&&filt.k==k&&filt.v==v?null:{k,v};sel=null;draw()}});
function readSetupSafe(){try{readSetup()}catch(e){}}
$("pfilt").addEventListener("input",e=>{pq=e.target.value;clearTimeout(pT);pT=setTimeout(()=>{if(S&&D&&$("res").classList.contains("on"))draw()},180)});
$("shade").addEventListener("click",()=>{ploRangeKeep();sheet(null);readSetupSafe();drawSetup()});
$("brush").addEventListener("input",e=>$("brushV").textContent=e.target.value+"%");
const rg=$("rgrid");
rg.addEventListener("pointerdown",e=>{painting={val:null,brush:+$("brush").value/100,seen:new Set()};paint(e.target);e.preventDefault()});
rg.addEventListener("pointermove",e=>{if(painting)paint(document.elementFromPoint(e.clientX,e.clientY))});
addEventListener("pointerup",()=>painting=null);addEventListener("pointercancel",()=>painting=null);
document.addEventListener("change",e=>{if(e.target.closest("#setup")){if(e.target.dataset.dyn){readSetupSafe();ST.dyn.on=e.target.checked;save();drawSetup();return}if(e.target.dataset.dopt){readSetupSafe();ST.dyn[e.target.dataset.dopt]=e.target.checked;save();drawSetup();return}if(e.target.dataset.fb){readSetupSafe();ST.forceBet=e.target.checked;save();drawSetup();return}const dk=e.target.dataset.dk;if(dk){readSetupSafe();ST.donk[dk]=e.target.checked;save();drawSetup();return}readSetupSafe();if(e.target.dataset.sz||e.target.id=="cap")drawSetup()}});
initRanges();drawSetup();
/*SW*/
