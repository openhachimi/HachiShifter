// Windows: node native_tuning_live.mjs EXE FIXTURE.hjpx NEW_TEMP_FOLDER
// Own window, isolated registry and settings; never save to the fixture.
import {spawn} from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import readline from 'node:readline';
import assert from 'node:assert/strict';
import {setTimeout as wait} from 'node:timers/promises';
const [exe,original,dir,bank,hopProject]=process.argv.slice(2).map(x=>path.resolve(x));
fs.mkdirSync(dir);const env={...process.env,TEMP:dir,TMP:dir,HACHI_TEST_SETTINGS_DIR:path.join(dir,'cfg')};
const fixture=path.join(dir,'original.hjpx');fs.copyFileSync(original,fixture,fs.constants.COPYFILE_EXCL);
if(bank){
 const testBank=path.join(dir,'bank');fs.cpSync(bank,testBank,{recursive:true});fs.mkdirSync(env.HACHI_TEST_SETTINGS_DIR);
 fs.writeFileSync(path.join(env.HACHI_TEST_SETTINGS_DIR,'HachiShifterNext.settings'),`<PROPERTIES><VALUE name="assets.materialFolders" val="${testBank.replaceAll('&','&amp;')}"/></PROPERTIES>`);
}
const root=path.join(dir,'HachiShifter-MCP');const editor=spawn(exe,[],{env,stdio:'ignore'});let client;
try {
 let session;
 for(let i=0;i<300&&!session;i++){
  await wait(100);assert.equal(editor.exitCode,null);
  if(fs.existsSync(root))for(const id of fs.readdirSync(root))if(fs.existsSync(path.join(root,id,'session.json')))session=id;
 }
 assert.ok(session,'missing isolated session');
 client=spawn(exe,['--mcp-live','--session='+session],{env,stdio:['pipe','pipe','inherit']});
 const lines=readline.createInterface({input:client.stdout})[Symbol.asyncIterator]();let id=0;
 async function rpc(method,params={}){
  client.stdin.write(JSON.stringify({jsonrpc:'2.0',id:++id,method,params})+'\n');
  const timer=setTimeout(()=>client.kill(),60000);
  try {const r=JSON.parse((await lines.next()).value);assert.equal(r.id,id);assert.ok(!r.error,JSON.stringify(r.error));return r.result;} finally {clearTimeout(timer);}
 }
 async function call(name,args={},reject=false){
  const r=await rpc('tools/call',{name,arguments:args});const text=r.content[0].text;
  assert.equal(!!r.isError,reject,name+': '+text.slice(0,250));if(reject)return text;
  try{return JSON.parse(text);}catch{return text;}
 }
 const status=()=>call('editor_status');const edit=async(name,args={})=>call(name,{...args,expected_revision:(await status()).revision});
 async function job(name,args){const j=await edit(name,args);if(!j.job_id)return j;
  for(let i=0;i<600;i++){await wait(120);const v=await call('editor_job_status',{job_id:j.job_id});if(v.state==='running')continue;assert.ok(v.state==='completed'&&!v.result.isError,JSON.stringify(v).slice(0,500));return v.result;}throw Error('job timeout: '+name);}
 await rpc('initialize');const tools=(await rpc('tools/list')).tools;
 for(const name of ['native_tuning_preview','native_tuning_commit'])assert.ok(tools.find(t=>t.name===name).inputSchema.required.includes('document_id'));
 assert.equal((await status()).session_id,session);await job('project_open',{path:fixture,discard_unsaved:true});
 const query=()=>call('editor_query',{scope:'project',limit:256});const all=(await query()).notes;
 const targets=all.filter(n=>n.native_tuning_note).slice(0,2);assert.equal(targets.length,2,'need two editable notes');
 const [a,b]=targets;const select=note_ids=>edit('editor_select',{note_ids});await select([a.id,b.id]);
  const state=await status();const guard={document_id:state.document_id,expected_revision:state.revision};
 if(process.env.HACHI_TEST_EXPRESSION==='1'){
  const sung=all.filter(n=>n.native_tuning_note).sort((x,y)=>x.project_start_seconds-y.project_start_seconds);
  assert.equal(sung.length,6);const chosen=sung.slice(0,4).map(n=>n.id);await select(sung.map(n=>n.id));
  const request='前四个音从轻柔逐渐唱实，最后两个音不动，不改音高、素材和节奏';
  const cmd={...guard,request,targets:chosen,start:{gain_db:-2,tension:-.12,breath:.04},end:{gain_db:.6,tension:.06,breath:0}};
  const tool='native_expression_preview';
  for(const invalid of [{targets:['absent']},{start:{drift:.1}},{start:{gain_db:60}},{targets:[a.id,a.id]}])await call(tool,{...cmd,...invalid},true);
  const plan=await call(tool,cmd);assert.equal(plan.committed,false);assert.equal(plan.changes.length,4);
  assert.deepEqual(plan.changes.map(x=>x.note_id),chosen);assert.equal((await status()).revision,state.revision);
  const action={document_id:state.document_id,preview_id:plan.preview_id};
  await call('native_tuning_commit',{...guard,...action,confirmed:true},true);
  const audition=JSON.parse((await job('native_tuning_audition',{...action,context_seconds:1})).content[0].text);
  assert.equal(audition.committed,false);assert.notDeepEqual(fs.readFileSync(audition.before),fs.readFileSync(audition.proposed));
  console.log('A/B',audition.before,audition.proposed);await call('native_tuning_commit',{...guard,...action},true);await edit('native_tuning_commit',{...action,confirmed:true});
  const changed=(await query()).notes;for(const n of sung){const c=changed.find(x=>x.id===n.id);
   for(const k of ['midi','label','project_start_seconds','duration_seconds','material_audio_id','material_region_id'])assert.equal(c[k],n[k]);
   if(chosen.includes(n.id))assert.notEqual(c.gain,n.gain);else assert.deepEqual(c,n);
  }
  await edit('undo');assert.deepEqual((await query()).notes,all);console.log('PASS relative phrase, excluded ending, identity, undo');
  process.exitCode=0;
 }else{
 if(process.env.HACHI_TEST_INBOX==='1'){
  await select([a.id]);const scoped={document_id:state.document_id,note_id:a.id};
  const hearing=JSON.parse((await job('material_listen',{...scoped,from_seconds:0,to_seconds:5})).content[0].text);
  console.log('LISTEN',hearing);assert.ok(fs.statSync(hearing.wav).size>1000);
  const base={...guard,listen_id:hearing.listen_id};
  if(process.env.HACHI_TEST_LISTEN_DRAFT){
   const proposal=JSON.parse(fs.readFileSync(process.env.HACHI_TEST_LISTEN_DRAFT,'utf8'));
   assert.equal(hearing.source_sha256,proposal.sha256);
   const heardDraft=await call('material_annotation_preview',{...base,regions:proposal.regions});
   assert.equal(heardDraft.committed,false);assert.equal((await status()).revision,state.revision);
   fs.writeFileSync(path.join(dir,'review.json'),JSON.stringify({source_sha256:hearing.source_sha256,regions:heardDraft.regions,committed:false},null,2));
   console.log('PASS listening proposal validated without publication');
  }
  await call('material_annotation_preview',{...base,regions:[{start:0,end:hearing.to_seconds+1,label:'outside'}]},true);
  const regions=[{start:0,end:.07,label:'fixture-only',p:.02,c_end:.03},{start:.07,end:.15,label:''}];
  const draft=await call('material_annotation_preview',{...base,regions});assert.equal(draft.committed,false);
  const commit={...guard,draft_id:draft.draft_id,confirmed:true};
  await call('material_annotation_commit',{...commit,confirmed:false},true);
  const published=JSON.parse((await job('material_annotation_commit',commit)).content[0].text);
  assert.ok(published.committed&&published.registered);assert.ok(published.managed_file.startsWith(dir));
  await call('material_annotation_commit',commit,true);
  const second=await call('material_annotation_preview',{...base,regions:[{start:.03,end:.14,label:'fixture-variant'}]});
  const next=JSON.parse((await job('material_annotation_commit',{...commit,draft_id:second.draft_id})).content[0].text);
  assert.equal(next.managed_file,published.managed_file);assert.notEqual(next.audio_id,published.audio_id);
  assert.equal((await status()).revision,state.revision);await select([a.id,b.id]);
  console.log('PASS bounded listen, draft range validation, approval, one-use commit, deduplicated variants');
  const saveItem=async(kind,extra={})=>JSON.parse((await job('material_collection_save',{document_id:state.document_id,confirmed:true,name:kind,kind,tags:'inbox-test',...extra})).content[0].text);
  const raw=await saveItem('raw',{listen_id:hearing.listen_id});
  const segmented=await saveItem('segmented',{listen_id:hearing.listen_id,regions,managed:false});
  const performance=await saveItem('performance');assert.equal(performance.notes,2);assert.equal(raw.notes,1);assert.equal(segmented.notes,2);
  assert.equal(segmented.storage,'reference');assert.equal(performance.storage,'managed');
  const listed=JSON.parse((await job('material_collection_list',{query:'inbox-test'})).content[0].text);assert.equal(listed.total,3);
  for(const item of [raw,segmented,performance]){
   const audition=JSON.parse((await job('material_collection_audition',{document_id:state.document_id,collection_id:item.collection_id})).content[0].text);
   assert.equal(audition.committed,false);assert.ok(fs.statSync(audition.wav).size>1000);console.log(item.kind??item.name,audition.wav);
   const s=await status();const place=JSON.parse((await job('material_collection_place',{document_id:s.document_id,track_id:a.track_id,collection_id:item.collection_id,at_seconds:80})).content[0].text);
   assert.equal(place.revision,s.revision+1);assert.equal((await query()).total,all.length+item.notes);
   await edit('undo');assert.equal((await query()).total,all.length);
  }
  console.log('PASS raw, segmented reference and managed performance save, list, placement and undo');
  if(process.env.HACHI_TEST_LISTEN_DRAFT){
   const proposal=JSON.parse(fs.readFileSync(process.env.HACHI_TEST_LISTEN_DRAFT,'utf8'));
   const sentence=await saveItem('segmented',{name:'test-phrase',listen_id:hearing.listen_id,regions:proposal.regions.slice(1)});
   const preview=JSON.parse((await job('material_collection_audition',{document_id:state.document_id,collection_id:sentence.collection_id})).content[0].text);
   assert.equal(sentence.notes,6);console.log('PASS six-segment audition',preview.wav);
  }
  await select([a.id,b.id]);guard.expected_revision=(await status()).revision;
 }
 const edits=[{note_id:a.id,gain:a.gain===.75?.5:.75},{note_id:b.id,tension:b.tension===.25?0:.25}];
 const preview=()=>call('native_tuning_preview',{...guard,edits});
 for(const bad of [[edits[0],{note_id:b.id,gain:9}],[edits[0],edits[0]],[{note_id:a.id,label:'wrong'}]])await call('native_tuning_preview',{...guard,edits:bad},true);
 const p=await preview();assert.equal(p.committed,false);assert.equal(p.changes.length,2);assert.equal((await status()).revision,guard.expected_revision);
 const commit={...guard,preview_id:p.preview_id};await select([a.id]);await call('native_tuning_commit',commit,true);await select([a.id,b.id]);
 await call('native_tuning_commit',{...commit,document_id:'old'},true);
 const result=await call('native_tuning_commit',commit);assert.equal(result.revision,guard.expected_revision+1);await call('native_tuning_commit',{...commit,expected_revision:result.revision},true);
 const verify=async changed=>{const rows=(await query()).notes;const x=rows.find(n=>n.id===a.id),y=rows.find(n=>n.id===b.id);assert.equal(x.gain,changed?edits[0].gain:a.gain);assert.equal(y.tension,changed?edits[1].tension:b.tension);for(const n of targets){const row=rows.find(o=>o.id===n.id);for(const key of ['material_audio_id','material_region_id','label','project_start_seconds','duration_seconds'])assert.equal(row[key],n[key]);}};
 await verify(true);await edit('undo');await verify(false);await edit('redo');await verify(true);console.log('PASS preview restrictions / single undo / redo / material identities');
 await select([a.id,b.id]);
 const inspect=()=>call('native_tuning_inspect',{samples:9});const initial=await inspect();
 const own=(s,id)=>s.notes.find(n=>n.id===id).own_pitch_midi;
 assert.equal(own(initial,a.id).length,9);
 const desired=a.midi+.34;const stroke={note_id:a.id,pitch:[[a.duration_seconds*.2,a.midi],[a.duration_seconds*.5,desired],[a.duration_seconds*.8,a.midi]]};
 const envelope={note_id:b.id,amplitude_db:[[0,-6],[b.duration_seconds/2,-1],[b.duration_seconds,-4]]};
 const guards={document_id:initial.document_id,expected_revision:initial.revision};
 await call('native_curve_preview',{...guards,edits:[stroke,{...envelope,amplitude_db:[[0,0],[0,-3]]}]},true);
 assert.equal((await status()).revision,initial.revision);
 const plan=await call('native_curve_preview',{...guards,edits:[stroke,envelope]});
 const audition=await job('native_tuning_audition',{document_id:initial.document_id,preview_id:plan.preview_id});
 const paths=JSON.parse(audition.content[0].text);assert.equal(paths.committed,false);
 const beforeAudio=fs.readFileSync(paths.before),afterAudio=fs.readFileSync(paths.proposed);
 assert.equal(beforeAudio.length,afterAudio.length);assert.ok(beforeAudio.length>1000&&!beforeAudio.subarray(128).equals(afterAudio.subarray(128)));
 assert.deepEqual(own(await inspect(),a.id),own(initial,a.id));console.log('PASS nonmutating WAV A/B',paths);
 assert.equal(plan.changes.length,2);assert.equal((await status()).revision,initial.revision);
 assert.ok(Math.abs(plan.changes.find(n=>n.note_id===a.id).own_pitch_after[4][1]-desired)<.001);
 const changed=await call('native_tuning_commit',{...guards,preview_id:plan.preview_id});assert.equal(changed.revision,initial.revision+1);
 await select([a.id,b.id]);const updated=await inspect();assert.ok(Math.abs(own(updated,a.id)[4][1]-desired)<.001);
 const checkWav=path.join(dir,'committed.wav');
 await job('export_wav',{path:checkWav,track_id:paths.track_id,from_seconds:paths.from_seconds,to_seconds:paths.to_seconds,sample_rate:48000,channels:2,bit_depth:24});
 const actual=fs.readFileSync(checkWav);assert.equal(actual.length,afterAudio.length);assert.ok(actual.subarray(128).equals(afterAudio.subarray(128)),'audition vs committed render');
 console.log('PASS proposed audio matches committed export');
 await edit('undo');await select([a.id,b.id]);assert.deepEqual(own(await inspect(),a.id),own(initial,a.id));
 console.log('PASS inspected local F0, rejected late invalid envelope, mixed pitch and gain preview, exact single undo');
 const group=initial.groups[0];
 if(group){
  const s=await status();const g={document_id:s.document_id,group_id:group.group_id,amplitude:.71,expected_revision:s.revision};
  await select([a.id]);await call('native_glide_preview',g,true);
  await select(all.filter(n=>n.track_id===a.track_id).map(n=>n.id));
  const selectedGroup=(await inspect()).groups.find(q=>q.group_id===group.group_id);assert.ok(selectedGroup.fully_selected);
  await select(selectedGroup.selected_member_ids);
  {
   if(group.stored_controls)await call('native_glide_preview',g,true);
   assert.match(await call('native_glide_preview',{...g,replace_controls:true},true),/Manual note pitch is protected/);
   assert.equal((await status()).revision,s.revision);console.log('PASS protected manual phrase and partial selection');
  }
 }
 const saved=path.join(dir,'edited.hjpx');await edit('project_save',{path:saved});await job('project_open',{path:saved});await verify(true);console.log('PASS save and reopen');
 await job('render_prepare',{});const wav=path.join(dir,'edited.wav');await job('export_wav',{path:wav,sample_rate:48000,channels:2,bit_depth:24});assert.ok(fs.statSync(wav).size>100);console.log('PASS render and export');
 await edit('project_new',{discard_unsaved:true});
 const ust=path.join(dir,'score.ust');fs.writeFileSync(ust,'[#VERSION]\nUST Version1.2\n[#SETTING]\nTempo=120\nTracks=1\nProjectName=Layers\n[#0000]\nLength=480\nLyric=ni\nNoteNum=60\n[#0001]\nLength=480\nLyric=ka\nNoteNum=62\n[#TRACKEND]\n');
 await job('import_ust',{path:ust});const workflow=()=>call('native_workflow_status');const layers=await workflow();
 const ref=layers.tracks.find(t=>t.role==='score_reference');assert.ok(ref,JSON.stringify(layers.tracks));
 const tuning=layers.tracks.find(t=>t.reference_track_id===ref.track_id);assert.ok(tuning&&tuning.notes===0&&!ref.compose);
 const rows=async()=> (await call('editor_query',{scope:'project',track_id:ref.track_id})).notes;
 const notes=await rows();assert.equal(notes.length,2);
 const args={document_id:layers.document_id,track_id:tuning.track_id,note_ids:notes.map(n=>n.id)};
 const illegal={note_id:notes[0].id,gain:.4};
 assert.match(await call('set_note',{...illegal,expected_revision:layers.revision},true),/READ_ONLY_REFERENCE/);
 assert.match(await call('editor_batch',{commands:[{name:'set_note',arguments:illegal}],expected_revision:layers.revision},true),/READ_ONLY_REFERENCE/);
 await call('native_materialize_reference',{...args,note_ids:[],expected_revision:layers.revision},true);
 const created=await edit('native_materialize_reference',args);assert.equal(created.created,2);
 const again=await edit('native_materialize_reference',args);assert.equal(again.created,0);assert.equal(again.revision,created.revision);
 await edit('undo');assert.equal((await workflow()).tracks.find(t=>t.track_id===tuning.track_id).notes,0);await edit('redo');
 const pair=path.join(dir,'pair.hjpx');await edit('project_save',{path:pair});await job('project_open',{path:pair});
 assert.deepEqual(await rows(),notes);assert.equal((await workflow()).tracks.find(t=>t.reference_track_id===ref.track_id).notes,2);
 console.log('PASS imported reference, immutable score, tuning projection, reuse, undo and pairing after reopen');
 if(bank){
  const readTuning=async()=> (await call('editor_query',{scope:'project',track_id:tuning.track_id})).notes.find(n=>n.label==='ka');
  const target=await readTuning();await select([target.id]);const document_id=(await status()).document_id;
  const other=(await query()).notes.find(n=>n.track_id===tuning.track_id&&n.label==='ni');await select([other.id]);
  const alternate=await edit('native_material_picker',{document_id,note_id:other.id,query:'ka'});
  const lookup={document_id,picker_id:alternate.picker_id};let candidates;
  for(let k=0;k<250;k++){candidates=await call('native_material_candidates',lookup);if(candidates.state!=='loading')break;await wait(100);}
  assert.equal(candidates.state,'ready');assert.ok(candidates.total>=2);assert.equal(candidates.query,'ka');
  const exact=candidates.candidates[0];await edit('native_material_action',{...lookup,candidate_id:exact.candidate_id,action:'choose'});
  for(let k=0;k<250;k++){candidates=await call('native_material_candidates',lookup);if(candidates.state!=='applying')break;await wait(100);}
  assert.equal(candidates.state,'committed',JSON.stringify(candidates));
  const replaced=(await query()).notes.find(n=>n.id===other.id);assert.equal(replaced.label,'ni');assert.equal(replaced.material_region_id,exact.region_id);
  await edit('undo');await select([target.id]);console.log('PASS free alias selection without lyric mutation');
  assert.deepEqual((await status()).selected_note_ids,[target.id]);
  const {picker_id}=await edit('native_material_picker',{note_id:target.id,document_id});const ctx={picker_id,document_id};
  const listing=async()=>{for(let k=0;k<250;k++){const q=await call('native_material_candidates',ctx);if(!['loading','applying'].includes(q.state))return q;await wait(100);}throw Error('picker timeout');};
  const list=await listing();assert.equal(list.state,'ready',JSON.stringify(list));assert.ok(list.total>=2,JSON.stringify(list));
  const picked=list.candidates[0];const action={...ctx,candidate_id:picked.candidate_id};
  const preview=await edit('native_material_action',{...action,action:'context'});assert.equal(preview.committed,false);
  let heard;for(let i=0;i<600;i++){heard=await listing();if(heard.context_state!=='rendering')break;await wait(100);}
  assert.equal(heard.context_state,'ready',JSON.stringify(heard).slice(0,800));assert.equal(heard.context_candidate_id,picked.candidate_id);
  assert.ok(fs.statSync(heard.context_wav).size>1000);assert.equal((await status()).revision,list.revision);assert.deepEqual(await readTuning(),target);
  console.log('PASS context audition leaves live note and revision intact',heard.context_wav);
  assert.match(await call('native_material_action',{...action,action:'choose',candidate_id:'invalid',expected_revision:list.revision},true),/STALE_CANDIDATE/);
  await call('native_material_action',{...action,action:'audition',expected_revision:list.revision});await wait(300);assert.equal((await status()).revision,list.revision);
  await edit('native_material_action',{...action,action:'choose'});const applied=await listing();assert.equal(applied.state,'committed',JSON.stringify(applied));
  const bound=await readTuning();assert.equal(bound.material_region_id,picked.region_id);assert.equal(bound.material_audio_id,picked.audio_id);
  assert.deepEqual(await rows(),notes);await edit('undo');assert.equal((await readTuning()).material_region_id,target.material_region_id);
  console.log('PASS ranked lookup, invalid candidate, audition request, exact binding, reference protected and undo');
 }
 if(hopProject){
  const file=path.join(dir,'hops.hjpx');fs.copyFileSync(hopProject,file);await job('project_open',{path:file,discard_unsaved:true});
  await select((await query()).notes.map(n=>n.id));const s=await inspect();assert.equal(s.groups.length,1);assert.ok(s.groups[0].fully_selected);
  await select(s.groups[0].selected_member_ids);
  const g={document_id:s.document_id,group_id:s.groups[0].group_id,amplitude:.71,expected_revision:s.revision};
  await call('native_glide_preview',g,true);
  const glide=await call('native_glide_preview',{...g,replace_controls:true});assert.equal(glide.committed,false);
  const applied=await call('native_tuning_commit',{document_id:s.document_id,expected_revision:s.revision,preview_id:glide.preview_id});assert.equal(applied.revision,s.revision+1);await edit('undo');
  console.log('PASS full group glide and undo');
 }
 }
} finally {client?.kill();editor.kill();}
