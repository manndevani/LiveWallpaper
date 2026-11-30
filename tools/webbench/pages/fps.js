// Counts frames the page actually draws and saves the rate every second,
// with the page's viewport, pixel ratio and canvas size.
(function(){let n=0,t0=performance.now(),hist=[];
function tick(){n++;requestAnimationFrame(tick);}requestAnimationFrame(tick);
setInterval(()=>{const t=performance.now();hist.push(Math.round(n*1000/(t-t0)));n=0;t0=t;
const c=document.querySelector('canvas');const dims=innerWidth+'x'+innerHeight+'@'+devicePixelRatio+(c?' canvas '+c.width+'x'+c.height:'');
try{localStorage.setItem('lwbench','FPS['+hist.join(',')+']DIMS['+dims+']END')}catch(e){}},1000);})();
