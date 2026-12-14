// The settings page JogDeckSettings serves. One small self-contained file:
// no fonts or scripts from the internet, because in setup the phone has none.
// It asks /c for the fields and values, /n for the Wi-Fi networks, and sends
// the form to /s, files to /u in 32 KB pieces (X-Key/X-Name/X-At/X-Total headers), deletes with /d.
#pragma once

static const char JOGDECK_SETTINGS_PAGE[] PROGMEM = R"JDPAGE(<!DOCTYPE html>
<html lang=en><head><meta charset=utf-8>
<meta name=viewport content="width=device-width,initial-scale=1">
<title>JogDeck</title>
<style>
*{box-sizing:border-box}
body{margin:0;font:16px/1.45 -apple-system,BlinkMacSystemFont,"Segoe UI",Roboto,sans-serif;background:#F2F5F5;color:#1C2626}
header{background:#14898F;color:#fff;padding:20px 18px 18px}
header div{max-width:560px;margin:0 auto}
h1{margin:0;font-size:22px;font-weight:700}
#st{margin:2px 0 0;font-size:14px;opacity:.9}
main{max-width:560px;margin:0 auto;padding:6px 14px 32px}
section{background:#fff;border-radius:12px;padding:16px;margin:14px 0;box-shadow:0 1px 3px rgba(0,0,0,.07)}
h2{font-size:13px;margin:0 0 4px;color:#117A80;text-transform:uppercase;letter-spacing:.06em}
label{display:block;font-weight:600;margin:16px 0 4px}
.h{font-size:13px;color:#5E6E6E;margin:0 0 6px}
.h a{color:#117A80;word-break:break-all}
.need{border:2px solid #E0A100;background:#FFFBEF}
input,select,textarea{width:100%;font:inherit;padding:11px 12px;border:1px solid #CCD6D6;border-radius:8px;background:#fff;color:inherit}
textarea{font:14px/1.45 ui-monospace,Menlo,Consolas,monospace;resize:vertical}
input:focus,select:focus,textarea:focus{outline:2px solid #14898F;outline-offset:-1px}
.sw{display:flex;align-items:center;justify-content:space-between;gap:12px}
.sw input{width:22px;height:22px;accent-color:#117A80;flex:none}
button{font:inherit;font-weight:600;border:0;border-radius:8px;padding:14px;width:100%;background:#117A80;color:#fff;cursor:pointer}
button:active{background:#14898F}
.s{background:#E6F2F2;color:#117A80;width:auto;padding:7px 14px;font-size:14px;margin-top:10px}
.row{display:flex;align-items:center;justify-content:space-between;gap:8px;padding:8px 0;border-bottom:1px solid #EDF1F1;font-size:15px;word-break:break-all}
.row small{color:#5E6E6E;white-space:nowrap}
.row .s{margin:0}
#m{margin:14px 0 0;padding:12px 14px;border-radius:10px;background:#1C2626;color:#fff;font-size:15px}
.bar{position:sticky;bottom:0;padding:10px 0 14px;background:linear-gradient(transparent,#F2F5F5 30%)}
.lh{display:flex;align-items:baseline;justify-content:space-between;gap:10px}.lh label{margin-bottom:4px}
.lk{width:auto;padding:4px 2px;background:none;color:#117A80;font-size:14px}
.pw{position:relative}.pw input{padding-right:70px}
.eye{position:absolute;right:4px;top:4px;bottom:4px;width:auto;padding:0 12px;background:#E6F2F2;color:#117A80;font-size:13px}
#wj{margin-top:14px}#wj:disabled{background:#9DBFC1}
#m.bad{background:#8A2B2B}
a{color:#117A80}
footer{text-align:center;color:#8A9696;font-size:12px;padding:0 0 24px}
.rw{display:flex;align-items:center;gap:6px;padding:7px 0;border-bottom:1px solid #EDF1F1}
.rw input,.rw select{width:auto;flex:1 1 0;min-width:0;padding:8px}
.rw select{flex:0 0 auto;padding:8px 4px}
.rw input[type=checkbox]{flex:none;width:22px;height:22px;accent-color:#117A80}
.rw span{flex:1;min-width:0;word-break:break-all}
.ic{flex:none;width:34px;padding:7px 0;background:#E6F2F2;color:#117A80;font-size:13px}
.ic:disabled{opacity:.3}
.ad{display:flex;gap:6px;margin-top:10px}.ad input{flex:1;min-width:0}.ad button{width:auto;padding:0 16px}
.chip{width:auto;padding:5px 12px;margin:8px 6px 0 0;border-radius:16px;background:#E6F2F2;color:#117A80;font-size:14px}
.er{color:#8A2B2B;font-size:14px;margin-top:6px}
.on{color:#117A80;font-size:13px;font-weight:600}
.dt{display:flex;gap:8px}.dt input{flex:1;min-width:0}
.pk{display:grid;grid-template-columns:1fr auto auto auto;gap:6px;padding:9px 0;border-bottom:1px solid #EDF1F1}
.pk select{grid-column:1/-1}.pk input{min-width:0}
</style></head><body>
<header><div><h1 id=t>JogDeck</h1><p id=st>Loading&hellip;</p></div></header>
<main><form id=F>
<section><h2>Wi-Fi</h2>
<div class=h>JogDeck joins the first one it can see, from the top.</div><div id=wl></div>
<div class=lh><label for=ws id=wsl>Add a network</label><button type=button class=lk id=rs>Scan again</button></div>
<select id=ws></select>
<input id=wo placeholder="Network name" autocomplete=off autocapitalize=none hidden style="margin-top:8px">
<label for=wp>Password</label><input id=wp type=password autocomplete=off>
<button type=button id=wj>Connect</button></section>
<section id=fs hidden><h2>Settings</h2><div id=fl></div></section>
<div class=bar><p id=m hidden></p><button id=sv hidden>Save settings</button></div>
</form></main>
<footer>Lonely Binary JogDeck</footer>
<script>
const $=s=>document.querySelector(s),O='\x01';
function help(t){const d=E('div',{className:'h'});t.split(/(https?:\/\/[^\s]+)/).forEach((p,i)=>{if(i%2){const m=p.match(/^(.*?)([.,;:!?)]*)$/);d.append(E('a',{href:m[1],target:'_blank',rel:'noopener',textContent:m[1]}),m[2])}else if(p)d.append(p)});return d}
function E(t,a,...c){const e=document.createElement(t);for(const k in a||{})e[k]=a[k];e.append(...c);return e}
const J=(u,o)=>fetch(u,o).then(r=>r.json()),wait=t=>new Promise(r=>setTimeout(r,t));
const piece=(k,file,at)=>new Promise((ok,no)=>{const x=new XMLHttpRequest(),b=file.slice(at,at+32768);x.open('POST','/u');x.timeout=20000;
 const h={'X-Key':encodeURIComponent(k),'X-Name':encodeURIComponent(file.name),'X-At':at,'X-Total':file.size,'Content-Type':'application/octet-stream'};
 for(const n in h)x.setRequestHeader(n,h[n]);
 x.onload=()=>{try{ok(JSON.parse(x.responseText))}catch(e){no(e)}};x.onerror=x.ontimeout=no;x.send(b)});
async function send(k,file){msg('Uploading '+file.name+'…');
 for(let at=0;;){let r,t=0;
  for(;;){try{r=await piece(k,file,at);break}catch(e){if(++t>3)throw e;await wait(500)}}
  if(!r.ok)return r;at+=32768;if(at>=file.size)return r;
  msg('Uploading '+file.name+' '+Math.round(at*100/file.size)+'%')}
}
let C={f:[]},nets=[];
// a password box with a Show / Hide button
function eye(i){const w=E('div',{className:'pw'}),b=E('button',{type:'button',className:'eye',textContent:'Show'});
 b.onclick=()=>{const s=i.type=='password';i.type=s?'text':'password';b.textContent=s?'Hide':'Show'};
 i.replaceWith?.call(i,w);w.append(i,b);return w}
function msg(t,bad){const m=$('#m');m.textContent=t||'';m.className=bad?'bad':'';m.hidden=!t}
function kb(n){return n<1024?n+' B':n<1048576?(n/1024).toFixed(0)+' KB':(n/1048576).toFixed(1)+' MB'}
async function load(){
 C=await J('/c');document.title=C.p+' - JogDeck';$('#t').textContent=C.p;
 $('#st').textContent=C.on?'On '+C.ws+' · '+C.ip+' · jogdeck.local':C.ap?'Setup network '+C.an:'Not on Wi-Fi';
 savedNets();fillNets();fields();
}
const saved=n=>C.wl.some(w=>w[0]==n);
function savedNets(){
 const b=$('#wl'),k=C.wl.filter(w=>!w[1]).length;b.innerHTML='';
 $('#wsl').textContent=C.wl.length?'Add a network':'Network';
 C.wl.forEach(([n,fix],i)=>{
  const bt=(t,a,dis)=>{const x=E('button',{type:'button',className:'ic',textContent:t,disabled:dis});
   x.onclick=async()=>{if(a=='forget'&&!confirm('Forget '+n+'?'))return;
    try{const r=await J('/w',{method:'POST',body:new URLSearchParams({a,i})});if(!r.ok)throw r.e;refresh()}catch(e){msg('Could not change the list',1)}};return x};
  b.append(E('div',{className:'rw'},E('span',{},n,' ',n==C.ws&&C.on?E('small',{className:'on'},'connected'):fix?E('small',{className:'h'},'built in'):''),
   ...(fix?[]:[bt('▲','up',!i),bt('▼','down',i>=k-1),bt('✕','forget')])))});
}
// after a list or file change: only those parts again, so edits not yet saved stay
async function refresh(){
 const c=await J('/c');for(const k of ['wl','ws','on','fs'])C[k]=c[k];savedNets();fillNets();
 for(const f of c.f)if(f.t=='files'){const o=$('#fb_'+f.k);if(o)o.replaceWith(filesBox(f))}
}
function fillNets(){
 const s=$('#ws'),cur=s.value;s.innerHTML='';
 s.append(E('option',{value:'',textContent:C.wl.length?'—':nets.length?'Choose a network…':'Looking for networks…'}));
 for(const n of nets)s.append(E('option',{value:n,textContent:n+(saved(n)?' (saved)':'')}));
 s.append(E('option',{value:O,textContent:'Other network…'}));
 if(cur&&[...s.options].some(o=>o.value==cur))s.value=cur;wifiChange();
}
function wifiChange(){
 const v=$('#ws').value;$('#wo').hidden=v!=O;$('#wj').disabled=!v;
 $('#wj').textContent=v&&saved(v)&&v!=O?(v==C.ws&&C.on?'Update password':'Connect to '+v):'Connect';
 $('#wp').placeholder=v&&saved(v)?'Saved - leave empty to keep it':'Leave empty if it has none';
}
async function scan(again){
 for(let i=0;i<12;i++){
  try{const r=await J('/n'+(again&&!i?'?r=1':''));if(!r.busy){nets=r.n;fillNets();return}}catch(e){}
  await wait(1500)}
}
function fields(){
 const b=$('#fl');b.innerHTML='';$('#fs').hidden=$('#sv').hidden=!C.f.length;
 for(const f of C.f){
  const id='f_'+f.k;let e;
  if(f.t=='toggle'){b.append(E('label',{className:'sw',htmlFor:id},f.l,E('input',{type:'checkbox',id,checked:!!f.v})));if(f.h)b.append(help(f.h));continue}
  if(f.t=='number')e=E('input',{id,type:'number',min:f.min,max:f.max,value:f.v,inputMode:'numeric'});
  else if(f.t=='choice'){e=E('select',{id});f.o.forEach((o,i)=>e.append(E('option',{value:i,textContent:o,selected:i==f.v})))}
  else if(f.t=='list')e=E('textarea',{id,value:f.v,rows:Math.min(14,Math.max(4,f.v.split('\n').length+1)),spellcheck:false,autocapitalize:'none'});
  else if(f.t=='secret')e=eye(E('input',{id,type:'password',autocomplete:'off',placeholder:f.set?'Saved - leave empty to keep it':'Not set yet',className:f.set?'':'need'}));
  else if(f.t=='files')e=filesBox(f);
  else if(f.t=='rows')e=rowsBox(f);
  else if(f.t=='time')e=E('input',{id,type:'time',value:f.v,step:60});
  else if(f.t=='datetime')e=dateBox(f);
  else if(f.t=='picks')e=picksBox(f);
  else e=E('input',{id,value:f.v,autocomplete:'off'});
  b.append(E('label',{htmlFor:id},f.l));if(f.h)b.append(help(f.h));b.append(e);
 }
}
function rowsBox(f){
 const cols=f.c.split('|').map(s=>{const[n,k,a]=s.split(':');return{n:n.trim(),k:(k||'text').trim(),a:(a||'').trim()}});
 const len=c=>+c.a||40,opt=c=>c.a.split(',').map(s=>s.trim());
 const fix=(c,v)=>{v=(v||'').replace(/[|\n\r]/g,'').trim();if(c.k=='upper')v=v.toUpperCase();return v.slice(0,len(c)).trim()};
 let R=f.v.split('\n').map(l=>l.trim()).filter(l=>l).map(l=>l.split('|').map(s=>s.trim()));
 const d=E('div',{id:'f_'+f.k}),L=E('div'),er=E('div',{className:'er'}),cnt=E('small',{className:'h'}),ch=E('div');
 const dup=(v,me)=>R.some((r,i)=>i!==me&&r[0].toUpperCase()==v.toUpperCase());
 const guess=v=>{for(const g of f.g.split(';')){const[o,l]=g.split('=');if(o&&l&&(l.trim()=='*'||l.split(',').some(x=>x.trim().toUpperCase()==v.toUpperCase())))return o.trim()}return ''};
 d.value=()=>R.map(r=>cols.map((c,j)=>r[j]??'').join(' | ')).join('\n');
 function add(v){v=fix(cols[0],v);er.textContent='';if(!v)return false;
  if(dup(v,-1)){er.textContent=v+' is already in the list';return false}
  if(R.length>=f.max){er.textContent='At most '+f.max+' - delete one first';return false}
  let gd=0;R.push(cols.map((c,j)=>{if(!j)return v;if(c.k=='toggle')return '1';if(c.k=='number')return c.a.split(',')[0];
   if(c.k=='choice'){const o=opt(c),g=!gd++&&guess(v);return o.includes(g)?g:o[0]}return ''}));draw();return true}
 function draw(){L.innerHTML='';
  R.forEach((r,i)=>{const bt=(t,fn,dis)=>{const x=E('button',{type:'button',className:'ic',textContent:t,disabled:dis});x.onclick=()=>{fn();draw()};return x};
   const w=E('div',{className:'rw'},bt('▲',()=>[R[i-1],R[i]]=[R[i],R[i-1]],!i),bt('▼',()=>[R[i+1],R[i]]=[R[i],R[i+1]],i==R.length-1));
   cols.forEach((c,j)=>{let e;
    if(c.k=='toggle'){e=E('input',{type:'checkbox',checked:r[j]!='0',title:c.n});e.onchange=()=>r[j]=e.checked?'1':'0'}
    else if(c.k=='choice'){e=E('select',{title:c.n});for(const o of opt(c))e.append(E('option',{value:o,textContent:o,selected:o==r[j]}));e.onchange=()=>r[j]=e.value}
    else if(c.k=='number'){const[a,b]=c.a.split(',');e=E('input',{type:'number',min:a,max:b,value:r[j]||a,inputMode:'numeric',title:c.n});e.onchange=()=>r[j]=e.value}
    else{e=E('input',{value:r[j]||'',maxLength:len(c),autocapitalize:c.k=='upper'?'characters':'none',spellcheck:false,title:c.n});
     e.onchange=()=>{const v=fix(c,e.value);if(!j&&(!v||dup(v,i))){er.textContent=v?v+' is already in the list':'It cannot be empty';e.value=r[j];return}er.textContent='';r[j]=e.value=v}}
    w.append(e)});
   w.append(bt('✕',()=>R.splice(i,1)));L.append(w)});
  if(!R.length)L.append(E('div',{className:'h'},'Nothing yet.'));
  cnt.textContent=R.length+' of '+f.max;ch.innerHTML='';
  for(const h of f.hint.split(',').map(s=>s.trim()).filter(s=>s&&!dup(fix(cols[0],s),-1))){
   const x=E('button',{type:'button',className:'chip',textContent:'+ '+h});x.onclick=()=>add(h);ch.append(x)}
 }
 const inp=E('input',{placeholder:'Add a '+cols[0].n,maxLength:len(cols[0]),autocapitalize:cols[0].k=='upper'?'characters':'none',spellcheck:false,enterKeyHint:'done'}),
  ab=E('button',{type:'button',className:'s',textContent:'Add'});
 const go=()=>{if(add(inp.value))inp.value=''};ab.onclick=go;
 inp.onkeydown=ev=>{if(ev.key=='Enter'){ev.preventDefault();go()}};
 d.append(L,E('div',{className:'ad'},inp,ab),er,cnt,ch);draw();return d;
}
const p2=n=>String(n).padStart(2,'0');
// date + time, the phone's own to start with; sent only once changed or the button is pressed
function dateBox(f){
 const d=E('div',{id:'f_'+f.k}),dt=E('input',{type:'date'}),tm=E('input',{type:'time',step:60});let set=false;
 const now=()=>{const n=new Date();dt.value=n.getFullYear()+'-'+p2(n.getMonth()+1)+'-'+p2(n.getDate());tm.value=p2(n.getHours())+':'+p2(n.getMinutes())};
 now();dt.onchange=tm.onchange=()=>set=true;
 const b=E('button',{type:'button',className:'s',textContent:"Use this phone's time"});b.onclick=()=>{now();set=true;msg('Press Save settings to set it.')};
 d.value=()=>{if(!set||!dt.value||!tm.value)return '';const[y,m,dd]=dt.value.split('-'),[h,mi]=tm.value.split(':');
  return String(Math.round(new Date(+y,m-1,+dd,+h,+mi).getTime()/1000))};
 d.append(E('div',{className:'dt'},dt,tm),b);return d;
}
// a list where each item is picked from the options, then named
function picksBox(f){
 const sh=o=>{let s=o.trim();if(/^(UTC|GMT)/.test(s)&&s.includes(' '))s=s.slice(s.indexOf(' ')+1);return s.split(/[,(\/]/)[0].trim()||o};
 let R=f.v.split('\n').map(l=>l.trim()).filter(l=>l).map(l=>{const i=l.lastIndexOf('|');return[i<0?l:l.slice(0,i).trim(),i<0?0:+l.slice(i+1)||0]});
 const d=E('div',{id:'f_'+f.k}),L=E('div'),cnt=E('small',{className:'h'});
 d.value=()=>R.map(([n,i])=>(n.replace(/[|\n]/g,'').trim()||sh(f.o[i]))+' | '+i).join('\n');
 const sel=v=>{const s=E('select');f.o.forEach((o,i)=>s.append(E('option',{value:i,textContent:o,selected:i==v})));return s};
 function draw(){L.innerHTML='';
  R.forEach((r,i)=>{const bt=(t,fn,dis)=>{const x=E('button',{type:'button',className:'ic',textContent:t,disabled:dis});x.onclick=()=>{fn();draw()};return x};
   const s=sel(r[1]),n=E('input',{value:r[0]==sh(f.o[r[1]])?'':r[0],placeholder:sh(f.o[r[1]]),maxLength:24});
   s.onchange=()=>{r[1]=+s.value;n.placeholder=sh(f.o[r[1]]);if(!n.value)r[0]=''};n.oninput=()=>r[0]=n.value;
   L.append(E('div',{className:'pk'},s,n,bt('▲',()=>[R[i-1],R[i]]=[R[i],R[i-1]],!i),bt('▼',()=>[R[i+1],R[i]]=[R[i],R[i+1]],i==R.length-1),bt('✕',()=>R.splice(i,1))))});
  if(!R.length)L.append(E('div',{className:'h'},'Nothing yet.'));
  cnt.textContent=R.length+' of '+f.max;ad.disabled=R.length>=f.max;
 }
 const pick=sel(0),ad=E('button',{type:'button',className:'s',textContent:'Add'});
 ad.onclick=()=>{if(R.length<f.max){R.push(['',+pick.value]);draw()}};
 d.append(L,E('label',{},'Add'),pick,E('div',{},ad,' ',cnt));draw();return d;
}
function filesBox(f){
 const d=E('div',{id:'fb_'+f.k}),inp=E('input',{type:'file',multiple:true,accept:f.a||'',id:'f_'+f.k,style:'margin-top:6px'});
 for(const [n,s] of f.files){
  const del=E('button',{type:'button',className:'s',textContent:'Delete'});
  del.onclick=async()=>{if(!confirm('Delete '+n+'?'))return;await J('/d',{method:'POST',body:new URLSearchParams({k:f.k,n})});msg('Deleted '+n);refresh()};
  d.append(E('div',{className:'row'},E('span',{},n,' ',E('small',{},kb(s))),del));
 }
 if(!f.files.length)d.append(E('div',{className:'h'},'No files yet.'));
 const up=E('button',{type:'button',className:'s',textContent:'Upload'});
 up.onclick=async()=>{
  if(!inp.files.length){inp.click();return}
  for(const file of inp.files){
   try{const r=await send(f.k,file);if(!r.ok){msg(file.name+': '+r.e,1);return}}
   catch(e){msg('Upload failed: '+file.name,1);return}
  }
  msg('Uploaded.');refresh();
 };
 d.append(inp,E('div',{},up,E('small',{className:'h',style:'margin-left:10px'},kb(C.fs)+' free')));return d;
}
async function save(ev){
 ev.preventDefault();const p=new URLSearchParams();
 for(const f of C.f){
  if(f.t=='files')continue;const e=$('#f_'+f.k);const v=f.t=='toggle'?(e.checked?1:0):typeof e.value=='function'?e.value():e.value;
  if((f.t=='secret'||f.t=='datetime')&&!v)continue;p.append('f_'+f.k,v);
  if(f.t=='datetime')try{p.append('z_'+f.k,Intl.DateTimeFormat().resolvedOptions().timeZone||'')}catch(x){}
 }
 msg('Saving…');
 try{const r=await J('/s',{method:'POST',body:p});if(!r.ok)throw r.e}
 catch(e){msg('Could not save'+(typeof e=='string'?': '+e:''),1);return}
 msg('Saved.');load();
}
// The Wi-Fi card's own button: saves only the network, puts it first and joins it
async function join(){
 let s=$('#ws').value;if(s==O)s=$('#wo').value.trim();const pw=$('#wp').value;
 if(!s){msg('Choose a network first',1);return}
 if(!saved(s)&&C.wl.filter(x=>!x[1]).length>=5&&!confirm('5 networks are saved. Adding '+s+' forgets the last one in the list.'))return;
 msg('Saving '+s+'…');
 try{const r=await J('/s',{method:'POST',body:new URLSearchParams({ws:s,wp:pw})});if(!r.ok)throw r.e}
 catch(e){msg('Could not save'+(typeof e=='string'?': '+e:''),1);return}
 $('#wp').value='';$('#wp').type='password';$('#wp').nextSibling.textContent='Show';
 msg('Saved. JogDeck is joining '+s+'…');
 for(let i=0;i<20;i++){
  await wait(2000);
  try{const c=await J('/c');if(c.on&&c.ws==s){msg('JogDeck is on '+s+'. Join '+s+' with this phone too, then open http://jogdeck.local or http://'+c.ip+' to change settings later.');return}}
  catch(e){msg('The phone lost the setup network. If JogDeck\'s screen now shows "jogdeck.local", it has joined '+s+'. If it shows '+C.an+' again, check the password.');return}
 }
 msg('JogDeck could not join '+s+'. Check the password and try again.',1);
}
$('#F').onsubmit=save;$('#ws').onchange=wifiChange;$('#wj').onclick=join;eye($('#wp'));
for(const i of ['#wp','#wo'])$(i).onkeydown=e=>{if(e.key=='Enter'){e.preventDefault();join()}};$('#rs').onclick=()=>{msg('');scan(1)};
load().then(()=>scan(0)).catch(()=>msg('JogDeck did not answer. Reload the page.',1));
</script></body></html>)JDPAGE";
