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
},function(){app.textContent="Could not load the settings. Reload the page."})
}();
