#!/usr/bin/env python3
"""Adds the MTT range library (Cash / MTT switch, menus, chart viewer, solver spots) to a
Postflop Solver index.html.   usage: inject.py index.html mtt.json out.html [version-suffix]"""
import sys, json, re

src, data, out = sys.argv[1], sys.argv[2], sys.argv[3]
h = open(src, encoding='utf8').read()
mtt = json.dumps(json.load(open(data)), separators=(',', ':'), ensure_ascii=True).replace('</', '<\\/')

def once(s, old, new):
    if s.count(old) != 1:
        sys.exit('anchor not found exactly once: ' + old[:70])
    return s.replace(old, new)

CSS = """
/* cash / MTT library */
.seg2{display:flex;background:#1a1a1a;border:1px solid var(--line);border-radius:6px;padding:3px;gap:3px;margin-bottom:10px}
.seg{flex:1;min-height:40px;border-radius:4px;font-weight:600;color:var(--dim)}
.seg.on{background:var(--acc);color:#1b1b1b}
.mc .mf{position:absolute;inset:0;display:flex}.mc .mf i{display:block;height:100%}
.cell.nr{background:#141414}.cell.nr .nm{color:#555;text-shadow:none}
.mhead{display:flex;gap:8px;align-items:center;margin-bottom:8px}
#shLib h1{z-index:5}
.mok{color:var(--call);font-size:12.5px;margin-top:6px;min-height:17px}
"""
h = once(h, '</style>', CSS + '</style>')

OLD_SHEET_START = '<div class="sheet" id="shLib"><h1>Preflop lines <button class="btn" data-close>Close</button></h1>'
h = once(h, OLD_SHEET_START,
         '<div class="sheet" id="shLib"><h1>Ranges <button class="btn" data-close>Close</button></h1>'
         '<div class="seg2" id="libMode"></div><div id="libMtt"></div><div id="libCash">')
# close the extra wrapper: the cash note is the last thing in the sheet
m = re.search(r'(<div class="sheet" id="shLib">.*?</p>)(</div>)', h, re.S)
if not m: sys.exit('library sheet end not found')
h = h[:m.end(1)] + '</div>' + h[m.end(1):]

JS = r"""
// ---------------------------------------------------------------- MTT range library
const MTT=__MTT__;
const MST=[];for(let c=0;c<5;c++)for(let r=0;r<5;r++)for(let a=0;a<5;a++)if(c+r+a<=4)MST.push([c,r,a]);
const MAL="0123456789abcdefghijklmnopqrstuvwxy",MCOL=["var(--call)","var(--b2)","var(--b5)"],MORD=["SB","BB","UTG","UTG+1","LJ","HJ","CO","BTN"];
let MU={mode:"cash",stack:30,cat:0,sit:-1,pos:0,part:"all",msg:""};
try{const m=JSON.parse(localStorage.getItem("pfs_mtt")||"null");if(m){MU.mode=m.mode=="mtt"?"mtt":"cash";MU.stack=m.stack;MU.cat=m.cat}}catch(e){}
function mSave(){try{localStorage.setItem("pfs_mtt",JSON.stringify({mode:MU.mode,stack:MU.stack,cat:MU.cat}))}catch(e){}}
function mCell(ch,i){const k=ch.d[i];return k=="z"?null:MST[MAL.indexOf(k)]}
function mRangeText(ch,parts){const o=[];for(let i=0;i<169;i++){const q=mCell(ch,i);if(!q)continue;let w=0;for(const p of parts)w+=q[p];if(w>0)o.push(cellName(i)+(w<4?":"+w/4:""))}return o.join(",")}
function mFirstIn(S){const a=MTT.sits.find(s=>s.s==S&&s.k=="sbfi");if(a)return a.ch[0];for(const s of MTT.sits)if(s.s==S&&s.c==0){const c=s.ch.find(c=>c.p=="SB"&&c.f[0]>0.5);if(c)return c}return null}
// Postflop spots that can be built from a situation: opener's raising range against one caller, or the two blinds.
function mttSpots(s){const out=[],S=s.s,r2=x=>Math.round(x*100)/100;
 if(s.o){const os=MTT.sits[s.o[0]],O=os.ch[s.o[1]],z=O.z||2.25;
  for(const ch of s.ch){if(ch.p==O.p||!(ch.f[0]>0.5)||MORD.indexOf(ch.p)<0)continue;
   const first=MORD.indexOf(ch.p)<MORD.indexOf(O.p),cr=mRangeText(ch,[0]),or=mRangeText(O,[1]);
   out.push({n:O.p+" open, "+ch.p+" call",pl:first?[ch.p,O.p]:[O.p,ch.p],r:first?[cr,or]:[or,cr],pot:r2(2*z+1+(ch.p=="SB"?0:0.5)+(ch.p=="BB"?0:1)),stack:r2(S-z),pfr:first?1:0,sub:O.p+" range from "+os.t})}}
 if(s.c==2){const fi=mFirstIn(S),vl=MTT.sits.find(x=>x.s==S&&x.k=="bbvl"),vs=MTT.sits.find(x=>x.s==S&&x.k=="bbvs"),mine=s.k=="sbfi";
  if(fi&&vl&&(mine||s.k=="bbvl")&&fi.f[0]>0.5)out.push({n:"SB limp, BB check",pl:["SB","BB"],r:[mRangeText(fi,[0]),mRangeText((s.k=="bbvl"?s:vl).ch[0],[0])],pot:3,stack:S-1,pfr:0,sub:"limped pot"});
  if(fi&&vs&&(mine||s.k=="bbvs")&&fi.f[1]>0.5){const z=fi.z||3;out.push({n:"SB open, BB call",pl:["SB","BB"],r:[mRangeText(fi,[1]),mRangeText(vs.ch[0],[0])],pot:r2(2*z+1),stack:r2(S-z),pfr:0,sub:"SB raises to "+z+"bb"})}}
 return out}
function drawLibAll(){$("libMode").innerHTML=[["cash","Cash"],["mtt","MTT"]].map(([k,l])=>'<button class="seg'+(MU.mode==k?" on":"")+'" data-lmode="'+k+'">'+l+'<\/button>').join("");
 $("libCash").style.display=MU.mode=="cash"?"":"none";$("libMtt").style.display=MU.mode=="mtt"?"":"none";if(MU.mode=="cash")drawLib();else drawMtt()}
function drawMtt(){if(MU.sit>=0)return drawMttChart();
 const stacks=[...new Set(MTT.sits.map(s=>s.s))];if(!stacks.includes(MU.stack))MU.stack=30;
 const cats=[...new Set(MTT.sits.filter(s=>s.s==MU.stack).map(s=>s.c))];if(!cats.includes(MU.cat))MU.cat=cats[0];
 $("libMtt").innerHTML='<div class="small dim" style="margin-bottom:5px">Stack, big blinds<\/div><div class="chips" style="margin-bottom:10px">'+stacks.map(x=>'<button class="chip'+(x==MU.stack?" on":"")+'" data-mstack="'+x+'">'+x+'<\/button>').join("")
  +'<\/div><div class="chips" style="margin-bottom:6px">'+cats.map(c=>'<button class="chip'+(c==MU.cat?" on":"")+'" data-mcat="'+c+'">'+MTT.cats[c]+'<\/button>').join("")
  +'<\/div><div class="list">'+MTT.sits.map((s,i)=>s.s!=MU.stack||s.c!=MU.cat?"":'<button data-msit="'+i+'"><span class="grow">'+esc(s.t)+'<br><span class="small dim">'+s.ch.map(c=>c.p).join(" · ")+'<\/span><\/span><span class="dim">&rsaquo;<\/span><\/button>').join("")
  +'<\/div><p class="note">From your MTT preflop spreadsheet. Mixed hands are rounded to quarters.<\/p>'}
function drawMttChart(){const s=MTT.sits[MU.sit];if(!(MU.pos<s.ch.length))MU.pos=0;const ch=s.ch[MU.pos],f=ch.f,fold=Math.max(0,100-f[0]-f[1]-f[2]);
 const parts=[0,1,2].filter(k=>f[k]>0);if(MU.part!="all"&&!parts.includes(+MU.part))MU.part="all";
 let g="";for(let i=0;i<169;i++){const q=mCell(ch,i);g+=q?'<div class="cell mc'+(q[0]+q[1]+q[2]?"":" off")+'"><span class="mf">'+[0,1,2].map(k=>q[k]?'<i style="width:'+q[k]*25+'%;background:'+MCOL[k]+'"><\/i>':"").join("")+'<\/span><span class="nm">'+cellName(i)+'<\/span><\/div>':'<div class="cell nr"><span class="nm">'+cellName(i)+'<\/span><\/div>'}
 const sw=(c,l,v)=>'<span><i class="sw" style="background:'+c+'"><\/i>'+l+" "+v.toFixed(1)+'%<\/span>',spots=mttSpots(s);
 $("libMtt").innerHTML='<div class="mhead"><button class="btn" data-mback="1">&lsaquo; '+s.s+'bb · '+MTT.cats[s.c]+'<\/button><b class="grow">'+esc(s.t)+'<\/b><\/div>'
  +(s.ch.length>1?'<div class="chips" style="margin-bottom:8px">'+s.ch.map((c,i)=>'<button class="chip'+(i==MU.pos?" on":"")+'" data-mpos="'+i+'">'+c.p+'<\/button>').join("")+'<\/div>':'<div class="small dim" style="margin-bottom:6px">'+ch.p+'<\/div>')
  +'<div class="grid">'+g+'<\/div><div class="legend">'+sw("#3a3a3a","Fold",fold)+[0,1,2].map(k=>f[k]>0?sw(MCOL[k],esc(ch.a[k]),f[k]):"").join("")+(ch.d.includes("z")?'<span><i class="sw" style="background:#141414;border:1px solid var(--line)"><\/i>not in range here<\/span>':"")+'<\/div>'
  +(ch.w?'<p class="note" style="color:var(--acc)">'+esc(ch.w)+'<\/p>':"")+(s.n?'<p class="note">'+esc(s.n)+'<\/p>':"")
  +'<div class="panel" style="margin-top:12px"><h2>Use in the solver<\/h2>'
  +(spots.length?'<div class="list" style="margin-bottom:10px">'+spots.map((p,i)=>'<button data-mspot="'+i+'"><span class="grow"><b>'+esc(p.n)+'<\/b><br><span class="small dim">pot '+p.pot+', stack '+p.stack+" · "+esc(p.sub)+'<\/span><\/span><span class="tag">Load<\/span><\/button>').join("")+'<\/div>':"")
  +(parts.length?'<div class="small dim" style="margin-bottom:5px">Or send this chart to one player<\/div><div class="chips" style="margin-bottom:8px">'+(parts.length>1?'<button class="chip'+(MU.part=="all"?" on":"")+'" data-mpart="all">Everything played<\/button>':"")+parts.map(k=>'<button class="chip'+(MU.part==k||parts.length==1?" on":"")+'" data-mpart="'+k+'">'+esc(ch.a[k])+'<\/button>').join("")
   +'<\/div><div class="row"><button class="btn grow" data-msend="0">First to act<\/button><button class="btn grow" data-msend="1">In position<\/button><\/div>':"")
  +'<div class="mok">'+esc(MU.msg)+'<\/div><\/div>';MU.msg=""}
function mttClick(t,d){
 if(d.lmode){MU.mode=d.lmode;MU.sit=-1;mSave();drawLibAll()}
 else if(d.mstack){MU.stack=+d.mstack;mSave();drawMtt()}
 else if(d.mcat){MU.cat=+d.mcat;mSave();drawMtt()}
 else if(d.msit){MU.sit=+d.msit;MU.pos=0;MU.part="all";drawMtt();$("shLib").scrollTop=0}
 else if(d.mback){MU.sit=-1;drawMtt()}
 else if(d.mpos){MU.pos=+d.mpos;MU.part="all";drawMtt()}
 else if(d.mpart){MU.part=d.mpart=="all"?"all":+d.mpart;drawMtt()}
 else if(d.mspot){const s=MTT.sits[MU.sit],p=mttSpots(s)[+d.mspot];readSetupSafe();ST.pot=p.pot;ST.stack=p.stack;ST.names=p.pl.slice();ST.rt=p.r.slice();ST.pfr=p.pfr;ST.spotName=p.n;ST.spotSub="MTT "+s.s+"bb, "+s.t;initRanges();ST.rt=RANGES.map(r=>r.text);save();MU.sit=-1;sheet(null);drawSetup()}
 else if(d.msend){const s=MTT.sits[MU.sit],ch=s.ch[MU.pos],parts=[0,1,2].filter(k=>ch.f[k]>0),use=MU.part=="all"?parts:[+MU.part],p=+d.msend;readSetupSafe();ST.rt[p]=mRangeText(ch,use);ST.names[p]=ch.p==ST.names[1-p]?ch.p+"2":ch.p;ST.spotName="Custom spot";ST.spotSub="MTT "+s.s+"bb ranges";initRanges();ST.rt=RANGES.map(r=>r.text);save();drawSetup();
  MU.msg=ch.p+" "+(MU.part=="all"?"range":ch.a[+MU.part].toLowerCase()+" range")+" set as the "+(p?"in-position":"first-to-act")+" player, "+rangeCombos(RANGES[p]).toFixed(0)+" combos. Pot and stack are unchanged.";drawMtt()}
 else return false;return true}
"""
JS = JS.replace('__MTT__', mtt)

h = once(h, '// ---------------------------------------------------------------- events\n',
         JS.lstrip('\n') + '// ---------------------------------------------------------------- events\n')
h = once(h, 'if(t.id=="libBtn"){drawLib();sheet("shLib")}',
         'if(mttClick(t,d)){}\n else if(t.id=="libBtn"){MU.sit=-1;drawLibAll();sheet("shLib")}')

ver = sys.argv[4] if len(sys.argv) > 4 else None
if ver:
    m = re.search(r'textContent="(v\d+)( · )"', h)
    if not m: sys.exit('version label not found')
    h = h.replace(m.group(0), 'textContent="%s%s%s"' % (m.group(1), ver, m.group(2)))
open(out, 'w', encoding='utf8').write(h)
print('written', out, len(h), 'bytes')
