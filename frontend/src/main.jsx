import React, { useEffect, useMemo, useState } from 'react'
import { createRoot } from 'react-dom/client'
import { Activity, ArrowUpRight, Cpu, Gauge, HardDrive, LayoutDashboard, LockKeyhole, MessageSquare, Network, Play, RefreshCw, Server, ShieldCheck, Zap } from 'lucide-react'
import { Area, AreaChart, Bar, BarChart, CartesianGrid, ResponsiveContainer, Tooltip, XAxis, YAxis } from 'recharts'
import './styles.css'

const API = import.meta.env.VITE_API_URL || 'http://localhost:8000/api'
const fmt = (n, d=0) => Number.isFinite(Number(n)) ? Number(n).toLocaleString(undefined,{maximumFractionDigits:d}) : '—'
const formatBytes = n => n < 1024 ? `${n} B` : n < 1024*1024 ? `${(n/1024).toFixed(1)} KB` : `${(n/1024/1024).toFixed(1)} MB`
const statusClass = s => (s||'').toLowerCase()
async function apiFetch(path, init){
  const response = await fetch(`${API}${path}`, init)
  let data = null
  try { data = await response.json() } catch {}
  if (!response.ok) throw new Error(data?.detail || `Request failed (${response.status})`)
  return data
}

function App(){
  const [section,setSection]=useState('dashboard')
  const [system,setSystem]=useState(null)
  const [health,setHealth]=useState(null)
  const [metrics,setMetrics]=useState([])
  const [experiments,setExperiments]=useState([])
  const [scheduler,setScheduler]=useState([])
  const [samples,setSamples]=useState([])
  const [loading,setLoading]=useState(true)
  const [refreshing,setRefreshing]=useState(false)
  const [apiError,setApiError]=useState('')
  const [prompt,setPrompt]=useState('Explain how resource-aware admission control helps manage local LLM inference.')
  const [taskType,setTaskType]=useState('Interactive')
  const [priority,setPriority]=useState(3)
  const [tokens,setTokens]=useState(200)
  const [busy,setBusy]=useState(false)
  const [result,setResult]=useState(null)
  const [error,setError]=useState('')
  const [lastUpdated,setLastUpdated]=useState(null)
  const [taskCount,setTaskCount]=useState(3)
  const [algorithm,setAlgorithm]=useState('FCFS')
  const [quantum,setQuantum]=useState(25)
  const [batchTasks,setBatchTasks]=useState([
    {prompt:'Explain operating system scheduling.',task_type:'Interactive',priority:3,max_tokens:120},
    {prompt:'Explain deadlocks and their prevention.',task_type:'Analysis',priority:1,max_tokens:160},
    {prompt:'Explain virtual memory and paging.',task_type:'Background',priority:2,max_tokens:100},
  ])
  const [batchBusy,setBatchBusy]=useState(false)
  const [batchResult,setBatchResult]=useState(null)
  const [schedulerLog,setSchedulerLog]=useState('')
  const [logFiles,setLogFiles]=useState([])
  const [sessionId]=useState(()=>crypto.randomUUID())
  const [sessionInfo,setSessionInfo]=useState({admitted:false,active_count:0,limit:3,message:'Registering this tab…'})
  const [sessionRows,setSessionRows]=useState([])

  async function refresh(){
    setRefreshing(true)
    try{
      const [s,h,m,e,sc,hs,hs2]=await Promise.all([
        apiFetch('/system'),apiFetch('/health'),apiFetch('/metrics'),apiFetch('/experiments'),apiFetch('/scheduler/comparison'),apiFetch('/system/history'),apiFetch('/logs')
      ])
      setSystem(s);setHealth(h);setMetrics(m);setExperiments(e);setScheduler(sc);setLogFiles(hs2.files||[]);setApiError('');setLastUpdated(new Date())
      const sample={time:new Date().toLocaleTimeString([], {hour:'2-digit',minute:'2-digit',second:'2-digit'}),cpu:s.cpu_percent,ram:s.ram_percent,used:s.ram_used_mb,available:s.ram_available_mb}
      setSamples(prev=>{
        const base=prev.length?prev:(Array.isArray(hs)?hs.map(r=>({time:r.time,cpu:Number(r.cpu)||0,ram:Number(r.ram)||0,used:Number(r.used)||0,available:Number(r.available)||0})):[])
        return [...base,sample].slice(-36)
      })
    }catch(err){setApiError(err.message||'API connection unavailable. Start the backend service to enable live data.')}
    finally{setLoading(false);setRefreshing(false)}
  }
  useEffect(()=>{refresh();const t=setInterval(refresh,4000);return()=>clearInterval(t)},[])

  // Each browser tab registers a unique lease. The backend mutex serializes
  // registry changes; the semaphore enforces the maximum number of active tabs.
  useEffect(()=>{
    let stopped=false
    const payload={session_id:sessionId,label:`Browser tab · ${sessionId.slice(0,8)}`}
    const syncStatus=async()=>{
      try{
        const status=await apiFetch('/sessions')
        if(!stopped){
          const rows=status.sessions||[]
          const thisTabActive=rows.some(row=>row.session_id===sessionId)
          setSessionRows(rows)
          setSessionInfo(prev=>({...prev,active_count:status.active_count,limit:status.limit,
            admitted:thisTabActive,
            message:thisTabActive?'Session admitted':`Session limit reached (${status.limit} active tabs). Waiting for an available slot.`}))
        }
      }catch{}
    }
    const register=async()=>{
      try{
        const data=await apiFetch('/sessions/register',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(payload)})
        if(!stopped)setSessionInfo(data)
        await syncStatus()
      }catch(e){if(!stopped)setSessionInfo({admitted:false,active_count:0,limit:3,message:`Session service unavailable: ${e.message}`})}
    }
    const heartbeat=async()=>{
      try{
        let data=await apiFetch('/sessions/heartbeat',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(payload)})
        if(!data.admitted)data=await apiFetch('/sessions/register',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(payload)})
        if(!stopped)setSessionInfo(data)
        await syncStatus()
      }catch(e){if(!stopped)setSessionInfo(prev=>({...prev,admitted:false,message:'Unable to renew this tab session. Retrying…'}))}
    }
    register()
    // Poll frequently so blocked tabs acquire a freed slot quickly. A heartbeat
    // also retries registration when this tab is waiting for admission.
    const timer=setInterval(heartbeat,2500)
    // sendBeacon with application/json can be dropped by browsers because it
    // may require a CORS preflight. fetch keepalive reliably sends the JSON body
    // while the page is unloading.
    const release=()=>{
      try{
        fetch(`${API}/sessions/release`,{
          method:'POST',
          headers:{'Content-Type':'application/json'},
          body:JSON.stringify(payload),
          keepalive:true
        }).catch(()=>{})
      }catch{}
    }
    window.addEventListener('pagehide',release)
    return()=>{stopped=true;clearInterval(timer);window.removeEventListener('pagehide',release)}
  },[sessionId])


  async function submit(){
    if(!prompt.trim())return
    setBusy(true);setError('');setResult(null)
    try{
      const data=await apiFetch('/tasks',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({prompt,task_type:taskType,priority,max_tokens:Number(tokens)})})
      setResult(data);await refresh()
    }catch(e){setError(e.message||'Unable to reach backend. Is Ollama running?')}
    finally{setBusy(false)}
  }

  function changeTaskCount(value){
    const count=Math.max(1,Math.min(20,Number(value)||1))
    setTaskCount(count)
    setBatchTasks(prev=>Array.from({length:count},(_,i)=>prev[i]||{prompt:'',task_type:'Interactive',priority:3,max_tokens:200}))
  }
  function updateBatchTask(index,key,value){
    setBatchTasks(prev=>prev.map((task,i)=>i===index?{...task,[key]:value}:task))
  }
  async function submitBatch(){
    if(!sessionInfo.admitted){setError('This browser tab has not been admitted. Close another tab or wait for a slot.');return}
    if(batchTasks.slice(0,taskCount).some(t=>!t.prompt.trim())){setError('Please enter a prompt for every task.');return}
    setBatchBusy(true);setError('');setBatchResult(null);setResult(null)
    try{
      const data=await apiFetch('/scheduler/run',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({
        algorithm,quantum:Number(quantum),session_id:sessionId,tasks:batchTasks.slice(0,taskCount).map(t=>({...t,priority:Number(t.priority),max_tokens:Number(t.max_tokens)}))
      })})
      setBatchResult(data)
      const log=await apiFetch('/scheduler/log')
      setSchedulerLog(log.content||'')
      await refresh()
    }catch(e){setError(e.message||'Unable to run scheduled workload. Check that Ollama is running.')}
    finally{setBatchBusy(false)}
  }

  const counts=useMemo(()=>experiments.reduce((a,r)=>{const d=(r.Decision||r.decision||'').toUpperCase();a[d]=(a[d]||0)+1;return a},{}),[experiments])
  const avgLatency=useMemo(()=>{const vals=metrics.map(r=>Number(r.Latency_ms||r.latency_ms)).filter(v=>Number.isFinite(v)&&v>0);return vals.length?vals.reduce((a,b)=>a+b,0)/vals.length:0},[metrics])
  const totalTokens=metrics.reduce((a,r)=>a+Number(r.Generated_Tokens||r.generated_tokens||0),0)
  const nav=[{id:'dashboard',label:'Overview',icon:LayoutDashboard},{id:'inference',label:'Inference console',icon:MessageSquare},{id:'analytics',label:'Analytics',icon:Gauge},{id:'sessions',label:'Session control',icon:LockKeyhole}]
  const apiOnline=health?.api==='online' && !apiError

  return <div className="app-shell">
    <aside className="sidebar">
      <div className="brand"><div className="brand-mark"><Network size={19}/></div><div><b>LLMTrace</b><small>RESOURCE INTELLIGENCE</small></div></div>
      <div className="nav-caption">WORKSPACE</div>
      {nav.map(n=><button key={n.id} className={`nav-item ${section===n.id?'active':''}`} onClick={()=>setSection(n.id)}><n.icon size={17}/><span>{n.label}</span>{n.id==='inference'&&<span className="nav-dot"/>}</button>)}
      <div className="sidebar-bottom"><div className="engine-card"><div className="engine-top"><span className={`live-dot ${apiOnline?'':'offline'}`}/>Engine status</div><strong>{apiOnline&&health?.ollama?'Ollama connected':'Waiting for Ollama'}</strong><small>{health?.model||'Gemma local runtime'}</small><div className="engine-meter"><span style={{width:apiOnline&&health?.ollama?'100%':'12%'}}/></div></div><div className="profile"><div className="avatar">LT</div><div><b>Local workspace</b><small>Ubuntu · localhost</small></div><span className="profile-state"/></div></div>
    </aside>
    <main className="main-area">
      <header className="topbar"><div className="crumb">Workspace <span>/</span> <b>{nav.find(n=>n.id===section)?.label||'Overview'}</b></div><div className="top-actions"><div className={`connection ${sessionInfo.admitted?'':'offline'}`} title={sessionInfo.message}><span className={`live-dot ${sessionInfo.admitted?'':'offline'}`}/>{`Tabs ${sessionInfo.active_count||0}/${sessionInfo.limit||3}`}</div><div className="connection" title={apiError||''}><span className={`live-dot ${apiOnline?'':'offline'}`}/>{apiOnline?'Local engine online':'Engine offline'}</div><button className="refresh-btn" onClick={refresh} title="Refresh"><RefreshCw size={16} className={refreshing?'spin':''}/></button></div></header>
      <div className="content">
        <div className="page-heading"><div><div className="eyebrow">LLM OPERATIONS / LOCAL CLUSTER</div><h1>{section==='dashboard'?'System overview':section==='inference'?'Inference console':section==='sessions'?'Concurrent session control':'Performance analytics'}</h1><p>{section==='dashboard'?'A real-time view of your inference runtime and resource-aware task admission.':section==='sessions'?'Mutex-protected session registry with a three-tab capacity limit.':'Inspect workload performance, resource conditions, and task execution outcomes.'}</p></div><div className="updated">{loading?'Loading telemetry…':refreshing?'Refreshing…':lastUpdated?`Updated ${lastUpdated.toLocaleTimeString()}`:'Waiting for telemetry'}</div>
</div>
        {section==='dashboard'&&<>
          <div className="stat-grid">
            <Stat icon={Cpu} label="CPU utilization" value={`${fmt(system?.cpu_percent,1)}%`} sub="Host processor load" meter={system?.cpu_percent||0} color="violet"/>
            <Stat icon={HardDrive} label="Memory usage" value={`${fmt(system?.ram_percent,1)}%`} sub={`${fmt(system?.ram_used_mb)} / ${fmt(system?.ram_total_mb)} MB`} meter={system?.ram_percent||0} color="cyan"/>
            <Stat icon={Activity} label="Inference latency" value={avgLatency?`${fmt(avgLatency/1000,2)} s`:'—'} sub="Average from recorded runs" color="orange"/>
            <Stat icon={Zap} label="Tokens generated" value={fmt(totalTokens)} sub="Across logged inference calls" color="green"/>
          </div>
          <div className="panel-grid"><div className="panel chart-panel"><PanelTitle title="Resource telemetry" sub="CPU and memory percentage · live samples" tag="LIVE"/><div className="chart-wrap"><ResponsiveContainer width="100%" height="100%"><AreaChart data={samples}><defs><linearGradient id="cpuFill" x1="0" y1="0" x2="0" y2="1"><stop offset="0%" stopColor="#9278ff" stopOpacity={.32}/><stop offset="100%" stopColor="#9278ff" stopOpacity={0}/></linearGradient><linearGradient id="ramFill" x1="0" y1="0" x2="0" y2="1"><stop offset="0%" stopColor="#43d4e8" stopOpacity={.25}/><stop offset="100%" stopColor="#43d4e8" stopOpacity={0}/></linearGradient></defs><CartesianGrid stroke="#20283a" strokeDasharray="3 4"/><XAxis dataKey="time" tick={{fill:'#7f8ba5',fontSize:11}} axisLine={false} tickLine={false}/><YAxis domain={[0,100]} tick={{fill:'#7f8ba5',fontSize:11}} axisLine={false} tickLine={false}/><Tooltip contentStyle={{background:'#111a2b',border:'1px solid #263248',borderRadius:10,color:'#e8edf8'}}/><Area type="monotone" dataKey="cpu" name="CPU" stroke="#9278ff" strokeWidth={2} fill="url(#cpuFill)"/><Area type="monotone" dataKey="ram" name="Memory" stroke="#40cfe4" strokeWidth={2} fill="url(#ramFill)"/></AreaChart></ResponsiveContainer></div><div className="chart-legend"><span><i className="legend-violet"/> CPU</span><span><i className="legend-cyan"/> Memory</span></div></div>
            <div className="panel admission-panel"><PanelTitle title="Admission control" sub="Recent decision distribution"/><div className="decision-summary"><DecisionCard label="Admitted" value={counts.ADMIT||0} tone="admit"/><DecisionCard label="Deferred" value={counts.DEFER||0} tone="defer"/><DecisionCard label="Rejected" value={counts.REJECT||0} tone="reject"/></div><div className="decision-note"><ShieldCheck size={16}/><span>Tasks are evaluated against available RAM, a safety reserve, and the configured hard memory limit.</span></div></div></div>
          <div className="panel table-panel"><PanelTitle title="Admission activity" sub="Latest decisions captured by the API" tag="RECENT"/><ActivityTable rows={experiments}/></div>
        </>}
        {section==='inference'&&<div className="scheduler-workspace">
          <div className="panel scheduler-config">
            <PanelTitle title="Workload & scheduler configuration" sub="Define the tasks yourself, then choose the scheduling policy."/>
            <div className="scheduler-controls">
              <div><label className="field-label">Number of tasks (1–20)</label><input type="number" min="1" max="20" value={taskCount} onChange={e=>changeTaskCount(e.target.value)}/></div>
              <div><label className="field-label">Scheduling algorithm</label><select value={algorithm} onChange={e=>setAlgorithm(e.target.value)}><option value="FCFS">FCFS · First Come, First Served</option><option value="ROUND_ROBIN">Round Robin</option><option value="PRIORITY">Priority Scheduling</option></select></div>
              {algorithm==='ROUND_ROBIN'&&<div><label className="field-label">Round Robin quantum (tokens)</label><input type="number" min="1" max="512" value={quantum} onChange={e=>setQuantum(Math.max(1,Math.min(512,Number(e.target.value))))}/></div>}
            </div>
            <div className="scheduler-explain">{algorithm==='FCFS'?'Admitted tasks execute in the order they were entered.':algorithm==='PRIORITY'?'Lower priority number means higher priority. Equal priorities preserve frontend submission order.':'Each admitted task receives up to the selected token quantum per turn, then returns to the ready queue if it still has tokens remaining.'}</div>
          </div>
          <div className="task-entry-list">
            {batchTasks.slice(0,taskCount).map((task,index)=><div className="panel task-entry" key={index}>
              <div className="task-entry-heading"><h3>Task {index+1}</h3><span>Submission position {index+1}</span></div>
              <label className="field-label">Prompt</label>
              <textarea rows="3" value={task.prompt} onChange={e=>updateBatchTask(index,'prompt',e.target.value)} placeholder={`Enter the prompt for task ${index+1}...`}/>
              <div className="form-row">
                <div><label className="field-label">Task category</label><select value={task.task_type} onChange={e=>updateBatchTask(index,'task_type',e.target.value)}><option>Interactive</option><option>Long Generation</option><option>Background</option><option>Analysis</option></select></div>
                <div><label className="field-label">Priority (1–5)</label><select value={task.priority} onChange={e=>updateBatchTask(index,'priority',Number(e.target.value))}>{[1,2,3,4,5].map(x=><option key={x} value={x}>{x}{x===1?' · highest':x===5?' · lowest':''}</option>)}</select></div>
                <div><label className="field-label">Maximum tokens</label><input type="number" min="1" max="2000" value={task.max_tokens} onChange={e=>updateBatchTask(index,'max_tokens',Math.max(1,Math.min(2000,Number(e.target.value))))}/></div>
              </div>
              <div className="task-estimate">Estimated task RAM: <b>{(50+Number(task.max_tokens)*0.05).toFixed(1)} MB</b></div>
            </div>)}
          </div>
          <button className="run-button scheduler-run" onClick={submitBatch} disabled={!sessionInfo.admitted||batchBusy||batchTasks.slice(0,taskCount).some(t=>!t.prompt.trim())}>{batchBusy?<><RefreshCw size={16} className="spin"/> Scheduling and running tasks…</>:<><Play size={16} fill="currentColor"/> Run {taskCount} tasks using {algorithm==='ROUND_ROBIN'?'Round Robin':algorithm==='PRIORITY'?'Priority':'FCFS'}</>}</button>
          {error&&<div className="error-box">{error}</div>}
          {batchResult&&<div className="panel batch-results">
            <PanelTitle title="Scheduling run results" sub={`Run ${batchResult.run_id} · ${batchResult.algorithm==='ROUND_ROBIN'?'Round Robin':batchResult.algorithm==='PRIORITY'?'Priority Scheduling':'FCFS'}`}/>
            <div className="batch-summary">
              <MiniMetric label="Submitted" value={batchResult.submitted_count}/>
              <MiniMetric label="Admitted" value={batchResult.admitted_count}/>
              <MiniMetric label="Deferred" value={batchResult.deferred_count}/>
              <MiniMetric label="Rejected" value={batchResult.rejected_count}/>
            </div>
            <div className="execution-order"><b>Actual scheduler execution order</b><div>{batchResult.execution_order?.length?batchResult.execution_order.map((id,i)=><React.Fragment key={id}><span className="order-chip">{i+1}. {id}</span>{i<batchResult.execution_order.length-1&&<span className="order-arrow">→</span>}</React.Fragment>):'No admitted tasks were executed.'}</div>
              {batchResult.algorithm==='ROUND_ROBIN'&&batchResult.schedule_trace?.length>0&&<><b className="rr-trace-label">Round Robin turn-by-turn trace</b><div>{batchResult.schedule_trace.map((row,i)=><React.Fragment key={`${row.Task_ID}-${row.Slice_Number}`}><span className="order-chip">#{row.Execution_Position} {row.Task_ID} · slice {row.Slice_Number} · {row.Generated_Tokens} tokens</span>{i<batchResult.schedule_trace.length-1&&<span className="order-arrow">→</span>}</React.Fragment>)}</div></>}
            </div>
            {batchResult.results?.map((r,i)=><div className="batch-task-result" key={r.task_id}>
              <div className="batch-result-head"><div><b>{r.task_id}</b><span>{r.task_type} · Priority {r.priority}</span></div><span className={`result-badge ${statusClass(r.decision==='ADMIT'?r.status:r.decision)}`}>{r.decision==='ADMIT'?r.status:r.decision}</span></div>
              <div className="batch-prompt">{r.prompt}</div>
              <div className="result-reason">{r.reason}</div>
              <div className="result-metrics"><MiniMetric label="Generated tokens" value={r.generated_tokens??'—'}/><MiniMetric label="Latency" value={r.latency_ms!=null?`${fmt(Number(r.latency_ms)/1000,2)} s`:'—'}/><MiniMetric label="Tokens/sec" value={fmt(r.tokens_per_second,2)}/><MiniMetric label="RAM estimate" value={r.estimated_ram_mb!=null?`${r.estimated_ram_mb} MB`:'—'}/></div>
              {r.slices?.length>0&&<div className="slice-list"><b>Round Robin turns:</b> {r.slices.map(s=>`#${s.slice}: ${s.generated_tokens} tokens (${s.remaining_tokens} remaining)`).join(' · ')}</div>}
              {r.response&&<><h4>Model response</h4><div className="response-text">{r.response}</div></>}
            </div>)}
          </div>}
          {schedulerLog&&<div className="panel table-panel"><PanelTitle title="Scheduler execution log" sub="Persistent backend log: logs/scheduler_execution.log"/><pre className="scheduler-log">{schedulerLog}</pre></div>}
        </div>}
        {section==='sessions'&&<div className="panel table-panel">
          <PanelTitle title="Concurrent browser sessions" sub="Maximum three active browser tabs · mutex-protected registry"/>
          <div className="batch-summary"><MiniMetric label="Active tabs" value={`${sessionInfo.active_count||0} / ${sessionInfo.limit||3}`}/><MiniMetric label="Available slots" value={Math.max(0,(sessionInfo.limit||3)-(sessionInfo.active_count||0))}/><MiniMetric label="This tab" value={sessionInfo.admitted?'Admitted':'Blocked'}/></div>
          <div className={sessionInfo.admitted?'decision-note':'error-box'}>{sessionInfo.message}</div>
          <div className="session-table">{sessionRows.map(row=><div className="batch-task-result" key={row.session_id}><b>{row.label}</b><span>{row.session_id}</span><small>Last heartbeat: {row.last_seen}</small></div>)}</div>
        </div>}
        {section==='analytics'&&<><div className="stat-grid"><Stat icon={Gauge} label="Tasks logged" value={fmt(metrics.length)} sub="Inference metric rows" color="violet"/><Stat icon={ShieldCheck} label="Admission records" value={fmt(experiments.length)} sub="Admission experiment entries" color="cyan"/><Stat icon={Activity} label="Average latency" value={avgLatency?`${fmt(avgLatency/1000,2)} s`:'—'} sub="Recorded inference requests" color="orange"/><Stat icon={Zap} label="Total output" value={fmt(totalTokens)} sub="Generated tokens recorded" color="green"/></div><div className="panel table-panel csv-download-panel"><PanelTitle title="Download logging CSVs" sub="Download the CSV log files generated by this project. The list updates when you refresh telemetry." tag="LOG EXPORTS"/><div className="csv-download-list">{logFiles.length?logFiles.map(file=><div className="csv-download-row" key={file.name}><div><b>{file.name}</b><small>{formatBytes(file.size_bytes)} · Updated {new Date(file.updated_at).toLocaleString()}</small></div><a className="csv-download-button" href={`${API}/logs/${encodeURIComponent(file.name)}`} download><ArrowUpRight size={14}/> Download CSV</a></div>):<div className="empty-cell">No CSV log files found yet.</div>}</div></div><div className="panel chart-panel"><PanelTitle title="Scheduler comparison" sub="Average timing metrics from scheduler experiment CSV" tag="CSV DATA"/><div className="chart-wrap tall"><ResponsiveContainer width="100%" height="100%"><BarChart data={scheduler}><CartesianGrid stroke="#20283a" strokeDasharray="3 4"/><XAxis dataKey="Algorithm" tick={{fill:'#9aa7bd',fontSize:11}} axisLine={false} tickLine={false}/><YAxis tick={{fill:'#7f8ba5',fontSize:11}} axisLine={false} tickLine={false}/><Tooltip contentStyle={{background:'#111a2b',border:'1px solid #263248',borderRadius:10,color:'#e8edf8'}}/><Bar dataKey="Average_Waiting_Time" name="Avg waiting" fill="#9278ff" radius={[4,4,0,0]}/><Bar dataKey="Average_Turnaround_Time" name="Avg turnaround" fill="#40cfe4" radius={[4,4,0,0]}/><Bar dataKey="Average_Response_Time" name="Avg response" fill="#f5a65b" radius={[4,4,0,0]}/></BarChart></ResponsiveContainer></div></div><div className="panel table-panel"><PanelTitle title="Inference history" sub="Recent metrics recorded from the engine/API"/><MetricsTable rows={metrics}/></div><div className="panel table-panel"><PanelTitle title="Admission experiments" sub="CSV-backed audit trail"/><ActivityTable rows={experiments}/></div></>}
        <footer className="footer"><span>LLMTrace · Resource-aware local inference</span><span>API {apiOnline?'connected':'disconnected'} <i className={`live-dot ${apiOnline?'':'offline'}`}/></span></footer>
      </div>
    </main>
  </div>
}
function Stat({icon:Icon,label,value,sub,meter,color}){return <div className="stat-card"><div className={`stat-icon ${color}`}><Icon size={18}/></div><div className="stat-label">{label}</div><div className="stat-value">{value}</div><div className="stat-sub">{sub}</div>{meter!==undefined&&<div className="meter"><span className={color} style={{width:`${Math.max(0,Math.min(100,meter))}%`}}/></div>}</div>}
function PanelTitle({title,sub,tag}){return <div className="panel-title"><div><h2>{title}</h2><p>{sub}</p></div>{tag&&<span className="panel-tag">{tag}</span>}</div>}
function DecisionCard({label,value,tone}){return <div className={`decision-card ${tone}`}><div className="decision-label"><i/> {label}</div><strong>{value}</strong></div>}
function MiniMetric({label,value}){return <div className="mini-metric"><span>{label}</span><b>{value}</b></div>}
function ActivityTable({rows}){const data=[...rows].reverse().slice(0,8);return <div className="table-scroll"><table><thead><tr><th>Task</th><th>Type</th><th>Decision</th><th>RAM estimate</th><th>Executed</th><th>Latency</th><th>Time</th></tr></thead><tbody>{data.length?data.map((r,i)=><tr key={i}><td className="task-id">#{r.Task_ID||r.task_id||i+1}</td><td>{r.Task_Type||r.task_type||'—'}</td><td><span className={`status ${statusClass(r.Decision||r.decision)}`}>{r.Decision||r.decision||'—'}</span></td><td>{fmt(r.Estimated_RAM_MB||r.estimated_ram_mb,1)} MB</td><td>{r.Executed||String(r.executed||'—')}</td><td>{r.Latency_ms&&r.Latency_ms!=='N/A'?`${fmt(Number(r.Latency_ms)/1000,2)} s`:r.latency_ms&&r.latency_ms!=='N/A'?`${fmt(Number(r.latency_ms)/1000,2)} s`:'—'}</td><td>{r.Timestamp||r.timestamp||'—'}</td></tr>):<tr><td colSpan="7" className="empty-cell">No admission records yet. Submit an inference task to populate this table.</td></tr>}</tbody></table></div>}
function MetricsTable({rows}){const data=[...rows].reverse().slice(0,8);return <div className="table-scroll"><table><thead><tr><th>Task</th><th>Type</th><th>Latency</th><th>Tokens</th><th>Inference time</th><th>Tokens/sec</th></tr></thead><tbody>{data.length?data.map((r,i)=><tr key={i}><td className="task-id">#{r.Task_ID||i+1}</td><td>{r.Task_Type||'—'}</td><td>{fmt(Number(r.Latency_ms)/1000,2)} s</td><td>{fmt(r.Generated_Tokens)}</td><td>{fmt(r.Inference_ms)} ms</td><td>{fmt(r.Tokens_Per_Second,2)}</td></tr>):<tr><td colSpan="6" className="empty-cell">No inference metrics recorded.</td></tr>}</tbody></table></div>}

createRoot(document.getElementById('root')).render(<App/>)
