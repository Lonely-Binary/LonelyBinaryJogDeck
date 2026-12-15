// Starts the page on JogDeck: loads /api/config and connects the page to the
// board. build.py puts this in place of the design's own start-up code.
!function(){
function J(u,b){return fetch(u,b===void 0?void 0:{method:"POST",headers:{"Content-Type":"application/json"},body:JSON.stringify(b)}).then(function(r){
 if(r.ok)return r.json();return r.json().then(function(x){throw x&&x.e||r.status},function(){throw r.status})})}
function C(x){return JSON.parse(JSON.stringify(x))}
var app=document.getElementById("app");
J("/api/config").then(function(c){
 var type={},last;
 c.groups.forEach(function(g){g.items.forEach(function(i){type[i.key]=i.type;if(i.type=="dateTime"&&!c.values[i.key])c.values[i.key]="T"})});
 last=C(c.values);
 // only what changed; a date and time goes as Unix time plus the phone's zone
 c.onSave=function(v){var o={},k,n=0,d;
  for(k in v){if(type[k]=="files"||JSON.stringify(v[k])===JSON.stringify(last[k]))continue;
   if(type[k]=="dateTime"){d=new Date(v[k]);if(isNaN(d))continue;o[k]=String(Math.round(d/1e3));try{o[k+"~tz"]=Intl.DateTimeFormat().resolvedOptions().timeZone||""}catch(e){}}
   else o[k]=v[k];n++}
  return n?J("/api/save",o).then(function(){last=C(v)}):Promise.resolve()};
 c.onScan=function(){return J("/api/wifi/scan")};
 c.onOrder=function(l){J("/api/wifi/order",l)};
 // JogDeck may change channel while it joins: the phone can lose it for a
 // moment, so keep asking for up to 30 s
 c.onConnect=function(s,p){return J("/api/wifi/connect",{ssid:s,pass:p}).then(function(){return new Promise(function(ok,no){var n=30;
  (function ask(){setTimeout(function(){J("/api/wifi/status").then(function(r){
   if(r.state=="connected")ok({ip:r.ip});else if(r.state=="connecting"&&--n>0)ask();else no(r.state=="badpw"?"badpw":"notfound")},
   function(){--n>0?ask():no("notfound")})},1e3)})()})},function(){throw"notfound"})};
 c.onDelete=function(n,k){J("/api/files/delete",{key:k,name:n})};
 // files go in 32 KB pieces: one long request over Wi-Fi can stall for good
 c.onUpload=function(f,prog,k){var at=0;
  function piece(tries){var end=Math.min(at+32768,f.size),x=new XMLHttpRequest;
   return new Promise(function(ok,no){
    x.open("POST","/api/files?key="+encodeURIComponent(k)+"&name="+encodeURIComponent(f.name)+"&at="+at+"&total="+f.size);
    x.setRequestHeader("Content-Type","application/octet-stream");x.timeout=2e4;
    x.setRequestHeader("X-Key",encodeURIComponent(k));x.setRequestHeader("X-Name",encodeURIComponent(f.name));x.setRequestHeader("X-At",at);x.setRequestHeader("X-Total",f.size);
    x.upload.onprogress=function(e){prog((at+e.loaded)/(f.size||1))};
    x.onload=function(){if(x.status<300)return ok();var m;try{m=JSON.parse(x.responseText).e}catch(e){}no({m:m,hard:x.status>=400&&x.status<500||x.status==507})};
    x.onerror=x.ontimeout=function(){no({})};x.send(f.slice(at,end))
   }).then(function(){at=end;prog(at/(f.size||1));if(at<f.size)return piece(3)},
    function(e){if(!e.hard&&tries>0)return new Promise(function(r){setTimeout(r,600)}).then(function(){return piece(tries-1)});throw e.m||"Upload failed"})}
  return piece(3)};
 c.autoTheme=1;
 var scan=!c.wifi.scan.length;
 if(scan)c.wifiState="scanning";
 var page=JD.mount(app,c);
 if(scan)c.onScan().then(function(l){c.wifi.scan=l},function(){}).then(function(){page.wifi({st:"list"})});
 if(c.software)software(c.software);
},function(){app.textContent="Could not load the settings. Reload the page."});
// The Software card: this program's version, an update, and the other projects
function software(sw){
 var h=JD.h,main=app.querySelector("main"),ft=main.querySelector("._ft"),card=h("section",{class:"_card",style:"gap:14px","aria-label":"Software"});
 main.insertBefore(h("h2",null,"Software"),ft);main.insertBefore(card,ft);
 function nv(a,b){a=String(a).split(".");b=String(b).split(".");for(var i=0;i<3;i++){var d=(+a[i]||0)-(+b[i]||0);if(d)return d}return 0}
 function mb(n){return (n/1048576).toFixed(1)+" MB"}
 function go(a,self){
  if(!confirm((self?"Update to ":"Install ")+a.id+" "+a.version+"? JogDeck restarts with it. Your settings and Wi-Fi stay."))return;
  J("/api/apps/install",{id:a.id}).then(function(){
   card.textContent="";
   card.append(h("div",{class:"_msg in",role:"status"},h("span",{class:"_spin"}),h("span",null,h("b",null,"Installing "+a.id+" "+a.version+"…"),"Watch JogDeck’s screen. It restarts by itself in about a minute; then open its settings again.")))
  },function(e){alert(typeof e=="string"?e:"JogDeck could not start the install.")})}
 function draw(r){
  card.textContent="";
  if(!r){card.append(h("div",{class:"_msg in"},h("span",{class:"_spin"}),h("span",null,"Checking for updates…")));return}
  var me=null,others=[];
  (r.apps||[]).forEach(function(a){if(a.id==sw.id)me=a;else others.push(a)});
  var up=me&&nv(me.version,sw.version)>0;
  card.append(h("div",{class:"_ih"},h("h3",null,sw.id),h("span",{class:"_sm"+(r.ok&&!up?" ok":"")},r.ok?(up?"Update available":"Up to date"):"Version "+sw.version)));
  if(!r.ok){card.append(h("p",{class:"_ds"},"This is version "+sw.version+". "+(r.error||"Could not check for updates.")));return}
  if(up){
   card.append(h("div",{class:"_msg ok"},JD.ic("up2"),h("span",null,h("b",null,"Version "+me.version+" is out"),"You have "+sw.version+". "+(me.note||""))));
   card.append(h("button",{class:"_btn",onclick:function(){go(me,1)}},"Update to "+me.version+" · "+mb(me.size)))
  }else card.append(h("p",{class:"_ds"},"Version "+sw.version+" is the latest."));
  if(!others.length)return;
  card.append(h("div",{class:"_ih",style:"margin-top:8px"},h("h3",null,"Other projects"),h("span",{class:"_cnt"},others.length+"")));
  card.append(h("p",{class:"_ds"},"Swap this program for another. It replaces "+sw.id+"; you can come back to it the same way."));
  card.append(h("div",{class:"_li"},others.map(function(a){
   return h("div",{class:"_r"},h("div",{class:"_grow"},h("span",{class:"_nm",style:"font-weight:600"},a.id+" "+a.version),h("span",{class:"_sm",style:"white-space:normal"},a.note||"")),
    h("button",{class:"_chip",onclick:function(){go(a,0)}},"Install"))})))}
 draw(null);
 J("/api/apps").then(draw,function(){draw({ok:false,error:"Could not ask JogDeck."})})}
}();
