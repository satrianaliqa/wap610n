const $=id=>document.getElementById(id);
const esc=s=>String(s==null?'':s).replace(/&/g,'&amp;').replace(/</g,'&lt;').replace(/>/g,'&gt;').replace(/"/g,'&quot;').replace(/'/g,'&#39;');
const S={st:{},wf:{},cf:{},wm:{current_wmm:'0',ac:{}},cl:[],rm:{},ex:{},slList:[],aclList:[],rtList:[],vlList:[],pfList:[],aps:[],selAp:-1,conAp:null,upSec:0,ioPrev:null,ioRate:{erx:0,etx:0,wrx:0,wtx:0},dgTool:'ping',dgHost:'1.1.1.1',dgOut:'Ready.',logType:'dmesg',logOut:'Click Refresh to load system log.',pkg:null,pkgQ:'',pkgF:'all',pkgOut:'Click "Update Index" to fetch available packages.',pkgBusy:false,dirty:false};
let T=0,tmToast=null,modalTimer=null,wpsAbort=null,lastAct=Date.now(),authPaused=false,pollTick=0,pollBusy=false;

function msg(t){const e=$('ts');e.textContent=t;e.classList.add('on');clearTimeout(tmToast);tmToast=setTimeout(()=>e.classList.remove('on'),2800);}
const ut=s=>{const p=n=>String(n|0).padStart(2,'0');return`${s/86400|0}d ${p(s%86400/3600)}:${p(s%3600/60)}:${p(s%60)}`;};
function fmtB(n){n=Number(n)||0;if(n<1024)return n+' B';if(n<1048576)return(n/1024).toFixed(1)+' KB';if(n<1073741824)return(n/1048576).toFixed(2)+' MB';return(n/1073741824).toFixed(2)+' GB';}
const fmtR=r=>r>=1024?(r/1024).toFixed(1)+' MB/s':r.toFixed(1)+' KB/s';

async function getJ(u){const r=await fetch(u,{cache:'no-store',credentials:'same-origin'});if(!r.ok)throw new Error('HTTP '+r.status);return r.json();}
async function getT(u){const r=await fetch(u,{cache:'no-store',credentials:'same-origin'});if(!r.ok)throw new Error('HTTP '+r.status);return r.text();}
async function postForm(u,params){
  const body=new URLSearchParams();
  Object.keys(params).forEach(k=>{if(params[k]!=null)body.append(k,String(params[k]));});
  const r=await fetch(u,{method:'POST',credentials:'same-origin',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:body.toString()});
  const txt=await r.text();
  if(!r.ok){
    if(r.status===401)authPaused=true;
    try{const j=JSON.parse(txt);if(j&&j.message)throw new Error(j.message);}catch(e){if(e&&!(e instanceof SyntaxError))throw e;}
    const clean=txt.trim();
    if(clean&&clean[0]!=='<'&&clean.length<=160)throw new Error(clean);
    throw new Error('HTTP '+r.status);
  }
  return txt;
}
async function postCtl(params){
  const txt=await postForm('/cgi-bin/router_ctl.cgi',params);
  let j;try{j=JSON.parse(txt);}catch{throw new Error(txt||'Invalid JSON response');}
  if(j.status!=='success')throw new Error(j.message||'Operation failed');
  return j;
}

function isIp(s){
  const m=/^(\d{1,3})\.(\d{1,3})\.(\d{1,3})\.(\d{1,3})$/.exec(String(s||'').trim());
  if(!m)return false;
  const o=m.slice(1).map(Number);
  if(o.some(x=>x<0||x>255))return false;
  return !(o[0]===0||o[0]===127||o[0]>=224);
}
function isMask(s){
  const m=/^(\d{1,3})\.(\d{1,3})\.(\d{1,3})\.(\d{1,3})$/.exec(String(s||'').trim());
  if(!m)return false;
  const o=m.slice(1).map(Number);
  if(o.some(x=>x<0||x>255))return false;
  if(o[0]!==255)return false;
  const v=((o[0]<<24)|(o[1]<<16)|(o[2]<<8)|o[3])>>>0;
  if(v===0||v===0xFFFFFFFF)return false;
  const inv=(~v)>>>0;
  return (inv&(inv+1))===0;
}
function sameSub(ip1,ip2,mask){
  const toN=s=>s.split('.').reduce((a,x)=>((a<<8)|Number(x))>>>0,0);
  const m=toN(mask);return (toN(ip1)&m)===(toN(ip2)&m);
}
const isMac=s=>/^([0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2}$/.test(String(s||'').trim());
const isHost=s=>/^[A-Za-z0-9._-]{1,64}$/.test(String(s||'').trim());
const isIdent=s=>/^[A-Za-z0-9_-]+$/.test(String(s||'').trim());

function showModal(title,status,pct,hint,canCancel){
  $('mt').textContent=title;$('ms').textContent=status;
  const v=Math.max(0,Math.min(100,pct|0));
  $('mp').style.width=v+'%';$('mpct').textContent=v+'%';
  $('mhint').textContent=hint||'Do not power off device';
  $('mact').hidden=!canCancel;$('md').hidden=false;
}
function hideModal(){clearInterval(modalTimer);modalTimer=null;wpsAbort=null;$('md').hidden=true;$('mact').hidden=true;}
function cancelModal(){if(wpsAbort){wpsAbort();}else{hideModal();}}

function waitBusy(title,secs,newUrl,skipEarly){
  if(modalTimer){clearInterval(modalTimer);modalTimer=null;}
  let t=0,maxT=Math.max(5,secs||15),inFlight=false;
  showModal(title,'Saving configuration...',10,'Device applying settings...');
  const hs=$('hs');hs.textContent='APPLYING';hs.className='u w';
  modalTimer=setInterval(async()=>{
    t++;
    const pct=Math.min(95,10+Math.round((t/maxT)*85));
    showModal(title,'Applying changes & syncing flash...',pct,'Waiting for device...');
    if(newUrl&&secs<30&&t>=Math.min(8,maxT-2)){
      clearInterval(modalTimer);modalTimer=null;
      showModal(title,'Redirecting to new address...',100,'Connecting to '+newUrl);
      setTimeout(()=>{location.href=newUrl;},1500);
      return;
    }
    if(!newUrl&&!skipEarly&&t>=2&&secs<30&&!inFlight){
      inFlight=true;
      try{
        const r=await fetch('/api/status.json',{cache:'no-store',credentials:'same-origin'});
        if(r.status===401){hideModal();location.reload();return;}
        if(r.ok){const j=await r.json();if(!j.busy){hideModal();await refreshAll(true);ren();msg('Settings applied');return;}}
      }catch{}finally{inFlight=false;}
    }
    if(t>=maxT){
      hideModal();
      if(newUrl){location.href=newUrl;}else{await refreshAll(true);ren();msg('Operation finished');}
    }
  },1000);
}

async function applyGoForm(url,params,title,secs,newUrl){
  try{showModal(title,'Submitting request...',5,'Sending to device...');await postForm(url,params);S.dirty=false;waitBusy(title,secs,newUrl);}
  catch(err){hideModal();msg('Save failed: '+err.message);}
}

function syncExtArrays(){
  const ex=S.ex||{};
  S.slList=((ex.dhcp&&ex.dhcp.static_leases)||[]).map(l=>{const p=l.split('|');return{mac:p[0]||'',ip:p[1]||'',host:p[2]||''};}).filter(x=>x.mac&&x.ip);
  S.aclList=((ex.acl&&ex.acl.raw)||'').split(/\s+/).map(x=>x.trim()).filter(isMac);
  S.rtList=(ex.routes||[]).map(l=>{const p=l.split('|');return{dest:p[0]||'',mask:p[1]||'',gw:p[2]||'0.0.0.0',iface:p[3]||'br0',metric:p[4]||'0'};}).filter(x=>x.dest&&x.mask);
  S.vlList=(ex.vlans||[]).map(l=>{const p=l.split('|');return{vid:p[0]||'',iface:p[1]||'eth0',mode:p[2]||'bridge',ip:p[3]||'',mask:p[4]||''};}).filter(x=>x.vid);
  S.pfList=((ex.router&&ex.router.portfwd)||[]).map(l=>{const p=l.split('|');return{name:p[0]||'rule',proto:p[1]||'tcp',s:p[2]||'',e:p[3]||'',ip:p[4]||'',intp:p[5]||'0',en:p[6]!=='0'};}).filter(x=>x.s&&x.ip);
}

async function refreshAll(syncLists){
  const tNow=Date.now(),onAuth=e=>{if(String(e.message)==='HTTP 401')authPaused=true;},reqs=[
    getJ('/api/status.json').then(d=>{S.st=d;S.upSec=Number(d.uptime_sec)||0;}).catch(onAuth),
    getJ('/api/wifi.json').then(d=>{
      S.wf=d;
      const e=d.eth0||{},w=d.wlan0||{};
      if(S.ioPrev){
        const dt=(tNow-S.ioPrev.ts)/1000;
        if(dt>=1){
          S.ioRate={
            erx:Math.max(0,((Number(e.rx_bytes)||0)-S.ioPrev.erx)/1024/dt),
            etx:Math.max(0,((Number(e.tx_bytes)||0)-S.ioPrev.etx)/1024/dt),
            wrx:Math.max(0,((Number(w.rx_bytes)||0)-S.ioPrev.wrx)/1024/dt),
            wtx:Math.max(0,((Number(w.tx_bytes)||0)-S.ioPrev.wtx)/1024/dt)
          };
        }
      }
      S.ioPrev={ts:tNow,erx:Number(e.rx_bytes)||0,etx:Number(e.tx_bytes)||0,wrx:Number(w.rx_bytes)||0,wtx:Number(w.tx_bytes)||0};
    }).catch(onAuth),
    getJ('/api/config.json').then(d=>{S.cf=d;}).catch(onAuth),
    getJ('/api/clients.json').then(d=>{S.cl=d.clients||[];}).catch(onAuth),
    getJ('/api/state.json').then(d=>{if(d&&d.status==='success'){S.ex=d;if(d.remote)S.rm=d.remote;if(syncLists!==false){syncExtArrays();S.dirty=false;}}}).catch(onAuth)
  ];
  if(P[T]&&P[T][2]==='wireless')reqs.push(getJ('/api/wmm.json').then(d=>{if(d&&d.ac)S.wm=d;}).catch(onAuth));
  await Promise.all(reqs);
  updateHeader();
}

async function syncNow(){
  S.dirty=false;authPaused=false;lastAct=Date.now();
  await refreshAll(true);
  ren();
  msg('Synced live router state');
}

function updateHeader(){
  const st=S.st,cf=S.cf;
  const host=st.hostname||cf.hostname||'WAP610N';
  const ip=st.ip||cf.ip_lan||location.hostname;
  const ver=st.version?('FW '+st.version):'WAP610N';
  $('hm').textContent=host;$('hv').textContent=`${ver} | ${ip}`;document.title=`${host} - ${ip}`;
  const hs=$('hs');
  if(st.busy){hs.textContent='BUSY';hs.className='u w';}
  else if(cf.network_type==='0'){hs.textContent='STA UP';hs.className='u';}
  else{hs.textContent='AP UP';hs.className='u';}
}

const secName=m=>({'1':'Open','2':'WEP','3':'WPA/WPA2-Personal','4':'WPA/WPA2-Enterprise'}[String(m)]||('Mode '+m));
const chName=c=>(!c||String(c)==='0')?'Auto':'Ch '+c;
const CH2=[['0','Auto'],...[1,2,3,4,5,6,7,8,9,10,11,12,13,14].map(x=>[String(x),'Ch '+x])];
const CH5=[['0','Auto'],...[36,40,44,48,52,56,60,64,100,104,108,112,116,120,124,128,132,136,140,149,153,157,161,165].map(x=>[String(x),'Ch '+x])];
const opt=(vals,cur)=>vals.map(([v,l])=>`<option value="${esc(v)}"${String(cur)===String(v)?' selected':''}>${esc(l)}</option>`).join('');
const kv=(t,rows,extra='')=>`<div class="p"><h2>${esc(t)}${extra}</h2><div class="k">${rows.map(([k,v,cls])=>`<span>${esc(k)}</span><span class="${cls||''}">${v}</span>`).join('')}</div></div>`;
