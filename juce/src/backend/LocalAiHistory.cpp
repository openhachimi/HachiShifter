#include "LocalAiHistory.h"
#include "LocalAiTurn.h"
#if JUCE_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace hachi::backend
{
namespace
{
#if JUCE_WINDOWS
// Node 24 ships both sqlite and zstd, including consumed-byte counts for DSH's
// concatenated frames. No shell, temp file, CLI invocation or package install.
// The program is constant; provider and ID are separate, restricted arguments.
constexpr auto historyReader = R"HJS(
'use strict';
const fs=require('node:fs'), path=require('node:path'), z=require('node:zlib');
const [provider,wanted='']=process.argv.slice(1), env=process.env, home=require('node:os').homedir();
const entries=new Map(), lines=[]; let chars=0;
const text=x=>typeof x==='string'?x:'';
const parse=s=>{try{return JSON.parse(s)}catch{return null}};
const contents=x=>Array.isArray(x)?x.filter(t=>t?.type==='text'||t?.type==='input_text'||t?.type==='output_text').map(t=>text(t.text)).join('\n'):text(x);
function say(role,s){
 if(role!=='user'&&role!=='assistant')return;
 s=text(s).trim();if(!s)return;
 const item=(role==='user'?'User: ':'Assistant: ')+(s.length>12000?'…'+s.slice(-12000):s);
 lines.push(item);chars+=item.length;while(lines.length>80||chars>48000)chars-=lines.shift().length;
}
function add(id,title,cwd,time,resumable=true){
 if(!/^[A-Za-z0-9_-]{1,160}$/.test(id)||wanted&&id!==wanted||entries.has(id))return;
 entries.set(id,{id,title:text(title).replace(/\s+/g,' ').trim().slice(0,150)||id,cwd:text(cwd).slice(0,4096),time:Number(time)||0,resumable});
}
function children(dir,folders){try{return fs.readdirSync(dir,{withFileTypes:true}).filter(e=>folders?e.isDirectory():e.isFile()).map(e=>path.join(dir,e.name))}catch{return []}}
function stat(f){try{const s=fs.lstatSync(f);return s.isFile()?s:null}catch{return null}}
function chunk(f,start,size){const fd=fs.openSync(f,'r');try{const b=Buffer.allocUnsafe(size);return b.subarray(0,fs.readSync(fd,b,0,size,start))}finally{fs.closeSync(fd)}}
function tail(f,size,max=8388608){const n=Math.min(max,size);return chunk(f,size-n,n)}
function database(f){if(!stat(f))return;const db=new (require('node:sqlite').DatabaseSync)(f,{readOnly:true,allowExtension:false});db.exec('PRAGMA query_only=ON; PRAGMA busy_timeout=200');return db}
function codex(){
 const root=env.CODEX_HOME||path.join(home,'.codex');let history;
 try{
  const db=database(path.join(root,'state_5.sqlite'));
  if(db){const sql=`SELECT id, substr(title,1,180) title,cwd,updated_at FROM threads WHERE archived=0 AND agent_role IS NULL `;
   for(const row of (wanted?db.prepare(sql+'AND id=?').all(wanted):db.prepare(sql+'ORDER BY updated_at DESC LIMIT 500').all()))add(row.id,row.title,row.cwd,row.updated_at*1000);
   db.close();}
 }catch{}
 if(wanted&&entries.has(wanted))try{
  history=database(path.join(root,'thread_history_1.sqlite'));
  const rows=history.prepare(`SELECT item_json FROM thread_items WHERE thread_id=? AND item_type IN ('userMessage','agentMessage') AND length(item_json)<2097152 ORDER BY rollout_ordinal DESC LIMIT 80`).all(wanted);
  for(const r of rows.reverse()){const m=parse(r.item_json);if(m?.type==='userMessage')say('user',contents(m.content));if(m?.type==='agentMessage')say('assistant',m.text)}
 }catch{}finally{history?.close()}
 if(wanted?lines.length:entries.size)return;
 const tree=path.join(root,'sessions');
 for(const year of children(tree,true))for(const month of children(year,true))for(const day of children(month,true))for(const f of children(day,false)){
  const id=path.basename(f).match(/-([a-f0-9-]{36})\.jsonl(?:\.zst)?$/i)?.[1];if(!id||wanted&&wanted!==id)continue;
  try{const st=stat(f);if(!st)continue;let b;
   if(f.endsWith('.zst')){if(st.size>33554432||!wanted&&st.size>2097152)continue;b=z.zstdDecompressSync(chunk(f,0,st.size),{maxOutputLength:67108864})}
   else b=chunk(f,0,Math.min(st.size,262144));
   const meta=parse(b.subarray(0,262144).toString().split('\n')[0])?.payload;if(meta?.id!==id||meta.source?.subagent)continue;
   if(wanted&&!f.endsWith('.zst'))b=tail(f,st.size);
   const rows=b.subarray(-8388608).toString().split('\n').map(parse).filter(Boolean);
   const events=rows.filter(r=>r.type==='event_msg'&&['user_message','agent_message'].includes(r.payload?.type));
   add(id,events.find(r=>r.payload.type==='user_message')?.payload.message,meta.cwd,st.mtimeMs);
   if(wanted){if(events.length)for(const r of events)say(r.payload.type==='user_message'?'user':'assistant',r.payload.message);
    else for(const r of rows)if(r.type==='response_item'&&r.payload?.type==='message')say(r.payload.role,contents(r.payload.content));return}
  }catch{}
 }
}
function claude(){
 const root=path.join(env.CLAUDE_CONFIG_DIR||path.join(home,'.claude'),'projects');
 for(const dir of children(root,true))for(const f of children(dir,false)){
  if(!f.endsWith('.jsonl'))continue;const id=path.basename(f,'.jsonl');if(wanted&&id!==wanted)continue;
  try{const st=stat(f);if(!st)continue;const initial=chunk(f,0,Math.min(st.size,131072)).toString().split('\n').map(parse).filter(Boolean);
   const rows=tail(f,st.size,wanted?8388608:32768).toString().split('\n').map(parse).filter(Boolean);
   const meta=initial.find(r=>r.sessionId===id&&r.cwd)||rows.find(r=>r.sessionId===id&&r.cwd);if(!meta||meta.isSidechain)continue;
   const title=rows.findLast(r=>r.customTitle)?.customTitle||rows.findLast(r=>r.aiTitle)?.aiTitle||contents(initial.find(r=>r.type==='user'&&!r.isMeta)?.message?.content);
   add(id,title,meta.cwd,st.mtimeMs);
   if(wanted){for(const r of rows)if(r.sessionId===id&&!r.isSidechain&&!r.isMeta&&!r.isCompactSummary&&r.type===r.message?.role)say(r.type,contents(r.message.content));return}
  }catch{}
 }
}
function opencode(){
 const f=path.join(env.XDG_DATA_HOME||path.join(home,'.local','share'),'opencode','opencode.db');const db=database(f);if(!db)return;
 const sql=`SELECT id,substr(title,1,180) title,directory,time_updated FROM session WHERE parent_id IS NULL AND time_archived IS NULL `;
 for(const s of (wanted?db.prepare(sql+'AND id=?').all(wanted):db.prepare(sql+'ORDER BY time_updated DESC LIMIT 500').all()))add(s.id,s.title,s.directory,s.time_updated);
 if(wanted&&entries.has(wanted)){
  const msgs=db.prepare(`SELECT id,json_extract(data,'$.role') role FROM message WHERE session_id=? ORDER BY time_created DESC,id DESC LIMIT 80`).all(wanted);
  const parts=db.prepare(`SELECT substr(json_extract(data,'$.text'),-12000) body FROM part WHERE message_id=? AND session_id=? AND json_extract(data,'$.type')='text' AND NOT coalesce(json_extract(data,'$.synthetic'),0) AND NOT coalesce(json_extract(data,'$.ignored'),0) ORDER BY id LIMIT 32`);
  for(const m of msgs.reverse())if(['user','assistant'].includes(m.role))say(m.role,parts.all(m.id,wanted).map(p=>text(p.body)).join('\n'));
 }db.close();
}
const magic=Buffer.from([40,181,47,253]);
function frames(b,visit){let start=0,remaining=33554432;
 while(start<b.length&&remaining>0){try{
  const d=z.zstdDecompressSync(b.subarray(start),{info:true,maxOutputLength:Math.min(remaining,8388608)});if(!d.engine.bytesWritten)break;
  start+=d.engine.bytesWritten;remaining-=d.buffer.length;for(const s of d.buffer.toString().split('\n')){const r=parse(s);if(r)visit(r)}
 }catch{start=b.indexOf(magic,start+1);if(start<0)break}}
}
function dsh(){
 const root=path.join(env.DSH_HOME||path.join(home,'.dsh'),'sessions');
 for(const dir of children(root,true))for(const sub of children(dir,true)){
  const id=path.basename(sub);if(wanted&&id!==wanted)continue;
  for(const version of [4,3])try{
   const f=path.join(sub,'session.v'+version+'.jsonl.zstd'),st=stat(f);if(!st)continue;
   const head=chunk(f,0,Math.min(st.size,65536));const meta=parse(z.zstdDecompressSync(head,{maxOutputLength:262144}).toString());
   if(meta?.type!=='session'||meta.id!==id||meta.origin==='subagent'||meta.delegationDepth>0)continue;
   let title='',first='',preset=meta.agentPreset??null;const describe=r=>{if(r.type==='session/title')title=text(r.data?.title);if(r.type==='agent-preset/selected')preset=r.data?.agentPreset;if(!first&&r.type==='user/message'&&r.data?.source?.kind==='user')first=contents(r.data.content)};
   frames(head,describe);
   if(wanted){const b=tail(f,st.size);let cursor=b.length,limit=0;while(limit<500&&cursor>0){const at=b.lastIndexOf(magic,cursor-1);if(at<0)break;cursor=at;++limit}
    frames(b.subarray(cursor),r=>{describe(r);const m=r.data?.message||r.data;
     if(r.type==='user/message'&&m?.role==='user'&&m.source?.kind==='user')say('user',contents(m.content));
     if(r.type==='assistant/message'&&m?.role==='assistant')say('assistant',contents(m.content));});
   }
   add(id,title||first,meta.cwd,st.mtimeMs,preset===null&&!!meta.cwd);break;
  }catch{}
  if(wanted&&entries.has(wanted))return;
 }
}
try{({codex,claude,opencode,dsh})[provider]()}catch{}
process.stdout.write(JSON.stringify({entries:[...entries.values()].sort((a,b)=>b.time-a.time).slice(0,500),transcript:lines.join('\n\n')}));
)HJS";

struct PipeHandle
{
    HANDLE value=nullptr;
    ~PipeHandle(){close();}
    void close(){if(value&&value!=INVALID_HANDLE_VALUE)CloseHandle(value);value=nullptr;}
};

juce::var runHistoryReader(const juce::String& provider,const juce::String& id,const std::atomic_bool& cancel)
{
    if(cancel.load()||(provider!="codex"&&provider!="claude"&&provider!="opencode"&&provider!="dsh")
        ||id.length()>160||!id.containsOnly("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-"))return {};
    const juce::File node(localAiExecutablePath("node"));
    if(node==juce::File{})return {};
    const auto program=juce::String::fromUTF8(historyReader);
    if(program.containsChar('"'))return {}; // -e literal, not a shell command
    // Keep the mutable command line alive through CreateProcessW.
    const auto args=node.getFullPathName().quoted()+" --no-warnings -e "+program.quoted()+" -- "+provider+" "+id;
    std::wstring mutableArgs(args.toWideCharPointer());
    SECURITY_ATTRIBUTES security{sizeof(SECURITY_ATTRIBUTES),nullptr,TRUE};
    PipeHandle readEnd,writeEnd,discard;
    if(!CreatePipe(&readEnd.value,&writeEnd.value,&security,0)||!SetHandleInformation(readEnd.value,HANDLE_FLAG_INHERIT,0))return {};
    discard.value=CreateFileW(L"NUL",GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,&security,OPEN_EXISTING,0,nullptr);
    if(discard.value==INVALID_HANDLE_VALUE)return {};
    STARTUPINFOW startup{};startup.cb=sizeof(startup);startup.dwFlags=STARTF_USESTDHANDLES;
    startup.hStdInput=discard.value;startup.hStdError=discard.value;startup.hStdOutput=writeEnd.value;
    PROCESS_INFORMATION process{};
    if(!CreateProcessW(node.getFullPathName().toWideCharPointer(),mutableArgs.data(),nullptr,nullptr,TRUE,CREATE_NO_WINDOW,nullptr,nullptr,&startup,&process))return {};
    PipeHandle child{process.hProcess};CloseHandle(process.hThread);writeEnd.close();discard.close();
    const auto deadline=GetTickCount64()+20000;
    juce::MemoryOutputStream output;
    for(;;)
    {
        if(cancel.load()||GetTickCount64()>deadline||output.getDataSize()>4*1024*1024)
        {TerminateProcess(child.value,1);WaitForSingleObject(child.value,1000);return {};}
        DWORD available=0;
        if(PeekNamedPipe(readEnd.value,nullptr,0,nullptr,&available,nullptr)&&available)
        {
            char bytes[8192];DWORD size=0;
            if(!ReadFile(readEnd.value,bytes,juce::jmin<DWORD>(available,sizeof(bytes)),&size,nullptr)||!size)break;
            output.write(bytes,size);continue;
        }
        if(WaitForSingleObject(child.value,10)==WAIT_OBJECT_0)
        {
            if(PeekNamedPipe(readEnd.value,nullptr,0,nullptr,&available,nullptr)&&available)continue;
            break;
        }
    }
    DWORD code=1;
    if(!GetExitCodeProcess(child.value,&code)||code!=0||cancel.load())return {};
    return juce::JSON::parse(output.toUTF8());
}
#else
juce::var runHistoryReader(const juce::String&,const juce::String&,const std::atomic_bool&){return {};}
#endif
LocalAiEntry entry(const juce::var& value)
{
    return {value["id"].toString(),value["title"].toString(),value["cwd"].toString(),(bool)value.getProperty("resumable",true)};
}
}
std::vector<LocalAiEntry> listLocalAiSessions(const juce::String& provider,const std::atomic_bool& cancel)
{
    std::vector<LocalAiEntry> result;
    const auto response=runHistoryReader(provider,{},cancel);
    if(const auto* items=response["entries"].getArray())for(const auto& item:*items)result.push_back(entry(item));
    return result;
}
LocalAiEntry readLocalAiSession(const juce::String& provider,const juce::String& id,juce::String& transcript,const std::atomic_bool& cancel)
{
    transcript.clear();if(id.isEmpty())return {};
    const auto response=runHistoryReader(provider,id,cancel);
    if(const auto* items=response["entries"].getArray())for(const auto& item:*items)if(item["id"].toString()==id&&!cancel.load())
    {transcript=response["transcript"].toString();return entry(item);}
    return {};
}
}
