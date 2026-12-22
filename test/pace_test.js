// Same configs through the control page's JavaScript pace logic.
const fs=require('fs');const html=fs.readFileSync(__dirname+'/../web/control.html','utf8');
const grab=(name)=>{const i=html.indexOf(name);return html.slice(i,html.indexOf('\n  }\n',i)+4);};
const L=25;
eval(grab('function posFor'));eval(grab('function swimmerState'));
const vs=html.slice(html.indexOf('const validSplits'),html.indexOf('// Split plans'));eval(vs.replace(/const /g,'var '));
const rl=html.slice(html.indexOf('const repList'),html.indexOf('const fmt ='));eval(rl.replace(/const /g,'var '));
const lanes=[{reps:10,dist:100,interval:100,hold:70,spacing:5,delay:0,swimmers:4,overrides:{2:75},splits:{}},
{reps:1,dist:500,interval:480,hold:330,spacing:10,delay:0,swimmers:2,overrides:{},splits:{0:[14.1,15.7,15.7,15.7,15.7,15.7,15.7,15.7,15.7,15.7,15.7,15.6,15.6,15.6,15.6,15.6,15.5,15.3,15.2,14.9]}},
{reps:Infinity,dist:50,interval:60,hold:35,spacing:10,delay:3,swimmers:3,overrides:{},splits:{}},
{reps:4,dist:50,interval:60,hold:40,spacing:10,delay:0,swimmers:3,overrides:{1:45},splits:{},repHolds:[29,31,35,30]},
{reps:10,dist:25,interval:30,hold:20,spacing:5,delay:0,swimmers:4,overrides:{1:18},splits:{},uwYd:15,uwSpeed:2.5},
{reps:4,dist:50,interval:60,hold:40,spacing:10,delay:0,swimmers:3,overrides:{1:45},splits:{},repHolds:[29,31,35,30],mode:"pace"},
{reps:1,dist:500,interval:480,hold:330,spacing:10,delay:0,swimmers:2,overrides:{},splits:{0:[14.1,15.7,15.7,15.7,15.7,15.7,15.7,15.7,15.7,15.7,15.7,15.6,15.6,15.6,15.6,15.6,15.5,15.3,15.2,14.9]},mode:"pace"},
{reps:4,dist:50,interval:60,hold:40,spacing:10,delay:0,swimmers:3,overrides:{1:45},splits:{},repHolds:[29,31,35,30],swRepHolds:{0:[28,30,34,29],2:[32,34,38,33]},mode:"repeat"}];
const P={ready:0,swim:1,rest:2,done:3};let out=[];
lanes.forEach((l,c)=>{for(let k=0;k<l.swimmers;k++)for(let t=-5;t<700;t+=Math.fround(3.7)){t=Math.fround(t);const s=swimmerState(l,k,t);out.push(`${c} ${k} ${t.toFixed(1)} ${P[s.phase]} ${(s.phase==='swim'?s.x:0).toFixed(3)} ${(s.wait||0).toFixed(3)} ${(s.end||0).toFixed(3)}`);}});
fs.writeFileSync(__dirname+'/js.txt',out.join('\n')+'\n');
