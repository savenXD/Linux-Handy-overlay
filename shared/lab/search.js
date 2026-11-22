'use strict';
// Local concept expansion + TF-IDF similarity. No model, network, or packages.
window.LabSearch=(()=>{
 const stop=new Set('a an and are as at be by can do for from has have how i if in into is it its of on or our should that the their then these this to use using was we when where which with you your self return def class import np plt true false none cell task locked implement implementation student code here'.split(' '));
 const groups=[
 'battery batteries recharge recharging charge charging discharge discharging storage stored accumulator',
 'electricity electric energy power tariff tariffs price pricing cost costs solar sunlight photovoltaic',
 'grid grids navigation navigate navigating route routes routing path paths movement move moves maze',
 'obstacle obstacles blocked barrier barriers wall walls collision collisions avoid avoiding avoidance',
 'robot robots robotic autonomous agent agents',
 'delivery deliveries deliver delivering courier package packages parcel parcels dispatch transport',
 'drone drones flight flying fly aerial airspace aircraft',
 'clean cleaning cleaner cleaners dirt dirty vacuum vacuuming sweep sweeping',
 'traffic intersection intersections road roads signal signals light lights congestion vehicles vehicle',
 'queue queues queued waiting wait waits delay delays',
 'game games strategy strategies strategic nash equilibrium equilibria dominance dominated dominate payoff payoffs profit',
 'cooperative cooperate cooperation coordinate coordination collaborative teamwork team multiagent allocation assignments assignment tasks task',
 'pursuit pursue pursues chase chasing predator interceptor intercept capture capturing evasion evade evasive prey competitive',
 'contract contracts contractor contractors bid bids bidding auction auctions supplier suppliers procurement cnp',
 'hospital hospitals oxygen cylinder cylinders purity certification medical medicine medicines',
 'stochastic probabilistic probability probabilities random uncertain uncertainty slippery slip icy ice frozen freezing slide sliding slick rain wet mdp',
 'qlearning bellman reinforcement learning qtable reward rewards epsilon alpha gamma greedy exploration exploit exploitation',
 'flappy bird pipe pipes gap gaps flap flapping gravity altitude'
 ];
 const concepts=new Map();
 groups.forEach((group,index)=>group.split(' ').forEach(word=>{if(!concepts.has(word))concepts.set(word,[]);concepts.get(word).push('~'+index);}));
 const normalize=text=>text.normalize('NFKC').toLowerCase().replace(/\s+/g,' ').trim();
 function tokens(text){
  text=text.replace(/([a-z])([A-Z])/g,'$1 $2').replace(/q[_-]?(table|learning)/gi,' q$1 ');
  const result=[];
  for(const word of text.toLowerCase().match(/[a-z][a-z0-9]*/g)||[]){
   if(stop.has(word)||word.length<2)continue;
   result.push(word);for(const concept of concepts.get(word)||[])result.push(concept);
  }
  return result;
 }
 function codeTokens(text){
  if(!/\b(def|class|return|import)\b|[=]/.test(text))return [];
  text=text.replace(/"""[\s\S]*?"""|'''[\s\S]*?'''|"(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*'|#[^\n]*/g,' ');
  const words=text.match(/[a-zA-Z_][a-zA-Z_0-9]*|\d+(?:\.\d+)?|\+=|-=|==|!=|<=|>=|[^\s]/g)||[];
  if(words.length<10)return [];
  const keep=new Set('def class return if else elif for while in not and or max min sum len float int range random choice argmax zeros'.split(' '));
  const canonical=words.map(w=>/^[a-zA-Z_]/.test(w)?(keep.has(w)?w:'_'):/^\d/.test(w)?'#':w);
  return canonical.slice(2).map((_,i)=>'code:'+canonical.slice(i,i+3).join(' '));
 }
 function counts(words){const m=new Map();for(const word of words)m.set(word,(m.get(word)||0)+1);return m;}
 function create(problems){
  const docs=problems.map((problem,index)=>({problem,index,fields:[
   {text:problem.title+' '+problem.tags.join(' '),label:'Name and algorithm',weight:1.35},
   {text:problem.id+'.ipynb',label:'Problem ID',weight:1.2},
   ...problem.cells.flatMap((cell,i)=>[{text:cell.solved,label:`Cell ${i+1}`,weight:cell.type==='markdown'?1.15:.85},...(cell.original!==cell.solved?[{text:cell.original,label:`Cell ${i+1}`,weight:.85}]:[])])
  ]}));
  const df=new Map();
  docs.forEach(doc=>{
   const words=new Set();
   doc.fields.forEach(field=>{field.normal=normalize(field.text);field.counts=counts(tokens(field.text));field.codeCounts=counts(codeTokens(field.text));for(const word of [...field.counts.keys(),...field.codeCounts.keys()])words.add(word);});
   for(const word of words)df.set(word,(df.get(word)||0)+1);
  });
  const idf=word=>1+Math.log((problems.length+1)/(1+(df.get(word)||0)));
  function vector(freq){const v=new Map();let norm=0;for(const [word,n] of freq){const w=(1+Math.log(n))*idf(word)*(word[0]==='~'?.8:1);v.set(word,w);norm+=w*w;}return {v,norm:Math.sqrt(norm)};}
  docs.forEach(doc=>doc.fields.forEach(field=>{field.vector=vector(field.counts);field.codeVector=vector(field.codeCounts);}));
  function cosine(a,b){if(!a.norm||!b.norm)return 0;let dot=0;for(const [word,w] of a.v)dot+=w*(b.v.get(word)||0);return dot/(a.norm*b.norm);}
  return (query,mode='keyword')=>{
   const q=normalize(query);if(!q)return docs.map(doc=>({...doc,score:0,label:''}));
   const qv=vector(counts(tokens(query))),qc=vector(counts(codeTokens(query)));const results=[];
   for(const doc of docs){
    let best=0,label='';
    for(const field of doc.fields){
     const exact=field.normal.includes(q);
     const score=mode==='keyword'?(exact?field.weight:0):Math.max(cosine(qv,field.vector),.6*cosine(qc,field.codeVector))*field.weight+(exact?1:0);
     if(score>best){best=score;label=field.label;}
    }
    if(best>0&&(mode==='keyword'||best>=.09))results.push({...doc,score:best,label});
   }
   results.sort((a,b)=>b.score-a.score||a.index-b.index);
   if(mode==='semantic'&&results.length){const threshold=results[0].score*.22;return results.filter(r=>r.score>=threshold);}
   return results;
  };
 }
 return {create};
})();
