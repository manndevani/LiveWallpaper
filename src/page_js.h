/* page_js.h - the scripts livewall runs in web page wallpapers, shared by the
 * Windows helper (src/web.c) and the Linux one (linux/web.c), so a page meets
 * the same rules on both. Plain string literals: Windows puts L"" in front.
 * What each is for and how it was measured is written where web.c uses it. */
#pragma once

/* Brightness below 100%: a black layer over the page, which clicks pass
   through. %u.%02u: its opacity. */
#define PAGE_JS_DIM \
    "(function(){var d=document.getElementById('__livewall_dim');" \
    "if(!d){d=document.createElement('div');d.id='__livewall_dim';" \
    "d.style.cssText='position:fixed;left:0;top:0;right:0;bottom:0;background:#000;pointer-events:none;" \
    "z-index:2147483647';(document.body||document.documentElement).appendChild(d);}" \
    "d.style.opacity='%u.%02u';})();"

/* The frame cap: requestAnimationFrame hands the page at most %u frames a
   second, on a steady schedule. */
#define PAGE_JS_CAP \
    "(function(){var I=1000/%u,raf=window.requestAnimationFrame.bind(window),q=new Map(),n=0,on=false," \
    "next=0;function pump(t){if(t<next-2){raf(pump);return;}next=Math.max(next+I,t+I-2);on=false;" \
    "var l=Array.from(q.values());q.clear();" \
    "for(var i=0;i<l.length;i++){try{l[i](t);}catch(e){setTimeout(function(){throw e;});}}}" \
    "window.requestAnimationFrame=function(f){var k=++n;q.set(k,f);if(!on){on=true;raf(pump);}return k;};" \
    "window.cancelAnimationFrame=function(k){q.delete(k);};})();"

/* Wallpaper Engine's sound call. __livewall_audio(values) hands the page 128
   values; __livewall_hears says whether it asked for them. */
#define PAGE_JS_SOUND \
    "(function(){var c=[];window.wallpaperRegisterAudioListener=function(f){if(typeof f==='function')c.push(f);};" \
    "Object.defineProperty(window,'__livewall_hears',{get:function(){return c.length>0;}});" \
    "Object.defineProperty(window,'__livewall_audio',{value:function(a){for(var i=0;i<c.length;i++)" \
    "{try{c[i](a);}catch(e){setTimeout(function(){throw e;});}}}});})();"

/* Wallpaper Engine's calls for what another app is playing. The helper hands
   livewallMedia the same events a scene gets ({kind, ...}); a page that asks
   late hears the last of each, and one that hears nothing is told it is off.
   The cover's colours are worked out as in scene/scripts.js (coverColours). */
#define PAGE_JS_SONG \
    "(function(){var L={},last={},n=0,K={Status:'status',Playback:'playback',Properties:'properties',Thumbnail:'thumbnail',Timeline:'timeline'};" \
    "function str(v){return v==null?'':String(v);}function whole(v){return Math.trunc(+v)||0;}" \
    "function hex(c){return '#'+c.map(function(x){return (x<16?'0':'')+x.toString(16);}).join('');}" \
    "function rgb(h,s,v){var f=Math.fround,c=f(v*s),k=f(h*6)%6,x=f(c*(1-Math.abs(k%2-1))),m=f(v-c)," \
    "r=k<1?[c,x,0]:k<2?[x,c,0]:k<3?[0,c,x]:k<4?[0,x,c]:k<5?[x,0,c]:[c,0,x];" \
    "return r.map(function(t){return Math.max(0,Math.min(255,Math.trunc(f(f(t+m)*255))));});}" \
    "function lum(c){var l=c.map(function(x){x/=255;return x<=0.03928?x/12.92:Math.pow((x+0.055)/1.055,2.4);});" \
    "return 0.2126*l[0]+0.7152*l[1]+0.0722*l[2];}" \
    "function contrast(a,b){var p=lum(a),q=lum(b);return(Math.max(p,q)+0.05)/(Math.min(p,q)+0.05);}" \
    "function colours(px){var S=new Float32Array(360),V=new Float32Array(360),W=new Float64Array(360),N=new Float64Array(360),i;" \
    "for(i=0;i+3<px.length;i+=4){if(px[i+3]<16)continue;var r=px[i]/255,g=px[i+1]/255,b=px[i+2]/255,mx=Math.max(r,g,b),d=mx-Math.min(r,g,b);" \
    "if(d<1e-5||mx<=0)continue;var s=d/mx,h=(r>=mx?(g-b)/d:g>=mx?(b-r)/d+2:(r-g)/d+4)/6;if(h<0)h+=1;" \
    "var z=Math.max(0,Math.min(359,Math.trunc(h*360)));S[z]+=s;V[z]+=mx;W[z]+=Math.trunc(s*mx*100);N[z]++;}" \
    "function far(a,b){var d=Math.abs(a-b);return d>180?360-d:d;}" \
    "function pick(w){var best=0,at=-1;for(var i=0;i<360;i++){var x=w(i);if(x>best){best=Math.trunc(x);at=i;}}return at;}" \
    "function col(i){return i<0?[0,0,0]:rgb(Math.fround(i/360),Math.fround(S[i]/N[i]),Math.fround(V[i]/N[i]));}" \
    "var a=pick(function(i){return W[i];}),b=pick(function(i){return W[i]*far(a,i)/180;})," \
    "c=pick(function(i){return W[i]*Math.pow(far(a,i)/180*far(b,i)/180,2);}),A=col(a),B=col(b),C=col(c)," \
    "H=contrast(A,[0,0,0])>=2.5?[0,0,0]:[255,255,255],x=contrast(A,B),y=contrast(A,C);" \
    "return[A,B,C,x>=2.5&&x>y?B:y>=2.5?C:H,H];}" \
    "function cover(url,c){return{thumbnail:url,primaryColor:hex(c[0]),secondaryColor:hex(c[1]),tertiaryColor:hex(c[2]),textColor:hex(c[3]),highContrastColor:hex(c[4])};}" \
    "var O=[0,0,0],none=cover('data:image/png;base64,',[O,O,O,O,O]);" \
    "function call(k,e){if(L[k])try{L[k](e);}catch(x){setTimeout(function(){throw x;});}}" \
    "function tell(k,e){if(k==='status'&&!e.enabled)last={};last[k]=e;call(k,e);}" \
    "Object.defineProperty(window,'wallpaperMediaIntegration',{value:{PLAYBACK_STOPPED:0,PLAYBACK_PLAYING:1,PLAYBACK_PAUSED:2}});" \
    "Object.keys(K).forEach(function(N){var k=K[N];window['wallpaperRegisterMedia'+N+'Listener']=function(f){if(typeof f!=='function')return;L[k]=f;" \
    "if(last[k])setTimeout(function(){if(last[k])call(k,last[k]);});else if(k==='status')setTimeout(function(){if(!last.status)tell(k,{enabled:false});},2500);};});" \
    "Object.defineProperty(window,'__livewall_asks',{get:function(){return Object.keys(L).length>0;}});" \
    "Object.defineProperty(window,'__livewall_colours',{value:colours});" \
    "Object.defineProperty(window,'livewallMedia',{value:function(m){var k=m.kind;" \
    "if(k==='status')tell(k,{enabled:!!m.enabled});else if(k==='playback')tell(k,{state:whole(m.state)});" \
    "else if(k==='timeline')tell(k,{position:whole(m.position),duration:whole(m.duration)});" \
    "else if(k==='properties')tell(k,{title:str(m.title),artist:str(m.artist),subTitle:str(m.subTitle),albumTitle:str(m.albumTitle)," \
    "albumArtist:str(m.albumArtist),genres:str(m.genres),contentType:str(m.contentType)});" \
    "else if(k==='thumbnail'){var me=++n,i=new Image(),u='data:image/png;base64,'+(m.data||'');if(!m.data){tell(k,none);return;}" \
    "i.onload=function(){if(me!==n)return;var v=document.createElement('canvas'),x=v.getContext('2d',{willReadFrequently:true});" \
    "v.width=i.naturalWidth;v.height=i.naturalHeight;x.drawImage(i,0,0);tell(k,cover(u,colours(x.getImageData(0,0,v.width,v.height).data)));};" \
    "i.onerror=function(){if(me===n)tell(k,none);};i.src=u;}}});})();"

/* What a page has asked for: 1 the PC's sound, 2 what is playing. */
#define PAGE_JS_ASKED "(window.__livewall_hears?1:0)|(window.__livewall_asks?2:0)"

/* Drops the "file:///" pages put in front of a picked file's address (BASE;
   RE is BASE inside a regular expression). style.background and the like
   aren't setters in Chromium (it looks them up by name), so the style
   attribute they change is fixed as it changes, before the next frame. */
#define PAGE_JS_FILES(RE, BASE) \
    "(function(){var R=/file:\\/\\/\\/(?=" RE ")/g;" \
    "function f(v){return typeof v==='string'?v.replace(R,''):v;}" \
    "function wrap(o,k){var d;while(o&&!(d=Object.getOwnPropertyDescriptor(o,k)))o=Object.getPrototypeOf(o);" \
    "if(!d||!d.set)return;" \
    "Object.defineProperty(o,k,{configurable:true,enumerable:d.enumerable,get:d.get," \
    "set:function(v){d.set.call(this,f(v));}});}" \
    "var C=CSSStyleDeclaration.prototype;wrap(C,'cssText');var sp=C.setProperty;C.setProperty=function(n,v,p){return sp.call(this,n,f(v),p);};" \
    "[HTMLImageElement,HTMLMediaElement,HTMLSourceElement,HTMLScriptElement].forEach(function(T){wrap(T.prototype,'src');});" \
    "var sa=Element.prototype.setAttribute;Element.prototype.setAttribute=function(n,v){return sa.call(this,n,f(v));};" \
    "var fe=window.fetch;if(fe)window.fetch=function(u,o){return fe.call(this,f(u),o);};" \
    "var xo=XMLHttpRequest.prototype.open;XMLHttpRequest.prototype.open=function(m,u){arguments[1]=f(u);" \
    "return xo.apply(this,arguments);};" \
    "new MutationObserver(function(l){l.forEach(function(r){var e=r.target,v=e.getAttribute('style');" \
    "if(v&&v.indexOf('file:///" BASE "')>=0)e.setAttribute('style',f(v));});})" \
    ".observe(document,{attributes:true,attributeFilter:['style'],subtree:true});})();"

/* The page's own settings. The whole script is HEAD, the settings file's text
   (escaped), MID, COMMON, SET, the user's values (escaped), TAIL. */
#define PAGE_JS_PROPS_COMMON \
    "function want(O,k){if(O&&Object.prototype.hasOwnProperty.call(O,k)){try{return JSON.parse(O[k]);}" \
    "catch(e){}}return D[k];}" \
    "function same(a,b){return JSON.stringify(a)===JSON.stringify(b);}" \
    "function oops(e){setTimeout(function(){throw e;});}"

/* Wallpaper Engine's project.json. WE_TAIL's %u: the frame cap. */
#define PAGE_JS_WE_HEAD \
    "(function(){window.wallpaperRequestRandomFileForProperty=function(){};var P,D={},on=false;try{P=JSON.parse(\""

#define PAGE_JS_WE_MID \
    "\");P=(P.general&&P.general.properties)||{};}catch(e){return;}" \
    "for(var k in P)if(P[k]&&typeof P[k]==='object')D[k]=P[k].value;"

#define PAGE_JS_WE_SET \
    "function set(O,tell){var c={},n=0;for(var k in P){if(!P[k]||typeof P[k]!=='object')continue;" \
    "var v=want(O,k);if(!same(v,P[k].value)){P[k].value=v;c[k]=P[k];n++;}}" \
    "var l=window.wallpaperPropertyListener;" \
    "if(tell&&n&&l&&l.applyUserProperties)try{l.applyUserProperties(c);}catch(e){oops(e);}}" \
    "try{set(JSON.parse(\""

#define PAGE_JS_WE_TAIL \
    "\"),false);}catch(e){}" \
    "Object.defineProperty(window,'__livewall_props',{value:function(s){try{set(JSON.parse(s),on);}catch(e){}}});" \
    "window.addEventListener('load',function(){setTimeout(function(){on=true;var l=window.wallpaperPropertyListener;" \
    "if(!l)return;try{if(l.applyGeneralProperties)l.applyGeneralProperties({fps:%u});}catch(e){oops(e);}" \
    "try{if(l.applyUserProperties)l.applyUserProperties(P);}catch(e){oops(e);}},0);});})();"

/* Lively's LivelyProperties.json. */
#define PAGE_JS_LIVELY_HEAD \
    "(function(){var P,D={},on=false;try{P=JSON.parse(\""

#define PAGE_JS_LIVELY_MID \
    "\");}catch(e){return;}" \
    "function skip(p){return !p||typeof p!=='object'||p.type==='button'||p.type==='label';}" \
    "for(var k in P)if(!skip(P[k]))D[k]=P[k].value;" \
    "function tell(k){var p=P[k],v=p.value;if(p.type==='folderDropdown')v=v?(p.folder?p.folder+'/':'')+v:null;" \
    "if(typeof window.livelyPropertyListener==='function')try{window.livelyPropertyListener(k,v);}" \
    "catch(e){oops(e);}}"

#define PAGE_JS_LIVELY_SET \
    "function set(O,t){for(var k in P){if(skip(P[k]))continue;var v=want(O,k);" \
    "if(!same(v,P[k].value)){P[k].value=v;if(t)tell(k);}}}" \
    "try{set(JSON.parse(\""

#define PAGE_JS_LIVELY_TAIL \
    "\"),false);}catch(e){}" \
    "Object.defineProperty(window,'__livewall_props',{value:function(s){try{set(JSON.parse(s),on);}catch(e){}}});" \
    "window.addEventListener('load',function(){setTimeout(function(){on=true;" \
    "for(var k in P)if(!skip(P[k]))tell(k);},0);});})();"

/* The user changed a value: this, the values (escaped) and \") */
#define PAGE_JS_PROPS_AGAIN \
    "window.__livewall_props&&window.__livewall_props(\""

/* The scene player's report as JSON, or "" while it isn't ready. */
#define PAGE_JS_SCENE_REPORT \
    "(function(r){if(!r||!r.ready)return'';var o={layers:r.layers,drawn:r.drawn," \
    "ms:r.ms,audio:r.audio,media:r.media,fromBase:(r.fromBase||[]).length};" \
    "['error','missing','skipped','shaderErrors','scriptErrors','frameErrors'].forEach(" \
    "function(k){var v=r[k];if(v&&(typeof v!=='object'||Object.keys(v).length))" \
    "o[k]=v;});return JSON.stringify(o);})(window.sceneReport)"

/* Linux only. WebKitGTK's player opens videos and sounds from http and blob
   addresses, not from ours (2026-12-22, with every codec there: error 4), so
   an audio or video element with a file of the page's gets it as a blob. Set
   by script: before the player sees it, and play() waits for it. Written in
   the page: when the player refuses it. */
#define PAGE_JS_MEDIA \
    "(function(){var P=/^lw(page|file):/,M=HTMLMediaElement.prototype,S=new WeakMap(),D=Object.getOwnPropertyDescriptor(M,'src'), " \
    "SA=Element.prototype.setAttribute,PL=M.play;" \
    "function full(u){try{return new URL(u,document.baseURI).href;}catch(e){return '';}}" \
    "function swap(m,u){var s={url:u};s.done=fetch(u).then(function(r){if(!r.ok)throw 0;return r.blob();}).then(function(b){" \
    "if(S.get(m)!==s)return;s.blob=URL.createObjectURL(b);D.set.call(m,s.blob);},function(){if(S.get(m)===s){S.delete(m);D.set.call(m,'data:,');}});" \
    "var o=S.get(m);if(o&&o.blob)URL.revokeObjectURL(o.blob);S.set(m,s);return s;}" \
    "function set(m,v){var u=full(v);if(P.test(u))swap(m,u);else{S.delete(m);D.set.call(m,v);}}" \
    "Object.defineProperty(M,'src',{configurable:true,enumerable:true,get:function(){var s=S.get(this);return s?s.url:D.get.call(this);},set:function(v){set(this,String(v));}});" \
    "Element.prototype.setAttribute=function(n,v){if(this instanceof HTMLMediaElement&&String(n).toLowerCase()==='src')set(this,String(v));else SA.call(this,n,v);};" \
    "M.play=function(){var m=this,s=S.get(m);return s&&!s.blob?s.done.then(function(){return PL.call(m);}):PL.call(m);};" \
    "window.addEventListener('error',function(e){var t=e.target,m=t instanceof HTMLSourceElement?t.parentNode:t;" \
    "if(!(m instanceof HTMLMediaElement))return;var u=full(t.getAttribute('src')||'');if(!P.test(u)||S.has(m))return;" \
    "e.stopImmediatePropagation();swap(m,u);},true);})();"
