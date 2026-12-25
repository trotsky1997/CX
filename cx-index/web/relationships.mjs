// Bounded projection of explicitly observed fixture edges, not a resolver.
export function relationships(fixture,root,snapshot,{direction="out",depth=2,limit=12}={}){
 if(fixture.snapshotId!==snapshot)return {kind:"error",reason:"snapshot"};
 if(!["out","in"].includes(direction)||!Number.isInteger(depth)||depth<1||depth>4||!Number.isInteger(limit)||limit<1||limit>50)return {kind:"error",reason:"bounds"};
 if(!Array.isArray(fixture.records)||!Array.isArray(fixture.observations)||fixture.records.length>256||fixture.observations.length>512)return {kind:"error",reason:"fixture-bounds"};
 const nodes=new Map(fixture.records.map(r=>[r.id,r]));
 if(!nodes.has(root))return {kind:"unobserved",coverage:fixture.coverage};
 const queue=[{id:root,depth:0}],visited=new Set([root]),seenEdges=new Set(),rows=[];
 let truncated=false,expanded=0;
 while(queue.length){
   const current=queue.shift();
   const adjacent=fixture.observations.filter(e=>direction==="out"?e.owner===current.id:e.target===current.id&&e.unresolved===false);
   if(current.depth>=depth){if(adjacent.some(e=>!seenEdges.has(e.id)))truncated=true;continue;}
   expanded++;
   for(const edge of adjacent){
     if(seenEdges.has(edge.id))continue;
     if(rows.length===limit){truncated=true;break;}
     seenEdges.add(edge.id);
     const next=direction==="out"?edge.target:edge.owner;
     const known=edge.unresolved===false&&nodes.has(next);
     const resolution=known?"fixture relationship":edge.unresolved===true?"unresolved":"unknown";
     rows.push({id:edge.id,depth:current.depth+1,from:nodes.get(edge.owner)?.label??edge.owner,to:edge.target&&nodes.has(edge.target)?nodes.get(edge.target).label:edge.name,role:edge.role,condition:edge.condition,resolution,sourceId:edge.sourceId});
     if(known&&!visited.has(next)){visited.add(next);queue.push({id:next,depth:current.depth+1});}
   }
 }
 return {kind:"relationships",snapshotId:snapshot,coverage:fixture.coverage,direction,depth,limit,truncated,expanded,rows,provenance:nodes.get(root)};
}
