// Same track configs through the control page's JavaScript (compare with track_test.cpp).
const fs=require('fs');const html=fs.readFileSync(__dirname+'/../web/control.html','utf8');
const a=html.indexOf('// ---- track math start'),b=html.indexOf('// ---- track math end');
const curMarks=()=>[];
eval(html.slice(a,b).replace(/const /g,'var '));
const blk=(tau,react)=>({mode:'blocks',blocks:{dist:25,time:3.9,tau,react}});
const K=[blk(0.9,0),blk(1.2,0.15),blk(1.5,0),blk(0,0),{mode:'fly',fly:{runIn:20,delay:3,dist:25,time:2.8}},{mode:'fly',fly:{runIn:30,delay:4.2,dist:20,time:2.35}}];
const P={ready:0,swim:1,rest:2,done:3};const out=[];
K.forEach((k,c)=>{for(let t=-3;t<9;t+=Math.fround(0.037)){t=Math.fround(t);const s=trackState(k,t);out.push(`${c} ${t.toFixed(3)} ${P[s.phase]} ${s.x.toFixed(4)} ${trackEnd(k).toFixed(3)}`);}});
fs.writeFileSync(__dirname+'/track_js.txt',out.join('\n')+'\n');
