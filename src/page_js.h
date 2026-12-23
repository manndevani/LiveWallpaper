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
